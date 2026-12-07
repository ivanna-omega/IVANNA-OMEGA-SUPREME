// test_asrc_revival.cpp — Bug #4 (release 513): puerta de salida de
// BYPASS 0033 con reloj válido (Ruta A).
// ----------------------------------------------------------------------------
// Diagnóstico que fija (verificado en código 98b2213):
//   - El bypass lo impone `RouteAAsrc.asrcEnabled=false` (Kotlin, default;
//     decisión de Esse 2026-11-16). Nada lo ponía nunca en true y
//     `RouteAAsrc::reset()` preserva la decisión (no toca `enabled_`):
//     no existía ningún camino "reloj válido → salir de bypass".
//   - `decideAsrcRevival()` (dsp/asrc_revival.hpp) es ese camino como
//     decisión pura: MAY-REVIVE solo con reloj válido + deriva DENTRO del
//     riel ±500 ppm + buffer con hueco. Los números de la 459 que motivó
//     el bypass quedan fijados como casos: demanda −635 ppm (fuera del
//     riel) y pll_occ 96694 > cap 92256 (sobrelleno).
//
// Qué fija:
//   1. Reloj válido + deriva en riel + hueco → MAY-REVIVE.
//   2. Límite del riel: ±500 revive; ±501 no (el riel es el del
//      AsrcClockController: se comprueba que ambos valen lo mismo).
//   3. La demanda 459 (−635 ppm) sigue en bypass (fuera del riel).
//   4. Buffer sobrelleno (96694 > 92256) sigue en bypass; occupancy ==
//      capacity también es sobrelleno (sin hueco).
//   5. Sin reloj válido / deriva NaN o infinita → kClockInvalid.
//   6. Capacidad 0 → kBufferOverfull (nunca revive con capacidad
//      desconocida).
//   7. Los 4 motivos tienen nombre estable, no vacío y distinto.
//   8. `reset()` preserva la decisión: no fuerza bypass ni reactiva.
// ----------------------------------------------------------------------------
#include <cmath>
#include <cstdint>
#include <limits>

#include <gtest/gtest.h>

#include "../dsp/asrc_clock_controller.hpp"
#include "../dsp/asrc_revival.hpp"
#include "../ivanna_route_a_asrc.h"

namespace {

using ivanna::dsp::AsrcRevivalDecision;
using ivanna::dsp::AsrcRevivalEvidence;
using ivanna::dsp::AsrcRevivalReason;
using ivanna::dsp::decideAsrcRevival;
using ivanna::dsp::asrcRevivalReasonName;
using ivanna::dsp::kAsrcRevivalMaxDriftPpm;

// Números reales de la telemetría 459 (ver test_route_a_asrc_bypass.cpp).
constexpr double kDemand459Ppm = -635.0;   // demanda, fuera del riel ±500
constexpr uint64_t kOcc459 = 96694;        // pll_occ sobrelleno
constexpr uint64_t kCap459 = 92256;        // capacidad del buffer
constexpr double kRealDriftPpm = 58.055;   // deriva real medida v5, 2026-11-10

AsrcRevivalEvidence validEvidence() {
    AsrcRevivalEvidence ev;
    ev.clockValid = true;
    ev.driftPpm = kRealDriftPpm;
    ev.occupancyFrames = 1000;
    ev.capacityFrames = kCap459;
    return ev;
}

TEST(AsrcRevival, ValidClockInsideRailAndRoomRevives) {
    const AsrcRevivalDecision d = decideAsrcRevival(validEvidence());
    EXPECT_TRUE(d.mayRevive);
    EXPECT_EQ(d.reason, AsrcRevivalReason::kRevivalOk);
    EXPECT_STREQ(asrcRevivalReasonName(d.reason), "revival-ok");
}

TEST(AsrcRevival, RailBoundaryRevives) {
    AsrcRevivalEvidence ev = validEvidence();
    ev.driftPpm = 500.0;
    EXPECT_TRUE(decideAsrcRevival(ev).mayRevive);
    ev.driftPpm = -500.0;
    EXPECT_TRUE(decideAsrcRevival(ev).mayRevive);
    ev.driftPpm = 501.0;
    const AsrcRevivalDecision over = decideAsrcRevival(ev);
    EXPECT_FALSE(over.mayRevive);
    EXPECT_EQ(over.reason, AsrcRevivalReason::kDriftBeyondRail);
    ev.driftPpm = -501.0;
    EXPECT_EQ(decideAsrcRevival(ev).reason, AsrcRevivalReason::kDriftBeyondRail);
}

TEST(AsrcRevival, RailMatchesClockController) {
    // La puerta de revival y el controlador deben compartir el riel: si
    // el riel del controlador cambia, este test obliga a cambiar la puerta.
    EXPECT_DOUBLE_EQ(kAsrcRevivalMaxDriftPpm,
                     ivanna::dsp::AsrcClockController::Config{}.maxCorrectionPpm);
}

TEST(AsrcRevival, Demand459StaysBypassed) {
    AsrcRevivalEvidence ev = validEvidence();
    ev.driftPpm = kDemand459Ppm;
    ev.occupancyFrames = kOcc459;  // las dos guardas fallan; manda el riel
    const AsrcRevivalDecision d = decideAsrcRevival(ev);
    EXPECT_FALSE(d.mayRevive);
    EXPECT_EQ(d.reason, AsrcRevivalReason::kDriftBeyondRail);
}

TEST(AsrcRevival, BufferOverfullStaysBypassed) {
    AsrcRevivalEvidence ev = validEvidence();
    ev.occupancyFrames = kOcc459;
    ev.capacityFrames = kCap459;
    const AsrcRevivalDecision d = decideAsrcRevival(ev);
    EXPECT_FALSE(d.mayRevive);
    EXPECT_EQ(d.reason, AsrcRevivalReason::kBufferOverfull);
    // occupancy == capacity también es sobrelleno: no queda hueco.
    ev.occupancyFrames = kCap459;
    EXPECT_EQ(decideAsrcRevival(ev).reason, AsrcRevivalReason::kBufferOverfull);
}

TEST(AsrcRevival, InvalidClockStaysBypassed) {
    AsrcRevivalEvidence ev = validEvidence();
    ev.clockValid = false;
    EXPECT_EQ(decideAsrcRevival(ev).reason, AsrcRevivalReason::kClockInvalid);
    EXPECT_FALSE(decideAsrcRevival(ev).mayRevive);
    ev = validEvidence();
    ev.driftPpm = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(decideAsrcRevival(ev).reason, AsrcRevivalReason::kClockInvalid);
    ev.driftPpm = std::numeric_limits<double>::infinity();
    EXPECT_EQ(decideAsrcRevival(ev).reason, AsrcRevivalReason::kClockInvalid);
}

TEST(AsrcRevival, ZeroCapacityStaysBypassed) {
    AsrcRevivalEvidence ev = validEvidence();
    ev.capacityFrames = 0;
    ev.occupancyFrames = 0;
    const AsrcRevivalDecision d = decideAsrcRevival(ev);
    EXPECT_FALSE(d.mayRevive);
    EXPECT_EQ(d.reason, AsrcRevivalReason::kBufferOverfull);
}

TEST(AsrcRevival, ReasonNamesAreStableAndDistinct) {
    const char* names[] = {
        asrcRevivalReasonName(AsrcRevivalReason::kRevivalOk),
        asrcRevivalReasonName(AsrcRevivalReason::kClockInvalid),
        asrcRevivalReasonName(AsrcRevivalReason::kDriftBeyondRail),
        asrcRevivalReasonName(AsrcRevivalReason::kBufferOverfull),
    };
    for (const char* n : names) {
        ASSERT_NE(n, nullptr);
        EXPECT_NE(n[0], '\0');
    }
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j)
            EXPECT_STRNE(names[i], names[j]);
}

TEST(AsrcRevival, ResetPreservesEnabledDecision) {
    // El reset de bloque preserva la decisión de bypass/reactivación:
    // ni fuerza bypass ni reactiva solo. La decisión la toma la puerta.
    ivanna::routea::RouteAAsrc asrcOn;
    EXPECT_TRUE(asrcOn.enabled());
    asrcOn.reset();
    EXPECT_TRUE(asrcOn.enabled());
    ivanna::routea::RouteAAsrc asrcOff;
    asrcOff.setEnabled(false);
    EXPECT_FALSE(asrcOff.enabled());
    asrcOff.reset();
    EXPECT_FALSE(asrcOff.enabled());
}

// ── 531 (ASRC ACTIVO, orden de Esse 2026-12-06 22:59) ──────────────────
// Deriva medida +221 a +308 ppm (condición 5A cumplida): TODO el rango
// medido está dentro del riel ±500 ppm, así que la puerta revive en los
// tres puntos (extremos y mitad). La demanda 459 (−635 ppm) sigue fuera
// del riel (ver Demand459StaysBypassed): el bypass solo se retiró
// porque la deriva REAL bajó dentro del riel, no porque se quitara la
// guarda.
TEST(AsrcRevival, MeasuredDrift531RangeRevives) {
    for (const double driftPpm : {221.0, 265.0, 308.0}) {
        AsrcRevivalEvidence ev = validEvidence();
        ev.driftPpm = driftPpm;
        const AsrcRevivalDecision d = decideAsrcRevival(ev);
        EXPECT_TRUE(d.mayRevive) << "deriva medida 531: " << driftPpm << " ppm";
        EXPECT_EQ(d.reason, AsrcRevivalReason::kRevivalOk);
    }
    // Y el extremo negativo del mismo rango también revive.
    AsrcRevivalEvidence evNeg = validEvidence();
    evNeg.driftPpm = -308.0;
    EXPECT_TRUE(decideAsrcRevival(evNeg).mayRevive);
}

} // namespace
