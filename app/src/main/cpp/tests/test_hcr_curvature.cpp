// test_hcr_curvature.cpp — PHA-6 V2 Ley III (LCF), spec §12 T012–T014.
// Campos analíticos sintéticos, sin medición real:
//   T012 onda plana ⇒ κ ≈ 0 ; T013 onda esférica ⇒ κ ≈ 2/r ;
//   T014 cerca de presión nula Q_κ → 0.
// Valores esperados fijados por espejo Python (numpy 1.26.4, doble
// precisión): T012 κ centro = 0 exacto, T013 error relativo 0.004%,
// T014 Q_κ = 0 exacto en el nulo. La matemática C++ corre en doble
// precisión interna, así que reproduce esos números.
// Estilo: gtest, como el resto de test_*.cpp del árbol. El frente 12
// registra este archivo en tests/CMakeLists.txt (no se toca aquí).

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/hcr/WavefrontCurvature.hpp"

using namespace portal::hcr;

namespace {

constexpr double kC = 343.0;      // velocidad del sonido [m/s]
constexpr double kFreqHz = 1000.0;
constexpr double kK = 6.2831853071795864769 * kFreqHz / kC;  // 18.3183 rad/m
constexpr double kTwoPi = 6.2831853071795864769;
constexpr float kH = 0.02f;       // paso de malla [m]
constexpr uint32_t kN = 11;       // 11³ por eje, centro exacto en el índice 5
constexpr uint32_t kProfileN3 = 3;

// Fase envuelta a (-π, π], como la entregaría una medición real.
float wrapPhase(double phi) {
    double w = std::fmod(phi + kTwoPi / 2.0, kTwoPi);
    if (w < 0.0) w += kTwoPi;
    return static_cast<float>(w - kTwoPi / 2.0);
}

size_t idx(uint32_t x, uint32_t y, uint32_t z) {
    return (static_cast<size_t>(z) * kN + y) * kN + x;
}

// Coordenada exacta por índice: el centro es 0.0 exacto (nada de
// -0.1 + 5*0.02, que en binario no es cero).
double coord(uint32_t i) { return (static_cast<int>(i) - 5) * static_cast<double>(kH); }

struct Grid {
    std::vector<float> phase;
    std::vector<float> amplitude;
    std::vector<CurvaturePoint> out;
    Grid() : phase(kN * kN * kN), amplitude(kN * kN * kN), out(kN * kN * kN) {}
    PhaseVolume volume() const {
        return PhaseVolume{phase.data(), amplitude.data(), kN, kN, kN, kH};
    }
};

CurvatureParams params() {
    CurvatureParams p{};
    p.noiseAmplitude = 1e-3f;
    p.confidenceThreshold = 0.25f;
    p.curvatureWeight = 0.20f;  // control 11: 20 tras N3
    p.frequencyHz = static_cast<float>(kFreqHz);
    p.speedOfSoundMps = static_cast<float>(kC);
    return p;
}

double meanRelErrInterior(const Grid& g, double (*expected)(double, double, double)) {
    double sum = 0.0;
    size_t n = 0;
    for (uint32_t z = 2; z + 2 < kN; ++z)
        for (uint32_t y = 2; y + 2 < kN; ++y)
            for (uint32_t x = 2; x + 2 < kN; ++x) {
                const double e = expected(coord(x), coord(y), coord(z));
                const double got = g.out[idx(x, y, z)].kappa;
                sum += std::fabs(got - e) / std::fabs(e);
                ++n;
            }
    return sum / static_cast<double>(n);
}

}  // namespace

// T012 — CurvaturePlane: onda plana sintética ⇒ κ ≈ 0.
TEST(HcrCurvature, T012PlaneWaveKappaZero) {
    Grid g;
    for (uint32_t z = 0; z < kN; ++z)
        for (uint32_t y = 0; y < kN; ++y)
            for (uint32_t x = 0; x < kN; ++x) {
                g.phase[idx(x, y, z)] = wrapPhase(kK * coord(x));
                g.amplitude[idx(x, y, z)] = 1.0f;
            }
    ASSERT_TRUE(WavefrontCurvature::computeCurvature(g.volume(), params(), kProfileN3,
                                                      g.out.data(), g.out.size()));
    const CurvaturePoint& c = g.out[idx(5, 5, 5)];
    EXPECT_NEAR(c.kappa, 0.0f, 1e-3f);            // espejo: 0.0 exacto
    EXPECT_NEAR(c.kMag, static_cast<float>(kK), 1e-3f);
    EXPECT_NEAR(c.nx, 1.0f, 1e-4f);               // frente viaja en +x
    EXPECT_NEAR(c.ny, 0.0f, 1e-4f);
    EXPECT_NEAR(c.nz, 0.0f, 1e-4f);
    EXPECT_GT(c.confidence, 0.8f);                // espejo: 0.8263
    EXPECT_GT(c.weight, 0.0f);
    double maxAbs = 0.0;
    for (uint32_t z = 2; z + 2 < kN; ++z)
        for (uint32_t y = 2; y + 2 < kN; ++y)
            for (uint32_t x = 2; x + 2 < kN; ++x)
                maxAbs = std::max(maxAbs, static_cast<double>(std::fabs(g.out[idx(x, y, z)].kappa)));
    EXPECT_LT(maxAbs, 1e-3);  // espejo: 0.0 exacto en todo el interior
}

// T013 — CurvatureSphere: onda esférica sintética ⇒ κ ≈ 2/r lejos de
// singularidades. Fuente en el origen, volumen centrado en (3, 0, 0).
TEST(HcrCurvature, T013SphericalWaveKappaTwoOverR) {
    Grid g;
    for (uint32_t z = 0; z < kN; ++z)
        for (uint32_t y = 0; y < kN; ++y)
            for (uint32_t x = 0; x < kN; ++x) {
                const double px = 3.0 + coord(x);
                const double py = coord(y);
                const double pz = coord(z);
                const double r = std::sqrt(px * px + py * py + pz * pz);
                g.phase[idx(x, y, z)] = wrapPhase(kK * r);
                g.amplitude[idx(x, y, z)] = static_cast<float>(1.0 / r);
            }
    ASSERT_TRUE(WavefrontCurvature::computeCurvature(g.volume(), params(), kProfileN3,
                                                      g.out.data(), g.out.size()));
    const CurvaturePoint& c = g.out[idx(5, 5, 5)];
    const double kExpected = 2.0 / 3.0;  // 2/r, r = 3 m
    // Espejo: κ = 0.666637, error relativo 0.004 %. Tolerancia 1 %.
    EXPECT_NEAR(c.kappa, kExpected, kExpected * 0.01);
    EXPECT_GT(c.confidence, 0.8f);  // espejo: 0.8263
    // Radio de curvatura recuperado ≈ distancia a la fuente.
    EXPECT_NEAR(WavefrontCurvature::radiusFromCurvature(c.kappa), 3.0f, 0.03f);
    // Error medio en el interior (espejo: 0.004 %, máx 0.005 %).
    auto expected = [](double dx, double dy, double dz) {
        const double px = 3.0 + dx;
        return 2.0 / std::sqrt(px * px + dy * dy + dz * dz);
    };
    EXPECT_LT(meanRelErrInterior(g, expected), 0.01);
}

// T014 — CurvatureNull: cerca de presión nula Q_κ → 0 (y w_curv = 0).
TEST(HcrCurvature, T014PressureNullConfidenceZero) {
    Grid g;
    for (uint32_t z = 0; z < kN; ++z)
        for (uint32_t y = 0; y < kN; ++y)
            for (uint32_t x = 0; x < kN; ++x) {
                g.phase[idx(x, y, z)] = wrapPhase(kK * coord(x));
                // Nulo lineal en el plano x = 0: A = |x| / L, L = 0.10 m.
                g.amplitude[idx(x, y, z)] = static_cast<float>(std::fabs(coord(x)) / 0.10);
            }
    ASSERT_TRUE(WavefrontCurvature::computeCurvature(g.volume(), params(), kProfileN3,
                                                      g.out.data(), g.out.size()));
    const CurvaturePoint& nullPt = g.out[idx(5, 5, 5)];
    EXPECT_EQ(nullPt.confidence, 0.0f);  // A = 0 exacto ⇒ Q_SNR = 0 ⇒ Q_κ = 0
    EXPECT_EQ(nullPt.weight, 0.0f);      // bajo umbral: renderer a presión/tiempo
    // Una celda del nulo (A = 0.2) ya tiene confianza alta: el nulo es local.
    const CurvaturePoint& near = g.out[idx(6, 5, 5)];
    EXPECT_GT(near.confidence, 0.8f);  // espejo: 0.8262
    EXPECT_GT(near.weight, 0.0f);
    // Lejos del nulo, confianza alta.
    EXPECT_GT(g.out[idx(2, 5, 5)].confidence, 0.8f);  // espejo: 0.8263
}

// Gates de perfil y de malla: N0–N2 curvatura = 0; sin desplazamiento
// espacial no se reconstruye nada.
TEST(HcrCurvature, ProfileGateN0ToN2IsZero) {
    Grid g;
    for (size_t i = 0; i < g.phase.size(); ++i) {
        g.phase[i] = 0.0f;
        g.amplitude[i] = 1.0f;
    }
    for (uint32_t level = 0; level < 3; ++level) {
        for (auto& p : g.out) p = CurvaturePoint{1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f};
        EXPECT_FALSE(WavefrontCurvature::computeCurvature(g.volume(), params(), level,
                                                           g.out.data(), g.out.size()));
        for (const auto& p : g.out) {
            EXPECT_EQ(p.kappa, 0.0f);
            EXPECT_EQ(p.confidence, 0.0f);
            EXPECT_EQ(p.weight, 0.0f);
        }
    }
    EXPECT_FALSE(WavefrontCurvature::curvatureAvailable(0));
    EXPECT_FALSE(WavefrontCurvature::curvatureAvailable(2));
    EXPECT_TRUE(WavefrontCurvature::curvatureAvailable(3));
    EXPECT_TRUE(WavefrontCurvature::curvatureAvailable(4));
}

TEST(HcrCurvature, SingleMicrophoneRejected) {
    // Un micrófono único (1×1×1) no da desplazamiento espacial: rechazo.
    const float phase = 0.0f;
    const float amp = 1.0f;
    PhaseVolume v{&phase, &amp, 1, 1, 1, kH};
    CurvaturePoint out{};
    EXPECT_FALSE(
        WavefrontCurvature::computeCurvature(v, params(), kProfileN3, &out, 1));
    EXPECT_EQ(out.kappa, 0.0f);
    EXPECT_EQ(out.weight, 0.0f);
    // Una línea de puntos (nx = 2) tampoco es un volumen 3D.
    std::vector<float> ph(2 * 3 * 3, 0.0f);
    std::vector<float> am(2 * 3 * 3, 1.0f);
    std::vector<CurvaturePoint> o(2 * 3 * 3);
    PhaseVolume v2{ph.data(), am.data(), 2, 3, 3, kH};
    EXPECT_FALSE(
        WavefrontCurvature::computeCurvature(v2, params(), kProfileN3, o.data(), o.size()));
    // Paso cero o negativo: rechazo.
    Grid g;
    PhaseVolume v3{g.phase.data(), g.amplitude.data(), kN, kN, kN, 0.0f};
    EXPECT_FALSE(WavefrontCurvature::computeCurvature(v3, params(), kProfileN3,
                                                       g.out.data(), g.out.size()));
    // Punteros nulos y buffer corto: rechazo sin crash.
    EXPECT_FALSE(WavefrontCurvature::computeCurvature(PhaseVolume{}, params(), kProfileN3,
                                                       g.out.data(), g.out.size()));
    EXPECT_FALSE(WavefrontCurvature::computeCurvature(g.volume(), params(), kProfileN3,
                                                       nullptr, 0));
    EXPECT_FALSE(WavefrontCurvature::computeCurvature(g.volume(), params(), kProfileN3,
                                                       g.out.data(), 10));
}

// Peso efectivo: gate por umbral (spec §2: Q_κ bajo umbral ⇒ w_curv = 0).
TEST(HcrCurvature, EffectiveWeightGate) {
    EXPECT_EQ(WavefrontCurvature::effectiveWeight(0.10f, 0.20f, 0.25f), 0.0f);
    EXPECT_EQ(WavefrontCurvature::effectiveWeight(0.24f, 0.20f, 0.25f), 0.0f);
    EXPECT_NEAR(WavefrontCurvature::effectiveWeight(0.25f, 0.20f, 0.25f), 0.05f, 1e-6f);
    EXPECT_NEAR(WavefrontCurvature::effectiveWeight(0.80f, 0.20f, 0.25f), 0.16f, 1e-6f);
    EXPECT_NEAR(WavefrontCurvature::effectiveWeight(1.00f, 0.20f, 0.25f), 0.20f, 1e-6f);
    EXPECT_EQ(WavefrontCurvature::effectiveWeight(0.0f, 0.20f, 0.25f), 0.0f);
}

// Q_SNR: A = 0 ⇒ 0 exacto; A = a_ruido ⇒ 0.5; A ≫ a_ruido ⇒ ≈ 1.
TEST(HcrCurvature, SnrConfidence) {
    EXPECT_EQ(WavefrontCurvature::snrConfidence(0.0f, 1e-3f), 0.0f);
    EXPECT_NEAR(WavefrontCurvature::snrConfidence(1e-3f, 1e-3f), 0.5f, 1e-6f);
    EXPECT_GT(WavefrontCurvature::snrConfidence(1.0f, 1e-3f), 0.999f);
    EXPECT_EQ(WavefrontCurvature::snrConfidence(1.0f, 0.0f), 1.0f);
    EXPECT_EQ(WavefrontCurvature::snrConfidence(0.0f, 0.0f), 0.0f);
}

// Radio de curvatura: frente plano ⇒ infinito; κ = 2/3 ⇒ r = 3 m.
TEST(HcrCurvature, RadiusFromCurvature) {
    EXPECT_TRUE(std::isinf(WavefrontCurvature::radiusFromCurvature(0.0f)));
    EXPECT_TRUE(std::isinf(WavefrontCurvature::radiusFromCurvature(1e-7f)));
    EXPECT_NEAR(WavefrontCurvature::radiusFromCurvature(2.0f / 3.0f), 3.0f, 1e-5f);
    EXPECT_NEAR(WavefrontCurvature::radiusFromCurvature(-1.0f), 2.0f, 1e-6f);
    EXPECT_EQ(WavefrontCurvature::radiusFromCurvature(
                  std::numeric_limits<float>::quiet_NaN()),
              0.0f);
}

// Amplitud nullptr = amplitud 1 en todo punto (Q_SNR = 1).
TEST(HcrCurvature, NullAmplitudeMeansUnity) {
    Grid g;
    for (uint32_t z = 0; z < kN; ++z)
        for (uint32_t y = 0; y < kN; ++y)
            for (uint32_t x = 0; x < kN; ++x)
                g.phase[idx(x, y, z)] = wrapPhase(kK * coord(x));
    PhaseVolume v{g.phase.data(), nullptr, kN, kN, kN, kH};
    ASSERT_TRUE(
        WavefrontCurvature::computeCurvature(v, params(), kProfileN3, g.out.data(),
                                             g.out.size()));
    EXPECT_NEAR(g.out[idx(5, 5, 5)].kappa, 0.0f, 1e-3f);
    EXPECT_GT(g.out[idx(5, 5, 5)].confidence, 0.8f);
}
