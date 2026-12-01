// ============================================================================
// ivanna_asrc_telemetry.h — TELEMETRÍA VIVA del ASRC del daemon (518).
//
// El ASRC del daemon (puente en omega_process + ivanna_asrcd) medía la deriva
// y publicaba el ratio, pero NADIE podía ver su estado en vivo: el log del
// daemon ("sin telemetria de frames") no distinguía archivo ausente / bloque
// inválido / bloque viejo (sin música), no había criterio de enganche del
// servo, y el ratio APLICADO por el puente (lo que de verdad corrige el
// audio) no salía de audioserver.
//
// Este archivo es el canal de telemetría: UN escritor (ivanna_asrcd, cada
// 20 ms) y N lectores (app por JNI, health_check, tests). Bloque propio de
// 104 B con magic 'ASRT', versión 1, seqlock de doble pwrite + CRC FNV-1a
// (el mismo patrón que Block en ivanna_asrc_ipc.h).
//
// NO TOCA EL SNAPSHOT omega_control_snapshot: la ABI v18 está COLISIONADA
// (512-audit = HMAC 840 B sin fused_*; 517 = 12 fused_* 856 B sin HMAC) y
// la 518 la reconcilia a v19 en feature/518 (coordinador de telemetría,
// FASE F0.1). Cuando v19 exista, estos mismos campos se pueden espejar
// ahí; este archivo sigue siendo la fuente viva sin depender de v19.
//
// Fail-closed: lector que ve magic/versión/CRC/seq inválidos devuelve
// "no disponible" (valid=false); jamás simula un valor.
// ============================================================================
#ifndef IVANNA_ASRC_TELEMETRY_H
#define IVANNA_ASRC_TELEMETRY_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace ivanna {
namespace asrc {

constexpr uint32_t kTelemetryMagic = 0x41535254u;  // 'ASRT'
constexpr uint16_t kTelemetryVersion = 1u;
constexpr size_t kTelemetrySize = 104;

// Kill switch del DAEMON (pal_asr.off, sin la c) y del PUENTE
// (pal_asrc.off, con la c): nombres distintos por diseño (ipc.h).
constexpr const char* kDefaultTelemetryShm =
    "/data/adb/ivanna_omega/asrc_telemetry.shm";

// Flags del bloque (bits 0-1 = mismos que Block en ivanna_asrc_ipc.h).
constexpr uint32_t kTelFlagKillSwitch = 1u << 0;   // daemon kill presente
constexpr uint32_t kTelFlagDaemonAlive = 1u << 1;  // asrcd vivo
constexpr uint32_t kTelFlagBridgeKill = 1u << 3;   // el puente vio pal_asrc.off
constexpr uint32_t kTelFlagLocked = 1u << 4;       // servo enganchado

// Estado del canal de frames (lo que el daemon ve del efecto).
enum class FramesState : uint32_t {
    kOk = 0,       // bloques frescos, el servo tiene medida
    kMissing = 1,  // archivo ausente o ilegible: el efecto no reporta
    kInvalid = 2,  // magic/versión/CRC/seqlock inválidos: canal corrupto
    kStale = 3,    // bloque válido pero viejo (>1 s): sin música o efecto parado
};

struct AsrcTelemetry {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t seq;
    uint32_t crc;
    double ppm;            // deriva estimada del servo (Theil-Sen)
    double ratio;          // ratio publicado por el daemon (con slew 5 ppm)
    double bridge_ratio;   // ratio APLICADO por el puente (del bloque de frames)
    int64_t frames;        // últimos frames acumulados del efecto
    int64_t frames_age_ms; // edad del bloque de frames (-1 si no hay)
    int64_t ts_ns;         // instante monotónico de publicación
    uint32_t servo_samples;  // muestras en la ventana del servo
    uint32_t servo_updates;  // publicaciones del ratio (contador del daemon)
    uint32_t frames_state;   // FramesState
    uint32_t lock_state;     // 0 = no enganchado, 1 = enganchado
    // 518 — salud del puente (del campo `reserved` del bloque de frames):
    uint32_t bridge_underflow;  // frames rellenados por el FIR: debe ser 0
    uint32_t bridge_fallbacks;  // bloques sin ratio válido (fallback a 1.0)
    uint32_t updates;        // publicaciones de este bloque
    uint32_t reserved;
    uint32_t seq_copy;
    uint32_t pad;
};

static_assert(sizeof(AsrcTelemetry) == kTelemetrySize,
              "AsrcTelemetry debe medir 104 bytes");

inline uint32_t telemetryCrcOf(const AsrcTelemetry& b) {
    AsrcTelemetry t = b;
    t.crc = 0;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&t);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(AsrcTelemetry); ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

inline int64_t telemetryMonotonicNs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

// Escritor único: ivanna_asrcd. Doble pwrite con seqlock (impar en curso,
// par publicado), igual que Writer en ivanna_asrc_ipc.h.
class AsrcTelemetryWriter {
public:
    AsrcTelemetryWriter() = default;
    ~AsrcTelemetryWriter() { close(); }
    bool open(const std::string& path) {
        close();
        path_ = path;
        fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (fd_ < 0) return false;
        seq_ = 0;
        updates_ = 0;
        AsrcTelemetry b{};
        return write(b);
    }
    void close() {
        if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
    }
    bool write(const AsrcTelemetry& in) {
        if (fd_ < 0) return false;
        AsrcTelemetry b = in;
        b.magic = kTelemetryMagic;
        b.version = kTelemetryVersion;
        b.updates = ++updates_;
        b.ts_ns = telemetryMonotonicNs();
        b.seq = ++seq_;
        b.seq_copy = b.seq;
        b.crc = telemetryCrcOf(b);
        if (::pwrite(fd_, &b, sizeof(b), 0) !=
            static_cast<ssize_t>(sizeof(b)))
            return false;
        b.seq = ++seq_;
        b.seq_copy = b.seq;
        b.crc = telemetryCrcOf(b);
        return ::pwrite(fd_, &b, sizeof(b), 0) ==
               static_cast<ssize_t>(sizeof(b));
    }
    const std::string& path() const { return path_; }

private:
    int fd_ = -1;
    std::string path_;
    uint32_t seq_ = 0;
    uint32_t updates_ = 0;
};

// Lector (app/JNI, health_check, tests). Solo lectura, sin O_CREAT.
class AsrcTelemetryReader {
public:
    AsrcTelemetryReader() = default;
    ~AsrcTelemetryReader() { close(); }
    void open(const std::string& path) {
        close();
        path_ = path;
        fd_ = ::open(path.c_str(), O_RDONLY);
    }
    void close() {
        if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
    }
    // Lectura validada (magic + versión + seq par + CRC). false = no
    // disponible: el llamador muestra "sin dato", nunca un valor simulado.
    bool read(AsrcTelemetry* out) const {
        if (!out || fd_ < 0) return false;
        for (int i = 0; i < 3; ++i) {
            AsrcTelemetry a{}, b{};
            if (::pread(fd_, &a, sizeof(a), 0) !=
                static_cast<ssize_t>(sizeof(a)))
                return false;
            if (a.magic != kTelemetryMagic ||
                a.version != kTelemetryVersion)
                return false;
            if (a.seq & 1u) continue;
            if (::pread(fd_, &b, sizeof(b), 0) !=
                static_cast<ssize_t>(sizeof(b)))
                return false;
            if (a.seq != b.seq) continue;
            if (a.crc != telemetryCrcOf(a)) return false;
            *out = a;
            return true;
        }
        return false;
    }
    const std::string& path() const { return path_; }

private:
    int fd_ = -1;
    std::string path_;
};

// Detector de ENGANCHE del servo (puro, sin I/O, testeable en host).
// Enganchado = 12+ estimaciones Y las últimas 6 dentro de una banda de
// 10 ppm. La histéresis es estructural: una sola estimación fuera de banda
// ensancha el rango y desbloquea; volver a enganchar exige 6 estables.
// El daemon alimenta una estimación por ciclo (20 ms) una vez el servo
// tiene >= 2 muestras; el enganche real tarda ~24 s de ventana (48
// muestras decimadas a 500 ms) en estabilizarse.
class AsrcLockDetector {
public:
    void feed(double ppm) {
        ring_[ring_i_] = ppm;
        ring_i_ = (ring_i_ + 1) % kRing;
        if (ring_n_ < kRing) ++ring_n_;
        ++total_;
    }
    void reset() {
        ring_n_ = 0;
        ring_i_ = 0;
        total_ = 0;
    }
    size_t feeds() const { return total_; }
    bool locked() const {
        if (total_ < kMinFeeds || ring_n_ < kRing) return false;
        double lo = ring_[0], hi = ring_[0];
        for (size_t i = 1; i < ring_n_; ++i) {
            if (ring_[i] < lo) lo = ring_[i];
            if (ring_[i] > hi) hi = ring_[i];
        }
        return (hi - lo) <= kBandPpm;
    }

private:
    static constexpr size_t kRing = 6;
    static constexpr size_t kMinFeeds = 12;
    static constexpr double kBandPpm = 10.0;
    double ring_[kRing] = {};
    size_t ring_n_ = 0;
    size_t ring_i_ = 0;
    size_t total_ = 0;
};

}  // namespace asrc
}  // namespace ivanna

#endif  // IVANNA_ASRC_TELEMETRY_H
