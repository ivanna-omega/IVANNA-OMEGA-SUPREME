// test_asrc_telemetry_518.cpp — Telemetría viva del ASRC del daemon (518).
//
// Cubre el canal nuevo asrc_telemetry.shm (ivanna_asrc_telemetry.h) y el
// diagnóstico clasificado del canal de frames (Reader::diagnose):
//   1. Roundtrip Writer -> Reader: todos los campos llegan intactos.
//   2. Tamper: un byte cambiado -> el lector rechaza (CRC).
//   3. Magic/versión erróneos -> el lector rechaza.
//   4. Detector de enganche: 12 estimaciones estables -> locked; un
//      outlier fuera de banda -> unlocked; 11 estimaciones -> no locked.
//   5. Diagnose: archivo ausente -> kNoFile; basura -> kBadMagic;
//      bloque válido -> kOk.
//   6. Integración servo + lock: frames avanzando a +14 ppm durante 30 s
//      (muestras decimadas a 500 ms, como el daemon) -> estima +14 ±2 ppm
//      y el detector se engancha.
//
// Sin NDK, sin root: SHM en /tmp. Umbrales fijados ANTES de medir.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>

#include "../asrc/ivanna_asrc_ipc.h"
#include "../asrc/ivanna_asrc_telemetry.h"
#include "../asrcd/ivanna_servo.h"

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool ok, const char* name) {
    if (ok) {
        ++g_pass;
        std::printf("  PASS: %s\n", name);
    } else {
        ++g_fail;
        std::printf("  FALLA: %s\n", name);
    }
}

const char* kTelPath = "/tmp/asrc518_telemetry.shm";
const char* kFramesPath = "/tmp/asrc518_frames.shm";

void cleanupFiles() {
    ::unlink(kTelPath);
    ::unlink(kFramesPath);
}

}  // namespace

int main() {
    using namespace ivanna::asrc;
    using ivanna::asrcd::TheilSenServo;
    cleanupFiles();

    // 1. Roundtrip completo.
    {
        AsrcTelemetryWriter w;
        check(w.open(kTelPath), "tel: Writer abre el SHM");
        AsrcTelemetry t{};
        t.flags = kTelFlagDaemonAlive | kTelFlagLocked;
        t.ppm = 14.02;
        t.ratio = 0.99998598;
        t.bridge_ratio = 0.99998598;
        t.frames = 690749504;
        t.frames_age_ms = 12;
        t.servo_samples = 48;
        t.servo_updates = 920558;
        t.frames_state = static_cast<uint32_t>(FramesState::kOk);
        t.lock_state = 1;
        t.bridge_underflow = 0;
        t.bridge_fallbacks = 3;
        check(w.write(t), "tel: Writer escribe el bloque");
        AsrcTelemetryReader r;
        r.open(kTelPath);
        AsrcTelemetry out{};
        check(r.read(&out), "tel: Reader lee el bloque");
        check(out.magic == kTelemetryMagic && out.version == kTelemetryVersion,
              "tel: magic y version intactos");
        check(out.flags == t.flags, "tel: flags intactos");
        check(std::fabs(out.ppm - 14.02) < 1e-9, "tel: ppm intacto");
        check(std::fabs(out.ratio - 0.99998598) < 1e-12, "tel: ratio intacto");
        check(std::fabs(out.bridge_ratio - 0.99998598) < 1e-12,
              "tel: bridge_ratio intacto");
        check(out.frames == 690749504, "tel: frames intacto");
        check(out.frames_age_ms == 12, "tel: frames_age_ms intacto");
        check(out.servo_samples == 48, "tel: servo_samples intacto");
        check(out.servo_updates == 920558, "tel: servo_updates intacto");
        check(out.frames_state == static_cast<uint32_t>(FramesState::kOk),
              "tel: frames_state intacto");
        check(out.lock_state == 1, "tel: lock_state intacto");
        check(out.bridge_underflow == 0, "tel: bridge_underflow intacto");
        check(out.bridge_fallbacks == 3, "tel: bridge_fallbacks intacto");
        check(out.updates == 2, "tel: updates == 2 (init + escritura)");
        std::printf("      (updates=%u ts_ns=%lld)\n", out.updates,
                    static_cast<long long>(out.ts_ns));
    }

    // 2. Tamper: un byte cambiado -> rechazo por CRC.
    {
        FILE* f = std::fopen(kTelPath, "r+b");
        check(f != nullptr, "tamper: se abre el SHM para corromperlo");
        if (f) {
            std::fseek(f, 16, SEEK_SET);  // primer byte de ppm
            const uint8_t bad = 0xFF;
            std::fwrite(&bad, 1, 1, f);
            std::fclose(f);
        }
        AsrcTelemetryReader r;
        r.open(kTelPath);
        AsrcTelemetry out{};
        check(!r.read(&out), "tamper: byte cambiado -> lector rechaza (CRC)");
        cleanupFiles();
    }

    // 3. Magic/versión erróneos -> rechazo.
    {
        AsrcTelemetryWriter w;
        check(w.open(kTelPath), "magic: Writer abre el SHM");
        AsrcTelemetry t{};
        t.ppm = 1.0;
        check(w.write(t), "magic: Writer escribe el bloque");
        // Sobrescribir el magic a mano (sin CRC válido: doble rechazo).
        FILE* f = std::fopen(kTelPath, "r+b");
        check(f != nullptr, "magic: se abre el SHM para corromperlo");
        if (f) {
            const uint32_t bad_magic = 0xDEADBEEFu;
            std::fwrite(&bad_magic, 4, 1, f);
            std::fclose(f);
        }
        AsrcTelemetryReader r;
        r.open(kTelPath);
        AsrcTelemetry out{};
        check(!r.read(&out), "magic: magic erróneo -> lector rechaza");
        cleanupFiles();
    }

    // 4. Detector de enganche.
    {
        AsrcLockDetector lock;
        check(!lock.locked(), "lock: sin muestras -> no enganchado");
        for (int i = 0; i < 11; ++i) lock.feed(14.0 + (i % 3) * 0.5);
        check(!lock.locked(), "lock: 11 estimaciones -> todavía no");
        lock.feed(14.2);
        check(lock.locked(), "lock: 12 estables en banda 10 ppm -> ENGANCHADO");
        lock.feed(14.1);
        check(lock.locked(), "lock: sigue estable -> sigue enganchado");
        lock.feed(30.0);  // outlier fuera de banda
        check(!lock.locked(), "lock: outlier +30 ppm -> PERDIDO");
        for (int i = 0; i < 6; ++i) lock.feed(14.0);
        check(lock.locked(), "lock: 6 estables de nuevo -> re-engancha");
        lock.reset();
        check(!lock.locked() && lock.feeds() == 0, "lock: reset limpia");
    }

    // 5. Diagnose del canal de frames.
    {
        Reader r;
        r.open("/tmp/asrc518_no_existe.shm", 500);
        Block b{};
        check(r.diagnose(&b) == Reader::Diag::kNoFile,
              "diag: archivo ausente -> kNoFile");
        r.close();
        FILE* f = std::fopen(kFramesPath, "w");
        check(f != nullptr, "diag: se crea archivo basura");
        if (f) {
            // 64 bytes (bloque completo) con magic inválido: el fallo debe
            // ser kBadMagic, no kNoFile (un archivo corto/vacío es kNoFile:
            // es el pre-creado por service.sh antes de que el efecto escriba).
            char junk[64];
            std::memset(junk, 0x7f, sizeof(junk));
            std::fwrite(junk, 1, sizeof(junk), f);
            std::fclose(f);
        }
        r.open(kFramesPath, 500);
        check(r.diagnose(&b) == Reader::Diag::kBadMagic,
              "diag: basura (magic inválido) -> kBadMagic");
        r.close();
        Writer w;
        check(w.open(kFramesPath), "diag: Writer abre el canal de frames");
        check(w.write(1.0, 0.0, kFlagDaemonAlive, 123456, monotonicNs()),
              "diag: Writer escribe un bloque válido");
        r.open(kFramesPath, 500);
        check(r.diagnose(&b) == Reader::Diag::kOk, "diag: bloque válido -> kOk");
        check(b.frames == 123456, "diag: kOk rellena el bloque (frames)");
        r.close();
        cleanupFiles();
    }

    // 6. Integración servo + lock a +14 ppm (30 s, decimación 500 ms).
    {
        TheilSenServo servo(48, 48000.0, 500.0);
        AsrcLockDetector lock;
        const double drift_ppm = 14.0;
        const double rate = 48000.0 * (1.0 + drift_ppm * 1e-6);
        int64_t t_ns = 0;
        double frames_d = 0.0;  // acumulación fraccional: truncar por paso
        int64_t frames = 0;     // (24000.336 -> 24000 siempre) mataría la
        for (int i = 0; i < 61; ++i) {  // 61 muestras x 500 ms = 30 s
            servo.add(t_ns, frames);
            double ppm = 0.0;
            if (servo.estimate(&ppm)) lock.feed(ppm);
            frames_d += rate * 0.5;  // deriva (+14 ppm) y la fracción se
            frames = static_cast<int64_t>(frames_d);  // acumula de verdad
            t_ns += 500'000'000LL;
        }
        double ppm = 0.0;
        check(servo.estimate(&ppm), "servo-14ppm: estima con 61 muestras");
        check(std::fabs(ppm - drift_ppm) < 2.0,
              "servo-14ppm: estima +14 ±2 ppm");
        check(servo.ready(), "servo-14ppm: ready con ventana llena");
        check(lock.locked(), "servo-14ppm: detector ENGANCHADO");
        std::printf("      (ppm=%.3f muestras=%zu feeds=%zu)\n", ppm,
                    servo.samples(), lock.feeds());
    }

    // 7. Reapertura perezosa: el Reader abre ANTES de que exista el archivo
    // (el daemon arranca antes que el efecto) y se recupera solo cuando
    // aparece, sin llamar a open() de nuevo.
    {
        const char* late_path = "/tmp/asrc518_tarde.shm";
        ::unlink(late_path);
        Reader r;
        r.open(late_path, 500);
        Block b{};
        check(r.diagnose(&b) == Reader::Diag::kNoFile,
              "reopen: sin archivo -> kNoFile");
        Writer w;
        check(w.open(late_path), "reopen: Writer crea el archivo después");
        check(w.write(1.0, 0.0, kFlagDaemonAlive, 777, monotonicNs()),
              "reopen: Writer escribe un bloque válido");
        // Sin re-llamar a open(): el siguiente diagnose debe ver el archivo.
        // (La reapertura está acotada a 1 intento/500 ms: esperar 600 ms.)
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        check(r.diagnose(&b) == Reader::Diag::kOk,
              "reopen: archivo aparece -> kOk sin re-open");
        check(b.frames == 777, "reopen: kOk rellena el bloque (frames)");
        r.close();
        ::unlink(late_path);
        cleanupFiles();
    }

    cleanupFiles();
    std::printf("test_asrc_telemetry_518: %d pasan, %d fallan\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
