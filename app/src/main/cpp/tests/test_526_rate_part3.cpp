// test_526_rate_part3.cpp — AUDITORÍA 3MUSES PARTE 3: MATEMÁTICAS Y TASAS.
//
// Dos secciones, NO mezclar:
//
//   SECCIÓN A — Arreglos de esta auditoría (deben pasar en main + copia):
//     A1  BEB: τ de envolvente en ms invariante con la tasa.
//     A2  BEB: cue transitorio Kalman con la escala calibrada (1/40).
//     A3  RirConvolver: fundido wet τ = 10 ms en ms a toda tasa.
//     A4  RirConvolver: BRIR sintetizada de 53.3 ms a toda tasa.
//     A5  Cadena NO neutra a 192k: finita y acotada (la 526 solo la
//         probaba en neutro: setNeutral() bypasea casi todo).
//
//   SECCIÓN B — Pins de huecos 192k/384k; RESUELTOS por las decisiones
//     de la auditoría (GORE 2026-12-10, con tope 192k de Esse).
//     B1  Volterra: rampa 8 ms a 192k — CERRADO por el parche-192
//         (VolterraH2Symmetric::setSampleRate, que el transductor
//         llama en prepare; el test lo llama igual que producción).
//     B2  NewPhysicsEngine: WOLA 512 fija ACEPTADA (ventana 2.67 ms,
//         cola 16 ms, bins 375 Hz @192k) — decisión: no se escala a
//         2048/512 (refactor grande de búferes std::array fijos;
//         documentado en new_physics_engine.hpp). El test fija el
//         comportamiento aceptado.
//     B3  FusedField/FusedResonator: tope 192k — CERRADO por topar
//         FusedChain::prepare a 192k (máximo coherente, decisión de
//         Esse). La cadena nunca pasa >192k a las hojas, así que
//         field/resonator corren a 192k, no a 48k. El test verifica
//         el tope de la cadena, no que las hojas acepten 384k.
#ifndef IVANNA_PZ1D_IVK1_PATH
#define IVANNA_PZ1D_IVK1_PATH ""
#endif

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_field.hpp"
#include "../fused/fused_resonator.hpp"
#include "../fused/new_physics_engine.hpp"
#include "../neuromorphic/biquad_envelope_bank.hpp"
#include "../neuromorphic/volterra_h2_symmetric.hpp"
#include "../spatial/RirConvolver.hpp"

#include "ivanna_test_seed.hpp"

namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }

namespace {

using ivanna::BiquadEnvelopeBank;
using ivanna::dsp::VolterraH2Symmetric;
using ivanna::dsp::VolterraLoadPolicy;
using ivanna::dsp::VolterraLoadStatus;
using ivanna::fused::FusedChain;
using ivanna::fused::FusedControls;
using ivanna::fused::FusedField;
using ivanna::fused::FusedResonator;
using ivanna::newphys::NewPhysicsEngine;

// τ en ms de un coeficiente one-pole por muestra a una tasa dada.
double tauMsFromAlpha(double alpha, double fs) {
    if (alpha <= 0.0 || alpha >= 1.0) return -1.0;
    return -1.0 / std::log(1.0 - alpha) / fs * 1000.0;
}

bool allFiniteBounded(const std::vector<double>& v, double bound) {
    for (double x : v)
        if (!std::isfinite(x) || std::fabs(x) > bound) return false;
    return true;
}

std::vector<std::uint8_t> readFileBytes(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const std::streamsize n = in.tellg();
    if (n <= 0) return {};
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(n));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(buf.data()), n)) return {};
    return buf;
}

}  // namespace

// ── SECCIÓN A ─────────────────────────────────────────────────────────────

TEST(RatePart3, BebEnvelopeTauMsInvariant) {
    BiquadEnvelopeBank bank48, bank192, bank384;
    bank48.init(48000);
    bank192.init(192000);
    bank384.init(384000);
    // τ históricas a 48k: ataque 20.83 ms, release 2.083 ms.
    const double atk48 = tauMsFromAlpha(bank48.env_attack, 48000.0);
    const double rel48 = tauMsFromAlpha(bank48.env_release, 48000.0);
    const double atk192 = tauMsFromAlpha(bank192.env_attack, 192000.0);
    const double rel192 = tauMsFromAlpha(bank192.env_release, 192000.0);
    const double atk384 = tauMsFromAlpha(bank384.env_attack, 384000.0);
    const double rel384 = tauMsFromAlpha(bank384.env_release, 384000.0);
    std::cout << "[rate-part3] BEB tau ataque ms: 48k=" << atk48
              << " 192k=" << atk192 << " 384k=" << atk384
              << "; release ms: 48k=" << rel48 << " 192k=" << rel192
              << " 384k=" << rel384 << "\n";
    EXPECT_NEAR(atk48, 20.8333, 0.5);
    EXPECT_NEAR(rel48, 2.08333, 0.2);
    EXPECT_NEAR(atk192, atk48, 0.5) << "el ataque a 192k debe durar lo mismo en ms que a 48k";
    EXPECT_NEAR(rel192, rel48, 0.2) << "el release a 192k debe durar lo mismo en ms que a 48k";
    EXPECT_NEAR(atk384, atk48, 0.5);
    EXPECT_NEAR(rel384, rel48, 0.2);
}

TEST(RatePart3, BebKalmanTransientCueScale) {
    // El Kalman global se asienta con 0.5 s de silencio; luego un
    // escalón 0 -> 0.8 (mono). Con la escala calibrada 1/40 el cue
    // transitorio T debe responder (~0.3); con la escala vieja 1/5000
    // daba ~0.003 (el refinado Kalman estaba muerto).
    BiquadEnvelopeBank bank;
    bank.init(48000);
    for (int i = 0; i < 24000; ++i) bank.extract(0.0f, 0.0f);
    float maxT = 0.0f;
    for (int i = 0; i < 400; ++i) {
        const auto c = bank.extract(0.8f, 0.8f);
        if (c.T > maxT) maxT = c.T;
    }
    std::cout << "[rate-part3] BEB cue transitorio max tras escalon 0->0.8: " << maxT << "\n";
    EXPECT_GT(maxT, 0.05f) << "el cue Kalman debe responder al ataque (escala 1/40 calibrada)";
    EXPECT_LT(maxT, 1.5f) << "el cue no debe saturarse";
}

TEST(RatePart3, RirWetFadeTauMsInvariant) {
    // El fundido wet es un one-pole por muestra con τ = 10 ms:
    // tras procesar τ ms de señal con setWetDry(1), wetNow() debe
    // estar en 1−1/e ≈ 0.632. Antes del arreglo el coeficiente era
    // fijo a 48000: a 192k el fundido duraba 2.5 ms (tras 2.5 ms ya
    // estaba en 0.632, y tras 10 ms en ~0.98).
    // NOTA: medirlo por la envolvente de audio NO sirve: load()
    // normaliza la IR (quita-DC + escala de energía), así que la
    // ganancia del wet no es 1.0 y la mezcla dry/wet apenas se mueve;
    // se lee wetNow() directo (telemetría añadida para el test).
    auto measureWetNowAfterTau = [](double fs) {
        Ivanna::RirConvolver rir;
        rir.setSampleRate(static_cast<int>(fs));
        std::vector<float> ir(512, 0.0f);
        ir[0] = 1.0f;
        rir.load(ir.data(), ir.data(), 512);
        rir.setWetDry(1.0f);
        const int n = static_cast<int>(0.010 * fs);  // 10 ms = 1τ
        std::vector<double> l(n, 0.0), r(n, 0.0);
        for (int i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / fs;
            l[i] = 0.5 * std::sin(2.0 * M_PI * 1000.0 * t);
            r[i] = l[i];
        }
        rir.process(l.data(), r.data(), n);
        return rir.wetNow();
    };
    const double w48 = measureWetNowAfterTau(48000.0);
    const double w192 = measureWetNowAfterTau(192000.0);
    const double w384 = measureWetNowAfterTau(384000.0);
    std::cout << "[rate-part3] RIR wetNow tras 10 ms (1 tau, diseno 0.632): 48k="
              << w48 << " 192k=" << w192 << " 384k=" << w384 << "\n";
    EXPECT_NEAR(w48, 0.632, 0.05);
    EXPECT_NEAR(w192, 0.632, 0.05) << "el fundido wet a 192k es 4x más rápido (coef. 48000 fijo)";
    EXPECT_NEAR(w384, 0.632, 0.05);
}

TEST(RatePart3, RirBrirLengthMsInvariant) {
    // La BRIR sintetizada (RT60 0.34 s) se trunca a su tope: la cola
    // audible debe durar ~53 ms a toda tasa (antes: 53 ms @48k,
    // 13 ms @192k porque el tope era 2560 muestras fijas).
    auto measureTailMs = [](double fs) {
        Ivanna::RirConvolver rir;
        rir.synthesizeMasterStudioBrir(0.34f, static_cast<int>(fs));
        rir.setWetDry(1.0f);
        const std::size_t n = static_cast<std::size_t>(0.3 * fs);
        std::vector<double> l(n, 0.0), r(n, 0.0);
        l[0] = 1.0;
        r[0] = 1.0;
        rir.process(l.data(), r.data(), static_cast<int>(n));
        std::size_t last = 0;
        for (std::size_t i = 0; i < n; ++i)
            if (std::fabs(l[i]) > 1e-3 || std::fabs(r[i]) > 1e-3) last = i;
        return static_cast<double>(last) / fs * 1000.0;
    };
    const double tail48 = measureTailMs(48000.0);
    const double tail192 = measureTailMs(192000.0);
    std::cout << "[rate-part3] BRIR cola audible ms: 48k=" << tail48 << " 192k=" << tail192 << "\n";
    // La cola audible es la IR (53.3 ms) más ~1 bloque de latencia
    // del overlap-save (10.7 ms @48k, 2.7 ms @192k): rango [45, 70].
    EXPECT_GT(tail48, 45.0);
    EXPECT_LT(tail48, 70.0);
    EXPECT_GT(tail192, 45.0) << "la BRIR a 192k se trunca a ~13 ms (tope fijo 2560 muestras)";
    EXPECT_LT(tail192, 70.0);
    const double ratio = tail192 / tail48;
    EXPECT_GT(ratio, 0.7);
    EXPECT_LT(ratio, 1.43);
}

TEST(RatePart3, ChainNonNeutral192kFinite) {
    // La 526 solo probaba la cadena a 192k en neutro (setNeutral()
    // bypasea casi todo). Aquí va con controles reales prendidos.
    FusedControls c;
    c.spatial.amount = 1.0f;
    c.spatial.azimuthDeg = 30.0f;
    c.spatial.distanceM = 1.0f;
    c.spatial.hrtfWet = 0.5f;
    c.field.amount = 0.5f;
    c.field.omniAmount = 0.5f;
    c.field.phiAmount = 0.5f;
    c.listenerRoom.roomWet = 0.22f;
    c.transducer.correction = 1.0f;
    c.tonal.curve = 1;
    c.tonal.lowDb = 2.0f;
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compThresholdDb = -12.0f;
    c.dynamics.safety = 1.0f;
    c.brain.mode = 0;
    c.brain.adaptation = 1.0f;
    c.clamp();
    for (double fs : {48000.0, 192000.0}) {
        FusedChain chain;
        chain.prepare(fs);
        chain.setControls(c);
        const std::size_t n = static_cast<std::size_t>(fs);
        std::vector<double> l(n, 0.0), r(n, 0.0);
        static const double kFreqs[] = {220.0, 440.0, 880.0, 1750.0, 3500.0};
        static const double kAmps[] = {0.30, 0.22, 0.15, 0.09, 0.05};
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
        l[n / 2] = 1.0;
        r[n / 2] = -0.8;
        chain.process(l.data(), r.data(), static_cast<int>(n));
        EXPECT_TRUE(allFiniteBounded(l, 10.0)) << "cadena no neutra a " << fs << " Hz: L no finita o desbordada";
        EXPECT_TRUE(allFiniteBounded(r, 10.0)) << "cadena no neutra a " << fs << " Hz: R no finita o desbordada";
    }
}

// ── SECCIÓN B (pins de huecos resueltos por decisión; deben pasar) ──────

TEST(RatePart3, VolterraEnvelopeRampMs192k) {
    // La envolvente de transición del Volterra (8 ms ataque) se
    // configura con fs fija 48000 en el ctor y nada la re-configura:
    // a 192k la rampa dura 2 ms reales en vez de 8 ms. El parche-192
    // lo cubre con VolterraH2Symmetric::setSampleRate(), que el
    // transductor llama en prepare (antes de cargar el kernel) y que
    // este test llama igual que producción.
    const auto pkg = readFileBytes(IVANNA_PZ1D_IVK1_PATH);
    ASSERT_FALSE(pkg.empty()) << "falta el .ivk1: " << IVANNA_PZ1D_IVK1_PATH;
    auto measureRampMs = [&](double fs) {
        VolterraH2Symmetric v(64, 2);
        v.setSampleRate(fs);  // como FusedTransducer::prepare
        v.setEnabled(false);
        VolterraLoadPolicy prod;
        if (v.loadKernelPackage(pkg.data(), pkg.size(), prod) != VolterraLoadStatus::Ok)
            return -1.0;
        v.setEnabled(true);
        // Seno 100 Hz, amp 0.3; bloques de 128: la ganancia publicada
        // sube 0 -> 1 con la rampa de ataque (8 ms diseñados).
        std::vector<float> in(256), out(256);
        for (std::size_t i = 0; i < in.size(); i += 2) {
            const double t = static_cast<double>(i / 2) / fs;
            in[i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 100.0 * t));
            in[i + 1] = in[i];
        }
        int samples = 0;
        for (int b = 0; b < 64; ++b) {
            v.processInterleaved(in.data(), out.data(), 128, 2);
            samples += 128;
            if (v.currentTransitionGain() >= 0.99f) break;
        }
        if (v.currentTransitionGain() < 0.99f) return -1.0;
        return static_cast<double>(samples) / fs * 1000.0;
    };
    const double ramp48 = measureRampMs(48000.0);
    const double ramp192 = measureRampMs(192000.0);
    std::cout << "[rate-part3] Volterra rampa ataque ms: 48k=" << ramp48
              << " 192k=" << ramp192 << " (diseno: 8 ms a toda tasa)\n";
    ASSERT_GT(ramp48, 0.0) << "no se midió la rampa a 48k";
    EXPECT_NEAR(ramp48, 8.0, 2.0);
    ASSERT_GT(ramp192, 0.0) << "no se midió la rampa a 192k";
    EXPECT_NEAR(ramp192, 8.0, 2.0)
        << "la envolvente Volterra a 192k dura 2 ms (fs fija 48000 en el ctor)";
}

TEST(RatePart3, NpeStftWindowAndRoomTailMs192k) {
    // NewPhysicsEngine: STFT N=512/hop=128 y cola de sala UPOLA de
    // 24 particiones x 128 son fijas EN MUESTRAS. A 192k la ventana
    // es 2.67 ms (resolución 375 Hz) y la cola de sala 16 ms.
    // DECISIÓN (GORE 2026-12-10, auditoría Parte 1): WOLA 512 fija
    // ACEPTADA — no se escala a 2048/512 (refactor grande de búferes
    // std::array fijos; documentado en new_physics_engine.hpp). Este
    // test fija el comportamiento aceptado (si alguien escala la STFT
    // en el futuro, el test lo detecta).
    const double winMs192 = static_cast<double>(NewPhysicsEngine::kFftSize) / 192000.0 * 1000.0;
    const double tailMs192 = static_cast<double>(NewPhysicsEngine::kRoomParts) *
                             static_cast<double>(NewPhysicsEngine::kHopSize) / 192000.0 * 1000.0;
    const double binHz192 = 192000.0 / static_cast<double>(NewPhysicsEngine::kFftSize);
    std::cout << "[rate-part3] NPE a 192k: ventana=" << winMs192 << " ms, cola sala="
              << tailMs192 << " ms, bin=" << binHz192 << " Hz\n";
    EXPECT_NEAR(winMs192, 2.6667, 0.05) << "la ventana STFT es 2.67 ms a 192k (WOLA 512 fija, aceptada)";
    EXPECT_NEAR(tailMs192, 16.0, 0.5) << "la cola de sala es 16 ms a 192k (UPOLA fija, aceptada)";
    EXPECT_NEAR(binHz192, 375.0, 5.0) << "la resolución de bin es 375 Hz a 192k (WOLA 512 fija, aceptada)";
}

TEST(RatePart3, FieldResonatorRate384k) {
    // Tope de cadena 192 kHz (decisión de Esse 2026-12-10: 192 es el
    // tope; FusedChain::prepare topa a 192000). Las hojas FusedField
    // y FusedResonator topan a 192000 por su cuenta; la cadena nunca
    // les pasa más de 192k, así que corren a 192k, no a 48k. Este test
    // verifica el tope de la cadena: prepare(384000) deja field y
    // resonator a 192000.
    FusedChain chain;
    chain.prepare(384000.0);
    std::cout << "[rate-part3] Cadena tras prepare(384000): field="
              << chain.field().sampleRate()
              << " resonator=" << chain.resonator().sampleRate() << "\n";
    EXPECT_DOUBLE_EQ(chain.field().sampleRate(), 192000.0)
        << "la cadena debe topar a 192k, no dejar field a 48k";
    EXPECT_DOUBLE_EQ(chain.resonator().sampleRate(), 192000.0)
        << "la cadena debe topar a 192k, no dejar resonator a 48k";
    // Y a 192k directo, las hojas corren a 192k.
    FusedField field;
    field.prepare(192000.0);
    EXPECT_DOUBLE_EQ(field.sampleRate(), 192000.0);
    FusedResonator reson;
    reson.prepare(192000.0);
    EXPECT_DOUBLE_EQ(reson.sampleRate(), 192000.0);
}
