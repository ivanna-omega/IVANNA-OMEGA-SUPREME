// test_hcr_gramian.cpp — PHA-6 V2 Holografía Causal Resonante, PASO 1 (§17).
// Tests T002–T010 del spec §12 sobre RoomModalStateSpace +
// FiniteHorizonGramian. Estilo gtest, como el resto de test_*.cpp.
//
// Los valores singulares M1 (kS10SingularValues) se asertan con tolerancia
// relativa 1e-6 — no solo rango booleano (V2.1 M1). El x_d de T008–T010 es
// un vector unitario fijo (rng normal seed 7, normalizado; reproducido en
// /tmp/f1_proto_xi.py): con E_budget=1e6, Q_conf=0.9 y λ_noise=1e-3 da
// ξ = 0.341187 / 0.374184 / 0.379354 a 20/50/120 ms (Python de referencia).
// Escala: Wc §10 es ~1e-6, así que Emin(x_d unitario) ~ 7–8e5 y el
// presupuesto debe darse en esas unidades (energía de la suma ZOH Σ‖u_k‖²).
//
// T010, honestidad documentada: truncar más (relTol 1e-10 → 1e-1) EXCLUYE
// direcciones débiles de Emin, así que Emin baja; lo que mide la pérdida
// de ambición es el residuo no alcanzable (uf 0 → 0.165) y el rango
// (12 → <12), más la caída de ξ ante más ruido de sensor y menos
// confianza de calibración. No se finge que Emin suba al truncar.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/hcr/FiniteHorizonGramian.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"
#include "../portal/hcr/RoomModalStateSpace.hpp"

using namespace portal::hcr;

namespace {

constexpr uint32_t kN = 2 * kS10Modes;  // 12
constexpr uint32_t kM = kS10Inputs;     // 2
constexpr double kDt = kS10DtS;         // 0.25 ms

// x_d unitario fijo (ver cabecera): rng normal seed 7, normalizado.
constexpr double kXd[kN] = {
    0.000553359692385433, 0.13438465840999783, -0.12331538859909008,
    -0.4006147875287845, -0.2045244881777528, -0.44607221472847125,
    0.027054387349214486, 0.6028688142818238, -0.221409181252856,
    -0.2791081271361796, 0.22034557281755074, 0.1605384270591695};

double vecNorm2(const double* v, uint32_t n) {
    double s = 0.0;
    for (uint32_t i = 0; i < n; ++i) s += v[i] * v[i];
    return std::sqrt(s);
}

double maxAsym(const double* w, uint32_t n) {
    double m = 0.0, scale = 0.0;
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t j = 0; j < n; ++j) {
            m = std::max(m, std::abs(w[i * n + j] - w[j * n + i]));
            scale = std::max(scale, std::abs(w[i * n + j]));
        }
    return scale > 0.0 ? m / scale : m;
}

std::vector<double> wcAt(double horizonS) {
    RoomModalStateSpace s = RoomModalStateSpace::syntheticPrior();
    std::vector<double> w(kN * kN, 0.0);
    EXPECT_TRUE(s.isValid());
    EXPECT_TRUE(computeControllabilityGramian(s.a(), s.b(), s.stateDim(),
                                              s.inputDim(), horizonS, kDt,
                                              w.data()));
    return w;
}

std::vector<double> woAt(double horizonS, const double* c, uint32_t p) {
    RoomModalStateSpace s = RoomModalStateSpace::syntheticPrior();
    std::vector<double> w(kN * kN, 0.0);
    EXPECT_TRUE(computeObservabilityGramian(s.a(), c, s.stateDim(), p,
                                            horizonS, kDt, w.data()));
    return w;
}

std::vector<double> identityC() {
    std::vector<double> c(kN * kN, 0.0);
    for (uint32_t i = 0; i < kN; ++i) c[i * kN + i] = 1.0;
    return c;
}

// C ciega al modo 5 (último): filas 10 y 11 a cero.
std::vector<double> blindMode5C() {
    std::vector<double> c = identityC();
    for (uint32_t j = 0; j < kN; ++j) {
        c[10 * kN + j] = 0.0;
        c[11 * kN + j] = 0.0;
    }
    return c;
}

void expectNearRel(double got, double exp, double relTol) {
    EXPECT_GT(exp, 0.0);
    EXPECT_LE(std::abs(got - exp) / exp, relTol)
        << "got=" << got << " expected=" << exp;
}

}  // namespace

// ── T002: estabilidad modal ──────────────────────────────────────────────────
TEST(HcrGramian, T002_ModalStability) {
    RoomModalStateSpace s = RoomModalStateSpace::syntheticPrior();
    ASSERT_TRUE(s.isValid());
    EXPECT_TRUE(s.isStable());
    EXPECT_EQ(s.stateDim(), 12u);
    EXPECT_EQ(s.inputDim(), 2u);
    EXPECT_EQ(s.modes(), 6u);
    // Decaimiento modal 1/(ζω): modo 0 = 1/(0.025·2π·72) ≈ 0.08842 s.
    expectNearRel(s.modalDecayTimeS(0), 1.0 / (0.025 * 2.0 * M_PI * 72.0),
                  1e-12);
    // Modo 5: 1/(0.060·2π·557) ≈ 0.004763 s.
    expectNearRel(s.modalDecayTimeS(5), 1.0 / (0.060 * 2.0 * M_PI * 557.0),
                  1e-12);

    // ζ = 0, ζ < 0 o f ≤ 0 ⇒ build() rechaza el plan, isStable() false.
    RoomModalStateSpace bad;
    double zetaZero[kS10Modes] = {0.025, 0.030, 0.040, 0.035, 0.050, 0.0};
    EXPECT_FALSE(bad.build(kS10FreqHz, zetaZero, &kS10G[0][0], kS10Modes,
                           kS10Inputs));
    EXPECT_FALSE(bad.isStable());
    double zetaNeg[kS10Modes] = {0.025, 0.030, 0.040, 0.035, 0.050, -0.06};
    EXPECT_FALSE(bad.build(kS10FreqHz, zetaNeg, &kS10G[0][0], kS10Modes,
                           kS10Inputs));
    double freqZero[kS10Modes] = {72.0, 117.0, 183.0, 266.0, 391.0, 0.0};
    EXPECT_FALSE(bad.build(freqZero, kS10Zeta, &kS10G[0][0], kS10Modes,
                           kS10Inputs));
    EXPECT_FALSE(bad.build(kS10FreqHz, kS10Zeta, &kS10G[0][0], 0, kS10Inputs));
    EXPECT_FALSE(bad.build(kS10FreqHz, kS10Zeta, &kS10G[0][0], kS10Modes, 0));
    EXPECT_FALSE(bad.build(nullptr, kS10Zeta, &kS10G[0][0], kS10Modes,
                           kS10Inputs));
    // A/B del prior: bloque modo 0 = [[0, ω], [-ω, -2ζω]]; B fila 1 = G[0].
    const double w0 = 2.0 * M_PI * 72.0;
    EXPECT_DOUBLE_EQ(s.a()[0 * 12 + 1], w0);
    EXPECT_DOUBLE_EQ(s.a()[1 * 12 + 0], -w0);
    EXPECT_DOUBLE_EQ(s.a()[1 * 12 + 1], -2.0 * 0.025 * w0);
    EXPECT_DOUBLE_EQ(s.a()[0 * 12 + 0], 0.0);
    EXPECT_DOUBLE_EQ(s.b()[1 * 2 + 0], 1.00);
    EXPECT_DOUBLE_EQ(s.b()[1 * 2 + 1], 0.82);
    EXPECT_DOUBLE_EQ(s.b()[0 * 2 + 0], 0.0);
}

// ── T003: simetría Wc/Wo ─────────────────────────────────────────────────────
TEST(HcrGramian, T003_GramianSymmetry) {
    const std::vector<double> wc = wcAt(0.050);
    const std::vector<double> c = identityC();
    const std::vector<double> wo = woAt(0.050, c.data(), kN);
    const double asymC = maxAsym(wc.data(), kN);
    const double asymO = maxAsym(wo.data(), kN);
    std::printf("T003 asym Wc=%.3e Wo=%.3e (relativa a max|W|)\n", asymC, asymO);
    EXPECT_LE(asymC, 1e-12);
    EXPECT_LE(asymO, 1e-12);
}

// ── T004: PSD (autovalores negativos solo dentro de error numérico) ─────────
TEST(HcrGramian, T004_GramianPsd) {
    // Error numérico definido: λ_neg ≥ −1e-12 · λ_max.
    for (double t : {0.020, 0.050, 0.120}) {
        const std::vector<double> wc = wcAt(t);
        std::vector<double> lam(kN);
        ASSERT_TRUE(gramianEigenvalues(wc.data(), kN, lam.data()));
        std::printf("T004 Wc T=%.0fms lam_min=%.6e lam_max=%.6e\n", t * 1000,
                    lam[kN - 1], lam[0]);
        EXPECT_GE(lam[kN - 1], -1e-12 * lam[0]);
        EXPECT_GT(lam[kN - 1], 0.0);  // §10: definido positivo
        const std::vector<double> c = identityC();
        const std::vector<double> wo = woAt(t, c.data(), kN);
        ASSERT_TRUE(gramianEigenvalues(wo.data(), kN, lam.data()));
        std::printf("T004 Wo T=%.0fms lam_min=%.6e lam_max=%.6e\n", t * 1000,
                    lam[kN - 1], lam[0]);
        EXPECT_GE(lam[kN - 1], -1e-12 * lam[0]);
        EXPECT_GT(lam[kN - 1], 0.0);
    }
}

// ── T005: rango 12/12 + valores singulares M1 en los 3 horizontes ──────────
TEST(HcrGramian, T005_ReachabilityKnown) {
    for (uint32_t h = 0; h < 3; ++h) {
        const double t = kS10HorizonsS[h];
        const std::vector<double> wc = wcAt(t);
        std::vector<double> s(kN);
        ASSERT_TRUE(gramianSingularValues(wc.data(), kN, s.data()));
        EXPECT_EQ(gramianRank(wc.data(), kN, 1e-10), 12u);
        const double ratio = gramianConditionRatio(wc.data(), kN);
        std::printf("T005 T=%.0fms rank=12/12 ratio=%.8f (M1 %.8f) s0=%.6e\n",
                    t * 1000, ratio, kS10Ratio[h], s[0]);
        expectNearRel(ratio, kS10Ratio[h], 1e-6);
        for (uint32_t i = 0; i < kN; ++i) {
            expectNearRel(s[i], kS10SingularValues[h][i], 1e-6);
            if (i > 0) EXPECT_LE(s[i], s[i - 1]);  // descendentes
        }
    }
}

// ── T006: x_perp se calcula y nunca se oculta ───────────────────────────────
TEST(HcrGramian, T006_UnreachableTarget) {
    // Sistema con el modo 5 no controlable (fila G = 0): rango 10/12.
    double gBlind[kS10Modes][kS10Inputs];
    for (uint32_t m = 0; m < kS10Modes; ++m)
        for (uint32_t j = 0; j < kS10Inputs; ++j) gBlind[m][j] = kS10G[m][j];
    gBlind[5][0] = 0.0;
    gBlind[5][1] = 0.0;
    RoomModalStateSpace s;
    ASSERT_TRUE(s.build(kS10FreqHz, kS10Zeta, &gBlind[0][0], kS10Modes,
                        kS10Inputs));
    std::vector<double> wc(kN * kN, 0.0);
    ASSERT_TRUE(computeControllabilityGramian(s.a(), s.b(), s.stateDim(),
                                              s.inputDim(), 0.050, kDt,
                                              wc.data()));
    EXPECT_EQ(gramianRank(wc.data(), kN, 1e-10), 10u);
    // Objetivo puro en el modo no controlable: x_perp ≈ x_d entero.
    double xd[kN] = {};
    xd[10] = 1.0;
    double xPerp[kN] = {};
    double eMin = -1.0;
    ASSERT_TRUE(unreachableResidual(wc.data(), xd, kN, 1e-10, xPerp, &eMin));
    std::printf("T006 |x_perp|=%.6f (debe ser ~1) Emin=%.3e (debe ser ~0)\n",
                vecNorm2(xPerp, kN), eMin);
    expectNearRel(vecNorm2(xPerp, kN), 1.0, 1e-6);
    EXPECT_LE(std::abs(eMin), 1e-12);
    EXPECT_DOUBLE_EQ(xPerp[10], 1.0);
    // Y el objetivo alcanzable tiene residuo ~0: x_d = columna 0 de Wc.
    double xdReach[kN];
    for (uint32_t i = 0; i < kN; ++i) xdReach[i] = wc[i * kN + 0];
    ASSERT_TRUE(
        unreachableResidual(wc.data(), xdReach, kN, 1e-10, xPerp, &eMin));
    EXPECT_LE(vecNorm2(xPerp, kN) / vecNorm2(xdReach, kN), 1e-9);
    EXPECT_GT(eMin, 0.0);
    // evaluateAperture también reporta el residuo (no lo esconde en ξ).
    const std::vector<double> c = identityC();
    const std::vector<double> wo = woAt(0.050, c.data(), kN);
    HcrAperture ap{};
    ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), xd, kN, 1e6, 0.9,
                                 1e-3, 1e-10, &ap));
    std::printf("T006 aperture: xi=%.6f uf=%.6f xPerpNorm=%.6f\n", ap.xi,
                ap.unreachableFraction, ap.xPerpNorm);
    EXPECT_NEAR(ap.unreachableFraction, 1.0, 1e-6);
    EXPECT_NEAR(ap.xPerpNorm, 1.0, 1e-6);
    EXPECT_LT(ap.xi, 0.05);  // objetivo inalcanzable ⇒ ξ casi nulo
}

// ── T007: energía mínima y reconstrucción ────────────────────────────────────
TEST(HcrGramian, T007_EnergyMinimum) {
    RoomModalStateSpace s = RoomModalStateSpace::syntheticPrior();
    ASSERT_TRUE(s.isValid());
    const double horizonS = 0.050;
    const uint32_t steps = static_cast<uint32_t>(std::llround(horizonS / kDt));
    ASSERT_EQ(steps, 200u);
    std::vector<double> ad(kN * kN, 0.0), bd(kN * kM, 0.0);
    ASSERT_TRUE(
        zohDiscretize(s.a(), s.b(), kN, kM, kDt, ad.data(), bd.data()));
    const std::vector<double> wc = wcAt(horizonS);
    // x_d alcanzable por construcción: x_d = Wc · y.
    double y[kN];
    for (uint32_t i = 0; i < kN; ++i) y[i] = kXd[i];
    double xd[kN] = {};
    for (uint32_t i = 0; i < kN; ++i)
        for (uint32_t j = 0; j < kN; ++j) xd[i] += wc[i * kN + j] * y[j];
    // λ = W†·x_d; u_{K-1-j} = Bdᵀ·(Ad^j)ᵀ·λ (control de mínima energía).
    std::vector<double> wInv(kN * kN, 0.0);
    ASSERT_TRUE(truncatedPseudoinverse(wc.data(), kN, 1e-10, wInv.data()));
    double lam[kN] = {};
    for (uint32_t i = 0; i < kN; ++i)
        for (uint32_t j = 0; j < kN; ++j) lam[i] += wInv[i * kN + j] * xd[j];
    double eMin = 0.0;
    for (uint32_t i = 0; i < kN; ++i) eMin += xd[i] * lam[i];
    // Potencias Ad^j.
    std::vector<std::vector<double>> adPow(steps + 1,
                                           std::vector<double>(kN * kN, 0.0));
    for (uint32_t i = 0; i < kN; ++i) adPow[0][i * kN + i] = 1.0;
    for (uint32_t j = 1; j <= steps; ++j)
        for (uint32_t r = 0; r < kN; ++r)
            for (uint32_t cc = 0; cc < kN; ++cc) {
                double acc = 0.0;
                for (uint32_t kk = 0; kk < kN; ++kk)
                    acc += ad[r * kN + kk] * adPow[j - 1][kk * kN + cc];
                adPow[j][r * kN + cc] = acc;
            }
    std::vector<double> u(static_cast<size_t>(steps) * kM, 0.0);
    for (uint32_t j = 0; j < steps; ++j) {
        // v = (Ad^j)ᵀ·λ
        double v[kN] = {};
        for (uint32_t r = 0; r < kN; ++r)
            for (uint32_t cc = 0; cc < kN; ++cc)
                v[r] += adPow[j][cc * kN + r] * lam[cc];
        for (uint32_t m = 0; m < kM; ++m) {
            double acc = 0.0;
            for (uint32_t r = 0; r < kN; ++r) acc += bd[r * kM + m] * v[r];
            u[(steps - 1 - j) * kM + m] = acc;
        }
    }
    // Simulación discreta x_{k+1} = Ad·x_k + Bd·u_k.
    double x[kN] = {};
    for (uint32_t k = 0; k < steps; ++k) {
        double xn[kN] = {};
        for (uint32_t r = 0; r < kN; ++r) {
            double acc = 0.0;
            for (uint32_t cc = 0; cc < kN; ++cc) acc += ad[r * kN + cc] * x[cc];
            for (uint32_t m = 0; m < kM; ++m)
                acc += bd[r * kM + m] * u[k * kM + m];
            xn[r] = acc;
        }
        for (uint32_t r = 0; r < kN; ++r) x[r] = xn[r];
    }
    double err = 0.0;
    for (uint32_t i = 0; i < kN; ++i) err += (x[i] - xd[i]) * (x[i] - xd[i]);
    err = std::sqrt(err) / vecNorm2(xd, kN);
    double energy = 0.0;
    for (double v : u) energy += v * v;
    std::printf("T007 |x_K-x_d|/|x_d|=%.3e energia=%.6e Emin=%.6e rel=%.3e\n",
                err, energy, eMin, std::abs(energy - eMin) / eMin);
    EXPECT_LE(err, 1e-6);
    EXPECT_LE(std::abs(energy - eMin) / eMin, 1e-6);
    // Emin vía unreachableResidual coincide con x_dᵀ·W†·x_d.
    double eMin2 = -1.0;
    ASSERT_TRUE(unreachableResidual(wc.data(), xd, kN, 1e-10, nullptr, &eMin2));
    EXPECT_LE(std::abs(eMin2 - eMin) / eMin, 1e-9);
}

// ── T008: modo no observable no recibe control agresivo ─────────────────────
TEST(HcrGramian, T008_ObservabilityGate) {
    const std::vector<double> wc = wcAt(0.050);
    const std::vector<double> cFull = identityC();
    const std::vector<double> cBlind = blindMode5C();
    const std::vector<double> woFull = woAt(0.050, cFull.data(), kN);
    const std::vector<double> woBlind = woAt(0.050, cBlind.data(), kN);
    std::vector<double> lamFull(kN), lamBlind(kN);
    ASSERT_TRUE(gramianEigenvalues(woFull.data(), kN, lamFull.data()));
    ASSERT_TRUE(gramianEigenvalues(woBlind.data(), kN, lamBlind.data()));
    std::printf("T008 lam_o min: full=%.6e ciega=%.6e (2 autovalores ~0)\n",
                lamFull[kN - 1], lamBlind[kN - 1]);
    EXPECT_GT(lamFull[kN - 1], 1e-3);   // todos los modos observables
    EXPECT_LT(lamBlind[kN - 1], 1e-9);  // modo 5 invisible: λ ≈ 0
    EXPECT_LT(lamBlind[kN - 2], 1e-9);  // sus 2 coordenadas de estado
    EXPECT_GT(lamBlind[kN - 3], 1e-3);  // el resto sigue observable
    HcrAperture apFull{}, apBlind{};
    ASSERT_TRUE(evaluateAperture(wc.data(), woFull.data(), kXd, kN, 1e6, 0.9,
                                 1e-3, 1e-10, &apFull));
    ASSERT_TRUE(evaluateAperture(wc.data(), woBlind.data(), kXd, kN, 1e6, 0.9,
                                 1e-3, 1e-10, &apBlind));
    std::printf("T008 xi full=%.6f ciega=%.6f chi_o full=%.6f ciega=%.6f\n",
                apFull.xi, apBlind.xi, apFull.chiO, apBlind.chiO);
    EXPECT_LT(apBlind.chiO, apFull.chiO);
    EXPECT_LT(apBlind.xi, apFull.xi);
    // El gate: con el modo ciego, ξ cae (0.374 → 0.324) — el plan no puede
    // ser tan ambicioso como con observabilidad completa.
    EXPECT_LT(apBlind.xi, 0.35);
    EXPECT_GT(apFull.xi, 0.35);
}

// ── T009: barrido de horizonte: ξ coherente con T y presupuesto ─────────────
TEST(HcrGramian, T009_HorizonSweep) {
    const std::vector<double> c = identityC();
    double prevXi = -1.0;
    for (uint32_t h = 0; h < 3; ++h) {
        const double t = kS10HorizonsS[h];
        const std::vector<double> wc = wcAt(t);
        const std::vector<double> wo = woAt(t, c.data(), kN);
        HcrAperture ap{};
        ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.9,
                                     1e-3, 1e-10, &ap));
        std::printf("T009 T=%.0fms xi=%.6f chi_c=%.6f chi_o=%.6f Emin=%.4e\n",
                    t * 1000, ap.xi, ap.chiC, ap.chiO, ap.eMin);
        // Valores fijados por el Python de referencia (tolerancia 1e-6 rel).
        const double kXiRef[3] = {0.341187439800144, 0.3741843697777992,
                                  0.37935371205034196};
        expectNearRel(ap.xi, kXiRef[h], 1e-6);
        EXPECT_GT(ap.xi, prevXi);  // ξ crece con T (más memoria temporal)
        EXPECT_LE(ap.xi, 1.0);
        EXPECT_GE(ap.xi, 0.0);
        prevXi = ap.xi;
    }
    // Menor presupuesto ⇒ menor ambición (mismo T = 50 ms).
    const std::vector<double> wc50 = wcAt(0.050);
    const std::vector<double> wo50 = woAt(0.050, c.data(), kN);
    HcrAperture apLow{}, apHigh{};
    ASSERT_TRUE(evaluateAperture(wc50.data(), wo50.data(), kXd, kN, 1e5, 0.9,
                                 1e-3, 1e-10, &apLow));
    ASSERT_TRUE(evaluateAperture(wc50.data(), wo50.data(), kXd, kN, 1e6, 0.9,
                                 1e-3, 1e-10, &apHigh));
    std::printf("T009 budget 1e5 xi=%.6f vs 1e6 xi=%.6f\n", apLow.xi,
                apHigh.xi);
    EXPECT_LT(apLow.xi, apHigh.xi);
    EXPECT_LT(apLow.xi, 0.01);
}

// ── T010: robustez: sube Σ_H ⇒ más regularización, menos ambición ──────────
TEST(HcrGramian, T010_Robustness) {
    const std::vector<double> wc = wcAt(0.050);
    const std::vector<double> c = identityC();
    const std::vector<double> wo = woAt(0.050, c.data(), kN);
    // (a) Más truncamiento (regularización) ⇒ rango menor y residuo mayor.
    HcrAperture apFine{}, apCoarse{};
    ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.9,
                                 1e-3, 1e-10, &apFine));
    ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.9,
                                 1e-3, 1e-1, &apCoarse));
    std::printf("T010 relTol 1e-10: rank=%u uf=%.4f xi=%.6f | 1e-1: rank=%u "
                "uf=%.4f xi=%.6f\n",
                apFine.rank, apFine.unreachableFraction, apFine.xi,
                apCoarse.rank, apCoarse.unreachableFraction, apCoarse.xi);
    EXPECT_EQ(apFine.rank, 12u);
    EXPECT_LT(apCoarse.rank, 12u);
    EXPECT_GT(apCoarse.unreachableFraction, apFine.unreachableFraction);
    EXPECT_GT(apCoarse.unreachableFraction, 0.1);
    // (b) Más ruido de sensor (λ_noise) ⇒ χ_o y ξ caen.
    HcrAperture apQuiet{}, apNoisy{};
    ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.9,
                                 1e-3, 1e-10, &apQuiet));
    ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.9,
                                 1e-1, 1e-10, &apNoisy));
    std::printf("T010 lam_noise 1e-3: xi=%.6f chi_o=%.6f | 1e-1: xi=%.6f "
                "chi_o=%.6f\n",
                apQuiet.xi, apQuiet.chiO, apNoisy.xi, apNoisy.chiO);
    EXPECT_LT(apNoisy.xi, apQuiet.xi);
    EXPECT_LT(apNoisy.xi, 0.1);
    // (c) Menos confianza de calibración (Q_conf) ⇒ ξ cae en proporción.
    HcrAperture apConf{};
    ASSERT_TRUE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.5,
                                 1e-3, 1e-10, &apConf));
    EXPECT_NEAR(apConf.xi, apQuiet.xi * 0.5 / 0.9, 1e-9);
    // (d) Args inválidos se rechazan (fail-closed).
    HcrAperture apBad{};
    EXPECT_FALSE(evaluateAperture(nullptr, wo.data(), kXd, kN, 1e6, 0.9,
                                  1e-3, 1e-10, &apBad));
    EXPECT_FALSE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 0.0, 0.9,
                                  1e-3, 1e-10, &apBad));
    EXPECT_FALSE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 1.5,
                                  1e-3, 1e-10, &apBad));
    EXPECT_FALSE(evaluateAperture(wc.data(), wo.data(), kXd, kN, 1e6, 0.9,
                                  -1e-3, 1e-10, &apBad));
    EXPECT_FALSE(computeControllabilityGramian(nullptr, nullptr, kN, kM,
                                               0.050, kDt, nullptr));
    {
        // 51.1 ms no es múltiplo de dt = 0.25 ms ⇒ se rechaza.
        RoomModalStateSpace sp = RoomModalStateSpace::syntheticPrior();
        std::vector<double> buf(kN * kN, 0.0);
        EXPECT_FALSE(computeControllabilityGramian(
            sp.a(), sp.b(), kN, kM, 0.0511, kDt, buf.data()));
    }
}
