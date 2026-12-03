// test_hcr_phase.cpp — PHA-6 V2, Ley V (LTF-OC, §2). FRENTE 5.
// Cubre T018 (CausalOrder) y T019 (PhaseTransport) del spec §12, más las
// propiedades de apoyo: fase desenvuelta, retardo de grupo, escena ambigua
// (estabilidad primero) y compatibilidad de planes para crossfade.
// Estilo: gtest, como el resto de test_*.cpp del árbol. El frente 12
// registra este binario en tests/CMakeLists.txt; aquí NO se toca CMake.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/hcr/CausalPhaseTransport.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"

using namespace portal::hcr;

namespace {

constexpr float kSr = 48000.0f;
constexpr float kPi = 3.14159265358979323846f;

TransportConfig n0Config() {
    // Controles del plan N0 activo (M2): phaseTransport 80 (§7.14),
    // causalOrder 90 (§7.15), tomados del struct compartido.
    const HcrControlsV2 c = HcrControlsV2::defaultsActive20();
    TransportConfig cfg{};
    cfg.sampleRateHz = kSr;
    cfg.phaseTransport = c.phaseTransport;
    cfg.causalOrder = c.causalOrder;
    return cfg;
}

CausalSignature geneziSignature() {
    // Directo 9.55 ms (3.27 m / 343 m/s, Genezi N1) + 3 early ordenadas.
    CausalSignature s{};
    s.tauDirectSec = 0.00955f;
    s.tauEarlySec = {0.01200f, 0.01550f, 0.02100f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    s.earlyCount = 3;
    s.deltaMinSec = kHcrDefaultDeltaMinSec;
    return s;
}

CausalSignature violatingSignature() {
    // Dos early ANTES del directo y una apenas después: viola el orden.
    CausalSignature s{};
    s.tauDirectSec = 0.00955f;
    s.tauEarlySec = {0.00500f, 0.00900f, 0.00970f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    s.earlyCount = 3;
    s.deltaMinSec = kHcrDefaultDeltaMinSec;
    return s;
}

}  // namespace

// ── T018: ninguna reflexión precede al directo por el renderer ──────────────

TEST(HcrPhaseT018, OrderViolationIsDetected) {
    CausalPhaseTransport t;
    t.configure(n0Config());
    const CausalSignature bad = violatingSignature();
    const float v = t.orderViolationSec(bad);
    // La peor early está 4.55 ms antes del directo (+ margen 0.95 ms).
    EXPECT_GT(v, 0.004f);
    EXPECT_FALSE(t.orderRespected(bad));
    EXPECT_TRUE(t.orderRespected(geneziSignature()));
    EXPECT_FLOAT_EQ(t.orderViolationSec(geneziSignature()), 0.0f);
}

TEST(HcrPhaseT018, EnforceOrderPushesEarlyAfterDirect) {
    CausalSignature bad = violatingSignature();
    const uint32_t fixed = CausalPhaseTransport::enforceOrder(bad, 90.0f);
    EXPECT_EQ(fixed, 3u);  // las 3 early estaban por debajo del mínimo
    CausalPhaseTransport t;
    t.configure(n0Config());
    EXPECT_TRUE(t.orderRespected(bad));
    const float margin = t.effectiveOrderMarginSec(kHcrDefaultDeltaMinSec);
    EXPECT_FLOAT_EQ(margin, 0.0005f + 0.0005f * 0.90f);  // 0.95 ms a 90
    for (uint32_t i = 0; i < bad.earlyCount; ++i)
        EXPECT_GE(bad.tauEarlySec[i], bad.tauDirectSec + margin);
}

TEST(HcrPhaseT018, SetTargetAutoEnforcesOrder) {
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset();
    ASSERT_TRUE(t.setTarget(violatingSignature()));
    EXPECT_FALSE(t.ambiguous());
    EXPECT_TRUE(t.orderRespected(t.target()));
    for (uint32_t i = 0; i < t.earlyCount(); ++i)
        EXPECT_GE(t.targetTauEarlySec(i), t.targetTauDirectSec() + 0.00095f);
}

TEST(HcrPhaseT018, NoEarlyPrecedesDirectDuringSlew) {
    // El transitorio de slew es donde un renderer ingenuo deja pasar una
    // early por delante del directo. Aquí se avanza por bloques y se exige
    // early ≥ directo en CADA paso, y margen completo al asentarse.
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    CausalSignature next = geneziSignature();
    next.tauDirectSec = 0.00400f;  // plan nuevo: directo mucho antes
    next.tauEarlySec = {0.00600f, 0.00900f, 0.01400f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    ASSERT_TRUE(t.requestPlan(next));
    float worstGap = 0.0f;
    for (int b = 0; b < 200; ++b) {
        t.advance(128);
        for (uint32_t i = 0; i < t.earlyCount(); ++i) {
            const float gap = t.currentTauEarlySec(i) - t.currentTauDirectSec();
            worstGap = std::min(worstGap, gap);
            EXPECT_GE(gap, -1e-9f) << "bloque " << b << " early " << i;
        }
    }
    EXPECT_GE(worstGap, -1e-9f);
    EXPECT_TRUE(t.orderRespected(t.target()));
    for (uint32_t i = 0; i < t.earlyCount(); ++i)
        EXPECT_GE(t.currentTauEarlySec(i),
                  t.currentTauDirectSec() + 0.00095f - 1e-6f);
}

TEST(HcrPhaseT018, CausalFirHasNoPreArrivalEnergy) {
    // Renderer simulado: IR construida con los retardos vigentes. La energía
    // antes del tap del directo debe ser EXACTAMENTE cero (T018 + T020).
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    t.advance(48000);  // asentar
    const int directTap =
        static_cast<int>(std::lround(t.currentDelaySamplesDirect()));
    ASSERT_GT(directTap, 0);
    std::vector<float> ir(4096, 0.0f);
    ir[static_cast<size_t>(directTap)] = 1.0f;
    for (uint32_t i = 0; i < t.earlyCount(); ++i) {
        const int tap = static_cast<int>(std::lround(t.currentDelaySamplesEarly(i)));
        EXPECT_GE(tap, directTap + 1) << "early " << i << " precede al directo";
        ASSERT_LT(static_cast<size_t>(tap), ir.size());
        ir[static_cast<size_t>(tap)] += 0.5f;
    }
    float preEnergy = 0.0f;
    for (int n = 0; n < directTap; ++n) preEnergy += ir[static_cast<size_t>(n)] * ir[static_cast<size_t>(n)];
    EXPECT_FLOAT_EQ(preEnergy, 0.0f);
}

TEST(HcrPhaseT018, OrderLossIsSmoothAndMonotone) {
    // J_order (softplus) penaliza sin discontinuidad: más violación ⇒ más
    // pérdida; con holgura amplia ⇒ pérdida ≈ 0.
    CausalSignature ok = geneziSignature();
    CausalSignature mild = violatingSignature();
    mild.tauEarlySec[0] = 0.00900f;  // solo 0.55 ms antes del directo
    mild.tauEarlySec[1] = 0.01200f;
    mild.tauEarlySec[2] = 0.01550f;
    const float lossOk = CausalPhaseTransport::orderLoss(ok, 90.0f);
    const float lossMild = CausalPhaseTransport::orderLoss(mild, 90.0f);
    const float lossBad = CausalPhaseTransport::orderLoss(violatingSignature(), 90.0f);
    // Escena ordenada: solo el residuo del softplus de la early más cercana
    // (hueco 1.5 ms ⇒ softplus(−1.5) ≈ 0.20); el resto es ≈ 0.
    EXPECT_LT(lossOk, 0.25f);
    EXPECT_GT(lossMild, lossOk);
    EXPECT_GT(lossBad, lossMild);
    EXPECT_TRUE(std::isfinite(lossBad));
}

// ── T019: cambio de plan sin salto de fase audible ni zipper ─────────────────

TEST(HcrPhaseT019, PhaseAccumulatorSurvivesPlanChange) {
    // Fase que cruza π varias veces (pasos de 0.3 rad). A mitad se cambia
    // de plan: la fase desenvuelta debe continuar EXACTA, sin reinicio.
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    constexpr int kSteps = 200;
    constexpr float kStep = 0.3f;
    float wrapped = 0.0f;
    float unwrapped = 0.0f;
    for (int n = 0; n < kSteps; ++n) {
        wrapped += kStep;
        if (wrapped > kPi) wrapped -= 2.0f * kPi;
        unwrapped = t.unwrapPhase(0, wrapped);
        if (n == 99) {
            CausalSignature next = geneziSignature();
            next.tauDirectSec = 0.00800f;
            next.tauEarlySec = {0.01100f, 0.01400f, 0.01900f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
            ASSERT_TRUE(t.requestPlan(next));
            t.advance(128);
        }
    }
    // Fase total esperada: 200 pasos × 0.3 rad = 60 rad (sin módulo).
    // Tolerancia 1e-3: el error float acumulado en 200 pasos envueltos es
    // ~1e-4 y no es un salto de fase, es precisión float.
    EXPECT_NEAR(unwrapped, 60.0f, 1e-3f);
    EXPECT_NEAR(t.phase(0), 60.0f, 1e-3f);
}

TEST(HcrPhaseT019, NoPhaseJumpAcrossWrapBoundary) {
    // El caso que rompe la interpolación ingenua: 3.0 → −3.0 envuelto es un
    // paso de +0.283 rad, NO de −6.0 rad.
    EXPECT_NEAR(CausalPhaseTransport::wrappedDelta(-3.0f, 3.0f), 0.28318531f, 1e-6f);
    EXPECT_NEAR(CausalPhaseTransport::wrappedDelta(3.0f, -3.0f), -0.28318531f, 1e-6f);
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset();
    EXPECT_NEAR(t.unwrapPhase(0, 3.0f), 3.0f, 1e-6f);
    // Fase desenvuelta interpolada entre 3.0 y 3.283… (el −3.0 desenvuelto).
    const float cont = t.unwrapPhase(0, -3.0f);
    EXPECT_NEAR(cont, 3.28318531f, 1e-6f);
    EXPECT_NEAR(CausalPhaseTransport::interpolateUnwrapped(3.0f, cont, 0.5f),
                3.14159265f, 1e-6f);
}

TEST(HcrPhaseT019, SlewAndAccelLimitsRespectedPerSample) {
    // Salto de retardo de 9 ms con S_τ efectivo 1.2 ms/s y A_τ 10 ms/s²:
    // |Δτ| por muestra ≤ S·dt y |Δv| por muestra ≤ A·dt, sin excepción.
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    CausalSignature far = geneziSignature();
    far.tauDirectSec = 0.01855f;  // +9 ms
    far.tauEarlySec = {0.02100f, 0.02450f, 0.03000f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    ASSERT_TRUE(t.setTarget(far));
    const float slew = t.effectiveSlewSecPerSec();  // 0.0012 s/s a 80
    EXPECT_NEAR(slew, 0.0012f, 1e-7f);
    const float dt = 1.0f / kSr;
    float prevTau = t.currentTauDirectSec();
    float prevVel = t.directDelayVelocity();
    float maxStep = 0.0f;
    float maxDv = 0.0f;
    for (int n = 0; n < 48000 * 8; ++n) {  // 8 s: el salto necesita 7.5 s
        t.advance(1);
        const float tau = t.currentTauDirectSec();
        const float vel = t.directDelayVelocity();
        maxStep = std::max(maxStep, std::fabs(tau - prevTau));
        maxDv = std::max(maxDv, std::fabs(vel - prevVel));
        prevTau = tau;
        prevVel = vel;
    }
    EXPECT_LE(maxStep, slew * dt + 5e-9f);  // +2 ULP float del getter (2.2e-9 c/u)
    // A·dt por muestra en rampa/aceleración/frenado, más un cuanto extra
    // (2·A·dt) por el redondeo discreto de la llegada exacta al objetivo.
    EXPECT_LE(maxDv, 2.0f * 0.010f * dt + 1e-9f);
    EXPECT_NEAR(t.currentTauDirectSec(), 0.01855f, 1e-6f);
    EXPECT_NEAR(t.directDelayVelocity(), 0.0f, 1e-9f);  // asentado, sin rebote
}

TEST(HcrPhaseT019, CrossfadeIsMonotoneAndCompletes) {
    // Crossfade compatible 0 → 1 sin saltos (anti-zipper): pasos de
    // 1/total por muestra, monótono, completo a los 192 samples (4 ms).
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    EXPECT_EQ(t.crossfadeSamplesTotal(), 192u);
    CausalSignature next = geneziSignature();
    next.tauDirectSec = 0.00800f;
    next.tauEarlySec = {0.01100f, 0.01400f, 0.01900f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    ASSERT_TRUE(t.requestPlan(next));
    EXPECT_FLOAT_EQ(t.crossfade(), 0.0f);
    EXPECT_TRUE(t.planChangeInProgress());
    float prev = 0.0f;
    for (uint32_t n = 0; n < 192; ++n) {
        t.advance(1);
        EXPECT_GE(t.crossfade(), prev);
        EXPECT_LE(t.crossfade() - prev, 1.0f / 192.0f + 1e-6f);
        prev = t.crossfade();
    }
    EXPECT_FLOAT_EQ(t.crossfade(), 1.0f);
    EXPECT_FALSE(t.planChangeInProgress());
}

TEST(HcrPhaseT019, IncompatiblePlanIsRejectedWithoutPhaseReset) {
    // Estructura distinta (2 early en vez de 3): no hay crossfade
    // compatible; el plan vigente y la fase quedan intactos.
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    EXPECT_NEAR(t.unwrapPhase(0, 1.0f), 1.0f, 1e-6f);
    CausalSignature other = geneziSignature();
    other.earlyCount = 2;
    other.tauEarlySec = {0.01200f, 0.01550f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    EXPECT_FALSE(t.requestPlan(other));
    EXPECT_FLOAT_EQ(t.targetTauDirectSec(), geneziSignature().tauDirectSec);
    EXPECT_EQ(t.earlyCount(), 3u);
    EXPECT_NEAR(t.phase(0), 1.0f, 1e-6f);
    EXPECT_FLOAT_EQ(t.crossfade(), 1.0f);
}

TEST(HcrPhaseT019, AmbiguousSceneHoldsOriginalSignal) {
    // Firma ambigua (NaN): se rechaza, ambiguous() = true, objetivo y fase
    // intactos — estabilidad primero, se conserva la señal original.
    CausalPhaseTransport t;
    t.configure(n0Config());
    t.reset(geneziSignature());
    EXPECT_NEAR(t.unwrapPhase(0, 0.5f), 0.5f, 1e-6f);
    CausalSignature nan = geneziSignature();
    nan.tauDirectSec = std::nanf("");
    EXPECT_FALSE(t.setTarget(nan));
    EXPECT_TRUE(t.ambiguous());
    EXPECT_FLOAT_EQ(t.targetTauDirectSec(), geneziSignature().tauDirectSec);
    EXPECT_NEAR(t.phase(0), 0.5f, 1e-6f);
    // Una firma válida limpia el flag y vuelve a operar.
    ASSERT_TRUE(t.setTarget(geneziSignature()));
    EXPECT_FALSE(t.ambiguous());
    CausalSignature neg = geneziSignature();
    neg.tauEarlySec[0] = -0.001f;
    EXPECT_FALSE(t.requestPlan(neg));
    EXPECT_TRUE(t.ambiguous());
}

// ── Apoyo: retardo de grupo y pérdidas de fase ───────────────────────────────

TEST(HcrPhaseSupport, GroupDelayFromLinearPhase) {
    // φ(ω) = −τ·ω con τ = 2 ms ⇒ τ_group = 2 ms en todo el rango.
    const float tau = 0.002f;
    const float w1 = 2.0f * kPi * 1000.0f;
    const float w2 = 2.0f * kPi * 2000.0f;
    const float gd = CausalPhaseTransport::groupDelayFromUnwrapped(-tau * w1, -tau * w2, w1, w2);
    EXPECT_NEAR(gd, tau, 1e-7f);
    EXPECT_FLOAT_EQ(CausalPhaseTransport::groupDelayFromUnwrapped(1.0f, 2.0f, 100.0f, 100.0f),
                    0.0f);  // Δω = 0, sin división por cero
}

TEST(HcrPhaseSupport, PhaseAndDelayLosses) {
    EXPECT_FLOAT_EQ(CausalPhaseTransport::phaseLoss(0.10f, 0.10f, 2.0f), 0.0f);
    EXPECT_NEAR(CausalPhaseTransport::phaseLoss(0.15f, 0.10f, 2.0f), 0.10f, 1e-7f);
    EXPECT_NEAR(CausalPhaseTransport::delayLoss(0.002f, 0.001f, 3.0f), 0.003f, 1e-7f);
    EXPECT_FLOAT_EQ(CausalPhaseTransport::phaseLoss(std::nanf(""), 0.1f, 1.0f), 0.0f);
}

TEST(HcrPhaseSupport, ControlsClampAndEffectiveSlew) {
    CausalPhaseTransport t;
    TransportConfig cfg{};
    cfg.sampleRateHz = kSr;
    cfg.phaseTransport = 100.0f;  // máximo control 14: slew = base
    cfg.causalOrder = 100.0f;
    t.configure(cfg);
    EXPECT_NEAR(t.effectiveSlewSecPerSec(), 0.001f, 1e-7f);
    EXPECT_NEAR(t.effectiveOrderMarginSec(0.0005f), 0.001f, 1e-7f);
    EXPECT_EQ(t.crossfadeSamplesTotal(), 240u);  // 5 ms a 48 kHz
    cfg.phaseTransport = 0.0f;  // mínimo: doble slew, crossfade 0
    t.configure(cfg);
    EXPECT_NEAR(t.effectiveSlewSecPerSec(), 0.002f, 1e-7f);
    EXPECT_EQ(t.crossfadeSamplesTotal(), 0u);
    cfg.phaseTransport = 500.0f;  // fuera de rango: se recorta a 100
    t.configure(cfg);
    EXPECT_NEAR(t.config().phaseTransport, 100.0f, 1e-6f);
}
