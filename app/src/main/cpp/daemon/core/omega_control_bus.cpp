/*
 * omega_control_bus.cpp — Implementación de OmegaControlBus
 *
 * Writer (daemon process):  crea/abre SHM, publica snapshots atómicos.
 * Reader (audioserver):     mapea SHM en read-only, lee sin bloqueo.
 *
 * Validado en host (g++/clang++ sin NDK). Integración ARM64: ver CI gate.
 *
 * ABI v19 (Fase 0 de la 518, 2026-12-01: reconciliación de la ABI v18
 * colisionada — fused_* de la 517 + HMAC-SHA256 de la auditoría 39 H6):
 * el snapshot lleva HMAC-SHA256 (campo hmac[32] tras crc32) con clave por
 * instalación en snapshot_hmac.key (0640 root:audio, grupo 1005). publish()
 * estampa el HMAC; readLatest() lo verifica antes de aceptar (con recarga
 * por mtime si la clave rotó) y exige timestamp_ms monótono (anti-replay).
 * Sin clave, el bus opera en modo CRC-only SOLO en bootstrap (el fichero
 * clave aún no existe) o para el lector app sin privilegio (EACCES por
 * diseño, solo telemetría). Si el fichero clave EXISTE pero no se puede
 * cargar, publish() se niega a publicar y readLatest() rechaza el
 * snapshot (fail-closed, 522): un HMAC esperado no se degrada en
 * silencio a CRC (eso hizo silencioso el fallo de la 519).
 */

#include "../../include/omega_control_bus.h"
#include "OmegaDspSnapshot.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#if defined(__ANDROID__)
#include <grp.h>
#endif

namespace ivanna {

// ── Helpers internos ──────────────────────────────────────────────────────────

static uint64_t nowMs() noexcept {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1'000'000ULL);
}

// GID audio (AID_AUDIO = 1005, fijo en Android): el grupo que puede leer
// el snapshot (0640) y la clave HMAC. BUG 519 (verificado en vivo
// 2026-12-03, Moto G85): el servicio de audio
// (android.hardware.audio.service_64, dominio SELinux hal_audio_default,
// UID 1041 audioserver) NO tiene el grupo audioserver (1041) entre sus
// grupos suplementarios; SÍ tiene el grupo audio (1005). Por eso un
// snapshot 0640 root:audioserver le daba EACCES en openReader() a nivel
// DAC, antes de que SELinux entrara en juego — la premisa vieja («el
// efecto lee por grupo audioserver») era falsa para ese proceso. En
// Android se resuelve por nombre (como effect_local_files.h con
// getpwnam); en host es el literal 1005 (el fchown fallará sin root y se
// aplica el fallback 0644).
static gid_t audioGid() noexcept {
#if defined(__ANDROID__)
    if (const struct group* gr = ::getgrnam("audio")) {
        return gr->gr_gid;
    }
#endif
    return static_cast<gid_t>(1005);
}

// Lee un fichero de clave de exactamente 32 bytes. Devuelve false si no
// existe, no se puede leer o no tiene 32 bytes exactos (clave inválida:
// nunca se acepta parcial).
static bool readKeyFile(const char* path, uint8_t key[32], uint64_t& mtimeOut) noexcept {
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st{};
    const bool okStat = (::fstat(fd, &st) == 0);
    bool ok = false;
    if (okStat && S_ISREG(st.st_mode) && st.st_size == 32) {
        uint8_t buf[32];
        ssize_t got = 0;
        while (got < 32) {
            const ssize_t n = ::read(fd, buf + got, 32 - static_cast<size_t>(got));
            if (n <= 0) break;
            got += n;
        }
        if (got == 32) {
            std::memcpy(key, buf, 32);
            mtimeOut = static_cast<uint64_t>(st.st_mtime);
            ok = true;
        }
    }
    ::close(fd);
    return ok;
}

// ── Clave HMAC del snapshot ───────────────────────────────────────────────────

bool OmegaControlBus::loadHmacKey(const char* keyPath) const noexcept {
    uint8_t key[32];
    uint64_t mtime = 0;
    if (!readKeyFile(keyPath, key, mtime)) return false;
    std::memcpy(m_hmacKey, key, 32);
    m_hasHmacKey = true;
    m_hmacKeyMtime = mtime;
    return true;
}

// Repara el grupo de una clave HMAC ya existente (best-effort, sin
// fallar la carga): una clave de la 519 nace 0640 root:audioserver y el
// servicio de audio no puede leerla (bug 519). Solo la toca el daemon
// (root); si el chown falla (host sin root) se sigue con lo que haya.
static void repairHmacKeyGroup(const char* keyPath) noexcept {
    struct stat st{};
    if (::stat(keyPath, &st) != 0) return;
    const gid_t agid = audioGid();
    if (st.st_gid == agid) return;
    if (::chown(keyPath, static_cast<uid_t>(-1), agid) != 0) {
        OMEGA_CTRL_LOGW("generateHmacKey: chown de la clave existente a audio falló (%s) — el efecto seguirá sin leerla si es 0640",
                        strerror(errno));
    }
}

bool OmegaControlBus::generateHmacKey(const char* keyPath) noexcept {
    // Si ya existe una clave válida, reutilizarla (clave por instalación).
    // Antes de devolverla, reparar su grupo si viene de la 519 (0640
    // root:audioserver): sin esto el daemon nunca endurece la clave vieja
    // y el efecto seguiría sin poder leerla tras cada reinicio.
    if (loadHmacKey(keyPath)) {
        repairHmacKeyGroup(keyPath);
        return true;
    }
    // Generar 32 bytes de /dev/urandom.
    uint8_t key[32];
    const int ur = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (ur < 0) {
        OMEGA_CTRL_LOGW("generateHmacKey: /dev/urandom no disponible: %s", strerror(errno));
        return false;
    }
    ssize_t got = 0;
    while (got < 32) {
        const ssize_t n = ::read(ur, key + got, 32 - static_cast<size_t>(got));
        if (n <= 0) break;
        got += n;
    }
    ::close(ur);
    if (got != 32) {
        OMEGA_CTRL_LOGW("generateHmacKey: /dev/urandom dio %d/32 bytes", (int)got);
        return false;
    }
    // Crear con O_EXCL (si otro proceso la creó entre medias, cargar esa).
    const int fd = ::open(keyPath, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0640);
    if (fd < 0) {
        if (errno == EEXIST) {
            const bool ok = loadHmacKey(keyPath);
            if (ok) repairHmacKeyGroup(keyPath);
            return ok;
        }
        OMEGA_CTRL_LOGW("generateHmacKey: open(%s) failed: %s (el efecto no puede crearla: solo root)",
                        keyPath, strerror(errno));
        return false;
    }
    // fchmod explícito (umask no debe debilitar el 0640 pedido en open()).
    if (::fchmod(fd, 0640) != 0) {
        OMEGA_CTRL_LOGW("generateHmacKey: fchmod 0640 falló: %s", strerror(errno));
        ::close(fd);
        return false;
    }
    // Grupo audio (bug 519): el efecto (servicio de audio, grupo audio
    // 1005) debe poder LEER la clave. Si el fchown falla (grupo
    // inexistente en host sin root), el fichero queda 0640 root:root y el
    // efecto no podrá leerlo: se degrada a 0644 con warning (el HMAC sigue
    // protegiendo la autenticidad; solo la confidencialidad de la clave
    // baja al estado previo al fix).
    if (::fchown(fd, 0, audioGid()) != 0) {
        OMEGA_CTRL_LOGW("generateHmacKey: fchown a audio falló (%s) — clave en 0644 (degradado)",
                        strerror(errno));
        (void)::fchmod(fd, 0644);
    }
    ssize_t written = 0;
    while (written < 32) {
        const ssize_t n = ::write(fd, key + written, 32 - static_cast<size_t>(written));
        if (n <= 0) break;
        written += n;
    }
    ::close(fd);
    if (written != 32) {
        OMEGA_CTRL_LOGW("generateHmacKey: escritura incompleta (%d/32 bytes)", (int)written);
        return false;
    }
    return loadHmacKey(keyPath);
}

void OmegaControlBus::ensureHmacKey() const noexcept {
    if (m_hasHmacKey || m_hmacKeyDenied) return;
    const uint64_t now = nowMs();
    if (now - m_lastKeyRetryMs < 1000ULL) return;  // <= 1 intento/s
    m_lastKeyRetryMs = now;
    // Distinguir "aún no existe" (el daemon no la creó: reintentar luego)
    // de "sin permiso" (este proceso nunca podrá leerla: la app).
    struct stat st{};
    if (::stat(m_hmacKeyPath, &st) != 0) {
        if (errno == EACCES) m_hmacKeyDenied = true;
        return;
    }
    // 522: el fichero EXISTE: si no se puede cargar (corrupto, tamaño
    // != 32 B, permisos rotos), la clave es esperada pero inutilizable:
    // marcarlo para que publish() se niegue y readLatest() rechace
    // (fail-closed). Si carga, limpiar la marca (rotación reparada).
    if (loadHmacKey(m_hmacKeyPath)) {
        m_hmacKeyUnreadable = false;
    } else {
        m_hmacKeyUnreadable = true;
    }
}

// Copia consistente del snapshot bajo seqlock (sin checks de generación
// ni de HMAC): para el log de attach, que no debe leer m_region->snapshot
// directo (auditoría 39, snapshot H6).
bool OmegaControlBus::snapshotCopyLocked(OmegaDspSnapshot& out) const noexcept {
    if (!m_region) return false;
    for (int retries = 0; retries < 32; ++retries) {
        const uint32_t g1 = m_region->guard.load(std::memory_order_acquire);
        if (g1 & 1u) continue;
        std::memcpy(&out, &m_region->snapshot, sizeof(out));
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t g2 = m_region->guard.load(std::memory_order_acquire);
        if (g1 == g2) return true;
    }
    return false;
}

// Copia consistente del último snapshot PUBLICADO en la región mmap
// (seqlock, sin validar generación/HMAC/timestamp: es la región que este
// proceso mapea, la misma que lee el efecto). La usa el bucle del daemon
// para que GET_STATUS reporte los amounts del snapshot que realmente se
// aplica (ítem 5, 520): leer de vuelta lo publicado, no el lastSnap en
// memoria, cierra cualquier divergencia entre ambos (reset de sesión,
// re-siembra, segundo escritor). false = bus no abierto o lectura rota.
bool OmegaControlBus::publishedSnapshotCopy(OmegaDspSnapshot& out) const noexcept {
    return snapshotCopyLocked(out);
}

// ── Writer side ───────────────────────────────────────────────────────────────

bool OmegaControlBus::openWriter(const char* path) noexcept {
    // H7/M8: el singleton ya está ligado a una ruta. La misma ruta es el
    // comportamiento de siempre (true); OTRA ruta es un error (false +
    // log) — antes se devolvía true en silencio y el caller creía haber
    // religado el bus. El hook de test hace close() antes de religar.
    if (m_region) {
        if (std::strncmp(m_path, path, sizeof(m_path)) == 0) return true;
        OMEGA_CTRL_LOGW("openWriter: bus ya ligado a %s, no a %s (hacer close() antes de religar)",
                        m_path, path);
        return false;
    }

    // H6/H2: el snapshot es 0640 root:audio (el efecto lee por grupo;
    // ninguna app lo lee ni lo escribe por DAC). El 0644 previo lo dejaba
    // legible por cualquier app (frontera H6). Grupo audio (1005), NO
    // audioserver: bug 519 (vivo 2026-12-03) — el servicio de audio no
    // tiene el grupo audioserver entre sus grupos; con 0640
    // root:audioserver recibía EACCES en openReader(). O_NOFOLLOW: el
    // fichero no debe ser un enlace simbólico (H4-attach).
    int fd = ::open(path, O_RDWR | O_CREAT | O_NOFOLLOW, 0640);
    if (fd < 0) {
        OMEGA_CTRL_LOGW("openWriter: open(%s) failed: %s", path, strerror(errno));
        return false;
    }
    // Lote 2 (518, fix fchmod): el fchmod era FATAL y se repetía cada
    // 10–20 s en el efecto (audioserver). El fichero lo crea el daemon
    // (root) y el efecto abre por grupo audio (el open O_RDWR
    // funciona), pero fchmod es EPERM porque el efecto no es el dueño.
    // El modo ya es adecuado en ese caso: no se exige el fchmod. Se hace
    // fstat ANTES de intentar el fchmod y se salta si el modo ya es 0640;
    // si el fchmod falla pero el modo actual ya es adecuado (el llamador
    // puede escribir — probado por el open O_RDWR que acaba de tener
    // éxito — y el modo no es world-writable), se sigue con warning,
    // no FATAL. Solo se falla si el modo es realmente inadecuado
    // (world-writable) y no se puede endurecer.
    struct stat st{};
    const int fstatRc = ::fstat(fd, &st);
    if (fstatRc != 0) {
        OMEGA_CTRL_LOGW("openWriter: fstat(%s) failed: %s", path, strerror(errno));
        ::close(fd);
        return false;
    }
    const mode_t curMode = st.st_mode & 0777;
    // Adecuado = el llamador puede escribir (open O_RDWR lo probó) y el
    // fichero no es world-writable. 0640 (snapshot root:audio) y
    // 0664 (bus local, la app lee por other) son adecuados.
    const bool modeAdequate = ((curMode & 0002) == 0);
    if (curMode != 0640) {
        if (::fchmod(fd, 0640) != 0) {
            if (!modeAdequate) {
                OMEGA_CTRL_LOGW("openWriter: FATAL fchmod 0640 failed (modo %03o world-writable): %s",
                                (unsigned)curMode, strerror(errno));
                ::close(fd);
                return false;
            }
            OMEGA_CTRL_LOGW("openWriter: fchmod 0640 falló (%s) — modo actual %03o adecuado, se sigue",
                            strerror(errno), (unsigned)curMode);
        }
    }
    // (si curMode == 0640, no se toca nada: el fchmod es un no-op)
    // Grupo audio (bug 519): sin él, el efecto (servicio de audio, grupo
    // audio 1005) recibe EACCES en openReader() a nivel DAC, antes de que
    // SELinux entre en juego (el 0644 previo existía por esto). Si el
    // fchown falla, fallback a 0644 + warning (el HMAC sigue protegiendo
    // la autenticidad). Si el grupo ya es audio, no se intenta el fchown.
    // Un snapshot viejo de la 519 (0640 root:audioserver) se repara aquí
    // solo: al reabrirlo el daemon lo pasa a root:audio en cada arranque.
    // El fchmod 0644 del fallback solo se intenta si el modo actual lo
    // necesita; si el modo ya es adecuado, no se bloquea el bus por el
    // fchmod.
    const gid_t agid = audioGid();
    if (st.st_gid != agid) {
        if (::fchown(fd, 0, agid) != 0) {
            OMEGA_CTRL_LOGW("openWriter: fchown a audio falló (%s) — snapshot en 0644 (degradado)",
                            strerror(errno));
            if (!modeAdequate && ::fchmod(fd, 0644) != 0) {
                OMEGA_CTRL_LOGW("openWriter: FATAL fchmod 0644 failed: %s", strerror(errno));
                ::close(fd);
                return false;
            }
        }
    }

    // H4-attach: el fichero debe ser regular y de un dueño de confianza:
    // root (el daemon, que es quien crea el snapshot) o el mismo uid del
    // proceso (tests host / bus local creado por el propio efecto). Un
    // fichero pre-creado por otro uid (o un enlace, ya descartado por
    // O_NOFOLLOW) se rechaza: no se adopta contenido de origen desconocido.
    // Lote 2: antes se exigía st_uid == geteuid(), lo que rechazaba el
    // bus local / snapshot root:audio cuando el efecto (audioserver)
    // lo abría como writer — el FATAL fchmod y este rechazo eran el mismo
    // bloqueo. Root es el daemon de confianza, no un origen desconocido.
    const bool isReg = S_ISREG(st.st_mode);
    const bool trustedUid = (st.st_uid == ::geteuid()) || (st.st_uid == 0);
    if (!isReg || !trustedUid) {
        OMEGA_CTRL_LOGW("openWriter: fstat rechazó %s (regular=%d uid=%d esperado=%d o root)",
                        path, (int)isReg, (int)st.st_uid, (int)::geteuid());
        ::close(fd);
        return false;
    }

    // Asegurar tamaño mínimo de REGION_SIZE bytes
    if ((size_t)st.st_size < REGION_SIZE) {
        if (::ftruncate(fd, (off_t)REGION_SIZE) < 0) {
            OMEGA_CTRL_LOGW("openWriter: ftruncate failed: %s", strerror(errno));
            ::close(fd);
            return false;
        }
    }

    void* addr = ::mmap(nullptr, REGION_SIZE,
                        PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (addr == MAP_FAILED) {
        OMEGA_CTRL_LOGW("openWriter: mmap failed: %s", strerror(errno));
        ::close(fd);
        return false;
    }

    m_fd       = fd;
    m_region   = reinterpret_cast<SharedControlRegion*>(addr);
    std::strncpy(m_path, path, sizeof(m_path) - 1);
    m_path[sizeof(m_path) - 1] = '\0';

    if (m_region == nullptr) {
        OMEGA_CTRL_LOGW("openWriter: invalid shm region nullptr");
        ::munmap(addr, REGION_SIZE);
        ::close(fd);
        m_fd = -1;
        m_region = nullptr;
        m_path[0] = '\0';
        return false;
    }

    m_isWriter = true;

    // Clave HMAC del snapshot (best-effort): si no se puede generar, el
    // bus publica en CRC-only y readLatest() lo advertirá una vez.
    // 522: con ruta de test redirigida, generar sobre el fichero temporal.
    if (!generateHmacKey(m_hmacKeyPath)) {
        OMEGA_CTRL_LOGW("openWriter: sin clave HMAC — publicando en CRC-only (degradado)");
    }

    // H4-attach: normalizar el guard a par SIEMPRE antes de decidir.
    // Guard impar = escritura interrumpida (el daemon murió a mitad de
    // publish): NO se adopta el contenido; se re-inicializa con
    // makeNeutral(). Contenido con magic/versión/CRC inválido (archivo
    // nuevo o ABI anterior) también se re-inicializa. El attach válido se
    // decide por COPIA bajo seqlock (H6-lecturas), nunca por lectura
    // directa de m_region->snapshot.
    const uint32_t guardAtOpen = m_region->guard.load(std::memory_order_acquire);
    OmegaDspSnapshot existing{};
    const bool haveExisting =
        ((guardAtOpen & 1u) == 0) && snapshotCopyLocked(existing) &&
        existing.magic == OMEGA_CTRL_MAGIC &&
        existing.version == OMEGA_CTRL_VERSION && existing.isValid();
    if (!haveExisting) {
        // 0044 (Fallo 4): SHM nueva nace NEUTRA (makeNeutral), no
        // makeDefault() (coloreada: HRTF on, widener, intensity 0.92).
        // El efecto podría leerla antes del primer publish del daemon.
        auto def = OmegaDspSnapshot::makeNeutral();
        // Escribir con seqlock limpio: garantiza transición sin lecturas corruptas
        m_region->guard.store(1u, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        std::memcpy(&m_region->snapshot, &def, sizeof(def));
        std::atomic_thread_fence(std::memory_order_seq_cst);
        m_region->guard.store(0u, std::memory_order_release);
        OMEGA_CTRL_LOGD("openWriter: initialized SHM v%u at %s%s",
                        (unsigned)OMEGA_CTRL_VERSION, path,
                        (guardAtOpen & 1u) ? " (guard impar: escritura interrumpida, re-inicializado)" : "");
        m_lastGeneration = def.generation;
    } else {
        OMEGA_CTRL_LOGD("openWriter: attached existing SHM at %s (gen=%llu)",
                        path,
                        (unsigned long long)existing.generation);
        m_lastGeneration = existing.generation;
    }
    return true;
}

bool OmegaControlBus::publish(const OmegaDspSnapshot& snap) noexcept {
    if (!m_region || !m_isWriter) return false;

    // Reintento espaciado de la clave (el efecto puede haber abierto su bus
    // local antes de que el daemon creara la clave): sin él, la telemetría
    // del bus local quedaría en ceros de HMAC para siempre y el daemon la
    // rechazaría (fail-closed) aunque la clave ya existiera.
    ensureHmacKey();
    // 522 (fail-closed HMAC, auditoría 521 §7 ítem 13): si el fichero
    // clave EXISTE pero no se puede cargar, NO publicar un snapshot con
    // HMAC en ceros: un lector con clave lo rechazaría y un lector sin
    // clave lo aceptaría por CRC en silencio (el fallo de la 519). No
    // publicar es mejor que publicar no autenticado: el efecto conserva
    // su último snapshot válido y el watchdog cae a defaults seguros.
    // El caso "aún no existe" (bootstrap) sigue publicando en CRC-only.
    if (!m_hasHmacKey && m_hmacKeyUnreadable) {
        if (!m_hmacPublishRefusedWarned) {
            m_hmacPublishRefusedWarned = true;
            OMEGA_CTRL_LOGW("publish: clave HMAC existe pero no se puede cargar — NO se publica (fail-closed)");
        }
        return false;
    }

    // Copiar localmente para poder mutar generation, timestamp y crc32
    OmegaDspSnapshot local = snap;
    local.magic     = OMEGA_CTRL_MAGIC;
    local.version   = OMEGA_CTRL_VERSION;
    local.generation = m_lastGeneration + 1;
    local.timestamp_ms = nowMs();
    local.stampCrc();
    // H6: estampar el HMAC DESPUÉS del CRC (el HMAC cubre el crc32).
    // Sin clave, hmac queda en ceros ("sin estampar"): un lector con clave
    // rechazará el snapshot; un lector sin clave lo acepta por CRC con
    // warning (degradación documentada).
    if (m_hasHmacKey) {
        local.stampHmac(m_hmacKey);
    } else {
        std::memset(local.hmac, 0, sizeof(local.hmac));
    }

    // Seqlock write: guard odd durante escritura, even en reposo.
    // FIX (2026-09-17): faltaba fence entre el memcpy del snapshot y el
    // segundo fetch_add (guard par). En ARM64 (modelo debil) el memcpy
    // podia reordenarse DESPUES del store par: el lector veia guard par
    // con el snapshot a medio escribir — torn read silencioso que el
    // seqlock existe precisamente para prevenir. Ahora:
    //   fetch_add(acq_rel) -> odd (visible antes de los datos)
    //   fence(seq_cst)     -> los datos no se reordenan antes del odd
    //   memcpy             -> escribe el snapshot
    //   fence(seq_cst)     -> los datos no se reordenan despues del even
    //   fetch_add(release) -> even (escritura completa visible)
    m_region->guard.fetch_add(1, std::memory_order_acq_rel); // odd → escritura
    std::atomic_thread_fence(std::memory_order_seq_cst);
    std::memcpy(&m_region->snapshot, &local, sizeof(local));
    std::atomic_thread_fence(std::memory_order_seq_cst);
    m_region->guard.fetch_add(1, std::memory_order_release); // even → estable

    m_lastGeneration = local.generation;
    return true;
}

// ── Reader side ───────────────────────────────────────────────────────────────

bool OmegaControlBus::openReader(const char* path) noexcept {
    // H7/M8: igual que openWriter (ver arriba).
    if (m_region) {
        if (std::strncmp(m_path, path, sizeof(m_path)) == 0) return true;
        OMEGA_CTRL_LOGW("openReader: bus ya ligado a %s, no a %s (hacer close() antes de religar)",
                        m_path, path);
        return false;
    }

    // Solo lectura: audioserver no tiene permiso de escritura al archivo del daemon.
    // O_NOFOLLOW (H4-attach): no seguir enlaces simbólicos.
    int fd = ::open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        OMEGA_CTRL_LOGD("openReader: %s not available yet (daemon not running?): %s",
                         path, strerror(errno));
        return false;
    }

    struct stat st{};
    if (::fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < REGION_SIZE) {
        OMEGA_CTRL_LOGW("openReader: invalid shm size=%lld",
                        (long long)(::fstat(fd, &st) == 0 ? st.st_size : -1));
        ::close(fd);
        return false;
    }

    void* addr = ::mmap(nullptr, REGION_SIZE,
                        PROT_READ, MAP_SHARED, fd, 0);
    if (addr == MAP_FAILED) {
        OMEGA_CTRL_LOGW("openReader: mmap failed: %s", strerror(errno));
        ::close(fd);
        return false;
    }

    m_fd       = fd;
    m_region   = reinterpret_cast<SharedControlRegion*>(addr);
    std::strncpy(m_path, path, sizeof(m_path) - 1);
    m_path[sizeof(m_path) - 1] = '\0';

    if (m_region == nullptr) {
        OMEGA_CTRL_LOGW("openReader: invalid shm region nullptr");
        ::munmap(addr, REGION_SIZE);
        ::close(fd);
        m_fd = -1;
        m_region = nullptr;
        m_path[0] = '\0';
        return false;
    }

    m_isWriter = false;
    // H3-replay: identidad del fichero + reset de la base de timestamps
    // (el fichero nuevo parte de 0: cualquier timestamp publicado es mayor).
    m_fileIno = static_cast<uint64_t>(st.st_ino);
    m_fileMtime = static_cast<int64_t>(st.st_mtime);
    m_lastAcceptedTimestampMs = 0;
    // Clave HMAC (best-effort): el efecto la lee (grupo audio); la
    // app no puede (EACCES: ensureHmacKey lo recordará y no reintentará).
    // Si aún no existe, ensureHmacKey() la reintentará <= 1/s.
    (void)loadHmacKey(m_hmacKeyPath);

    // H6-lecturas: el log de attach usa copia bajo seqlock, no lectura
    // directa de m_region->snapshot.
    OmegaDspSnapshot probe{};
    const uint64_t gen = snapshotCopyLocked(probe) ? probe.generation : 0;
    OMEGA_CTRL_LOGD("openReader: mapped SHM from %s (gen=%llu)",
                    path, (unsigned long long)gen);
    return true;
}

bool OmegaControlBus::readLatest(OmegaDspSnapshot& out,
                                  uint64_t& lastSeenGen) const noexcept {
    if (!m_region) return false;

    // Seqlock read: reintentar si guard es odd (escritura en curso)
    // o si guard cambió entre las dos lecturas (torn read).
    OmegaDspSnapshot snap;
    uint32_t g1, g2;

    // Límite de reintentos: en un lector de audio el writer daemon es un
    // proceso separado. En el peor caso (escritura dura ~1 µs) con 32
    // iteraciones cubrimos cualquier escenario real sin bloquear el thread.
    for (int retries = 0; retries < 32; ++retries) {
        g1 = m_region->guard.load(std::memory_order_acquire);
        if (g1 & 1u) continue;             // escritura en curso

        std::memcpy(&snap, &m_region->snapshot, sizeof(snap));

        // H8-fence: acquire fence entre el memcpy y la carga de g2. Sin él,
        // en ARM64 (modelo débil) la carga de g2 podría reordenarse ANTES
        // del memcpy y el lector aceptaría una copia a medio escribir con
        // guard par. El escritor sí tenía sus fences seq_cst; el lector no.
        std::atomic_thread_fence(std::memory_order_acquire);
        g2 = m_region->guard.load(std::memory_order_acquire);
        if (g1 == g2) goto consistent;     // lectura consistente
    }
    // Si llegamos aquí tras 32 reintentos, el writer está bajo presión extrema.
    // No actualizar 'out': usar último snapshot válido (o default del caller).
    return false;

consistent:
    // Nada nuevo
    if (snap.generation == lastSeenGen) return false;

    // Validar integridad antes de aceptar
    if (!snap.isValid()) {
        OMEGA_CTRL_LOGW("readLatest: snapshot inválido (gen=%llu magic=%08X crc_ok=%d) — usando último válido",
                        (unsigned long long)snap.generation,
                        snap.magic,
                        (int)snap.isCrcValid());
        return false;
    }

    // H6: autenticidad. Con clave, el HMAC debe ser válido. Si falla, la
    // clave pudo rotar: recargar SIEMPRE (sin puerta por mtime — la
    // comparación por segundos no detecta una rotación dentro del mismo
    // segundo ni una restauración que preserva el mtime, y el efecto
    // quedaba rechazando snapshots para siempre con la clave vieja en
    // caché). La recarga solo ocurre cuando el HMAC ya falló (caso
    // excepcional), así que no hay costo en el camino feliz.
    ensureHmacKey();
    if (m_hasHmacKey) {
        if (!snap.isHmacValid(m_hmacKey)) {
            bool reVerified = false;
            if (loadHmacKey(m_hmacKeyPath)) {
                reVerified = snap.isHmacValid(m_hmacKey);
            }
            if (!reVerified) {
                OMEGA_CTRL_LOGW("readLatest: HMAC inválido (gen=%llu) — snapshot rechazado",
                                (unsigned long long)snap.generation);
                return false;
            }
        }
    } else if (m_hmacKeyUnreadable) {
        // 522 (fail-closed HMAC, auditoría 521 §7 ítem 13): el fichero
        // clave EXISTE pero no se puede cargar (corrupto, tamaño != 32 B,
        // permisos rotos para un lector que sí debería leerlo). El HMAC
        // es esperado y no verificable: rechazar, no aceptar por CRC en
        // silencio. NO es el caso app (EACCES en stat → m_hmacKeyDenied,
        // que sigue en CRC-only por diseño: solo consume telemetría) ni
        // el bootstrap (fichero aún inexistente → CRC-only acotado hasta
        // que el daemon cree la clave y ensureHmacKey la recoja <= 1/s).
        if (!m_hmacRejectWarned) {
            m_hmacRejectWarned = true;
            OMEGA_CTRL_LOGW("readLatest: clave HMAC existe pero no se puede cargar — snapshot rechazado (fail-closed, no CRC-only)");
        }
        return false;
    } else if (!m_hmacNoKeyWarned) {
        m_hmacNoKeyWarned = true;
        OMEGA_CTRL_LOGW("readLatest: sin clave HMAC — verificando solo CRC (degradado; el lector de confianza debe tener clave)");
    }

    // H3-replay: el timestamp debe ser monótono. Un snapshot viejo
    // reinyectado (mismo HMAC válido, timestamp menor) se rechaza. Si el
    // fichero cambió de identidad Y el timestamp es más viejo, es
    // indistinguible de un replay: fail-closed (se rechaza; se actualiza
    // la identidad registrada para el log). El daemon nuevo nunca publica
    // timestamps viejos (CLOCK_MONOTONIC solo crece), así que el caso
    // legítimo no dispara esta rama.
    if (snap.timestamp_ms < m_lastAcceptedTimestampMs) {
        struct stat st{};
        if (::fstat(m_fd, &st) == 0 &&
            (static_cast<uint64_t>(st.st_ino) != m_fileIno ||
             static_cast<int64_t>(st.st_mtime) != m_fileMtime)) {
            m_fileIno = static_cast<uint64_t>(st.st_ino);
            m_fileMtime = static_cast<int64_t>(st.st_mtime);
            OMEGA_CTRL_LOGW("readLatest: fichero snapshot reemplazado con timestamp viejo — replay rechazado");
        }
        return false;
    }
    m_lastAcceptedTimestampMs = snap.timestamp_ms;

    out         = snap;
    lastSeenGen = snap.generation;
    return true;
}

void OmegaControlBus::close() noexcept {
    if (m_region) {
        ::munmap(m_region, REGION_SIZE);
        m_region = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
    m_isWriter = false;
    m_lastGeneration = 0;
    m_path[0] = '\0';
    // Nueva ligadura = nuevas baselines (H3-replay). La clave HMAC se
    // conserva: es por instalación, no por fichero.
    m_fileIno = 0;
    m_fileMtime = 0;
    m_lastAcceptedTimestampMs = 0;
}

} // namespace ivanna
