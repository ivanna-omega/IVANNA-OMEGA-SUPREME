// test_exciter_fused_path.cpp — EXCITER POR LA RUTA FUSIONADA (v2.5.525).
//
// Pregunta (auditoría Gemini 523 §7, verificada en render 2112): con
// exciter 0.0 vs 0.3 el render da bandas idénticas a 0.01 dB — ¿cableado
// roto o módulo estructuralmente débil?
//
// El módulo AISLADO está vivo (test_harmonic_exciter_fundamental:
// StillGeneratesHarmonics pasa: armónicos > -48 dBc a 3.5 kHz). Este test
// pasa el exciter por la ruta REAL (FusedControls → FusedDynamics →
// HarmonicExciter) y mide DOS cosas:
//   1. Tono puro 4 kHz, proyección de (out − dry) sobre f0/2f0/3f0:
//      si hay armónicos, el cableado está vivo (el wet llega al motor).
//   2. Señal tipo-música (suma de senos 220 Hz–3.5 kHz con AM lenta),
//      nulo entre exciter 0.0 y 0.3: si el nulo es profundo (< -40 dB),
//      el exciter NO mueve nada audible en música aunque el cableado
//      esté vivo → la falta es ESTRUCTURAL (la regresión de fundamental
//      se come el residuo en banda ancha), no de cableado.
//   3. Exciter 0.0 bit-exacto por FusedDynamics (congelar en 0.0 es seguro).
//
// Decisión 525 (SONIC, medida aquí, no heredada): ver el resultado de la
// corrida en el reporte de integración. Si (1) pasa y (2) reproduce el
// cero, el exciter se CONGELA en 0.0 en superficie (motor intacto).
#include <gtest/gtest.h>

#include "../fused/fused_dynamics.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "ivanna_test_seed.hpp"

namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }

namespace {

using ivanna::fused::FusedControls;
using ivanna::fused::FusedDynamics;

constexpr double kSr = 48000.0;
constexpr int kBlock = 512;
constexpr int kWarmup = 8;    // bloques descartados (convergencia wet/filtros)
constexpr int kWin = 16;      // bloques de análisis

// FusedDynamics con TODO neutro salvo el exciter (comp ratio 1, width 1,
// voice 0, safety 0): out − dry es EXACTAMENTE la contribución del exciter.
// (FusedDynamics no es copiable: se configura en sitio.)
void setupDynamics(FusedDynamics& d, float exciter) {
    d.prepare(kSr);
    FusedControls c;
    c.setNeutral();
    c.dynamics.exciter = exciter;
    d.setControls(c.dynamics);
}

// Genera `blocks` bloques de tono estéreo a f0 (ciclos enteros en la
// ventana de análisis) y devuelve la salida procesada (solo bloques de
// análisis) + la entrada seca correspondiente.
struct RunOut {
    std::vector<double> outL, dryL;
    double f0 = 0.0;
};

RunOut runTone(FusedDynamics& d, double fTarget, float amp, int blocks) {
    const int win = blocks * kBlock;
    const double f0 = std::round(fTarget * win / kSr) * kSr / win;
    RunOut r;
    r.f0 = f0;
    std::vector<double> L(kBlock), R(kBlock);
    long n = 0;
    for (int b = 0; b < kWarmup + blocks; ++b) {
        for (int i = 0; i < kBlock; ++i) {
            const double v = amp * std::sin(2.0 * M_PI * f0 * (double)(n++) / kSr);
            L[i] = R[i] = v;
        }
        d.process(L.data(), R.data(), kBlock);
        if (b >= kWarmup) {
            for (int i = 0; i < kBlock; ++i) {
                r.outL.push_back(L[i]);
                r.dryL.push_back(amp * std::sin(2.0 * M_PI * f0 *
                    (double)((b - kWarmup) * kBlock + i + (long)kWarmup * kBlock) / kSr));
            }
        }
    }
    return r;
}

// Proyección de (out − dry) sobre el armónico k de f0, relativa a `amp`.
double projectHarm(const RunOut& r, int k, double amp) {
    double re = 0.0, im = 0.0;
    const double off = (double)kWarmup * kBlock;
    for (size_t n = 0; n < r.outL.size(); ++n) {
        const double diff = r.outL[n] - r.dryL[n];
        const double w = 2.0 * M_PI * k * r.f0 * ((double)n + off) / kSr;
        re += diff * std::cos(w);
        im += diff * std::sin(w);
    }
    return 2.0 * std::sqrt(re * re + im * im) / (double)r.outL.size() / amp;
}

double rmsDb(const std::vector<double>& x) {
    double p = 0.0;
    for (double v : x) p += v * v;
    return 10.0 * std::log10(p / (double)x.size() + 1e-30);
}

}  // namespace

// 1) Cableado: el wet 0.3 llega al motor por la ruta fusionada.
TEST(ExciterFusedPath, PureToneGeneratesHarmonicsThroughFusedDynamics) {
    FusedDynamics d; setupDynamics(d, 0.3f);
    const RunOut r = runTone(d, 4000.0, 0.25f, kWin);  // -12 dBFS, como el render
    const double h2 = projectHarm(r, 2, 0.25);
    const double h3 = projectHarm(r, 3, 0.25);
    const double fund = projectHarm(r, 1, 0.25);
    const double harm = std::sqrt(h2 * h2 + h3 * h3);
    const double harmDbc = 20.0 * std::log10(harm + 1e-12);
    std::cout << "[exciter-fused] tono 4 kHz -12 dBFS wet 0.3: fund=" << fund
              << " H2=" << h2 << " H3=" << h3 << " harm=" << harm
              << " (" << harmDbc << " dBc)\n";
    // El módulo aislado da harm > 0.004 a 3.5 kHz; por la ruta fusionada
    // debe dar el mismo orden (drive 0.45 fijo en FusedDynamics).
    EXPECT_GT(harm, 0.004) << "H2=" << h2 << " H3=" << h3
                           << " — el wet NO llega al motor (cableado roto)";
    EXPECT_GT(harm, 2.0 * fund) << "los armónicos deben dominar a la fundamental";
}

// 2) Falta en música: nulo entre exciter 0.0 y 0.3 con señal tipo-música.
TEST(ExciterFusedPath, MusicLikeNullDepthIsDeep) {
    // Suma de senos 220 Hz–3.52 kHz (armónicos de un acorde) con AM lenta
    // (tremolo 0.7 Hz, profundidad 30%): contenido de banda ancha como
    // música, determinista, sin ruido de medida.
    const double freqs[] = {220.0, 330.0, 440.0, 660.0, 880.0, 1320.0, 1760.0, 2640.0, 3520.0};
    const double amps[] = {0.30, 0.22, 0.20, 0.15, 0.12, 0.09, 0.07, 0.05, 0.04};
    constexpr int kFreqs = 9;
    auto render = [&](float exciter) {
        FusedDynamics d; setupDynamics(d, exciter);
        std::vector<double> out;
        std::vector<double> L(kBlock), R(kBlock);
        long n = 0;
        for (int b = 0; b < kWarmup + kWin; ++b) {
            for (int i = 0; i < kBlock; ++i) {
                const double t = (double)(n++) / kSr;
                const double am = 1.0 + 0.3 * std::sin(2.0 * M_PI * 0.7 * t);
                double v = 0.0;
                for (int k = 0; k < kFreqs; ++k)
                    v += amps[k] * std::sin(2.0 * M_PI * freqs[k] * t);
                v *= am * 0.5;  // pico ~0.7, sin clipping
                L[i] = R[i] = v;
            }
            d.process(L.data(), R.data(), kBlock);
            if (b >= kWarmup)
                out.insert(out.end(), L.begin(), L.end());
        }
        return out;
    };
    const std::vector<double> out03 = render(0.3f);
    const std::vector<double> out00 = render(0.0f);
    ASSERT_EQ(out03.size(), out00.size());
    std::vector<double> diff(out03.size());
    for (size_t i = 0; i < diff.size(); ++i) diff[i] = out03[i] - out00[i];
    const double nullDb = rmsDb(diff) - rmsDb(out00);
    // Energía en la banda del exciter (> 3 kHz): HPF de 1 polo a 3 kHz.
    auto hpfEnergyDb = [](const std::vector<double>& x) {
        const double a = std::exp(-2.0 * M_PI * 3000.0 / kSr);
        double y = 0.0, p = 0.0, prev = 0.0;
        for (double v : x) {
            const double hp = v - prev + a * y;
            y = hp; prev = v;
            p += hp * hp;
        }
        return 10.0 * std::log10(p / (double)x.size() + 1e-30);
    };
    const double bandDeltaDb = hpfEnergyDb(out03) - hpfEnergyDb(out00);
    std::cout << "[exciter-fused] música: nulo 0.3-vs-0.0 = " << nullDb
              << " dB; delta energía >3 kHz = " << bandDeltaDb << " dB\n";
    // Reproducción de la falta del render: el exciter no mueve nada
    // audible en música (nulo profundo, delta de banda ~0.01 dB).
    EXPECT_LT(nullDb, -40.0) << "nulo poco profundo: el exciter SÍ mueve la música";
    EXPECT_LT(std::fabs(bandDeltaDb), 0.05) << "delta de banda audible";
}

// 3) Congelar en 0.0 es seguro: exciter 0.0 es bit-exacto por FusedDynamics.
TEST(ExciterFusedPath, ExciterZeroIsBitExact) {
    FusedDynamics d; setupDynamics(d, 0.0f);
    ASSERT_TRUE(d.isNeutral());
    const RunOut r = runTone(d, 4000.0, 0.25f, kWin);
    double maxDiff = 0.0;
    for (size_t i = 0; i < r.outL.size(); ++i)
        maxDiff = std::max(maxDiff, std::fabs(r.outL[i] - r.dryL[i]));
    EXPECT_EQ(maxDiff, 0.0) << "exciter 0.0 debe ser bit-exacto";
}
