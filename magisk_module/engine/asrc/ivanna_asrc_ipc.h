#ifndef IVANNA_ASRC_IPC_H
#define IVANNA_ASRC_IPC_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace ivanna {
namespace asrc {

constexpr uint32_t kShmMagic = 0x41535243u;  // 'ASRC'
constexpr uint32_t kShmVersion = 1u;
constexpr size_t kShmSize = 64;

constexpr uint32_t kFlagKillSwitch = 1u << 0;
constexpr uint32_t kFlagDaemonAlive = 1u << 1;
constexpr uint32_t kFlagClipping = 1u << 2;

struct Block {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t seq;
    uint32_t crc;
    double ratio;
    double ppm;
    int64_t frames;
    int64_t ts_ns;
    uint32_t updates;
    uint32_t reserved;
    uint32_t seq_copy;
    uint32_t pad;  // TASA DEL FLUJO en Hz (0 = desconocida -> 48000).
                   // La pone el puente (efecto); la lee el asrcd para
                   // fijar el nominal del servo. 0 mantiene compatibilidad
                   // con bloques viejos.
};

static_assert(sizeof(Block) == kShmSize, "Block debe medir 64 bytes");

uint32_t crcOf(const Block& b);
int64_t monotonicNs();
bool killSwitchPresent(const std::string& path);

class Writer {
public:
    Writer() = default;
    ~Writer();
    bool open(const std::string& path);
    void close();
    bool write(double ratio, double ppm, uint32_t flags,
               int64_t frames, int64_t ts_ns, uint32_t reserved = 0);
    // Tasa del flujo que se estampa en Block.pad en cada escritura.
    // 0 = desconocida (comportamiento viejo: nominal 48000).
    void setStreamRateHz(uint32_t hz) { rate_hz_ = hz; }
    const std::string& path() const { return path_; }
private:
    int fd_ = -1;
    std::string path_;
    uint32_t seq_ = 0;
    uint32_t updates_ = 0;
    uint32_t rate_hz_ = 0;
    bool writeRaw(const Block& b);
};

struct ReadResult {
    double ratio = 1.0;
    double ppm = 0.0;
    bool fresh = false;
    bool kill_switch = false;
    bool daemon_alive = false;
    uint32_t attempts = 0;
    const char* reason = "sin_dato";
};

class Reader {
public:
    Reader() = default;
    void open(const std::string& path, int max_age_ms = 200);
    void close();
    ReadResult read();
    // Lectura cruda validada (magic + seq par + crc). Se usa para la telemetría
    // de frames del efecto, que viaja en el mismo tipo de bloque.
    bool readBlock(Block* out) const;
    // 518 — Diagnóstico CLASIFICADO del canal (el daemon lo publica en la
    // telemetría viva y lo loguea con motivo distinto; readBlock() solo dice
    // sí/no y eso escondía si el problema era archivo ausente, bloque
    // inválido o seqlock inestable). kOk rellena *out como readBlock().
    enum class Diag { kOk, kNoFile, kBadMagic, kSeqlockUnstable };
    Diag diagnose(Block* out) const;
    const std::string& path() const { return path_; }
private:
    // 518 — reapertura PEREZOSA: open() una sola vez dejaba fd_=-1 para
    // siempre si el archivo aún no existía (el daemon arranca antes de que
    // el efecto cree frames.shm, o el puente antes de que el asrcd cree
    // ratio.shm): el lector quedaba ciego hasta reiniciar el proceso
    // aunque el archivo apareciera después. Ahora cada lectura reintenta
    // el open (acotado a 1 intento cada 500 ms) si fd_ < 0. Sin archivo
    // sigue siendo fallback 1.0, igual que antes; con archivo, se recupera
    // solo. O_RDONLY, sin O_CREAT: el lector nunca crea nada.
    mutable int fd_ = -1;
    mutable int64_t last_open_attempt_ns_ = 0;
    std::string path_;
    int max_age_ms_ = 200;
    bool ensureOpen() const;
    bool readRaw(Block* out) const;
};

// Kill switch del EFECTO (puente ASRC en audioserver): CON la c.
// El puente lo consulta en cada bloque; presente -> passthrough bit-exacto.
constexpr const char* kDefaultKillSwitch = "/data/adb/ivanna_omega/pal_asrc.off";
// Kill switch del DAEMON (ivanna_asrcd + cerebro v2): SIN la c. Es el
// archivo que service.sh pasa con --kill y que vigila supervisor.sh.
// NO unificar: son dos nombres distintos por diseño (el daemon se apaga
// con pal_asr.off; el puente, con pal_asrc.off). El default viejo de
// asrcd era pal_asrc.off: sin --kill, el asrcd miraba el archivo
// equivocado y pal_asr.off no lo paraba.
constexpr const char* kDefaultDaemonKillSwitch = "/data/adb/ivanna_omega/pal_asr.off";
constexpr const char* kDefaultShm = "/data/adb/ivanna_omega/asrc_ratio.shm";

}  // namespace asrc
}  // namespace ivanna

#endif
