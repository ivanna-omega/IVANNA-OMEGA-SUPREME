// HcrSnapshotBus.hpp — PHA-6 V2 Holografía Causal Resonante (2.5.520).
//
// Transporte del snapshot propio HCR (HcrSnapshotV2) entre app/JNI y
// audioserver (Ruta B). Header-only, sin dependencias del repo salvo el
// contrato (PortalHcrTypes.hpp).
//
// DECISIÓN DE TRANSPORTE (Fase 1, con evidencia en HEAD @ b020446):
// archivo SHM propio `omega_hcr_snapshot`, región propia con seqlock,
// SIN tocar OmegaDspSnapshot ni el bus existente. Evidencia:
//   · OmegaControlBus es singleton ligado a UNA ruta (H7/M8 en
//     daemon/core/omega_control_bus.cpp: openWriter/openReader rechazan
//     una segunda ruta distinta sin close() previo).
//   · SharedControlRegion lleva UN solo OmegaDspSnapshot y
//     static_assert(sizeof <= 4096) con REGION_SIZE = 4096
//     (include/omega_control_bus.h): un segundo slot cambiaría el layout
//     y rompería la ABI v19 (magic/versión/CRC/HMAC cubren el snapshot
//     entero; el bump invalida snapshots viejos por diseño).
//   · daemon/core/OmegaDspSnapshot.h (namespace omega, version == 1)
//     está LIMPIO en git (sin diff): decisión ABI V2.1 M3, INTACTO.
// Alternativa documentada y NO implementada: segundo slot en
// SharedControlRegion — exige bump ABI coordinado daemon+efecto y
// revalidación HMAC; solo con confirmación del coordinador.
//   · El fichero vive en /data/adb/ivanna_omega/ (igual que el bus local
//     de telemetría OMEGA_EFFECT_LOCAL_BUS_PATH): hereda ivanna_data_file
//     del directorio padre; creado 0644 para que audioserver lo lea por
//     other (mismo patrón que el bus local; SELinux aún puede denegar el
//     acceso y entonces el lector queda explícitamente offline, HCR OFF).
//
// REGLA DE UN SOLO ESCRITOR: el productor es el lado app/JNI (frente 10).
// En Ruta A la cadena NO publica aquí (renderiza en proceso); en Ruta B
// omega_effect SOLO lee. Dos escritores romperían el seqlock: el segundo
// openWriter sobre otra instancia del bus en el mismo proceso debe
// cerrarse antes (misma regla H7/M8 del bus existente).
//
// Sin HMAC en la 520 (M8 experimental): la integridad la dan magic +
// schemaVersion + checksum FNV-1a (HcrSnapshotV2::isValid) + generación
// monótona anti-replay. El snapshot solo lleva controles DSP; cualquier
// discrepancia ⇒ HCR OFF, ruta legacy intacta (T029/T038).
//
// RT: readLatest() es lock-free (seqlock, 32 reintentos, sin malloc, sin
// locks, sin I/O). publish()/openWriter()/openReader() son off-RT.

#pragma once

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#define HCR_BUS_LOGW(fmt, ...) \
    __android_log_print(ANDROID_LOG_WARN, "HcrSnapshotBus", fmt, ##__VA_ARGS__)
#else
#include <cstdio>
#define HCR_BUS_LOGW(fmt, ...) \
    std::fprintf(stderr, "[HCR BUS WRN] " fmt "\n", ##__VA_ARGS__)
#endif

#include "PortalHcrTypes.hpp"

namespace portal::hcr {

// Ruta del SHM propio HCR (fichero regular mmap, no shm_open: mismo
// patrón que el bus de control existente, que usa fichero en disco).
inline constexpr const char* kHcrSnapshotShmPath =
    "/data/adb/ivanna_omega/omega_hcr_snapshot";

// Región mmap: seqlock + snapshot propio. 144 B de snapshot; la región
// es una página (4096 B) como SharedControlRegion del bus existente.
struct alignas(64) HcrSnapshotRegion {
    std::atomic<uint32_t> guard;  // seqlock (odd = escritura en curso)
    uint32_t _pad;                // alineación 8 bytes para snapshot
    HcrSnapshotV2 snapshot;
};

static_assert(sizeof(HcrSnapshotRegion) <= 4096,
              "HcrSnapshotRegion no cabe en una página (4096 bytes)");
static_assert(offsetof(HcrSnapshotRegion, snapshot) == 8,
              "snapshot a offset 8 tras guard+pad");
static_assert(std::is_standard_layout_v<HcrSnapshotRegion>,
              "HcrSnapshotRegion POD");

class HcrSnapshotBus {
public:
    static constexpr size_t kRegionSize = 4096;

    HcrSnapshotBus() = default;
    HcrSnapshotBus(const HcrSnapshotBus&) = delete;
    HcrSnapshotBus& operator=(const HcrSnapshotBus&) = delete;

    [[nodiscard]] bool isOpen() const noexcept { return m_region != nullptr; }
    [[nodiscard]] bool isWriter() const noexcept { return m_isWriter; }

    // v2.5.522 (relevo HCR Ruta B): última generación estampada por
    // publish() en este proceso (espejo de
    // OmegaControlBus::lastPublishedGeneration, que el daemon usa para
    // GET_HCR_STATUS y GET_STATUS). Solo lectura del contador interno;
    // 0 = nunca publicó.
    [[nodiscard]] uint64_t lastPublishedGeneration() const noexcept {
        return m_lastGeneration;
    }

    // Writer (app/JNI, frente 10): crea/abre el fichero 0644 y lo mapea
    // RW. Si el contenido existente es inválido (fichero nuevo, guard
    // impar por escritura interrumpida, magic/versión/checksum malos),
    // se re-inicializa NEUTRO (controles spec OFF, generación 0, sellado)
    // bajo seqlock limpio — nunca se adopta contenido desconocido.
    // Off-RT (open + ftruncate + mmap + posible I/O).
    bool openWriter(const char* path = kHcrSnapshotShmPath) noexcept {
        if (m_region) {
            if (std::strncmp(m_path, path, sizeof(m_path)) == 0) return true;
            HCR_BUS_LOGW("openWriter: bus ya ligado a %s, no a %s (close() antes)",
                         m_path, path);
            return false;
        }
        const int fd = ::open(path, O_RDWR | O_CREAT | O_NOFOLLOW, 0644);
        if (fd < 0) {
            HCR_BUS_LOGW("openWriter: open(%s) failed: %s", path, std::strerror(errno));
            return false;
        }
        struct stat st{};
        if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            HCR_BUS_LOGW("openWriter: fstat rechazó %s", path);
            ::close(fd);
            return false;
        }
        // Modo adecuado = no world-writable. 0644 es el modo pedido (la
        // app crea, audioserver lee por other); si el fchmod a 0644 falla
        // pero el modo actual ya es adecuado, se sigue con warning (mismo
        // criterio que OmegaControlBus::openWriter, Lote 2 518).
        const mode_t curMode = st.st_mode & 0777;
        if (curMode != 0644) {
            if (::fchmod(fd, 0644) != 0 && (curMode & 0002) != 0) {
                HCR_BUS_LOGW("openWriter: FATAL fchmod 0644 failed (modo %03o world-writable)",
                             static_cast<unsigned>(curMode));
                ::close(fd);
                return false;
            }
        }
        if (static_cast<size_t>(st.st_size) < kRegionSize) {
            if (::ftruncate(fd, static_cast<off_t>(kRegionSize)) < 0) {
                HCR_BUS_LOGW("openWriter: ftruncate failed: %s", std::strerror(errno));
                ::close(fd);
                return false;
            }
        }
        void* addr = ::mmap(nullptr, kRegionSize, PROT_READ | PROT_WRITE,
                            MAP_SHARED, fd, 0);
        if (addr == MAP_FAILED) {
            HCR_BUS_LOGW("openWriter: mmap failed: %s", std::strerror(errno));
            ::close(fd);
            return false;
        }
        m_fd = fd;
        m_region = reinterpret_cast<HcrSnapshotRegion*>(addr);
        std::strncpy(m_path, path, sizeof(m_path) - 1);
        m_path[sizeof(m_path) - 1] = '\0';
        m_isWriter = true;

        const uint32_t guardAtOpen =
            m_region->guard.load(std::memory_order_acquire);
        HcrSnapshotV2 existing{};
        const bool haveExisting =
            ((guardAtOpen & 1u) == 0) && snapshotCopyLocked(existing) &&
            existing.isValid();
        if (!haveExisting) {
            HcrSnapshotV2 neutral{};  // spec OFF, generación 0
            neutral.seal();
            m_region->guard.store(1u, std::memory_order_release);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            std::memcpy(&m_region->snapshot, &neutral, sizeof(neutral));
            std::atomic_thread_fence(std::memory_order_seq_cst);
            m_region->guard.store(0u, std::memory_order_release);
            m_lastGeneration = 0;
        } else {
            m_lastGeneration = existing.generation;
        }
        return true;
    }

    // Reader (omega_effect, audioserver): solo lectura, O_RDONLY.
    // Off-RT en la apertura (open + mmap); readLatest() es RT-safe.
    bool openReader(const char* path = kHcrSnapshotShmPath) noexcept {
        if (m_region) {
            if (std::strncmp(m_path, path, sizeof(m_path)) == 0) return true;
            HCR_BUS_LOGW("openReader: bus ya ligado a %s, no a %s (close() antes)",
                         m_path, path);
            return false;
        }
        const int fd = ::open(path, O_RDONLY | O_NOFOLLOW);
        if (fd < 0) return false;  // productor aún no existe: reintentar luego
        struct stat st{};
        if (::fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) ||
            st.st_size < static_cast<off_t>(kRegionSize)) {
            ::close(fd);
            return false;
        }
        void* addr = ::mmap(nullptr, kRegionSize, PROT_READ, MAP_SHARED, fd, 0);
        if (addr == MAP_FAILED) {
            ::close(fd);
            return false;
        }
        m_fd = fd;
        m_region = reinterpret_cast<HcrSnapshotRegion*>(addr);
        std::strncpy(m_path, path, sizeof(m_path) - 1);
        m_path[sizeof(m_path) - 1] = '\0';
        m_isWriter = false;
        m_lastAcceptedGeneration = 0;
        return true;
    }

    // Publica un snapshot: estampa generation+1 y checksum (seal) sobre
    // una copia local; escribe bajo seqlock con fences seq_cst (mismo
    // patrón que OmegaControlBus::publish: en ARM64 el memcpy no debe
    // reordenarse fuera del guard impar/par). Off-RT (writer único).
    bool publish(const HcrSnapshotV2& snap) noexcept {
        if (!m_region || !m_isWriter) return false;
        HcrSnapshotV2 local = snap;
        local.generation = m_lastGeneration + 1;
        local.seal();
        m_region->guard.fetch_add(1, std::memory_order_acq_rel);  // odd
        std::atomic_thread_fence(std::memory_order_seq_cst);
        std::memcpy(&m_region->snapshot, &local, sizeof(local));
        std::atomic_thread_fence(std::memory_order_seq_cst);
        m_region->guard.fetch_add(1, std::memory_order_release);  // even
        m_lastGeneration = local.generation;
        return true;
    }

    // Lee el último snapshot NUEVO (generation distinta de lastSeenGen).
    // RT-safe: seqlock (32 reintentos), sin malloc/locks/I/O. Devuelve
    // false si no hay nada nuevo, si la lectura fue torn, o si el
    // snapshot NO es válido (magic/schema/checksum/controles: T029/T038)
    // — en ese caso `out` NO se toca y el llamador conserva el último
    // válido (HCR OFF si nunca hubo uno). La generación debe crecer:
    // un replay con generación <= aceptada se rechaza (fail-closed).
    bool readLatest(HcrSnapshotV2& out, uint64_t& lastSeenGen) const noexcept {
        if (!m_region) return false;
        HcrSnapshotV2 snap{};
        uint32_t g1 = 0, g2 = 0;
        for (int retries = 0; retries < 32; ++retries) {
            g1 = m_region->guard.load(std::memory_order_acquire);
            if ((g1 & 1u) != 0) continue;  // escritura en curso
            std::memcpy(&snap, &m_region->snapshot, sizeof(snap));
            std::atomic_thread_fence(std::memory_order_acquire);
            g2 = m_region->guard.load(std::memory_order_acquire);
            if (g1 == g2) goto consistent;
        }
        return false;  // writer bajo presión extrema: conservar último válido
    consistent:
        if (snap.generation == lastSeenGen) return false;  // nada nuevo
        // Verificar ANTES de leer campos (T029/T038): magic + schema +
        // checksum + controles finitos y en rango.
        if (!snap.isValid()) return false;
        // Anti-replay: la generación solo crece (el writer la estampa).
        if (snap.generation <= m_lastAcceptedGeneration &&
            m_lastAcceptedGeneration != 0) {
            return false;
        }
        m_lastAcceptedGeneration = snap.generation;
        out = snap;
        lastSeenGen = snap.generation;
        return true;
    }

    void close() noexcept {
        if (m_region) {
            ::munmap(m_region, kRegionSize);
            m_region = nullptr;
        }
        if (m_fd >= 0) {
            ::close(m_fd);
            m_fd = -1;
        }
        m_isWriter = false;
        m_lastGeneration = 0;
        m_lastAcceptedGeneration = 0;
        m_path[0] = '\0';
    }

private:
    // Copia consistente bajo seqlock (para el log/init de apertura).
    bool snapshotCopyLocked(HcrSnapshotV2& out) const noexcept {
        if (!m_region) return false;
        for (int retries = 0; retries < 32; ++retries) {
            const uint32_t g1 = m_region->guard.load(std::memory_order_acquire);
            if ((g1 & 1u) != 0) continue;
            std::memcpy(&out, &m_region->snapshot, sizeof(out));
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint32_t g2 = m_region->guard.load(std::memory_order_acquire);
            if (g1 == g2) return true;
        }
        return false;
    }

    int m_fd = -1;
    HcrSnapshotRegion* m_region = nullptr;
    bool m_isWriter = false;
    uint64_t m_lastGeneration = 0;                 // writer: última publicada
    mutable uint64_t m_lastAcceptedGeneration = 0;  // reader: anti-replay
    char m_path[256] = {};
};

}  // namespace portal::hcr

#undef HCR_BUS_LOGW
