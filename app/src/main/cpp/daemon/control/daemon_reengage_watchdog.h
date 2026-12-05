// daemon_reengage_watchdog.h — Vigilante de re-enganche del efecto (528, ítem 2).
//
// EL DEFECTO (REPORTE 527, 2026-12-05 03:51–04:03 CST, en vivo): el daemon
// publicaba ORBE 1.15 / HOLOS 1.20 pero el DSP estaba parado en ráfagas:
// beacon NoEffect (effect_state 0, consumer null), dsp_frames y
// dsp_applied_generation congelados, STATUS "no_clock". El re-arme
// NO_EFFECT (omega_effect_no_effect.h) solo corre DENTRO de omega_process()
// y solo tras 48000 frames; si AudioFlinger deja de llamar a process() del
// todo, ningún código del efecto puede re-armarse. Ningún ajuste de
// kNoEffectRearmFrames arregla ese caso: con 0 llamadas, 0 frames.
//
// EL ÚNICO ACTUADOR daemon→efecto que existe es el snapshot SHM. El pulso
// de bypass (SET_BYPASS por socket, hecho a mano en el REPORTE 527 ~04:00)
// SÍ convoca process() en passthrough: frames +245760 en 5 s con bypass 1.
// En passthrough omega_process() evalúa noEffectShouldEnable() en su
// entrada, así que el pulso alimenta disabledFrames hasta 48000 y limpia
// explicitlyDisabled; al volver a bypass 0 el efecto ya está enabled=true.
//
// ESTE ARCHIVO es la máquina de estados PURA del vigilante (sin I/O, sin
// locks, sin alloc): el bucle principal del daemon la alimenta con el
// beacon que ya lee en cada publicación (~1/s) y aplica sus acciones al
// snapshot ANTES de publicar. Testeable en host como classifyEffectBeacon;
// el cableado (bucle → snapshot → efecto) solo se verifica en el teléfono.
//
// PROHIBIDO aquí (ver MAPA-CODIGO §2.6 "Qué NO hacer"):
//   - Bajar kNoEffectRearmFrames (no arregla el caso sin process()).
//   - Acción ENABLE/REENGAGE/SET_REENGAGE por socket: el daemon no tiene
//     handle sobre el efecto; una respuesta ok:true sería mentira. El
//     vigilante es INTERNO del bucle; por socket solo hay lectura
//     (GET_REENGAGE_STATUS).
//   - Tocar omega_effect.cpp ni command_server.cpp (código muerto).
//
// UMBRALES (decisión 528, ítem 2):
//   - 15 s sostenido, NO 2 s: el clasificador del beacon ya usa una ventana
//     de 2 s (readEffectBeacon idleMs=2000). Una pausa normal, un cambio de
//     pista o una reconfiguración del HAL dejan el beacon en NoEffect unos
//     segundos sin que nada esté roto; pulsar a los 2 s convertiría cada
//     cambio de canción en un micro-corte audible de passthrough. 15 s está
//     muy por encima de cualquier transitorio normal y muy por debajo de las
//     paradas observadas en vivo (minutos, REPORTE 527). El coste de esperar
//     15 s es 15 s sin IVANNA; el coste de pulsar pronto es cortar la música
//     que sí sonaba.
//   - Histéresis 5 min: tras un pulso, no volver a pulsar hasta pasados
//     5 min aunque la parada siga. Sin ella, una instancia que AudioFlinger
//     abandona cada pocos minutos entraría en bucle pulso→ráfaga→parada→
//     pulso, con un corte audible en cada ciclo. 5 min es el mismo orden de
//     magnitud que la ráfaga de proceso observada tras un reinicio de app
//     (~5 min, REPORTE 527 §3): si el efecto no sostiene más que eso, el
//     problema es del HAL y la vía es la re-creación desde la app (Opción 2),
//     no más pulsos.
//   - Backoff 6 pulsos/hora: tope duro. Al llegar, el vigilante deja de
//     pulsar y lo deja visible en telemetría (backoff=true) en vez de
//     insistir en silencio. 6/hora con histéresis de 5 min es el máximo
//     alcanzable sin backoff (12/hora); el tope corta el bucle por la mitad
//     y deja constancia de que el HAL no sostiene la instancia.
//   - Timeout de pulso ~3 s (fail-closed): el pulso termina en cuanto el
//     beacon confirma frames avanzando >= kNoEffectRearmFrames (48000: el
//     re-arme ya se completó dentro del efecto) o el beacon vuelve a
//     Processing; y como máximo a los ~3 s aunque el beacon no confirme.
//     NUNCA se deja bypass=1 pegado: eso dejaría a Esse sin IVANNA hasta
//     reiniciar el daemon. El tick del bucle corre ~1/s, así que el peor
//     caso real es ~3–4 s; durante el pulso el bloque de publicación corre
//     en cada iteración (~20 Hz), así que lo normal es ~1–2 s.
//   - Confirmación por FRAMES, no por estado: Processing exige un bloque en
//     los últimos 2 s y puede tardar un tick en aparecer; los frames son
//     monótonos y 48000 frames en passthrough equivalen exactamente al
//     re-arme del efecto (kNoEffectRearmFrames).
//   - Solo con SESIÓN VIVA (sessionId > 0): sin sesión no hay nada que
//     re-enganchar y el pulso sería ruido. Sin beacon (Unavailable) no se
//     cuenta ni se pulsa: no hay instancia que re-enganchar.
//   - Con bypass del USUARIO ya en 1 no se pulsa: el efecto ya está en el
//     estado que el pulso crearía; pulsar no añadiría nada.
#pragma once

#include <cstdint>

#include "include/omega_effect_beacon.h"
#include "include/omega_effect_no_effect.h"

namespace ivanna::daemon {

// 528, ítem 2 — umbrales del vigilante (ver el comentario de cabecera).
inline constexpr uint64_t kReengageNoEffectThresholdMs = 15000u;  // 15 s sostenido
inline constexpr uint64_t kReengageHysteresisMs = 300000u;        // 5 min entre pulsos
inline constexpr uint64_t kReengagePulseTimeoutMs = 3000u;        // fail-closed
inline constexpr uint64_t kReengagePulseFrames = kNoEffectRearmFrames;  // 48000
inline constexpr uint32_t kReengageMaxPulsesPerHour = 6u;
inline constexpr uint64_t kReengageBackoffWindowMs = 3600000u;  // 1 h

// Estado observable del vigilante (el entero que se espeja en
// CommandPlaneState::reengageState para GET_STATUS / GET_TELEMETRY /
// GET_REENGAGE_STATUS; el nombre va en reengageStateName()).
enum class ReengageState : int {
    kIdle = 0,     // efecto procesando, sin sesión, o sin beacon
    kArming = 1,   // parado sostenido, contando hacia el umbral (o en backoff/histéresis)
    kPulsing = 2,  // bypass=1 publicado, esperando confirmación o timeout
};

inline const char* reengageStateName(ReengageState s) noexcept {
    switch (s) {
        case ReengageState::kIdle: return "idle";
        case ReengageState::kArming: return "arming";
        case ReengageState::kPulsing: return "pulsing";
    }
    return "unknown";
}

// Acción que el bucle debe aplicar al snapshot ANTES de publicar.
// kStartPulse: publicar masterBypass=1. kEndPulse: restaurar el bypass
// DESEADO por la app/usuario (0 si nunca pidió bypass). kNone: no tocar
// el bypass (el pulso activo, si lo hay, se mantiene).
enum class ReengageAction {
    kNone,
    kStartPulse,
    kEndPulse,
};

// Máquina de estados pura del vigilante. Una instancia vive en el bucle
// principal del daemon (ivanna_daemon.cpp) y se alimenta con el beacon que
// el bucle ya lee; NO lee ficheros ni toca el snapshot: devuelve acciones.
struct ReengageWatchdog {
    // --- estado (todo en ms CLOCK_MONOTONIC, como el bucle) ---
    ReengageState state = ReengageState::kIdle;
    uint64_t noEffectSinceMs = 0;   // inicio de la parada continua actual
    // noEffectSinceMs==0 es un instante válido (reloj falso en tests, o
    // daemon arrancado en el ms 0 teórico): el "no hay parada" lo marca
    // este bool, no el valor 0 del contador.
    bool noEffectActive = false;
    uint64_t pulseStartMs = 0;      // inicio del pulso activo (0 = no hay)
    uint64_t pulseStartFrames = 0;  // beacon frames al iniciar el pulso
    uint64_t lastPulseEndMs = 0;    // fin del último pulso (0 = nunca)
    bool hasPulsed = false;
    uint64_t pulsesTotal = 0;       // pulsos en la vida del daemon
    uint64_t lastPulseStartMs = 0;  // inicio del último pulso (0 = nunca)
    // Ventana de backoff: inicios de pulso dentro de la última hora.
    // Como el tope es 6, el anillo cabe en 6 entradas (FIFO por inserción).
    uint64_t pulseStartsInWindow[kReengageMaxPulsesPerHour] = {};
    uint32_t pulseStartsCount = 0;

    bool isPulsing() const noexcept { return state == ReengageState::kPulsing; }

    // Pulsos dentro de la ventana de 1 h (poda los expirados). El bucle lo
    // espeja a CommandPlaneState para GET_REENGAGE_STATUS.
    uint32_t pulsesInWindow(uint64_t nowMs) noexcept {
        pruneWindow(nowMs);
        return pulseStartsCount;
    }

    bool backoffActive(uint64_t nowMs) noexcept {
        return pulsesInWindow(nowMs) >= kReengageMaxPulsesPerHour;
    }

    // ms continuos con beacon != Processing (0 si procesa o no hay parada).
    // Durante el pulso sigue contando desde que empezó la parada.
    uint64_t noEffectMs(uint64_t nowMs) const noexcept {
        if (!noEffectActive || nowMs < noEffectSinceMs) return 0;
        return nowMs - noEffectSinceMs;
    }

    // Un tick por lectura del beacon. nowMs = CLOCK_MONOTONIC en ms.
    // beaconFrames = frames del beacon (0 si no hay beacon).
    // sessionAlive = sesión descubierta viva (sessionId > 0).
    // userBypass = la app/usuario pidió bypass=1 (desiredPerceptual).
    ReengageAction tick(uint64_t nowMs, ivanna::EffectBeaconState beacon,
                        uint64_t beaconFrames, bool sessionAlive,
                        bool userBypass) noexcept {
        if (state == ReengageState::kPulsing) {
            // Fin del pulso por: éxito (Processing, o frames avanzando
            // >= re-arme), timeout fail-closed, o pérdida de sesión.
            // La pérdida de sesión también cierra el pulso: sin sesión no
            // hay nada que re-enganchar y bypass=1 no debe sobrevivirla.
            const bool framesAdvanced =
                beaconFrames >= pulseStartFrames &&
                (beaconFrames - pulseStartFrames) >= kReengagePulseFrames;
            const bool timeout = nowMs >= pulseStartMs &&
                (nowMs - pulseStartMs) >= kReengagePulseTimeoutMs;
            if (!sessionAlive || beacon == ivanna::EffectBeaconState::Processing ||
                framesAdvanced || timeout) {
                endPulse(nowMs, beacon);
                if (!sessionAlive) {
                    // Sin sesión no hay nada que vigilar: a Idle directo
                    // (sin esto, endPulse dejaría Arming y el siguiente
                    // tick lo resetearía igual; Idle inmediato es honesto).
                    state = ReengageState::kIdle;
                    noEffectSinceMs = 0;
                    noEffectActive = false;
                }
                return ReengageAction::kEndPulse;
            }
            return ReengageAction::kNone;  // seguir en bypass=1
        }

        // No pulsando: solo cuenta una parada VISTA (beacon presente y no
        // Processing) con sesión viva. Processing, Unavailable o sin sesión
        // resetean el contador: no hay evidencia de parada que sostener.
        if (!sessionAlive || beacon == ivanna::EffectBeaconState::Processing ||
            beacon == ivanna::EffectBeaconState::Unavailable) {
            state = ReengageState::kIdle;
            noEffectSinceMs = 0;
            noEffectActive = false;
            return ReengageAction::kNone;
        }
        // beacon NoEffect o EnabledIdle con sesión viva: parada.
        if (state == ReengageState::kIdle) {
            state = ReengageState::kArming;
            noEffectSinceMs = nowMs;
            noEffectActive = true;
            return ReengageAction::kNone;
        }
        // Arming: solo pulsar si (a) el usuario no tiene bypass=1 ya,
        // (b) la parada lleva >= 15 s, (c) pasaron >= 5 min desde el
        // último pulso, (d) no se llegó al tope de 6 pulsos/hora.
        if (userBypass) return ReengageAction::kNone;
        if (nowMs < noEffectSinceMs ||
            (nowMs - noEffectSinceMs) < kReengageNoEffectThresholdMs) {
            return ReengageAction::kNone;
        }
        if (hasPulsed && nowMs >= lastPulseEndMs &&
            (nowMs - lastPulseEndMs) < kReengageHysteresisMs) {
            return ReengageAction::kNone;
        }
        if (backoffActive(nowMs)) return ReengageAction::kNone;
        state = ReengageState::kPulsing;
        pulseStartMs = nowMs;
        pulseStartFrames = beaconFrames;
        lastPulseStartMs = nowMs;
        hasPulsed = true;
        ++pulsesTotal;
        recordPulseStart(nowMs);
        return ReengageAction::kStartPulse;
    }

   private:
    void endPulse(uint64_t nowMs, ivanna::EffectBeaconState beacon) noexcept {
        lastPulseEndMs = nowMs;
        pulseStartMs = 0;
        pulseStartFrames = 0;
        if (beacon == ivanna::EffectBeaconState::Processing) {
            state = ReengageState::kIdle;
            noEffectSinceMs = 0;
            noEffectActive = false;
        } else {
            // Sigue parado (timeout o frames sin llegar): volver a contar
            // desde ahora; la histéresis de 5 min bloquea el re-pulso
            // aunque el umbral de 15 s se cumpla antes.
            state = ReengageState::kArming;
            noEffectSinceMs = nowMs;
            noEffectActive = true;
        }
    }

    void pruneWindow(uint64_t nowMs) noexcept {
        uint32_t kept = 0;
        for (uint32_t i = 0; i < pulseStartsCount; ++i) {
            const uint64_t t = pulseStartsInWindow[i];
            const bool fresh = nowMs >= t &&
                (nowMs - t) < kReengageBackoffWindowMs;
            if (fresh) pulseStartsInWindow[kept++] = t;
        }
        pulseStartsCount = kept;
    }

    void recordPulseStart(uint64_t nowMs) noexcept {
        pruneWindow(nowMs);
        if (pulseStartsCount < kReengageMaxPulsesPerHour) {
            pulseStartsInWindow[pulseStartsCount++] = nowMs;
        }
        // Si la ventana está llena no se registra: backoffActive() ya es
        // true y el tick no dispara el pulso, así que este camino no se
        // alcanza con la ventana llena.
    }
};

}  // namespace ivanna::daemon
