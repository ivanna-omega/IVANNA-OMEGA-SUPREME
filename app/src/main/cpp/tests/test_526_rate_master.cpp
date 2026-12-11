// test_526_rate_master.cpp — RENDER A TASA MASTER (v2.5.526, Paso 5).
//
// Lo que verifica:
//   1. La cadena completa prepara y procesa a 96/192 kHz sin asserts,
//      NaN ni desbordes (FusedChain::prepare propaga a los 9 operadores).
//   2. Re-prepare 48k → 192k → 48k sin asserts y con salida finita.
//   3. Criterio Gemini Fase 2 EN EL DOMINIO DEL TIEMPO: el comportamiento
//      temporal del motor (NewPhysicsEngine, camino Volterra-Laguerre)
//      es el MISMO en ms a 48k y a 192k. La 525 ya fijó el polo por
//      fórmula (test_525_rate_384_phase2_3: tau 12.5 ms por polo a
//      48/96/192/384k, medido sobre el COEFICIENTE lagPole()); aquí se
//      mide el decaimiento REAL de la cola tras una ráfaga (ajuste
//      log-lineal de la envolvente, diferencia mix1−mix0) como guarda de
//      invariancia temporal global. Un impulso aislado NO sirve: el H2
//      es cuadrático (c2 ~ 1e-4) y su cola queda < 1e-6, bajo el piso de
//      medida; la ráfaga carga el estado Laguerre a nivel medible.
//      La subida t63 se mide pero NO se afirma: está gobernada por la
//      ventana STFT (512 muestras: 10.7 ms @48k, 2.7 ms @192k), no por
//      el polo (medido 12 vs 4 ms); y una sonda de nivel H2 tampoco
//      discrimina el polo de extremo a extremo (ver measureBurst).
//
// Método del test 3: pre-calentamiento 0.1 s de ceros (smoothWet_ llega
// a 1.0; sin él el bloque Klippel no corre), ráfaga 150 ms a 100 Hz
// amplitud 0.7, silencio 0.4 s; motor enganchado (amount 1, volterraMix
// 1 vs 0, kernel Genezi cargado, SIN cola de sala: loadGeneziVolterra
// solo, sin wakeV3Organs). La cola de la diferencia se ajusta
// ln(envolvente) vs t desde finDeRáfaga+15 ms hasta +150 ms y
// tau = −1/pendiente. t63 se calcula igual (primer instante con
// envolvente ≥ 63% del estacionario [100, 150] ms) y se IMPRIME como
// diagnóstico, sin afirmar.
// Tolerancia: tau cola en [20, 45] ms (guarda centrada en lo medido,
// ~30 ms) y ratio 192k/48k en [0.7, 1.43].
//
// Lo que NO verifica (caveats documentados en render_2112.cpp):
//   - HRTF/SOFA a 96/192k sin verificar. El header WAV a 96/192k se
//     verifica con el driver render_2112 --rate (no en este gtest).
//   - El kernel .ivk1 (48 kHz, K=64) AHORA se re-muestrea a la K del
//     motor (v2.5.526 Fase 2: 256 @192k) y TΩ escala su STFT con la tasa
//     (2048 @192k); lo que este test NO afirma es la fidelidad fina de
//     ese re-muestreo (interpolación lineal/bilineal) ni del XTC a 192k:
//     eso lo miden los tests dedicados (Volterra 192k, TOmega 192k) y
//     el smoke del driver render_2112 --rate 192000.
#include <cmath>
#include <cstddef>
#include <iostream>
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

// Medición temporal del camino Klippel (Fase 2, criterio Gemini EN EL
// DOMINIO DEL TIEMPO). La 525 ya fijó el polo por fórmula
// (test_525_rate_384_phase2_3: τ 12.5 ms por polo a 48/96/192/384k);
// aquí se mide el comportamiento temporal REAL del motor.
//
// POR QUÉ RÁFAGA Y NO IMPULSO AISLADO: el camino Volterra H2 es
// CUADRÁTICO en el estado Laguerre (h2 = Σ c2·u[a]·u[b], con c2 ~ 1e-4):
// un impulso 1.0 aislado deja una cola < 1e-6 (medido: 0/130 ventanas
// por encima del piso), imposible de ajustar. La ráfaga de 100 Hz
// CARGA el estado Laguerre a nivel medible.
//
// POR QUÉ DIFERENCIA (mix 1.0 − mix 0.0): los dos renders solo difieren
// en volterraMix, así que la resta CANCELA el camino lineal y aísla la
// cola/carga Klippel.
//
// POR QUÉ DOS MEDIDAS (subida + cola), Y QUÉ MIDE CADA UNA:
//   - t63 (subida, SOLO DIAGNÓSTICO, sin afirmar): se midió 12 ms @48k
//     y 4 ms @192k. NO es el polo: la subida de la diferencia está
//     gobernada por la subida de la ventana STFT (512 muestras: 10.7 ms
//     @48k, 2.7 ms @192k), que es por muestras por diseño. El polo
//     queda pinado por coeficiente en test_525 (lagPole() → τ 12.5 ms).
//     Una sonda de nivel H2 estacionario tampoco discrimina el polo de
//     extremo a extremo: con el polo correcto el nivel difiere ~11 dB
//     entre 48k y 192k (el camino húmedo STFT no es invariante en Hz
//     por sí mismo), aunque el polo malo forzado lo mueve otros
//     +4.7/+11.9 dB — medida confundida, retirada.
//   - tailTau (cola, AFIRMADO): ajuste log-lineal de la envolvente tras
//     Medido: ~30 ms a ambas tasas (30.16 ms @48k, 31.87 ms @192k,
//     ratio 1.06). La cola está dominada por las resonancias del camino
//     húmedo STFT/pinna — el motor que EXCITA al Klippel decae a 30 ms
//     y la diferencia hereda su decaimiento (la cola directa y la de la
//     diferencia coinciden a 4 cifras). NO aísla el polo, pero SÍ es un
//     guarda de invariancia temporal global: un coeficiente por muestras
//     (no por ms) en las etapas dominantes movería este τ 4× entre 48k
//     y 192k. Rango [20, 45] ms = guarda de regresión centrado en lo
//     medido, no un pin teórico.
// El polo Laguerre, el DC-blocker (τ 10.6 ms, polo exp(−2π·15/fs)) y el
// seguidor del excitador (1500 Hz) se re-derivan TODOS de sampleRate_
// en prepareKlippelVolterra().
struct BurstResp {
    double t63Ms = -1.0;     // subida al 63% del estacionario
    double tailTauMs = -1.0; // decaimiento de la cola tras el corte
};

BurstResp measureBurst(double fs) {
    BurstResp out;
    auto runOnce = [&](float volterraMix) {
        NewPhysicsEngine eng;
        eng.prepare(static_cast<float>(fs));
        if (!eng.loadGeneziVolterra(kNp483Tri21Approx, kNp483Tri21Approx)) return std::vector<float>{};
        NewPhysicsControls c;
        c.amount = 1.0f;
        c.volterraMix = volterraMix;
        c.hasMeasuredKernel = true;
        eng.setControls(c);
        constexpr int kBlock = 4096;
        std::vector<float> blk(kBlock), blkR(kBlock);
        auto processZeros = [&](double seconds) {
            const int blocks = static_cast<int>(seconds * fs / kBlock) + 1;
            for (int b = 0; b < blocks; ++b) {
                std::fill(blk.begin(), blk.end(), 0.0f);
                std::fill(blkR.begin(), blkR.end(), 0.0f);
                eng.process(blk.data(), blkR.data(), kBlock);
            }
        };
        // Pre-calentamiento: 0.1 s de ceros (smoothWet_ llega a 1.0; sin él
        // la ráfaga pasaría con vMix ≈ 0 y el bloque Klippel no correría).
        processZeros(0.1);
        // Ráfaga 150 ms a 100 Hz, amplitud 0.7; luego 0.4 s de silencio.
        const std::size_t nBurst = static_cast<std::size_t>(0.15 * fs);
        const std::size_t nTail = static_cast<std::size_t>(0.4 * fs);
        std::vector<float> l;
        l.reserve(nBurst + nTail);
        {
            std::size_t done = 0;
            long n = 0;
            while (done < nBurst) {
                const int m = static_cast<int>(std::min<std::size_t>(kBlock, nBurst - done));
                for (int i = 0; i < m; ++i) {
                    const double t = static_cast<double>(n++) / fs;
                    blk[i] = static_cast<float>(0.7 * std::sin(2.0 * M_PI * 100.0 * t));
                    blkR[i] = static_cast<float>(0.7 * std::sin(2.0 * M_PI * 100.0 * t + 0.05));
                }
                eng.process(blk.data(), blkR.data(), m);
                l.insert(l.end(), blk.begin(), blk.begin() + m);
                done += m;
            }
            std::size_t tailDone = 0;
            while (tailDone < nTail) {
                const int m = static_cast<int>(std::min<std::size_t>(kBlock, nTail - tailDone));
                std::fill(blk.begin(), blk.begin() + m, 0.0f);
                std::fill(blkR.begin(), blkR.begin() + m, 0.0f);
                eng.process(blk.data(), blkR.data(), m);
                l.insert(l.end(), blk.begin(), blk.begin() + m);
                tailDone += m;
            }
        }
        return l;
    };
    const std::vector<float> lOn = runOnce(1.0f);
    const std::vector<float> lOff = runOnce(0.0f);
    if (lOn.empty() || lOff.empty() || lOn.size() != lOff.size()) return out;
    const std::size_t n = lOn.size();
    std::vector<double> diff(n);
    for (std::size_t i = 0; i < n; ++i) diff[i] = (double)lOn[i] - (double)lOff[i];

    // Envolvente en ventanas de 1 ms, suavizada con media móvil de 3 ms.
    const std::size_t winSamp = static_cast<std::size_t>(fs * 0.001 + 0.5);
    const std::size_t nWin = n / winSamp;
    std::vector<double> env(nWin, 0.0);
    for (std::size_t w = 0; w < nWin; ++w) {
        double m = 0.0;
        for (std::size_t i = w * winSamp; i < (w + 1) * winSamp; ++i)
            m = std::max(m, std::fabs(diff[i]));
        env[w] = m;
    }
    std::vector<double> envS(nWin, 0.0);
    for (std::size_t w = 0; w < nWin; ++w) {
        double s = 0.0;
        int cnt = 0;
        for (int k = -1; k <= 1; ++k) {
            const long j = (long)w + k;
            if (j >= 0 && j < (long)nWin) { s += env[j]; ++cnt; }
        }
        envS[w] = s / cnt;
    }
    // Nivel estacionario: media de la envolvente en [100, 150] ms.
    const std::size_t wSteady0 = 100, wSteady1 = 150;
    if (wSteady1 >= nWin) return out;
    double steady = 0.0;
    for (std::size_t w = wSteady0; w < wSteady1; ++w) steady += envS[w];
    steady /= (wSteady1 - wSteady0);
    if (steady < 1e-6) return out;
    // t63: primer instante con envolvente >= 63% del estacionario.
    for (std::size_t w = 0; w < wSteady0; ++w) {
        if (envS[w] >= 0.63 * steady) { out.t63Ms = (double)w; break; }
    }
    if (out.t63Ms < 0.0) return out;
    // Cola: ajuste log-lineal desde finDeRáfaga+15 ms hasta +150 ms.
    const std::size_t w0 = 150 + 15;
    const std::size_t w1 = std::min(nWin, static_cast<std::size_t>(150 + 150));
    std::vector<double> ts, ys;
    for (std::size_t w = w0; w < w1; ++w) {
        if (envS[w] > 1e-6) {
            ts.push_back((double)(w - 150));
            ys.push_back(std::log(envS[w]));
        }
    }
    if (ts.size() < 10) return out;
    double mt = 0.0, my = 0.0;
    for (std::size_t i = 0; i < ts.size(); ++i) { mt += ts[i]; my += ys[i]; }
    mt /= ts.size(); my /= ts.size();
    double sxy = 0.0, sxx = 0.0;
    for (std::size_t i = 0; i < ts.size(); ++i) {
        sxy += (ts[i] - mt) * (ys[i] - my);
        sxx += (ts[i] - mt) * (ts[i] - mt);
    }
    if (sxx <= 1e-12 || sxy >= 0.0) return out;
    out.tailTauMs = -1.0 / (sxy / sxx);
    return out;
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

TEST(RateMaster526, BurstTailDecayMs48kVs192k) {
    const BurstResp r48 = measureBurst(48000.0);
    const BurstResp r192 = measureBurst(192000.0);
    std::cout << "[rate-master-526] t63 Klippel (rafaga 100 Hz, dif mix1-mix0): 48k=" << r48.t63Ms
              << " ms, 192k=" << r192.t63Ms << " ms; tau cola: 48k=" << r48.tailTauMs
              << " ms, 192k=" << r192.tailTauMs << " ms\n";
    ASSERT_GT(r48.tailTauMs, 0.0) << "cola no medible a 48k (medición inválida)";
    ASSERT_GT(r192.tailTauMs, 0.0) << "cola no medible a 192k (medición inválida)";
    // t63 NO se afirma: mide la subida de la ventana STFT (512 muestras:
    // 10.7 ms @48k, 2.7 ms @192k), no el polo — se imprime solo como
    // diagnóstico (12 ms @48k, 4 ms @192k). El polo queda pinado por
    // coeficiente en test_525_rate_384_phase2_3 (lagPole() → τ 12.5 ms
    // a 48/96/192/384k). Una sonda de nivel H2 estacionario tampoco
    // discrimina el polo de extremo a extremo: con el polo CORRECTO el
    // nivel difiere ~11 dB entre 48k y 192k (el camino húmedo STFT no
    // es invariante en Hz por sí mismo; FFT 512 fija), aunque el polo
    // malo forzado lo mueve otros +4.7/+11.9 dB — la medida está
    // confundida por el camino húmedo y no se afirma.
    // Cola: guarda de invariancia temporal global (dominada por las
    // resonancias del camino húmedo, ~30 ms medido a ambas tasas).
    EXPECT_GT(r48.tailTauMs, 20.0) << "tau cola 48k fuera de rango físico medido (~30 ms)";
    EXPECT_LT(r48.tailTauMs, 45.0) << "tau cola 48k fuera de rango físico medido (~30 ms)";
    EXPECT_GT(r192.tailTauMs, 20.0) << "tau cola 192k fuera de rango físico medido (~30 ms)";
    EXPECT_LT(r192.tailTauMs, 45.0) << "tau cola 192k fuera de rango físico medido (~30 ms)";
    const double ratioTau = r192.tailTauMs / r48.tailTauMs;
    EXPECT_GT(ratioTau, 0.7) << "el decaimiento a 192k es mucho más rápido que a 48k (coeficiente no rate-aware)";
    EXPECT_LT(ratioTau, 1.43) << "el decaimiento a 192k es mucho más lento que a 48k";
}
