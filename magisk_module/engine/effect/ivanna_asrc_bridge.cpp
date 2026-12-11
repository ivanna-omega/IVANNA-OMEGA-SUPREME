// ivanna_asrc_bridge.cpp — la MANO enchufada al efecto. Sin excepciones, sin
// new plano en el camino de audio, sin llamadas bloqueantes.
#include "ivanna_asrc_bridge.h"

#include "../asrc/ivanna_asrc_core.h"
#include "../asrc/ivanna_asrc_ipc.h"

#include <atomic>
#include <cstring>
#include <new>

namespace ivanna_asrc_bridge {

namespace {

using ivanna::asrc::Core;
using ivanna::asrc::Reader;
using ivanna::asrc::Writer;

std::string g_ratio_path = ivanna::asrc::kDefaultShm;
std::string g_frames_path = "/data/adb/ivanna_omega/asrc_frames.shm";
std::string g_kill_path = ivanna::asrc::kDefaultKillSwitch;
std::string g_enable_path  = "/data/adb/ivanna_omega/asrc.enable";   // compat (fuerza ON)
std::string g_disable_path = "/data/adb/ivanna_omega/asrc.disable";  // KILL SWITCH del motor

std::atomic<bool> g_attempted{false};
Core* g_core = nullptr;
Reader* g_ratio_reader = nullptr;
Writer* g_frames_writer = nullptr;

std::atomic<int64_t> g_frames{0};
std::atomic<uint32_t> g_updates{0};
std::atomic<uint32_t> g_fallbacks{0};
std::atomic<uint32_t> g_float_blocks{0};
std::atomic<uint32_t> g_underflow{0};
std::atomic<bool> g_kill_seen{false};
// FIX (2026-11-14, lo cazó test_route_b_asrc_bridge): era uint32_t y solo
// guardaba la mitad baja del double (4 de 8 B); telemetry() recomponía un
// double corrupto (1.0001 se leía como 1.000001). El canal de frames hacia
// el servo usaba el double local correcto, así que el control no se veía
// afectado — solo la telemetría que lee la app. Ahora 64 bits completos.
std::atomic<uint64_t> g_applied_ratio_bits{0u};
// P2-9 (2026-12-10): última tasa del flujo vista en process/processF32.
// El puente la estampa en Block.pad para que el asrcd fije el nominal del
// servo; 0 = aún no vista (comportamiento viejo: nominal 48000).
std::atomic<uint32_t> g_stream_rate_hz{0u};

const char* g_reason = "sin_init";

// Un solo intento, con nothrow. Si algo falla, passthrough para siempre y
// audioserver sigue vivo (§4.4 y §5.4).
void tryInitOnce() {
    bool expected = false;
    if (!g_attempted.compare_exchange_strong(expected, true)) return;

    Core* core = new (std::nothrow) Core();
    if (!core) { g_reason = "sin_memoria_core"; return; }
    if (!core->init()) { delete core; g_reason = "init_core_fallo"; return; }

    Reader* rd = new (std::nothrow) Reader();
    Writer* wr = new (std::nothrow) Writer();
    if (!rd || !wr) {
        delete rd; delete wr; delete core;
        g_reason = "sin_memoria_ipc";
        return;
    }
    rd->open(g_ratio_path, 200);
    if (!wr->open(g_frames_path)) {
        // Sin canal de telemetría se puede seguir: el servo verá "sin datos"
        // y publicará 1.0. No es motivo para renunciar al resampler.
        g_reason = "sin_canal_frames";
    }

    g_core = core;
    g_ratio_reader = rd;
    g_frames_writer = wr;
    if (g_reason[0] == 's' && std::strcmp(g_reason, "sin_canal_frames") != 0)
        g_reason = "listo";
}

void publish(double ratio, uint32_t flags, int64_t frames) {
    if (!g_frames_writer) return;
    // 518 — el campo `reserved` del bloque lleva los contadores de salud
    // del puente (underflow abajo, fallbacks arriba): el daemon los releva
    // en la telemetría viva y la prueba en vivo los exige en 0 / estables.
    // No cambia el formato del bloque (reserved ya existía, siempre en 0).
    const uint32_t reserved =
        (g_underflow.load() & 0xFFFFu) |
        ((g_fallbacks.load() & 0xFFFFu) << 16);
    g_frames_writer->setStreamRateHz(g_stream_rate_hz.load());
    g_frames_writer->write(ratio, (ratio - 1.0) * 1e6, flags, frames,
                           ivanna::asrc::monotonicNs(), reserved);
    g_updates.fetch_add(1);
}

}  // namespace (anon)

// FIX 2.5.475 — Telemetría de frames sin resamplear. El efecto recibe el
// buffer en FLOAT (AudioFlinger mezcla en float; kOmegaDefaultFormat =
// PCM_FLOAT), así que process() (solo int16) jamás se invoca y el asrcd
// nunca recibía telemetría de frames (ratio pegado en 1.0, asrc_frames.shm
// en 0 bytes). Esta función publica el conteo de frames procesados para
// que el asrcd mida la deriva de reloj, SIN tocar el audio (no resamplea,
// no convierte, no aloca). Se llama desde omega_process en cada bloque,
// sea cual sea el formato del buffer.
void reportFrames(int64_t frames) {
    if (frames <= 0) return;
    tryInitOnce();
    if (!g_frames_writer) return;
    const int64_t f = g_frames.fetch_add(frames) + frames;
    publish(1.0, ivanna::asrc::kFlagDaemonAlive, f);
}

// v2.5.397 — RECTIFICACIÓN: el motor polifásico es el ESTADO POR DEFECTO.
// La 396 lo escondía detrás de un archivo `asrc.enable` que había que crear a
// mano: eso convertía el bypass en el producto. Aquí se invierte el sentido:
//   * sin archivos                        -> motor ACTIVO con la ratio del daemon
//   * /data/adb/ivanna_omega/asrc.disable -> motor OFF (kill switch, sin reiniciar)
//   * /data/adb/ivanna_omega/pal_asr.off  -> daemon OFF (publica 1.0 -> passthrough)
// El fail-closed NO se toca: ratio inválido, bloque viejo, CRC malo, NaN/Inf,
// fuera del riel o kill switch -> Core pone 1.0 -> memcpy bit-exacto.
bool polyphaseEnabled() {
    if (ivanna::asrc::killSwitchPresent(g_disable_path)) return false;
    return true;
}

void configure(const std::string& ratio_path, const std::string& frames_path,
               const std::string& kill_switch_path) {
    shutdown();
    g_ratio_path = ratio_path;
    g_frames_path = frames_path;
    g_kill_path = kill_switch_path;
}

size_t process(int16_t* buf, size_t frames, int channels, int rate) {
    // P2-9: la tasa del flujo viaja al asrcd en Block.pad (era (void)rate).
    if (rate > 0) g_stream_rate_hz.store(static_cast<uint32_t>(rate));
    if (!buf || frames == 0) return frames;
    if (channels < 1 || channels > 2) channels = 2;

    tryInitOnce();
    if (!g_core) { g_reason = "sin_core_passthrough"; return frames; }

    // Kill switch: se consulta en cada bloque, es un stat() de una ruta.
    if (ivanna::asrc::killSwitchPresent(g_kill_path)) {
        g_reason = "kill_switch";
        g_kill_seen.store(true);
        g_core->setBypass(true);
        const int64_t f = g_frames.fetch_add(static_cast<int64_t>(frames)) + frames;
        publish(1.0, ivanna::asrc::kFlagKillSwitch | ivanna::asrc::kFlagDaemonAlive, f);
        return frames;
    }
    g_kill_seen.store(false);
    // Sin asrc.disable -> motor activo (v2.5.397). Ver polyphaseEnabled().
    g_core->setBypass(!polyphaseEnabled());

    double ratio = 1.0;
    bool fresh = false;
    if (g_ratio_reader) {
        const ivanna::asrc::ReadResult r = g_ratio_reader->read();
        g_reason = r.reason;
        if (r.fresh) { ratio = r.ratio; fresh = true; }
    } else {
        g_reason = "sin_reader";
    }
    if (!fresh) g_fallbacks.fetch_add(1);

    const double applied = g_core->setRatio(ratio);
    uint64_t bits = 0;
    std::memcpy(&bits, &applied, sizeof(bits));
    g_applied_ratio_bits.store(bits);

    if (applied == 1.0) {
        g_core->processS16(buf, frames, buf, frames, channels);
        const int64_t f = g_frames.fetch_add(static_cast<int64_t>(frames)) + frames;
        publish(1.0, ivanna::asrc::kFlagDaemonAlive, f);
        return frames;
    }

    // Camino con ratio: bloque de salida estático (sin asignar en el camino de
    // audio). El tamaño cubre cualquier bloque de AudioFlinger.
    constexpr size_t kChunk = 8192;
    static int16_t scratch[kChunk * 2];
    size_t done_in = 0;
    size_t done_out = 0;
    while (done_in < frames) {
        size_t n = frames - done_in;
        if (n > kChunk) n = kChunk;
        const size_t produced = g_core->processS16(
            buf + done_in * channels, n, scratch, kChunk, channels).out_frames;
        if (produced == 0) break;
        std::memcpy(buf + done_out * channels, scratch,
                    produced * channels * sizeof(int16_t));
        done_in += n;
        done_out += produced;
    }
    if (done_out == 0) {
        // No se produjo nada (bloque más corto que el contexto del FIR): se
        // deja el audio tal cual. Jamás silencio por un fallo del resampler.
        g_reason = "produccion_cero_passthrough";
        const int64_t f = g_frames.fetch_add(static_cast<int64_t>(frames)) + frames;
        publish(1.0, ivanna::asrc::kFlagDaemonAlive, f);
        return frames;
    }
    const int64_t f = g_frames.fetch_add(static_cast<int64_t>(done_out)) + done_out;
    publish(applied, ivanna::asrc::kFlagDaemonAlive, f);
    return done_out;
}

// 518 — espejo float de process(). Sin scratch estático: Core::processF32
// es in-place (el FIR lee del FIFO, no del buffer de entrada) y de bloque
// fijo (sale = entra). El conteo de frames es el mismo convenio que
// process(): frames de SALIDA (== entrada por bloque fijo), una sola
// publicación por bloque — reportFrames() NO debe llamarse además (ver
// omega_process: el flag asrcHandled lo impide; doble conteo mediría 2x
// la tasa real y el servo se iría al riel).
size_t processF32(float* buf, size_t frames, int channels, int rate) {
    // P2-9: la tasa del flujo viaja al asrcd en Block.pad (era (void)rate).
    if (rate > 0) g_stream_rate_hz.store(static_cast<uint32_t>(rate));
    if (!buf || frames == 0) return frames;
    if (channels < 1 || channels > 2) channels = 2;

    tryInitOnce();
    if (!g_core) { g_reason = "sin_core_passthrough"; return frames; }

    g_float_blocks.fetch_add(1);

    // Kill switch: se consulta en cada bloque, es un stat() de una ruta.
    if (ivanna::asrc::killSwitchPresent(g_kill_path)) {
        g_reason = "kill_switch";
        g_kill_seen.store(true);
        g_core->setBypass(true);
        const int64_t f = g_frames.fetch_add(static_cast<int64_t>(frames)) + frames;
        publish(1.0, ivanna::asrc::kFlagKillSwitch | ivanna::asrc::kFlagDaemonAlive, f);
        return frames;
    }
    g_kill_seen.store(false);
    // Sin asrc.disable -> motor activo (v2.5.397). Ver polyphaseEnabled().
    g_core->setBypass(!polyphaseEnabled());

    double ratio = 1.0;
    bool fresh = false;
    if (g_ratio_reader) {
        const ivanna::asrc::ReadResult r = g_ratio_reader->read();
        g_reason = r.reason;
        if (r.fresh) { ratio = r.ratio; fresh = true; }
    } else {
        g_reason = "sin_reader";
    }
    if (!fresh) g_fallbacks.fetch_add(1);

    const double applied = g_core->setRatio(ratio);
    uint64_t bits = 0;
    std::memcpy(&bits, &applied, sizeof(bits));
    g_applied_ratio_bits.store(bits);

    const ivanna::asrc::ProcessStats st =
        g_core->processF32(buf, frames, buf, frames, channels);
    if (st.underflow_frames > 0)
        g_underflow.fetch_add(static_cast<uint32_t>(st.underflow_frames));
    if (st.out_frames == 0) {
        // No se produjo nada: se deja el audio tal cual. Jamás silencio
        // por un fallo del resampler (el Core ya rellena, esto es la red).
        // Se publica 1.0 (nada se resampleó), igual que process().
        g_reason = "produccion_cero_passthrough";
        const int64_t f0 = g_frames.fetch_add(static_cast<int64_t>(frames)) + frames;
        publish(1.0, ivanna::asrc::kFlagDaemonAlive, f0);
        return frames;
    }
    const int64_t f =
        g_frames.fetch_add(static_cast<int64_t>(st.out_frames)) + st.out_frames;
    publish(applied, ivanna::asrc::kFlagDaemonAlive, f);
    return st.out_frames;
}

Telemetry telemetry() {
    Telemetry t;
    t.frames_written = g_frames.load();
    t.last_call_ns = ivanna::asrc::monotonicNs();
    uint64_t bits = g_applied_ratio_bits.load();
    std::memcpy(&t.applied_ratio, &bits, sizeof(bits));
    t.passthrough = (t.applied_ratio == 1.0);
    t.ratio_updates = g_updates.load();
    t.fallback_events = g_fallbacks.load();
    t.float_blocks = g_float_blocks.load();
    t.underflow_frames = g_underflow.load();
    t.kill_switch = g_kill_seen.load();
    return t;
}

const char* lastReason() { return g_reason; }

void shutdown() {
    delete g_frames_writer; g_frames_writer = nullptr;
    delete g_ratio_reader;  g_ratio_reader = nullptr;
    delete g_core;          g_core = nullptr;
    g_attempted.store(false);
    g_reason = "shutdown";
}

}  // namespace ivanna_asrc_bridge
