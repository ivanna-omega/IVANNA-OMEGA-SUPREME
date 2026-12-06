// omega_local_telemetry_gate.h — Puerta de señal + sello de sesión del
// bus LOCAL de telemetría de Ruta B (v2.5.530, 2026-12-06).
//
// CAUSA RAÍZ MEDIDA EN VIVO (2026-12-06): dos instancias del efecto
// IVANNA Omega vivas en audioserver pelean por el mismo bus local
// (/data/adb/ivanna_omega/omega_effect_ctrl_local). La instancia
// huérfana (sesión 521, sin música) procesa silencio y publica ceros en
// CADA bloque; el último que escribe gana y los ceros tapan los niveles
// de la sesión viva (YouTube Music, sesión 545). El arreglo es que una
// instancia sin señal real NO publique.
//
//   - omega_local_telemetry_has_signal(): la puerta. Publicar SOLO si
//     rms > 1e-6f || peak > 1e-6f — el mismo umbral que ya usa el
//     publish de RawAudioMetrics en omega_effect.cpp y el puente JNI.
//     Cuando la música para, nadie publica: el bus se congela en los
//     últimos niveles vivos y el resolver los marca STALE a los 5 s
//     (comportamiento pedido; nunca fingir 0).
//   - omega_local_telemetry_prepare_publish(): estampa el sello de
//     sesión (reserved_v16 como int32_t telemetry_session_id, ABI v22)
//     y decide si se publica. Se llama en omega_publish_local_telemetry()
//     antes de CADA publicación, desde ctx->sessionId: el sello NO se
//     puede estampar al adoptar el snapshot (omega_preserve_effect_
//     telemetry no lo conserva y la adopción lo pondría en 0) ni en
//     omega_create_effect (pendingSnap nace en 0 hasta el primer
//     SET_PARAM).
//
// Puro y testeable en host (sin NDK, sin teléfono): omega_effect.cpp
// está BLOQUEADO para host (REPORT 0021), así que la decisión vive aquí
// y el test test_530_local_telemetry_gate.cpp fija el contrato sobre el
// bus REAL (writer/reader seqlock + CRC32 en /tmp) y verifica el
// cableado con un test estructural sobre omega_effect.cpp (precedente:
// test_omega_effect_creation_block).
#pragma once

#include <cstdint>

#include "omega_control_bus.h"

namespace ivanna {

// Umbral de señal real para publicar telemetría local. Idéntico al del
// publish de RawAudioMetrics (omega_effect.cpp) y al hasSignal del
// puente JNI (audioRouteBridgeLoop): por debajo, es silencio.
inline constexpr float kOmegaLocalTelemetrySignalThreshold = 1e-6f;

// ¿Este bloque trae señal real? Sin señal, la instancia NO publica y
// no pisa los valores vivos de la otra instancia.
inline bool omega_local_telemetry_has_signal(float rms, float peak) noexcept {
    return rms > kOmegaLocalTelemetrySignalThreshold ||
           peak > kOmegaLocalTelemetrySignalThreshold;
}

// Estampa el sello de sesión en `snap` y decide si se publica.
// Devuelve true solo si hay señal real (puerta). El sello se estampa
// SIEMPRE (también cuando no se publica): pendingSnap es de la
// instancia y el sello describe quién lo midió, no si se publicó.
// sessionId 0 = sin atribuir (efecto creado sin sesión, nunca en
// producción: AudioFlinger siempre pasa una sesión real).
inline bool omega_local_telemetry_prepare_publish(OmegaDspSnapshot& snap,
                                                  int32_t sessionId) noexcept {
    snap.reserved_v16 = static_cast<uint32_t>(sessionId);
    return omega_local_telemetry_has_signal(snap.raw_rms, snap.raw_peak);
}

}  // namespace ivanna
