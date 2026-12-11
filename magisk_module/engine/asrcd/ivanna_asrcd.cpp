// ============================================================================
// ivanna_asrcd.cpp — el DAEMON. Cerebro del ASRC. v2.5.396
//
// Proceso userspace aparte. NO se inyecta en nada, NO toca el HAL, NO usa
// LD_PRELOAD, NO depende de .rc ni de init. Lo arranca service.sh, que es el
// mecanismo que Magisk SÍ ejecuta (verificado: los módulos se montan y
// service.sh corre en late_start service, DESPUÉS de que init haya parseado
// /vendor/etc/init/ — que es justo lo que hacía imposible la vía .rc).
//
// Cada 20 ms: lee frames del efecto, alimenta Theil-Sen, publica ratio con
// slew de 5 ppm. Fail-closed: sin datos frescos publica 1.0, y si el daemon
// muere el bloque envejece y el efecto cae a 1.0 por timeout.
//
// 518 — TELEMETRÍA VIVA (ivanna_asrc_telemetry.h): además del ratio, el
// daemon publica cada ciclo el estado completo del lazo (enganche del
// servo, deriva ppm, ratio aplicado por el puente, edad de los frames,
// estado del canal, kill switches) en asrc_telemetry.shm. El log ya no
// dice solo "sin telemetria de frames": clasifica AUSENTE / INVÁLIDO /
// VIEJO (sin música o efecto parado) y registra las transiciones de
// enganche. La telemetría es best-effort: si no se puede abrir, el servo
// sigue (el ratio es el camino crítico, la telemetría no).
// ============================================================================
#include "../asrcd/ivanna_servo.h"
#include "../asrc/ivanna_asrc_ipc.h"
#include "../asrc/ivanna_asrc_telemetry.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>

namespace {

using ivanna::asrc::Block;
using ivanna::asrc::kFlagDaemonAlive;
using ivanna::asrc::kFlagKillSwitch;
using ivanna::asrc::killSwitchPresent;
using ivanna::asrc::monotonicNs;
using ivanna::asrcd::TheilSenServo;

std::atomic<bool> g_run{true};
void onSignal(int) { g_run.store(false); }

// Criterio único de validez (el mismo que el efecto y el Core, §6.4).
bool validRatio(double r) {
    if (!std::isfinite(r)) return false;
    return std::fabs((r - 1.0) * 1e6) <= 500.0 + 1e-9;
}

// Log con límite de frecuencia (§7.1): máximo una línea cada 5 s por tipo.
struct RateLimitedLog {
    int64_t last_ns = 0;
    bool allow() {
        const int64_t now = monotonicNs();
        if (now - last_ns < 5'000'000'000LL) return false;
        last_ns = now;
        return true;
    }
};

}  // namespace

int main(int argc, char** argv) {
    std::string ratio_path = ivanna::asrc::kDefaultShm;
    std::string frames_path = "/data/adb/ivanna_omega/asrc_frames.shm";
    std::string kill_path = ivanna::asrc::kDefaultDaemonKillSwitch;
    std::string telemetry_path = ivanna::asrc::kDefaultTelemetryShm;
    int period_ms = 20;
    bool verbose = false;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--ratio" && i + 1 < argc) ratio_path = argv[++i];
        else if (a == "--frames" && i + 1 < argc) frames_path = argv[++i];
        else if (a == "--kill" && i + 1 < argc) kill_path = argv[++i];
        else if (a == "--telemetry" && i + 1 < argc) telemetry_path = argv[++i];
        else if (a == "--period-ms" && i + 1 < argc) period_ms = std::atoi(argv[++i]);
        else if (a == "--verbose") verbose = true;
        else if (a == "--help") {
            std::printf("ivanna_asrcd [--ratio F] [--frames F] [--kill F] "
                        "[--telemetry F] [--period-ms N] [--verbose]\n");
            return 0;
        }
    }
    if (period_ms < 5) period_ms = 5;
    if (period_ms > 1000) period_ms = 1000;

    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    ivanna::asrc::Writer ratio_w;
    if (!ratio_w.open(ratio_path)) {
        std::fprintf(stderr, "ivanna_asrcd: no puedo abrir %s: %s\n",
                     ratio_path.c_str(), std::strerror(errno));
        return 2;
    }
    ivanna::asrc::Reader frames_r;
    frames_r.open(frames_path, 500);

    // 518 — telemetría viva (best-effort: si no abre, el servo sigue).
    ivanna::asrc::AsrcTelemetryWriter tel_w;
    bool telemetry_ok = tel_w.open(telemetry_path);
    if (!telemetry_ok) {
        std::printf("ivanna_asrcd: sin telemetria viva (no pude abrir %s); "
                    "el servo sigue\n",
                    telemetry_path.c_str());
        std::fflush(stdout);
    }

    TheilSenServo servo(48, 48000.0, 500.0);
    ivanna::asrc::AsrcLockDetector lock;
    double current_ratio = 1.0;
    double last_ppm = 0.0;
    double bridge_ratio = 1.0;
    int64_t last_frames = -1;
    int64_t last_add_ns = 0;
    int64_t last_frames_age_ms = -1;
    uint32_t bridge_underflow = 0;
    uint32_t bridge_fallbacks = 0;
    ivanna::asrc::FramesState frames_state =
        ivanna::asrc::FramesState::kMissing;
    bool bridge_kill = false;
    bool was_locked = false;
    uint32_t published = 0;
    RateLimitedLog log_no_frames, log_bad_frames, log_stale_frames, log_conv,
        log_pub;

    std::printf("ivanna_asrcd: ratio=%s frames=%s kill=%s period=%dms "
                "telemetry=%s\n",
                ratio_path.c_str(), frames_path.c_str(), kill_path.c_str(),
                period_ms, telemetry_path.c_str());
    std::fflush(stdout);

    while (g_run.load()) {
        if (killSwitchPresent(kill_path)) {
            ratio_w.write(1.0, 0.0, kFlagKillSwitch | kFlagDaemonAlive, 0,
                          monotonicNs());
            if (telemetry_ok) {
                ivanna::asrc::AsrcTelemetry t{};
                t.flags = ivanna::asrc::kTelFlagKillSwitch |
                          ivanna::asrc::kTelFlagDaemonAlive;
                t.ppm = 0.0;
                t.ratio = 1.0;
                t.bridge_ratio = 1.0;
                t.frames = 0;
                t.frames_age_ms = -1;
                t.servo_samples = 0;
                t.servo_updates = published;
                t.frames_state =
                    static_cast<uint32_t>(ivanna::asrc::FramesState::kMissing);
                t.lock_state = 0;
                tel_w.write(t);
            }
            std::printf("ivanna_asrcd: kill switch (%s) -> ratio 1.0, saliendo\n",
                        kill_path.c_str());
            std::fflush(stdout);
            return 0;
        }

        // 1-2. Telemetría del efecto (frames + instante), validada por seqlock.
        // 518: diagnóstico CLASIFICADO — el motivo viaja a la telemetría
        // viva y al log (antes todo era "sin telemetria de frames").
        Block b{};
        const ivanna::asrc::Reader::Diag diag = frames_r.diagnose(&b);
        const bool have = diag == ivanna::asrc::Reader::Diag::kOk;
        const int64_t now_ns = monotonicNs();
        if (have) {
            const int64_t age = now_ns - b.ts_ns;
            last_frames_age_ms = age / 1000000LL;
            bridge_ratio = b.ratio;
            bridge_kill = (b.flags & kFlagKillSwitch) != 0;
            // 518 — salud del puente (campo `reserved` del bloque de frames).
            bridge_underflow = b.reserved & 0xFFFFu;
            bridge_fallbacks = (b.reserved >> 16) & 0xFFFFu;
            frames_state = (age >= 0 && age < 1'000'000'000LL)
                               ? ivanna::asrc::FramesState::kOk
                               : ivanna::asrc::FramesState::kStale;
            // Decimación a 500 ms: el contador de frames es entero y con
            // 20 ms de base 1 frame = 1041 ppm de cuantización; con 500 ms son
            // 41.7 ppm y con la ventana de 48 muestras (~24 s) el error baja
            // por debajo de 1 ppm. El lazo de slew (5 ppm/actualización) cubre
            // la latencia de la decimación.
            const int64_t min_spacing = 500'000'000LL;
            if (age >= 0 && age < 1'000'000'000LL && b.frames != last_frames &&
                (last_add_ns == 0 || b.ts_ns - last_add_ns >= min_spacing)) {
                // P2-9: tasa del flujo (Block.pad; 0 = bloque viejo -> 48000).
                const double stream_hz = (b.pad > 0) ? static_cast<double>(b.pad) : 48000.0;
                servo.setNominalHz(stream_hz);
                servo.add(b.ts_ns, b.frames);
                last_frames = b.frames;
                last_add_ns = b.ts_ns;
            }
        } else {
            last_frames_age_ms = -1;
            bridge_ratio = 1.0;
            bridge_kill = false;
            if (diag == ivanna::asrc::Reader::Diag::kNoFile) {
                frames_state = ivanna::asrc::FramesState::kMissing;
                if (log_no_frames.allow()) {
                    std::printf("ivanna_asrcd: frames AUSENTES (sin archivo: "
                                "el efecto no reporta)\n");
                    std::fflush(stdout);
                }
            } else if (diag == ivanna::asrc::Reader::Diag::kSeqlockUnstable) {
                frames_state = ivanna::asrc::FramesState::kInvalid;
                if (log_bad_frames.allow()) {
                    std::printf("ivanna_asrcd: frames INESTABLES (seqlock: "
                                "el efecto escribe a la vez)\n");
                    std::fflush(stdout);
                }
            } else {
                frames_state = ivanna::asrc::FramesState::kInvalid;
                if (log_bad_frames.allow()) {
                    std::printf("ivanna_asrcd: frames INVALIDOS (magic/CRC: "
                                "canal corrupto)\n");
                    std::fflush(stdout);
                }
            }
        }
        if (have && frames_state == ivanna::asrc::FramesState::kStale &&
            log_stale_frames.allow()) {
            std::printf("ivanna_asrcd: frames VIEJOS (edad %lld ms: sin musica "
                        "o efecto sin reportar)\n",
                        static_cast<long long>(last_frames_age_ms));
            std::fflush(stdout);
        }

        // 3. Servo.
        double ppm = 0.0;
        if (servo.estimate(&ppm)) {
            last_ppm = ppm;
            lock.feed(ppm);
            if (verbose && log_conv.allow()) {
                std::printf("ivanna_asrcd: ppm=%+.3f ratio=%.9f muestras=%zu\n",
                            ppm, TheilSenServo::ratioFor(ppm), servo.samples());
                std::fflush(stdout);
            }
        }

        // 518 — transiciones de enganche (raras: se loguean siempre).
        const bool locked_now = lock.locked();
        if (locked_now != was_locked) {
            was_locked = locked_now;
            if (locked_now) {
                std::printf("ivanna_asrcd: servo ENGANCHADO ppm=%+.2f "
                            "(12+ estimaciones, banda 10 ppm)\n",
                            last_ppm);
            } else {
                std::printf("ivanna_asrcd: servo PERDIDO (deriva fuera de "
                            "banda, ppm=%+.2f)\n",
                            last_ppm);
            }
            std::fflush(stdout);
        }

        double target = servo.ready() ? TheilSenServo::ratioFor(last_ppm) : 1.0;
        if (!validRatio(target)) target = 1.0;
        current_ratio = TheilSenServo::slew(current_ratio, target, 5.0);
        if (!validRatio(current_ratio)) current_ratio = 1.0;

        // 4. Publicar.
        const double ppm_out = servo.ready() ? last_ppm : 0.0;
        if (ratio_w.write(current_ratio, ppm_out, kFlagDaemonAlive,
                          last_frames < 0 ? 0 : last_frames, monotonicNs())) {
            ++published;
        } else if (log_pub.allow()) {
            std::printf("ivanna_asrcd: no pude publicar el ratio\n");
            std::fflush(stdout);
        }

        // 518 — telemetría viva del lazo (best-effort, no bloquea el servo).
        if (telemetry_ok) {
            ivanna::asrc::AsrcTelemetry t{};
            t.flags = ivanna::asrc::kTelFlagDaemonAlive |
                      (locked_now ? ivanna::asrc::kTelFlagLocked : 0u) |
                      (bridge_kill ? ivanna::asrc::kTelFlagBridgeKill : 0u);
            t.ppm = ppm_out;
            t.ratio = current_ratio;
            t.bridge_ratio = bridge_ratio;
            t.frames = last_frames < 0 ? 0 : last_frames;
            t.frames_age_ms = last_frames_age_ms;
            t.servo_samples = static_cast<uint32_t>(servo.samples());
            t.servo_updates = published;
            t.frames_state = static_cast<uint32_t>(frames_state);
            t.lock_state = locked_now ? 1u : 0u;
            t.bridge_underflow = bridge_underflow;
            t.bridge_fallbacks = bridge_fallbacks;
            if (!tel_w.write(t)) {
                // Un fallo de escritura no mata el lazo: se reintenta en el
                // próximo ciclo; si persiste, el lector ve el bloque viejo.
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(period_ms));
    }

    ratio_w.write(1.0, 0.0, kFlagDaemonAlive, 0, monotonicNs());
    std::printf("ivanna_asrcd: salida limpia tras %u publicaciones, ratio 1.0\n",
                published);
    return 0;
}
