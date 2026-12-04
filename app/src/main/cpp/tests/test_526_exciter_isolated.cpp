// test_526_exciter_isolated.cpp — EXCITER AISLADO A NIVEL FusedChain (v2.5.526).
//
// PIN DE LA DECISIÓN 525 (ítem 4), NO UN BUG. La 525 midió que el exciter
// está MUERTO estructural en música (nulo 0.3-vs-0.0 de −67.65 dB a nivel
// FusedDynamics, test_exciter_fused_path) y lo CONGELÓ en 0.0 en superficie
// con el motor intacto. Este test fija ESA afirmación a nivel de la cadena
// COMPLETA con los controles reales del combo3t de 2112 (los del render
// publicado): exciter 0.0 vs 0.3 deben dar aire y correlación L/R idénticos
// dentro de tolerancia, porque si el exciter moviera algo audible en el
// render, este test lo cazaría.
//
// Si este test se pone en rojo, NO significa "hay que arreglar el exciter":
// significa que la decisión 525 (congelado por muerto estructural) dejó de
// ser cierta y hay que re-medir antes de tocar nada. Arreglar el exciter
// exigiría rediseñar el objeto (×24.7 en amplitud, ~3% THD — descartado
// en la 525) y es trabajo psicoacústico IMD, fuera de alcance.
//
// Métricas (las del análisis de renders Fase A, check2.py):
//   - nulo 0.3-vs-0.0 en dB (misma barra que test_exciter_fused_path: -40 dB).
//   - aire: energía 4–8 kHz (biquad pasa-altos RBJ a 4 kHz, Q 0.7071);
//     el render 522 midió bandas idénticas a 0.01 dB; aquí la tolerancia
//     es 0.05 dB (5× más laxa que la medida, aún estricta).
//   - dCorr: corrLR(out 0.3) − corrLR(out 0.0) (check2.py); tolerancia 0.005.
// Señal tipo-música: suma de 9 senos 220 Hz–3.5 kHz con AM lenta (0.7 Hz),
// estéreo con leve descorrelación L/R. Sin HRTF medida ni kernel .ivk1 en
// host (igual que el render: el loader falla y cae al HRTF sintetizado;
// Volterra usa su kernel por defecto) — el test compara 0.0 vs 0.3 sobre
// la MISMA cadena, así que esos fallbacks se cancelan en la diferencia.
#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "ivanna_test_seed.hpp"

namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }

namespace {

using ivanna::fused::FusedChain;
using ivanna::fused::FusedControls;

constexpr double kSr = 48000.0;
constexpr int kBlock = 4096;

// Controles combo3t de 2112 (render-full-combo3t.log: ORBE 0.7, HOLOS 0.35,
// PHI 0.4, VOLTERRA 0.2, ROOMWET 0.08, NEURO 0.3, TOMEGA 0; EQ re-afinada
// low −1.92 / presence 2.5; compresor −14 dB; split bypass). El exciter es
// el parámetro bajo prueba (0.0 = congelado 525, 0.3 = valor viejo 522).
FusedControls combo3tControls(float exciter) {
    FusedControls c;  // defaults del struct
    c.spatial.amount = 0.7f;
    c.spatial.azimuthDeg = 0.0f;
    c.spatial.distanceM = 0.35f;
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.amount = 0.35f;     // HOLOS
    c.field.phiAmount = 0.4f;   // Phi
    c.listenerRoom.rt60Sec = 0.34f;
    c.listenerRoom.roomWet = 0.08f;
    c.transducer.correction = 0.2f;  // Volterra
    c.tonal.curve = 1;               // Harman 2018
    c.tonal.trimDb = 0.0f;
    c.tonal.lowDb = -1.92f;
    c.tonal.midDb = -0.83f;
    c.tonal.highDb = 0.25f;
    c.tonal.presenceDb = 2.5f;
    c.dynamics.compThresholdDb = -14.0f;
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compAttackMs = 5.0f;
    c.dynamics.compReleaseMs = 100.0f;
    c.dynamics.exciter = exciter;
    c.split.transientAmount = 0.0f;
    c.split.tonalAmount = 1.0f;
    c.brain.adaptation = 0.3f;  // NEURO
    c.tOmegaEnabled = false;    // IVANNA_TOMEGA=0 (slot 68, sonido sin TΩ)
    c.clamp();
    return c;
}

// Señal tipo-música: 9 senos con AM lenta, estéreo levemente descorrelado.
void fillMusic(std::vector<double>& l, std::vector<double>& r, std::size_t n) {
    static const double kFreqs[] = {220.0, 330.0, 440.0, 550.0, 700.0,
                                    880.0, 1100.0, 1750.0, 3500.0};
    static const double kAmps[] = {0.30, 0.22, 0.20, 0.15, 0.12,
                                   0.09, 0.07, 0.05, 0.04};
    l.assign(n, 0.0);
    r.assign(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const double amL = 1.0 + 0.3 * std::sin(2.0 * M_PI * 0.7 * t);
        const double amR = 1.0 + 0.3 * std::sin(2.0 * M_PI * 0.7 * t + 0.9);
        double sL = 0.0, sR = 0.0;
        for (int k = 0; k < 9; ++k) {
            const double ph = 2.0 * M_PI * kFreqs[k] * t;
            sL += kAmps[k] * std::sin(ph);
            sR += kAmps[k] * std::sin(ph + 0.05 * k);
        }
        l[i] = 0.5 * amL * sL;
        r[i] = 0.5 * amR * sR;
    }
}

// Render por la cadena completa: 1 s de pre-roll de silencio (fundido de
// modo + rampas) + 2 s de música. Devuelve la salida de la música.
std::vector<double> renderChain(float exciter, std::vector<double>& outR) {
    FusedChain chain;
    chain.prepare(kSr);
    chain.setControls(combo3tControls(exciter));
    std::vector<double> z(static_cast<std::size_t>(kSr), 0.0);
    chain.process(z.data(), z.data(), static_cast<int>(z.size()));
    std::vector<double> l, r;
    fillMusic(l, r, static_cast<std::size_t>(2.0 * kSr));
    std::vector<double> bl(kBlock), br(kBlock);
    std::vector<double> oL, oR;
    for (std::size_t pos = 0; pos < l.size(); pos += kBlock) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlock, l.size() - pos));
        std::copy(l.begin() + pos, l.begin() + pos + n, bl.begin());
        std::copy(r.begin() + pos, r.begin() + pos + n, br.begin());
        chain.process(bl.data(), br.data(), n);
        oL.insert(oL.end(), bl.begin(), bl.begin() + n);
        oR.insert(oR.end(), br.begin(), br.begin() + n);
    }
    outR = oR;
    return oL;
}

double rmsOf(const std::vector<double>& x, std::size_t from = 0) {
    double p = 0.0;
    for (std::size_t i = from; i < x.size(); ++i) p += x[i] * x[i];
    return std::sqrt(p / static_cast<double>(x.size() - from));
}

double rmsDb(const std::vector<double>& x, std::size_t from = 0) {
    return 20.0 * std::log10(rmsOf(x, from) + 1e-30);
}

// Energía 4–8 kHz ("aire"): biquad pasa-altos RBJ a 4 kHz, Q 0.7071.
double airDb(const std::vector<double>& x, std::size_t from) {
    const double w0 = 2.0 * M_PI * 4000.0 / kSr;
    const double alpha = std::sin(w0) / (2.0 * 0.7071);
    const double cw = std::cos(w0);
    const double b0 = (1.0 + cw) / 2.0, b1 = -(1.0 + cw), b2 = (1.0 + cw) / 2.0;
    const double a0 = 1.0 + alpha, a1 = -2.0 * cw, a2 = 1.0 - alpha;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0, p = 0.0;
    for (std::size_t i = from; i < x.size(); ++i) {
        const double y = (b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0;
        x2 = x1; x1 = x[i]; y2 = y1; y1 = y;
        p += y * y;
    }
    return 10.0 * std::log10(p / static_cast<double>(x.size() - from) + 1e-30);
}

// Correlación L/R de Pearson sobre la ventana de medida.
double corrLR(const std::vector<double>& l, const std::vector<double>& r,
              std::size_t from) {
    double sl = 0.0, sr = 0.0, slr = 0.0, sll = 0.0, srr = 0.0;
    const double n = static_cast<double>(l.size() - from);
    for (std::size_t i = from; i < l.size(); ++i) {
        sl += l[i]; sr += r[i]; slr += l[i] * r[i];
        sll += l[i] * l[i]; srr += r[i] * r[i];
    }
    const double num = n * slr - sl * sr;
    const double den = std::sqrt((n * sll - sl * sl) * (n * srr - sr * sr));
    return den > 1e-30 ? num / den : 0.0;
}

bool allFiniteBounded(const std::vector<double>& v, double bound) {
    for (double x : v)
        if (!std::isfinite(x) || std::fabs(x) > bound) return false;
    return true;
}

}  // namespace

// PIN 525: con controles combo3t, exciter 0.0 ≡ 0.3 en música (nulo
// profundo, aire y dCorr idénticos). El cableado está vivo (lo prueba
// test_exciter_fused_path a nivel dynamics); aquí se fija que a nivel
// cadena el exciter no mueve nada audible.
TEST(ExciterIsolated526, Combo3tMusicNullIsDeep) {
    std::vector<double> r00, r03;
    const std::vector<double> l00 = renderChain(0.0f, r00);
    const std::vector<double> l03 = renderChain(0.3f, r03);
    ASSERT_EQ(l00.size(), l03.size());
    ASSERT_TRUE(allFiniteBounded(l00, 10.0)) << "salida exciter 0.0 no finita o desbordada";
    ASSERT_TRUE(allFiniteBounded(l03, 10.0)) << "salida exciter 0.3 no finita o desbordada";

    // Ventana de medida: último 1.5 s (se descartan 0.5 s de enganche).
    const std::size_t from = static_cast<std::size_t>(0.5 * kSr);
    std::vector<double> diff(l00.size() - from);
    for (std::size_t i = from; i < l00.size(); ++i) diff[i - from] = l03[i] - l00[i];
    const double nullDb = rmsDb(diff) - rmsDb(l00, from);
    const double dAirDb = airDb(l03, from) - airDb(l00, from);
    const double dCorr = corrLR(l03, r03, from) - corrLR(l00, r00, from);
    std::cout << "[exciter-526] combo3t musica: nulo 0.3-vs-0.0 = " << nullDb
              << " dB, aire 0.0=" << airDb(l00, from) << " dB aire 0.3="
              << airDb(l03, from) << " dB (d=" << dAirDb << " dB), dCorr="
              << dCorr << "\n";
    EXPECT_LT(nullDb, -40.0) << "nulo poco profundo: el exciter SI mueve la musica a nivel cadena";
    EXPECT_LT(std::fabs(dAirDb), 0.05) << "el aire cambia con el exciter";
    EXPECT_LT(std::fabs(dCorr), 0.005) << "la correlacion L/R cambia con el exciter";
}
