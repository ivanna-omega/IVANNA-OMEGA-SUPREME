// test_hcr_bifurcation.cpp — PHA-6 V2, Ley VI (LBPRF), PASO 7 (§17).
// Tests T034–T035, PARTE HOST. La parte perceptual con oyentes (ABX con
// niveles igualados, fatiga/claridad) queda PENDIENTE del ABX de Esse:
// estos tests verifican la dinámica, la histéresis y las guardas, no el
// sonido ni la preferencia. Ningún test aquí afirma un resultado perceptual.
//
// T034 (host): la dinámica converge a los dos mínimos estables según h;
//   el estado depende de la historia (doble pozo); un campo fuerte cambia
//   de régimen; oscilaciones pequeñas no cambian el régimen.
// T035 (host): m permanece en [−1,1] y finito ante entradas extremas;
//   sin saltos de estado ante entradas pequeñas; con perceptualTransition=0
//   el estado no se mueve solo; en la 531 sanitize CONSERVA
//   preferenceLearning=1 (control 28, A/B explícito y reversible) y
//   sigue forzando transducerGuard=1 — la vía de aprendizaje existe en
//   el flag, pero la clase no guarda preferencia: la bifurcación en sí
//   no aprende (dos instancias con los mismos controles reproducen el
//   mismo estado).
//
// Estilo: gtest, como el resto de test_*.cpp del árbol. Valores iniciales
// conservadores a=b=1, τ_m=0.5 s (mStar=1, hCrit=2/(3√3)≈0.3849): NO son
// constantes universales; se estiman por sujeto/sistema con comparaciones
// ciegas (spec §2 LBPRF).

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

#include "../portal/hcr/PerceptualBifurcation.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"

using namespace portal::hcr;

namespace {

PerceptualBifurcation activeBifurcation(double hysteresis = 0.5) {
    BifurcationParams p{};
    p.a = 1.0;
    p.b = 1.0;
    p.tauM = 0.5;
    p.hysteresis = hysteresis;
    p.transition = 1.0;  // dinámica activa (en la 520 el control 26 es 0)
    return PerceptualBifurcation(p);
}

double runFor(PerceptualBifurcation& b, double h, double seconds, double dt = 0.001) {
    const int n = static_cast<int>(seconds / dt);
    double m = b.state();
    for (int i = 0; i < n; ++i) m = b.step(h, dt);
    return m;
}

}  // namespace

// ── T034: convergencia a los mínimos estables según h ───────────────────────

TEST(HcrBifurcationT034, ConvergesToFocusMinimum) {
    auto b = activeBifurcation();
    b.reset(0.0);
    const double m = runFor(b, -0.2, 10.0);
    // h=-0.2: el mínimo estable del pozo de foco queda por debajo de -1,
    // así que m converge al recorte -1 (foco pleno).
    EXPECT_NEAR(m, -1.0, 1e-6);
    EXPECT_EQ(b.regime(), PerceptualRegime::kFocus);
    EXPECT_FALSE(b.isHalo());
}

TEST(HcrBifurcationT034, ConvergesToHaloMinimum) {
    auto b = activeBifurcation();
    b.reset(0.0);
    const double m = runFor(b, 0.2, 10.0);
    EXPECT_NEAR(m, 1.0, 1e-6);
    EXPECT_EQ(b.regime(), PerceptualRegime::kHalo);
    EXPECT_TRUE(b.isHalo());
}

TEST(HcrBifurcationT034, BistabilityDependsOnHistory) {
    // h=+0.1 < hCrit: los dos pozos existen; el régimen final depende de
    // dónde empezó m (doble pozo, no perilla lineal).
    auto fromFocus = activeBifurcation();
    fromFocus.reset(-0.9);
    EXPECT_LT(runFor(fromFocus, 0.1, 5.0), -0.8);
    EXPECT_EQ(fromFocus.regime(), PerceptualRegime::kFocus);

    auto fromHalo = activeBifurcation();
    fromHalo.reset(0.9);
    EXPECT_GT(runFor(fromHalo, 0.1, 5.0), 0.8);
    EXPECT_EQ(fromHalo.regime(), PerceptualRegime::kHalo);
}

TEST(HcrBifurcationT034, StrongFieldSwitchesRegime) {
    auto b = activeBifurcation();
    b.reset(-1.0);
    EXPECT_EQ(b.regime(), PerceptualRegime::kFocus);
    const double m = runFor(b, 0.8, 5.0);  // h=0.8 > hCrit: un solo mínimo
    EXPECT_GT(m, 0.9);
    EXPECT_EQ(b.regime(), PerceptualRegime::kHalo);
}

TEST(HcrBifurcationT034, SmallOscillationDoesNotSwitchRegime) {
    auto b = activeBifurcation();
    b.reset(-1.0);
    double m = b.state();
    for (int i = 0; i < 10000; ++i) {
        const double t = i * 0.001;
        m = b.step(0.1 * std::sin(2.0 * 3.141592653589793 * 0.5 * t), 0.001);
    }
    EXPECT_EQ(b.regime(), PerceptualRegime::kFocus);
    EXPECT_LT(m, -0.7);  // sigue en el pozo de foco, sin bombeo de régimen
}

TEST(HcrBifurcationT034, PotentialAndDerivativeAreConsistent) {
    auto b = activeBifurcation();
    // V(0.5, 0.1) = 0.25*0.0625 - 0.5*0.25 - 0.05 = -0.159375 (exacto).
    EXPECT_NEAR(b.potential(0.5, 0.1), -0.159375, 1e-12);
    // dm/dt = (-m³+m+h)/τ = (-0.125+0.5+0.1)/0.5 = 0.95 (exacto).
    EXPECT_NEAR(b.dmDt(0.5, 0.1), 0.95, 1e-12);
    // -dV/dm = τ·dm/dt: derivada numérica central de V contra la dinámica.
    const double eps = 1e-6;
    const double dVdm =
        (b.potential(0.5 + eps, 0.1) - b.potential(0.5 - eps, 0.1)) / (2.0 * eps);
    EXPECT_NEAR(-dVdm, 0.5 * b.dmDt(0.5, 0.1), 1e-6);
    EXPECT_NEAR(b.minimaLocation(), 1.0, 1e-12);
    EXPECT_NEAR(b.criticalField(), 2.0 / (3.0 * std::sqrt(3.0)), 1e-12);
    EXPECT_NEAR(b.regimeThreshold(), 0.5, 1e-12);  // histéresis 0.5 · mStar 1
}

// ── T035: sin intercambio de fatiga/claridad por la dinámica ────────────────
// (host: acotación, ausencia de saltos, congelamiento con transition=0,
//  sin aprendizaje). Lo perceptual (fatiga, claridad, preferencia) exige
// oyentes y queda pendiente del ABX de Esse.

TEST(HcrBifurcationT035, BoundedAndFiniteUnderExtremeInputs) {
    auto b = activeBifurcation();
    b.reset(0.0);
    const double m1 = b.step(10.0, 1.0);   // h y dt fuera de rango: se recortan
    const double m2 = b.step(-10.0, 1.0);
    const double m3 = b.step(std::numeric_limits<double>::quiet_NaN(), 0.001);
    const double m4 = b.step(0.5, 0.0);    // dt=0: no-op
    const double m5 = b.step(0.5, -1.0);   // dt<0: no-op
    for (double m : {m1, m2, m3, m4, m5}) {
        EXPECT_TRUE(std::isfinite(m));
        EXPECT_GE(m, -1.0);
        EXPECT_LE(m, 1.0);
    }
    EXPECT_EQ(m4, m3);  // dt<=0 no mueve el estado
    EXPECT_EQ(m5, m3);
}

TEST(HcrBifurcationT035, NoJumpOnSmallInput) {
    auto b = activeBifurcation();
    b.reset(-1.0);
    const double m0 = b.state();
    const double m1 = b.step(0.05, 0.001);
    // Un paso con h pequeño mueve m ~1e-4, no hay salto de estado.
    EXPECT_LT(std::abs(m1 - m0), 0.01);
    EXPECT_EQ(b.regime(), PerceptualRegime::kFocus);
    EXPECT_LT(runFor(b, 0.05, 1.0), -0.8);
    EXPECT_EQ(b.regime(), PerceptualRegime::kFocus);
}

TEST(HcrBifurcationT035, HysteresisLatchFlipsOnlyPastThreshold) {
    auto b = activeBifurcation(0.5);  // umbral ±0.5
    b.reset(-1.0);
    bool sawPositiveWithFocusRegime = false;
    double mAtFlip = 0.0;
    bool flipped = false;
    for (int i = 0; i < 5000 && !flipped; ++i) {
        const double m = b.step(0.6, 0.001);  // h>hCrit: m sube monótono
        if (m > 0.0 && b.regime() == PerceptualRegime::kFocus)
            sawPositiveWithFocusRegime = true;
        if (b.regime() == PerceptualRegime::kHalo) {
            mAtFlip = m;
            flipped = true;
        }
    }
    // Cruzar m=0 NO cambia el régimen: el latch espera al umbral +0.5.
    EXPECT_TRUE(sawPositiveWithFocusRegime);
    EXPECT_TRUE(flipped);
    EXPECT_GE(mAtFlip, 0.5);
    EXPECT_LT(mAtFlip, 0.55);  // el flip ocurre en el primer paso ≥ umbral
}

TEST(HcrBifurcationT035, TransitionZeroFreezesState) {
    // Control 26 = 0 en la 520: el estado no se mueve solo, ni con h fuerte.
    auto b = PerceptualBifurcation::fromControls(0.0f, 50.0f);
    b.reset(-0.7);
    for (int i = 0; i < 1000; ++i) b.step(0.8, 0.001);
    EXPECT_EQ(b.state(), -0.7);
    EXPECT_EQ(b.regime(), PerceptualRegime::kFocus);
    // El default del struct también es transition=0 (congelado).
    PerceptualBifurcation def;
    def.reset(0.3);
    def.step(0.8, 1.0);
    EXPECT_EQ(def.state(), 0.3);
}

TEST(HcrBifurcationT035, LearningPreservedIn531) {
    // 2.5.531 — el contrato cambió a propósito: sanitize() YA NO fuerza
    // preferenceLearning=0 (control 28, A/B explícito y reversible; el
    // daemon lo acepta desde la app). Solo lo normaliza a 0/1, y sigue
    // forzando transducerGuard=1 aunque la UI lo pida al revés. La
    // bifurcación en sí no aprende: dos instancias con los mismos
    // controles reproducen el mismo estado (determinista).
    HcrControlsV2 c{};
    c.preferenceLearning = 1;
    c.transducerGuard = 0;
    c.sanitize(0, 0.0f);
    EXPECT_EQ(c.preferenceLearning, 1u);
    EXPECT_EQ(c.transducerGuard, 1u);
    EXPECT_TRUE(c.isValid());

    auto b1 = PerceptualBifurcation::fromControls(100.0f, 50.0f);
    auto b2 = PerceptualBifurcation::fromControls(100.0f, 50.0f);
    b1.reset(-0.9);
    b2.reset(-0.9);
    EXPECT_EQ(runFor(b1, 0.2, 2.0), runFor(b2, 0.2, 2.0));  // determinista
    EXPECT_EQ(b1.params().transition, 1.0);
    EXPECT_EQ(b1.params().hysteresis, 0.5);
}

TEST(HcrBifurcationT035, InvalidParamsAreSanitized) {
    BifurcationParams p{};
    p.a = -3.0;
    p.b = 0.0;
    p.tauM = -1.0;
    p.hysteresis = 2.5;
    p.transition = -1.0;
    PerceptualBifurcation b(p);
    EXPECT_EQ(b.params().a, 1.0);
    EXPECT_EQ(b.params().b, 1.0);
    EXPECT_EQ(b.params().tauM, 0.5);
    EXPECT_EQ(b.params().hysteresis, 1.0);
    EXPECT_EQ(b.params().transition, 0.0);  // inválido ⇒ congelado (fail-closed)
    EXPECT_TRUE(std::isfinite(b.step(0.5, 0.01)));
    EXPECT_EQ(b.state(), 0.0);

    BifurcationParams nan{};
    nan.a = std::numeric_limits<double>::quiet_NaN();
    nan.transition = std::numeric_limits<double>::quiet_NaN();
    PerceptualBifurcation bn(nan);
    EXPECT_EQ(bn.params().a, 1.0);
    EXPECT_EQ(bn.params().transition, 0.0);
}
