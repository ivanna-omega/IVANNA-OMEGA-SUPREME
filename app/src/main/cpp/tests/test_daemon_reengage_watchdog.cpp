// test_daemon_reengage_watchdog.cpp — Vigilante de re-enganche del efecto (528, ítem 2).
//
// El re-arme NO_EFFECT solo corre dentro de omega_process(); si AudioFlinger
// deja de llamar a process() del todo, el efecto queda parado aunque el
// daemon publique valores sanos (REPORTE 527: ORBE 1.15 / HOLOS 1.20 con
// beacon NoEffect y dsp_frames congelados). El vigilante del daemon
// (daemon/control/daemon_reengage_watchdog.h) dispara un pulso de bypass=1
// por snapshot tras 15 s de parada sostenida con sesión viva, espera a que
// el beacon confirme frames avanzando >= kNoEffectRearmFrames (el re-arme
// ya se completó dentro del efecto) y restaura el bypass deseado; con
// timeout fail-closed de ~3 s aunque el beacon no confirme.
//
// La máquina es PURA (sin I/O, sin locks): este test la ejercita con un
// reloj falso y un beacon simulado, igual que test_no_effect_rearm fija la
// decisión pura del re-arme. El cableado (bucle → snapshot → efecto) solo
// se verifica en el teléfono. Compila en host sin NDK ni root.
#include "daemon/control/daemon_reengage_watchdog.h"
#include "include/omega_effect_no_effect.h"

#include <cstdint>
#include <cstdio>
#include <string>

using namespace ivanna;
using namespace ivanna::daemon;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::printf("FAIL: %s\n", msg); ++failures; } \
    else         { std::printf("ok:   %s\n", msg); } \
} while (0)

using Beacon = EffectBeaconState;

// Atajo: un tick con sesión viva, sin bypass del usuario, frames fijos.
static ReengageAction tickStalled(ReengageWatchdog& w, uint64_t nowMs,
                                  uint64_t frames = 100000u) {
    return w.tick(nowMs, Beacon::NoEffect, frames, true, false);
}

int main() {
    // 0. Los umbrales son el contrato (ver la cabecera del header).
    CHECK(kReengageNoEffectThresholdMs == 15000u, "umbral parada sostenida == 15000 ms (15 s, no 2 s)");
    CHECK(kReengageHysteresisMs == 300000u, "histeresis == 300000 ms (5 min entre pulsos)");
    CHECK(kReengagePulseTimeoutMs == 3000u, "timeout de pulso == 3000 ms (fail-closed)");
    CHECK(kReengageMaxPulsesPerHour == 6u, "tope backoff == 6 pulsos/hora");
    CHECK(kReengageBackoffWindowMs == 3600000u, "ventana backoff == 3600000 ms (1 h)");
    CHECK(kReengagePulseFrames == kNoEffectRearmFrames,
          "frames de confirmacion == kNoEffectRearmFrames (48000)");
    CHECK(kNoEffectRearmFrames == 48000u, "kNoEffectRearmFrames == 48000 (~1 s a 48 kHz)");

    // 1. Sin pulso antes del umbral: 14 s de parada solo arman.
    {
        ReengageWatchdog w;
        CHECK(tickStalled(w, 0) == ReengageAction::kNone, "t=0 parada -> sin accion, arma");
        CHECK(w.state == ReengageState::kArming, "t=0 -> estado arming");
        for (uint64_t t = 1000; t <= 14000; t += 1000) {
            CHECK(tickStalled(w, t) == ReengageAction::kNone, "antes de 15 s -> sin pulso");
        }
        CHECK(w.pulsesTotal == 0u, "antes de 15 s -> 0 pulsos");
        CHECK(w.noEffectMs(14000) == 14000u, "noEffectMs a los 14 s == 14000");
    }

    // 2. Pulso al superar el umbral con sesión viva (borde exacto 15 s).
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0);
        CHECK(tickStalled(w, 14999) == ReengageAction::kNone, "14999 ms -> aun sin pulso");
        CHECK(tickStalled(w, 15000) == ReengageAction::kStartPulse, "15000 ms exactos -> pulso");
        CHECK(w.state == ReengageState::kPulsing, "tras disparar -> estado pulsing");
        CHECK(w.pulsesTotal == 1u, "tras disparar -> 1 pulso");
        CHECK(w.lastPulseStartMs == 15000u, "lastPulseStartMs == 15000");
        CHECK(w.noEffectMs(16000) == 16000u, "noEffectMs sigue contando durante el pulso");
    }

    // 3. Sin pulso sin sesión: 60 s de NoEffect con sessionId 0 no hacen nada.
    {
        ReengageWatchdog w;
        for (uint64_t t = 0; t <= 60000; t += 5000) {
            CHECK(w.tick(t, Beacon::NoEffect, 100000u, false, false) ==
                      ReengageAction::kNone,
                  "sin sesion -> sin pulso aunque lleve 60 s parado");
        }
        CHECK(w.state == ReengageState::kIdle, "sin sesion -> estado idle");
        CHECK(w.pulsesTotal == 0u, "sin sesion -> 0 pulsos");
        CHECK(w.noEffectMs(60000) == 0u, "sin sesion -> noEffectMs 0");
    }

    // 4. Processing resetea el contador: hay que sostener 15 s DE NUEVO.
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0);
        (void)tickStalled(w, 10000);
        CHECK(w.tick(11000, Beacon::Processing, 200000u, true, false) ==
                  ReengageAction::kNone,
              "Processing -> sin accion");
        CHECK(w.state == ReengageState::kIdle, "Processing -> vuelve a idle");
        CHECK(w.noEffectMs(11000) == 0u, "Processing -> noEffectMs 0");
        (void)tickStalled(w, 12000);
        CHECK(tickStalled(w, 26000) == ReengageAction::kNone,
              "tras reset, 14 s de parada nueva -> aun sin pulso");
        CHECK(tickStalled(w, 27000) == ReengageAction::kStartPulse,
              "tras reset, 15 s de parada nueva -> pulso");
    }

    // 5. EnabledIdle también es parada (beacon != Processing con sesión viva).
    {
        ReengageWatchdog w;
        (void)w.tick(0, Beacon::EnabledIdle, 100000u, true, false);
        CHECK(w.tick(15000, Beacon::EnabledIdle, 100000u, true, false) ==
                  ReengageAction::kStartPulse,
              "EnabledIdle 15 s -> pulso");
    }

    // 6. Unavailable no cuenta ni pulsa: sin beacon no hay instancia.
    {
        ReengageWatchdog w;
        for (uint64_t t = 0; t <= 60000; t += 10000) {
            CHECK(w.tick(t, Beacon::Unavailable, 0, true, false) ==
                      ReengageAction::kNone,
                  "Unavailable -> sin pulso");
        }
        CHECK(w.state == ReengageState::kIdle, "Unavailable -> idle");
        (void)tickStalled(w, 61000);
        CHECK(tickStalled(w, 75000) == ReengageAction::kNone,
              "tras Unavailable, la parada cuenta desde que se VE (14 s -> no)");
        CHECK(tickStalled(w, 76000) == ReengageAction::kStartPulse,
              "tras Unavailable, 15 s vistos -> pulso");
    }

    // 7. Fin de pulso por frames: 47999 no bastan, 48000 sí (borde exacto).
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0, 100000u);
        CHECK(tickStalled(w, 15000, 100000u) == ReengageAction::kStartPulse,
              "pulso a los 15 s");
        CHECK(w.tick(15500, Beacon::NoEffect, 100000u + 47999u, true, false) ==
                  ReengageAction::kNone,
              "+47999 frames -> pulso sigue");
        CHECK(w.isPulsing(), "+47999 frames -> sigue pulsing");
        CHECK(w.tick(16000, Beacon::NoEffect, 100000u + 48000u, true, false) ==
                  ReengageAction::kEndPulse,
              "+48000 frames exactos -> fin de pulso");
        CHECK(w.state == ReengageState::kArming,
              "tras fin por frames con beacon aun parado -> arming (no idle)");
        CHECK(w.noEffectMs(16000) == 0u,
              "tras fin de pulso el contador de parada reinicia en ese instante");
    }

    // 8. Fin de pulso por Processing: el efecto volvió solo.
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0);
        (void)tickStalled(w, 15000);
        CHECK(w.tick(15500, Beacon::Processing, 100000u, true, false) ==
                  ReengageAction::kEndPulse,
              "Processing durante el pulso -> fin de pulso");
        CHECK(w.state == ReengageState::kIdle, "tras fin por Processing -> idle");
    }

    // 9. Fail-closed: timeout devuelve bypass a 0 sin confirmación del beacon.
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0, 50000u);
        CHECK(tickStalled(w, 15000, 50000u) == ReengageAction::kStartPulse,
              "pulso a los 15 s");
        CHECK(tickStalled(w, 16000, 50000u) == ReengageAction::kNone,
              "+1 s sin frames -> pulso sigue");
        CHECK(tickStalled(w, 17000, 50000u) == ReengageAction::kNone,
              "+2 s sin frames -> pulso sigue");
        CHECK(tickStalled(w, 17999, 50000u) == ReengageAction::kNone,
              "+2999 ms sin frames -> pulso sigue");
        CHECK(tickStalled(w, 18000, 50000u) == ReengageAction::kEndPulse,
              "+3000 ms exactos sin frames -> fin de pulso por timeout");
        CHECK(w.state == ReengageState::kArming,
              "tras timeout con beacon parado -> arming");
        CHECK(w.pulsesTotal == 1u, "timeout cuenta como pulso disparado (1)");
    }

    // 10. Histéresis: no re-pulso dentro de 5 min aunque la parada siga.
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0, 50000u);
        (void)tickStalled(w, 15000, 50000u);  // pulso 1
        CHECK(tickStalled(w, 18000, 50000u) == ReengageAction::kEndPulse,
              "pulso 1 termina por timeout a los 18 s");
        // La parada sigue, el umbral de 15 s se cumple a los 33 s, pero la
        // histéresis (fin 18000 + 300000) lo bloquea hasta los 318000.
        CHECK(tickStalled(w, 33000, 50000u) == ReengageAction::kNone,
              "15 s tras el fin -> sin re-pulso (histeresis)");
        CHECK(tickStalled(w, 200000, 50000u) == ReengageAction::kNone,
              "dentro de 5 min -> sin re-pulso");
        CHECK(tickStalled(w, 317999, 50000u) == ReengageAction::kNone,
              "1 ms antes de 5 min -> sin re-pulso");
        CHECK(tickStalled(w, 318000, 50000u) == ReengageAction::kStartPulse,
              "5 min exactos tras el fin -> segundo pulso");
        CHECK(w.pulsesTotal == 2u, "segundo pulso contado");
    }

    // 11. Bypass del usuario inhibe el pulso (ya está en bypass: nada que pulsar).
    {
        ReengageWatchdog w;
        (void)w.tick(0, Beacon::NoEffect, 100000u, true, true);
        CHECK(w.tick(20000, Beacon::NoEffect, 100000u, true, true) ==
                  ReengageAction::kNone,
              "bypass del usuario en 1 -> sin pulso aunque lleve 20 s parado");
        CHECK(w.state == ReengageState::kArming,
              "con bypass del usuario sigue armando (el contador corre)");
        CHECK(w.tick(20001, Beacon::NoEffect, 100000u, true, false) ==
                  ReengageAction::kStartPulse,
              "al quitar el bypass del usuario, con el umbral ya cumplido -> pulso");
    }

    // 12. Pérdida de sesión en mitad del pulso: fin de pulso (fail-closed).
    {
        ReengageWatchdog w;
        (void)tickStalled(w, 0);
        (void)tickStalled(w, 15000);
        CHECK(w.tick(16000, Beacon::NoEffect, 100000u, false, false) ==
                  ReengageAction::kEndPulse,
              "sesion perdida en mitad del pulso -> fin de pulso");
        CHECK(w.state == ReengageState::kIdle, "sin sesion -> idle");
    }

    // 13. Backoff: 6 pulsos/hora como máximo; el 7º se bloquea y se reabre
    // al expirar la ventana de la primera hora.
    {
        ReengageWatchdog w;
        uint64_t t = 0;
        uint64_t frames = 100000u;
        // Ciclo 1: armar desde 0 (15 s) -> pulso -> fin por frames (+48000).
        CHECK(w.tick(t, Beacon::NoEffect, frames, true, false) ==
                  ReengageAction::kNone,
              "backoff: armar ciclo 1");
        t += 15000;
        CHECK(w.tick(t, Beacon::NoEffect, frames, true, false) ==
                  ReengageAction::kStartPulse,
              "backoff: pulso 1");
        CHECK(w.pulsesTotal == 1u, "backoff: contador 1");
        t += 1000;
        frames += 48000u;
        CHECK(w.tick(t, Beacon::NoEffect, frames, true, false) ==
                  ReengageAction::kEndPulse,
              "backoff: fin de pulso 1 por frames");
        // Ciclos 2..6: al llegar t = fin anterior + 300000 (histéresis
        // exacta) el primer tick YA dispara: el umbral de 15 s lleva
        // cumplido desde el fin anterior (el contador reinicia ahí).
        t += 300000;
        for (int i = 2; i <= 6; ++i) {
            CHECK(w.tick(t, Beacon::NoEffect, frames, true, false) ==
                      ReengageAction::kStartPulse,
                  "backoff: pulso del ciclo");
            CHECK(w.pulsesTotal == static_cast<uint64_t>(i),
                  "backoff: contador de pulsos");
            t += 1000;
            frames += 48000u;
            CHECK(w.tick(t, Beacon::NoEffect, frames, true, false) ==
                      ReengageAction::kEndPulse,
                  "backoff: fin de pulso por frames");
            t += 300000;  // histéresis exacta hasta el siguiente ciclo
        }
        CHECK(w.backoffActive(t), "tras 6 pulsos en una hora -> backoff activo");
        CHECK(w.pulsesInWindow(t) == 6u, "ventana de 1 h lleva 6 pulsos");
        // 7º intento: umbral e histéresis cumplidos, pero el tope lo frena.
        CHECK(w.tick(t, Beacon::NoEffect, frames, true, false) ==
                  ReengageAction::kNone,
              "backoff: 7o intento bloqueado");
        CHECK(w.pulsesTotal == 6u, "backoff: siguen 6 pulsos");
        // Al expirar el primer pulso de la ventana (inicio 15000 + 1 h),
        // la ventana baja a 5 y el pulso vuelve a permitirse.
        const uint64_t reopenMs = 15000u + 3600000u;
        CHECK(w.tick(reopenMs, Beacon::NoEffect, frames, true, false) ==
                  ReengageAction::kStartPulse,
              "backoff: al expirar la ventana de 1 h -> pulso permitido");
        CHECK(w.pulsesTotal == 7u, "backoff: 7o pulso tras expirar la ventana");
    }

    // 14. Nombres de estado para telemetría.
    {
        CHECK(std::string(reengageStateName(ReengageState::kIdle)) == "idle",
              "stateName idle");
        CHECK(std::string(reengageStateName(ReengageState::kArming)) == "arming",
              "stateName arming");
        CHECK(std::string(reengageStateName(ReengageState::kPulsing)) == "pulsing",
              "stateName pulsing");
    }

    if (failures != 0) {
        std::printf("FAILURES: %d\n", failures);
        return 1;
    }
    std::printf("test_daemon_reengage_watchdog: ALL OK\n");
    return 0;
}
