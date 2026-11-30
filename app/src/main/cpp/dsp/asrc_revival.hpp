// asrc_revival.hpp — Puerta de salida de BYPASS 0033 con reloj válido
// (Bug #4, release 513; ALBA #14).
//
// PROBLEMA (verificado en código 98b2213): el ASRC de Ruta A está en
// BYPASS 0033 por decisión de Esse (2026-11-16) y el flag que lo impone
// (`RouteAAsrc.asrcEnabled`, Kotlin, default false) NUNCA se re-evalúa:
// nada lo pone en true, y `RouteAAsrc::reset()` preserva la decisión (no
// toca `enabled_`). El controlador (`AsrcClockController`) SÍ saldría de
// BYPASS con reloj válido — no está latchado — pero nadie le pregunta.
// No existía ninguna función que decidiera "reloj válido → salir".
//
// QUÉ HACE ESTE ARCHIVO: la decisión pura, testeable en host, sin tocar
// el camino de audio. `decideAsrcRevival()` devuelve MAY-REVIVE solo si
// SE CUMPLEN LAS TRES a la vez:
//   1. Reloj válido (`clockValid`, medido por el llamador: el servo PLL
//      enganchado con muestras correladas, no una suposición).
//   2. Deriva DENTRO del riel de corrección ±500 ppm
//      (`kAsrcRevivalMaxDriftPpm`, espejo de
//      `AsrcClockController::Config::maxCorrectionPpm`): la telemetría 459
//      que motivó el bypass pedía −635 ppm, es decir, deriva medible pero
//      FUERA del riel. Un reloj "válido" para revivir debe estar dentro
//      del riel, no solo dentro del reject de ±2000 ppm del controlador.
//   3. Buffer con hueco (`occupancyFrames < capacityFrames`): en la 459
//      el BridgePlayer estaba sobrelleno (pll_occ 96694 > cap 92256).
//      `occupancy == capacity` también es sobrelleno (sin hueco).
// Si alguna falla, el veredicto es STAY-BYPASSED con UN motivo estable
// (`AsrcRevivalReason`): nunca mudo, nunca ambiguo.
//
// QUÉ NO HACE: no cambia ningún default audible. El flag Kotlin sigue en
// false hasta que alguien llame explícitamente a
// `RouteAAsrc.tryReviveIfClockValid()` (espejo de esta decisión en
// Kotlin), y esa llamada NO existe hoy en BridgePlayer: la reactivación
// exige decisión explícita de Esse + ABX. Este archivo es la puerta, no
// la apertura. `reset()` sigue preservando la decisión (ver
// test_asrc_revival.cpp: ResetPreservesEnabled).
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ivanna::dsp {

// Riel de corrección del PLL de Ruta A (±500 ppm). Espejo de
// AsrcClockController::Config::maxCorrectionPpm: si el riel cambia, debe
// cambiar aquí también (el test test_asrc_revival.cpp fija el valor).
inline constexpr double kAsrcRevivalMaxDriftPpm = 500.0;

// Evidencia que el llamador mide en vivo (nada se inventa aquí).
struct AsrcRevivalEvidence {
    bool clockValid = false;       // servo PLL enganchado, muestras válidas
    double driftPpm = 0.0;         // deriva medida del reloj (ppm)
    uint64_t occupancyFrames = 0;  // ocupación actual del buffer (frames)
    uint64_t capacityFrames = 0;   // capacidad del buffer (frames)
};

// Motivo estable de la decisión: exactamente uno por evidencia
// (totalidad + exclusión mutua, verificado en Z3: bug4_z3_check.py).
enum class AsrcRevivalReason {
    kRevivalOk,          // reloj válido, deriva en riel, buffer con hueco
    kClockInvalid,       // sin reloj válido (o deriva no finita)
    kDriftBeyondRail,    // |deriva| > 500 ppm: fuera del riel de corrección
    kBufferOverfull,     // occupancy >= capacity (o capacidad 0)
};

inline const char* asrcRevivalReasonName(AsrcRevivalReason r) noexcept {
    switch (r) {
        case AsrcRevivalReason::kRevivalOk: return "revival-ok";
        case AsrcRevivalReason::kClockInvalid: return "clock-invalid";
        case AsrcRevivalReason::kDriftBeyondRail: return "drift-beyond-correction-rail";
        case AsrcRevivalReason::kBufferOverfull: return "buffer-overfull";
    }
    return "unknown";
}

struct AsrcRevivalDecision {
    bool mayRevive = false;
    AsrcRevivalReason reason = AsrcRevivalReason::kClockInvalid;
};

// Decisión pura: sin estado, sin I/O, sin allocs. El orden de las guardas
// es el orden de diagnóstico (reloj → riel → buffer).
inline AsrcRevivalDecision decideAsrcRevival(
        const AsrcRevivalEvidence& ev) noexcept {
    AsrcRevivalDecision out{};
    if (!ev.clockValid || !std::isfinite(ev.driftPpm)) {
        out.reason = AsrcRevivalReason::kClockInvalid;
        return out;
    }
    if (std::fabs(ev.driftPpm) > kAsrcRevivalMaxDriftPpm) {
        out.reason = AsrcRevivalReason::kDriftBeyondRail;
        return out;
    }
    if (ev.capacityFrames == 0 || ev.occupancyFrames >= ev.capacityFrames) {
        out.reason = AsrcRevivalReason::kBufferOverfull;
        return out;
    }
    out.mayRevive = true;
    out.reason = AsrcRevivalReason::kRevivalOk;
    return out;
}

} // namespace ivanna::dsp
