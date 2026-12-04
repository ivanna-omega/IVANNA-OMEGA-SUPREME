// HcrTelemetryBus.hpp — PHA-6 V2 Holografía Causal Resonante (2.5.522).
//
// Transporte de la telemetría HCR del renderer del efecto (audioserver,
// Ruta B) hacia la app/JNI (Ruta A lee su propio renderer en proceso).
// Header-only, sin dependencias del repo salvo el contrato
// (PortalHcrTypes.hpp). Espejo del HcrSnapshotBus pero en sentido
// contrario: el EFECTO escribe, la APP lee.
//
// POR QUÉ UN SEGUNDO SHM (y no el bus de control v19): la telemetría HCR
// no vive en OmegaDspSnapshot (ABI v19 cerrada; añadir campos es un bump
// coordinado daemon+efecto) y el bus local de telemetría del efecto
// (omega_effect_ctrl_local) lo espeja el daemon solo para los campos que
// conoce. El fichero propio `omega_hcr_telemetry` hereda ivanna_data_file
// del directorio padre, igual que `omega_hcr_snapshot`; creado 0644 para
// que la app lo lea por other (mismo patrón que el bus de snapshots).
//
// REGLA DE UN SOLO ESCRITOR: el efecto (proceso audioserver) es el único
// escritor; la app SOLO lee. Dos instancias del efecto (dos sesiones
// simultáneas) serializan el publish con try-lock sin bloqueo
// (g_hcrTelemetryPublishBusy en omega_effect.cpp, mismo patrón que el
// bus local de telemetría): el tick que pierde el try-lock se salta.
//
// SIN HMAC (igual que el bus de snapshots, M8 experimental): la
// integridad la dan magic implícito (el lector valida que los 17 floats
// sean finitos y que hcrActive/activeOutputs estén en rango) +
// seqlock + frescura por timestamp. La telemetría es INFORMATIVA: un
// valor corrupto o rancio ⇒ la tarjeta muestra "EN ESPERA"/ceros, nunca
// se usa para decidir audio (los gates de render leen el plan y los
// controles, no esta telemetría).
//
// RT: publish() es atómicos + memcpy, sin malloc/locks/I/O/syscalls —
// seguro desde omega_process, con throttle de 250 ms en el llamador
// (4 publicaciones/s; la telemetría no necesita cadencia de bloque).
// openWriter()/openReader() son off-RT (open + ftruncate + mmap).
// readLatest() es lock-free (seqlock, 32 reintentos), como en el bus
// de snapshots. La FRESCURA la juzga el lector con publishedMs
// (CLOCK_MONOTONIC ms): kHcrTelemetryFreshMs = 3000 ms, la misma
// ventana que el watchdog del snapshot de control.

#pragma once

#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#define HCR_TELEM_BUS_LOGW(fmt, ...) \
    __android_log_print(ANDROID_LOG_WARN, "HcrTelemetryBus", fmt, ##__VA_ARGS__)
#else
#include <cstdio>
#define HCR_TELEM_BUS_LOGW(fmt, ...) \
    std::fprintf(stderr, "[HCR TELEM BUS WRN] " fmt "\n", ##__VA_ARGS__)
#endif

#include "PortalHcrTypes.hpp"

namespace portal::hcr {

// Ruta del SHM propio de telemetría HCR (fichero regular mmap, mismo
// patrón que omega_hcr_snapshot).
inline constexpr const char* kHcrTelemetryShmPath =
    "/data/adb/ivanna_omega/omega_hcr_telemetry";

// Ventana de frescura: telemetría más vieja que esto es "EN ESPERA".
inline constexpr uint64_t kHcrTelemetryFreshMs = 3000;

// Región mmap: seqlock + timestamp + telemetría del renderer.
struct alignas(64) HcrTelemetryRegion {
    std::atomic<uint32_t> guard;  // seqlock (odd = escritura en curso)
    uint32_t _pad;                // alineación 8 bytes
    uint64_t publishedMs;         // CLOCK_MONOTONIC ms del publish
    HcrTelemetryV2 telemetry;
};

static_assert(sizeof(HcrTelemetryRegion) <= 4096,
              "HcrTelemetryRegion no cabe en una página (4096 bytes)");
static_assert(offsetof(HcrTelemetryRegion, telemetry) == 16,
              "telemetry a offset 16 tras guard+pad+publishedMs");
static_assert(std::is_standard_layout_v<HcrTelemetryRegion>,
              "HcrTelemetryRegion POD");

class HcrTelemetryBus {
public:
    static constexpr size_t kRegionSize = 4096;

    HcrTelemetryBus() = default;
    HcrTelemetryBus(const HcrTelemetryBus&) = delete;
    HcrTelemetryBus& operator=(const HcrTelemetryBus&) = delete;

    [[nodiscard]] bool isOpen() const noexcept { return m_region != nullptr; }
    [[nodiscard]] bool isWriter() const noexcept { return m_isWriter; }

    // Writer (omega_effect, audioserver): crea/abre el fichero 0644 y lo
    // mapea RW. Si el contenido existente es inválido (fichero nuevo,
    // guard impar, telemetría no finita), se re-inicializa a CEROS con
    // publishedMs = 0 bajo seqlock limpio — nunca se adopta contenido
    // desconocido. Off-RT (open + ftruncate + mmap + posible I/O).
    bool openWriter(const char* path = kHcrTelemetryShmPath) noexcept {
        if (m_region) {
            if (std::strncmp(m_path, path, sizeof(m_path)) == 0) return true;
            HCR_TELEM_BUS_LOGW("openWriter: bus ya ligado a %s, no a %s (close() antes)",
                               m_path, path);
            return false;
        }
        const int fd = ::open(path, O_RDWR | O_CREAT | O_NOFOLLOW, 0644);
        if (fd < 0) {
            HCR_TELEM_BUS_LOGW("openWriter: open(%s) failed: %s", path, std::strerror(errno));
            return false;
        }
        struct stat st{};
        if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            HCR_TELEM_BUS_LOGW("openWriter: fstat rechazó %s", path);
            ::close(fd);
            return false;
        }
        const mode_t curMode = st.st_mode & 0777;
        if (curMode != 0644) {
            if (::fchmod(fd, 0644) != 0 && (curMode & 0002) != 0) {
                HCR_TELEM_BUS_LOGW("openWriter: FATAL fchmod 0644 failed (modo %03o world-writable)",
                                   static_cast<unsigned>(curMode));
                ::close(fd);
                return false;
            }
        }
        if (static_cast<size_t>(st.st_size) < kRegionSize) {
            if (::ftruncate(fd, static_cast<off_t>(kRegionSize)) < 0) {
                HCR_TELEM_BUS_LOGW("openWriter: ftruncate failed: %s", std::strerror(errno));
                ::close(fd);
                return false;
            }
        }
        void* addr = ::mmap(nullptr, kRegionSize, PROT_READ | PROT_WRITE,
                            MAP_SHARED, fd, 0);
        if (addr == MAP_FAILED) {
            HCR_TELEM_BUS_LOGW("openWriter: mmap failed: %s", std::strerror(errno));
            ::close(fd);
            return false;
        }
        m_fd = fd;
        m_region = reinterpret_cast<HcrTelemetryRegion*>(addr);
        std::strncpy(m_path, path, sizeof(m_path) - 1);
        m_path[sizeof(m_path) - 1] = '\0';
        m_isWriter = true;

        const uint32_t guardAtOpen =
            m_region->guard.load(std::memory_order_acquire);
        HcrTelemetryV2 existing{};
        uint64_t existingMs = 0;
        const bool haveExisting =
            ((guardAtOpen & 1u) == 0) && snapshotCopyLocked(existing, existingMs) &&
            telemetryValid(existing);
        if (!haveExisting) {
            m_region->guard.store(1u, std::memory_order_release);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            m_region->publishedMs = 0;
            HcrTelemetryV2 zero{};
            std::memcpy(&m_region->telemetry, &zero, sizeof(zero));
            std::atomic_thread_fence(std::memory_order_seq_cst);
            m_region->guard.store(0u, std::memory_order_release);
        }
        return true;
    }

    // Reader (app/JNI): solo lectura, O_RDONLY. Off-RT en la apertura;
    // readLatest() es RT-safe.
    bool openReader(const char* path = kHcrTelemetryShmPath) noexcept {
        if (m_region) {
            if (std::strncmp(m_path, path, sizeof(m_path)) == 0) return true;
            HCR_TELEM_BUS_LOGW("openReader: bus ya ligado a %s, no a %s (close() antes)",
                               m_path, path);
            return false;
        }
        const int fd = ::open(path, O_RDONLY | O_NOFOLLOW);
        if (fd < 0) return false;  // efecto aún no publica: reintentar luego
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
        m_region = reinterpret_cast<HcrTelemetryRegion*>(addr);
        std::strncpy(m_path, path, sizeof(m_path) - 1);
        m_path[sizeof(m_path) - 1] = '\0';
        m_isWriter = false;
        return true;
    }

    // Publica una telemetría con su timestamp monótono. Escritor único.
    // RT-safe por construcción: solo atómicos + memcpy, sin I/O, alloc
    // ni locks (el throttle de cadencia lo pone el llamador).
    bool publish(const HcrTelemetryV2& telem, uint64_t nowMs) noexcept {
        if (!m_region || !m_isWriter) return false;
        if (!telemetryValid(telem)) return false;
        m_region->guard.fetch_add(1, std::memory_order_acq_rel);  // odd
        std::atomic_thread_fence(std::memory_order_seq_cst);
        m_region->publishedMs = nowMs;
        std::memcpy(&m_region->telemetry, &telem, sizeof(telem));
        std::atomic_thread_fence(std::memory_order_seq_cst);
        m_region->guard.fetch_add(1, std::memory_order_release);  // even
        return true;
    }

    // Lee la última telemetría consistente y válida. Devuelve false si
    // no hay nada legible, si la lectura fue torn, o si la telemetría
    // NO es válida (floats no finitos, hcrActive/activeOutputs fuera
    // de rango) — en ese caso `out` NO se toca. La frescura
    // (nowMs - publishedMs <= kHcrTelemetryFreshMs) la juzga el lector.
    bool readLatest(HcrTelemetryV2& out, uint64_t& publishedMsOut) const noexcept {
        if (!m_region) return false;
        HcrTelemetryV2 telem{};
        uint64_t ms = 0;
        uint32_t g1 = 0, g2 = 0;
        for (int retries = 0; retries < 32; ++retries) {
            g1 = m_region->guard.load(std::memory_order_acquire);
            if ((g1 & 1u) != 0) continue;  // escritura en curso
            ms = m_region->publishedMs;
            std::memcpy(&telem, &m_region->telemetry, sizeof(telem));
            std::atomic_thread_fence(std::memory_order_acquire);
            g2 = m_region->guard.load(std::memory_order_acquire);
            if (g1 == g2) goto consistent;
        }
        return false;  // writer bajo presión extrema: conservar último válido
    consistent:
        if (!telemetryValid(telem)) return false;
        out = telem;
        publishedMsOut = ms;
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
        m_path[0] = '\0';
    }

    // Validación del lector/escritor: los 17 floats finitos y los
    // contadores/flags en rango. Un plan sin publicar (todo ceros) ES
    // válido: significa "renderer sin plan / no renderizando".
    static bool telemetryValid(const HcrTelemetryV2& t) noexcept {
        const float f[] = {t.xiMean, t.xiMin, t.controllabilityRank,
                           t.observabilityRank, t.minControlEnergy,
                           t.unreachableResidual, t.boundaryReliability,
                           t.pressureErrorDb, t.fluxError, t.curvatureError,
                           t.phaseTransportError, t.minReserveDb,
                           t.distortionEstimate, t.perceptualState,
                           t.callbackMeanMs, t.callbackP95Ms, t.callbackP99Ms};
        for (float v : f)
            if (!std::isfinite(v)) return false;
        if (t.hcrActive > 1u) return false;
        if (t.experimental > 1u) return false;
        if (t.activeOutputs > 8u) return false;
        return true;
    }

private:
    // Copia consistente bajo seqlock (para el init de apertura).
    bool snapshotCopyLocked(HcrTelemetryV2& out, uint64_t& msOut) const noexcept {
        if (!m_region) return false;
        for (int retries = 0; retries < 32; ++retries) {
            const uint32_t g1 = m_region->guard.load(std::memory_order_acquire);
            if ((g1 & 1u) != 0) continue;
            msOut = m_region->publishedMs;
            std::memcpy(&out, &m_region->telemetry, sizeof(out));
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint32_t g2 = m_region->guard.load(std::memory_order_acquire);
            if (g1 == g2) return true;
        }
        return false;
    }

    int m_fd = -1;
    HcrTelemetryRegion* m_region = nullptr;
    bool m_isWriter = false;
    char m_path[256] = {};
};

}  // namespace portal::hcr

#undef HCR_TELEM_BUS_LOGW
