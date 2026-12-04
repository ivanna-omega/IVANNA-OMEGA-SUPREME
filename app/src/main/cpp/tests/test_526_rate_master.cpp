// test_526_rate_master.cpp — RENDER A TASA MASTER (v2.5.526, Paso 5).
//
// Lo que verifica:
//   1. La cadena completa prepara y procesa a 96/192 kHz sin asserts,
//      NaN ni desbordes (FusedChain::prepare propaga a los 9 operadores).
//   2. Re-prepare 48k → 192k → 48k sin asserts y con salida finita.
//   3. Criterio Gemini Fase 2 EN EL DOMINIO DEL TIEMPO: la respuesta al
//      impulso del motor (NewPhysicsEngine, camino Volterra-Laguerre)
//      decae con el MISMO tau en ms a 48k y a 192k. La 525 ya fijó el
//      polo por fórmula (test_525_rate_384_phase2_3: tau 12.5 ms por
//      polo); aquí se mide el decaimiento REAL de la cola del impulso
//      (ajuste log-lineal de la envolvente) para que un coeficiente
//      re-derivado mal no se esconda tras la fórmula.
//
// Método del test 3: impulso 1.0 + ceros 0.5 s, motor enganchado
// (amount 1, volterraMix 1, kernel Genezi cargado, SIN cola de sala:
// loadGeneziVolterra solo, sin wakeV3Organs). La cola tras +20 ms del
// pico es el banco Laguerre (el smear STFT dura ~11 ms a 48k, ~2.7 ms
// a 192k); se ajusta ln(envolvente) vs t y tau = −1/pendiente.
// Tolerancia: tau en [8, 20] ms a ambas tasas y ratio 192k/48k en
// [0.7, 1.43] (±30% aprox, por el ajuste y el smear residual).
//
// Lo que NO verifica (caveats documentados en render_2112.cpp):
//   - El kernel .ivk1 (48 kHz, K=64) NO se re-muestrea: a 96k sus taps
//     cubren la mitad de tiempo. El polo es rate-aware, el kernel no.
//   - HRTF/SOFA a 96/192k sin verificar; TΩ STFT colapsa igual que el
//     HPSS (mitigación: TΩ OFF para renders). El header WAV a 96/192k
//     se verifica con el driver render_2112 --rate (no en este gtest).
#include <cmath>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/new_physics_engine.hpp"
#include "../fused/np483_defaults.hpp"

#include "ivanna_test_seed.hpp"

namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }

namespace {

using ivanna::fused::FusedChain;
using ivanna::newphys::kNp483Tri21Approx;
using ivanna::newphys::NewPhysicsControls;
using ivanna::newphys::NewPhysicsEngine;

bool allFiniteBounded(const std::vector<double>& v, double bound) {
    for (double x : v)
        if (!std::isfinite(x) || std::fabs(x) > bound) return false;
    return true;
}

void fillMusicLike(std::vector<double>& l, std::vector<double>& r, double fs) {
    static const double kFreqs[] = {220.0, 440.0, 880.0, 1750.0, 3500.0};
    static const double kAmps[] = {0.30, 0.22, 0.15, 0.09, 0.05};
    const std::size_t n = l.size();
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / fs;
        double sL = 0.0, sR = 0.0;
        for (int k = 0; k < 5; ++k) {
            sL += kAmps[k] * std::sin(2.0 * M_PI * kFreqs[k] * t);
            sR += kAmps[k] * std::sin(2.0 * M_PI * kFreqs[k] * t + 0.05 * k);
        }
        l[i] = 0.5 * sL;
        r[i] = 0.5 * sR;
    }
}

void runChainAt(double fs, std::vector<double>& l, std::vector<double>& r) {
    FusedChain chain;
    chain.prepare(fs);
    chain.setNeutral();
    const std::size_t n = static_cast<std::size_t>(fs);  // 1 s
    l.assign(n, 0.0);
    r.assign(n, 0.0);
    fillMusicLike(l, r, fs);
    // Impulso en el centro (discriminador OLA, no RMS por hop).
    l[n / 2] = 1.0;
    r[n / 2] = -0.8;
    chain.process(l.data(), r.data(), static_cast<int>(n));
}

// Tau (ms) de la cola del impulso por ajuste log-lineal de la envolvente.
// Devuelve -1 si la cola no es medible (falla la medición, no el motor).
// NOTA: el motor tiene rampa de wet de 15 ms (smoothWet_) y el bloque
// Klippel solo corre con vMix > 0: hay que pre-calentar con ceros antes
// del impulso, o el impulso pasa con vMix ≈ 0 y nunca entra al banco
// Laguerre (la cola medida sería cero y el test daría -1).
double impulseTailTauMs(double fs) {
    NewPhysicsEngine eng;
    eng.prepare(static_cast<float>(fs));
    if (!eng.loadGeneziVolterra(kNp483Tri21Approx, kNp483Tri21Approx)) return -1.0;
    NewPhysicsControls c;
    c.amount = 1.0f;
    c.volterraMix = 1.0f;
    c.hasMeasuredKernel = true;
    eng.setControls(c);
    constexpr int kBlock = 4096;
    // Pre-calentamiento: 0.1 s de ceros en bloques (smoothWet_ llega a 1.0).
    {
        std::vector<float> z(kBlock, 0.0f), zr(kBlock, 0.0f);
        const int warmBlocks = static_cast<int>(0.1 * fs / kBlock) + 1;
        for (int b = 0; b < warmBlocks; ++b) eng.process(z.data(), zr.data(), kBlock);
    }
    const std::size_t n = static_cast<std::size_t>(0.5 * fs);
    std::vector<float> l(n, 0.0f), r(n, 0.0f);
    l[0] = 1.0f;
    r[0] = 1.0f;
    for (std::size_t pos = 0; pos < n; pos += kBlock) {
        const int m = static_cast<int>(std::min<std::size_t>(kBlock, n - pos));
        eng.process(l.data() + pos, r.data() + pos, m);
    }

    // Pico y su índice (primeros 50 ms).
    const std::size_t peakWin = static_cast<std::size_t>(0.05 * fs);
    double peak = 0.0;
    std::size_t peakIdx = 0;
    for (std::size_t i = 0; i < peakWin && i < n; ++i) {
        const double a = std::max(std::fabs((double)l[i]), std::fabs((double)r[i]));
        if (a > peak) { peak = a; peakIdx = i; }
    }
    if (peak < 1e-6) return -1.0;

    // Envolvente en ventanas de 1 ms desde pico+20 ms hasta pico+150 ms.
    const double winSec = 0.001;
    const std::size_t winSamp = static_cast<std::size_t>(fs * winSec + 0.5);
    const std::size_t t0 = peakIdx + static_cast<std::size_t>(0.020 * fs);
    const std::size_t t1 = std::min(n, peakIdx + static_cast<std::size_t>(0.150 * fs));
    std::vector<double> ts, ys;
    for (std::size_t s = t0; s + winSamp <= t1; s += winSamp) {
        double m = 0.0;
        for (std::size_t i = s; i < s + winSamp; ++i)
            m = std::max(m, std::max(std::fabs((double)l[i]), std::fabs((double)r[i])));
        if (m > 1e-6) {  // por encima del piso de ruido float
            ts.push_back((static_cast<double>(s - peakIdx) / fs) * 1000.0);
            ys.push_back(std::log(m));
        }
    }
    if (ts.size() < 10) return -1.0;
    // Regresión lineal ln(env) = a + b*t (ms); tau = -1/b.
    double mt = 0.0, my = 0.0;
    for (std::size_t i = 0; i < ts.size(); ++i) { mt += ts[i]; my += ys[i]; }
    mt /= ts.size(); my /= ts.size();
    double sxy = 0.0, sxx = 0.0;
    for (std::size_t i = 0; i < ts.size(); ++i) {
        sxy += (ts[i] - mt) * (ys[i] - my);
        sxx += (ts[i] - mt) * (ts[i] - mt);
    }
    if (sxx <= 1e-12 || sxy >= 0.0) return -1.0;  // sin decaimiento medible
    return -1.0 / (sxy / sxx);
}

}  // namespace

TEST(RateMaster526, ChainPrepare96kFinite) {
    std::vector<double> l, r;
    runChainAt(96000.0, l, r);
    EXPECT_TRUE(allFiniteBounded(l, 10.0)) << "cadena a 96k: salida L no finita o desbordada";
    EXPECT_TRUE(allFiniteBounded(r, 10.0)) << "cadena a 96k: salida R no finita o desbordada";
}

TEST(RateMaster526, ChainPrepare192kFinite) {
    std::vector<double> l, r;
    runChainAt(192000.0, l, r);
    EXPECT_TRUE(allFiniteBounded(l, 10.0)) << "cadena a 192k: salida L no finita o desbordada";
    EXPECT_TRUE(allFiniteBounded(r, 10.0)) << "cadena a 192k: salida R no finita o desbordada";
}

TEST(RateMaster526, Reprepare48kTo192k) {
    FusedChain chain;
    std::vector<double> l, r;
    chain.prepare(48000.0);
    chain.setNeutral();
    l.assign(48000, 0.0);
    r.assign(48000, 0.0);
    fillMusicLike(l, r, 48000.0);
    chain.process(l.data(), r.data(), 48000);
    EXPECT_TRUE(allFiniteBounded(l, 10.0)) << "a 48k inicial: L no finita";
    chain.prepare(192000.0);
    const std::size_t n = static_cast<std::size_t>(192000.0);
    l.assign(n, 0.0);
    r.assign(n, 0.0);
    fillMusicLike(l, r, 192000.0);
    chain.process(l.data(), r.data(), static_cast<int>(n));
    EXPECT_TRUE(allFiniteBounded(l, 10.0)) << "tras re-prepare a 192k: L no finita";
    EXPECT_TRUE(allFiniteBounded(r, 10.0)) << "tras re-prepare a 192k: R no finita";
    chain.prepare(48000.0);
    l.assign(48000, 0.0);
    r.assign(48000, 0.0);
    fillMusicLike(l, r, 48000.0);
    chain.process(l.data(), r.data(), 48000);
    EXPECT_TRUE(allFiniteBounded(l, 10.0)) << "tras volver a 48k: L no finita";
    EXPECT_TRUE(allFiniteBounded(r, 10.0)) << "tras volver a 48k: R no finita";
}

TEST(RateMaster526, ImpulseDecayMs48kVs192k) {
    const double tau48 = impulseTailTauMs(48000.0);
    const double tau192 = impulseTailTauMs(192000.0);
    std::cout << "[rate-master-526] tau cola impulso: 48k=" << tau48
              << " ms, 192k=" << tau192 << " ms\n";
    ASSERT_GT(tau48, 0.0) << "cola del impulso no medible a 48k (medición inválida)";
    ASSERT_GT(tau192, 0.0) << "cola del impulso no medible a 192k (medición inválida)";
    EXPECT_GT(tau48, 8.0) << "tau 48k fuera de rango físico (esperado ~12.5 ms)";
    EXPECT_LT(tau48, 20.0) << "tau 48k fuera de rango físico (esperado ~12.5 ms)";
    EXPECT_GT(tau192, 8.0) << "tau 192k fuera de rango físico (esperado ~12.5 ms)";
    EXPECT_LT(tau192, 20.0) << "tau 192k fuera de rango físico (esperado ~12.5 ms)";
    const double ratio = tau192 / tau48;
    EXPECT_GT(ratio, 0.7) << "el decaimiento a 192k es mucho más rápido que a 48k (coeficiente no rate-aware)";
    EXPECT_LT(ratio, 1.43) << "el decaimiento a 192k es mucho más lento que a 48k";
}
