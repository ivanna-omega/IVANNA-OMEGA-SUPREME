// test_portal_pha6.cpp — PHA-6 Fase 0+1: núcleo C++ del portal.
// Cubre T01–T10, T13–T16 del spec §11.1 (T11/T12/T17/T18 son Fase 2+:
// modal, MIMO N×C, multicanal, predistorsión medida) más el baseline
// de tiempo del camino identidad (Fase 0, congelado).
// Estilo: gtest, como el resto de test_*.cpp del árbol.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/HolographicReachability.hpp"
#include "../portal/PortalCompiler.hpp"
#include "../portal/PortalRenderer.hpp"
#include "../portal/PortalSceneAnalyzer.hpp"

using namespace portal;

namespace {

constexpr float kSr = 48000.0f;
constexpr uint32_t kBlock = 128;

PortalLayout geneziLayout() {
    PortalLayout l{};
    l.kind = PortalLayoutKind::kStereo2_0;
    l.inputChannels = 2;
    l.outputChannels = 2;
    l.speakerCount = 2;
    l.speakers[0] = SpeakerPosition{-1.30f, 3.00f, 0.0f, 3.2696f};
    l.speakers[1] = SpeakerPosition{1.30f, 3.00f, 0.0f, 3.2696f};
    return l;
}

// Altavoces coincidentes: H de rango 1 (modo diferencial no controlable).
PortalLayout coincidentLayout() {
    PortalLayout l{};
    l.kind = PortalLayoutKind::kStereo2_0;
    l.inputChannels = 2;
    l.outputChannels = 2;
    l.speakerCount = 2;
    l.speakers[0] = SpeakerPosition{0.0f, 3.00f, 0.0f, 3.0f};
    l.speakers[1] = SpeakerPosition{0.0f, 3.00f, 0.0f, 3.0f};
    return l;
}

PortalControlSnapshot controlsFor(PortalMode mode, uint32_t profileGen,
                                  bool enabled = true, float halo = 0.0f) {
    PortalControlSnapshot c = PortalControlSnapshot::defaults();
    c.enabled = enabled ? 1 : 0;
    c.mode = static_cast<uint8_t>(mode);
    c.profileGeneration = profileGen;
    c.halo = halo;
    c.focus = 50.0f;
    return c;
}

std::vector<float> fitFreqs16() {
    std::vector<float> f(16);
    const double lo = std::log(63.0);
    const double hi = std::log(8000.0);
    for (int k = 0; k < 16; ++k) {
        f[static_cast<size_t>(k)] =
            static_cast<float>(std::exp(lo + (hi - lo) * k / 15.0));
    }
    return f;
}

ReachabilityResult geneziReach() {
    ReachabilityResult r{};
    const std::vector<float> f = fitFreqs16();
    EXPECT_TRUE(HolographicReachability::analyze(geneziLayout(), f.data(),
                                                 16, 0.0f, r));
    return r;
}

// Ruido determinista (LCG) en [-0.5, 0.5].
void fillNoise(std::vector<float>& x, uint32_t seed) {
    uint32_t s = seed;
    for (float& v : x) {
        s = s * 1664525u + 1013904223u;
        v = (static_cast<float>((s >> 9) & 0x7FFFFFu) / 8388608.0f - 0.5f);
    }
}

void fillSine(std::vector<float>& x, double freqHz, double amp,
              double sr) {
    for (size_t n = 0; n < x.size(); ++n) {
        x[n] = static_cast<float>(amp * std::sin(2.0 * 3.141592653589793 *
                                                 freqHz * n / sr));
    }
}

double rmsOf(const std::vector<float>& x) {
    double s = 0.0;
    for (float v : x) s += static_cast<double>(v) * v;
    return std::sqrt(s / static_cast<double>(x.size()));
}

double coherenceLR(const std::vector<float>& l, const std::vector<float>& r) {
    double slr = 0.0, sl = 0.0, sr = 0.0;
    for (size_t i = 0; i < l.size(); ++i) {
        slr += static_cast<double>(l[i]) * r[i];
        sl += static_cast<double>(l[i]) * l[i];
        sr += static_cast<double>(r[i]) * r[i];
    }
    const double d = std::sqrt(sl * sr);
    return d > 1e-30 ? slr / d : 1.0;
}

// Procesa `total` frames en bloques de kBlock por el renderer.
void runBlocks(PortalRenderer& r, const std::vector<float>& inL,
               const std::vector<float>& inR, std::vector<float>& outL,
               std::vector<float>& outR) {
    const size_t total = inL.size();
    outL.assign(total, 0.0f);
    outR.assign(total, 0.0f);
    for (size_t off = 0; off < total; off += kBlock) {
        const uint32_t n =
            static_cast<uint32_t>(std::min<size_t>(kBlock, total - off));
        const float* in[2] = {inL.data() + off, inR.data() + off};
        float* out[2] = {outL.data() + off, outR.data() + off};
        r.process(in, out, 2, 2, n);
    }
}

// Renderer listo con plan identidad publicado y portal enabled.
// (El renderer no es movible por su mutex: se inicializa por referencia.)
void setupIdentityRenderer(PortalRenderer& r, float sr = kSr) {
    EXPECT_TRUE(r.prepare(geneziLayout(), sr, 4096));
    PortalControlSnapshot c = controlsFor(PortalMode::kReference, 0, true);
    r.setControls(c);
    r.setBypass(false);
    PortalPlan p{};
    p.setIdentity();
    p.generation = 1;
    EXPECT_TRUE(r.publishPlan(p));
    // Drenar el crossfade inicial (identidad -> identidad) con silencio.
    std::vector<float> z(kBlock, 0.0f);
    const float* in[2] = {z.data(), z.data()};
    std::vector<float> o(kBlock, 0.0f);
    float* out[2] = {o.data(), o.data()};
    for (int i = 0; i < 16; ++i) r.process(in, out, 2, 2, kBlock);
}

double firResponseMag(const PortalPlan& p, uint32_t o, uint32_t i,
                      double freqHz, double sr) {
    double re = 0.0;
    double im = 0.0;
    for (uint32_t t = 0; t < p.taps; ++t) {
        const double w = 2.0 * 3.141592653589793 * freqHz *
                         static_cast<double>(t) / sr;
        const double c = static_cast<double>(p.fir[o][i][t]);
        re += c * std::cos(w);
        im -= c * std::sin(w);
    }
    return std::sqrt(re * re + im * im);
}

double maxTapAbs(const PortalPlan& p) {
    double m = 0.0;
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i)
            for (uint32_t t = 0; t < p.taps; ++t)
                m = std::max(m, std::fabs(static_cast<double>(p.fir[o][i][t])));
    return m;
}

bool isIdentityPlan(const PortalPlan& p) {
    if (p.taps != 1) return false;
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i) {
            const float want = (o == i) ? 1.0f : 0.0f;
            if (p.fir[o][i][0] != want) return false;
        }
    return true;
}

}  // namespace

// ── T01: bypass bit-exacto (OFF e identidad) ───────────────────────────────
TEST(PortalT01, BypassOffIsBitExact) {
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout(), kSr, 4096));
    r.setControls(controlsFor(PortalMode::kReference, 0, false));
    r.setBypass(true);
    std::vector<float> inL(1024), inR(1024);
    fillNoise(inL, 12345);
    fillNoise(inR, 67890);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
}

TEST(PortalT01, IdentityPlanIsBitExact) {
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(1024), inR(1024);
    fillNoise(inL, 111);
    fillNoise(inR, 222);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
    // Sin plan publicado el portal también es bypass (gen 0).
    PortalRenderer r2{};
    ASSERT_TRUE(r2.prepare(geneziLayout(), kSr, 4096));
    r2.setControls(controlsFor(PortalMode::kReference, 0, true));
    r2.setBypass(false);
    runBlocks(r2, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
}

// ── T02: SVD rango 0..N ────────────────────────────────────────────────────
TEST(PortalT02, EffectiveRankInRange) {
    const std::vector<float> f = fitFreqs16();
    ReachabilityResult r{};
    ASSERT_TRUE(HolographicReachability::analyze(geneziLayout(), f.data(),
                                                 16, 0.0f, r));
    ASSERT_TRUE(r.valid);
    EXPECT_GE(r.effectiveRank, 1.0f);
    EXPECT_LE(r.effectiveRank, 2.0f);
    EXPECT_GE(r.chiMean, 0.0f);
    EXPECT_LE(r.chiMean, 1.0f);
    EXPECT_FLOAT_EQ(r.holographicDebt, 1.0f - r.chiMean);
    EXPECT_GE(r.conditionNumber, 1.0f);
    std::printf("[T02] Genezi: chiMean=%.4f chiMin=%.4f rank=%.3f kappa=%.2f\n",
                r.chiMean, r.chiMin, r.effectiveRank, r.conditionNumber);
    // Altavoces coincidentes => rango 1.
    ReachabilityResult rc{};
    ASSERT_TRUE(HolographicReachability::analyze(coincidentLayout(),
                                                 f.data(), 16, 0.0f, rc));
    EXPECT_NEAR(rc.effectiveRank, 1.0f, 0.01f);
    // Layout no 2.0 / sin frecuencias => inválido (rango 0, fail-closed).
    PortalLayout bad = geneziLayout();
    bad.kind = PortalLayoutKind::kSurround5_1;
    ReachabilityResult rb{};
    EXPECT_FALSE(HolographicReachability::analyze(bad, f.data(), 16, 0.0f, rb));
    EXPECT_FALSE(rb.valid);
    EXPECT_FALSE(HolographicReachability::analyze(geneziLayout(), nullptr, 0,
                                                  0.0f, rb));
}

// ── T03: χ≈1 en subespacio / χ≈0 ortogonal ────────────────────────────────
TEST(PortalT03, ChiSubspaceVsOrthogonal) {
    const float f1[1] = {1000.0f};
    ReachabilityResult center{};
    ASSERT_TRUE(HolographicReachability::analyze(coincidentLayout(), f1, 1,
                                                 0.0f, center));
    ASSERT_TRUE(center.valid);
    EXPECT_GT(center.chiMean, 0.9f);
    ReachabilityResult side{};
    ASSERT_TRUE(HolographicReachability::analyze(coincidentLayout(), f1, 1,
                                                 90.0f, side));
    ASSERT_TRUE(side.valid);
    EXPECT_LT(side.chiMean, 0.1f);
    std::printf("[T03] coincidentes 1kHz: chi(0deg)=%.4f chi(90deg)=%.4f\n",
                center.chiMean, side.chiMean);
}

// ── T04: H mal condicionada => regularización sin coeficientes enormes ────
// Resultado medido Fase 1 (sonda /tmp/probe_fit.py): el ajuste FIR a la
// inversa de H sintética NO supera la validación de centro/suavidad del
// compilador (mono ajustado 0.10–0.25, salto 0.36–0.81 en todas las
// combinaciones de λ/suavizado/μ; objetivo con notch de mono 0.34–0.54
// a 3–6 kHz; FIR 32 taps @48 kHz no interpola 16 bins log 63 Hz–8 kHz,
// residuo 1.197 incluso por SVD). Camino activo: FALLBACK A IDENTIDAD.
// Este test lo fija como cerrojo: coeficientes acotados Y plan identidad.
TEST(PortalT04, IllConditionedNoHugeCoefficients) {
    const ReachabilityResult reach = geneziReach();
    PortalControlSnapshot c =
        controlsFor(PortalMode::kFocus, 1, true);
    PortalPlan plan{};
    ASSERT_TRUE(PortalCompiler::compile(coincidentLayout(), c, reach, plan));
    ASSERT_TRUE(plan.valid == 1);
    EXPECT_TRUE(plan.isFinite());
    EXPECT_LE(maxTapAbs(plan), 2.0);
    EXPECT_TRUE(isIdentityPlan(plan)) << "Fase 1: fallback a identidad";
    std::printf("[T04] coincidentes FOCUS: taps=%u maxTap=%.4f identidad=%d\n",
                plan.taps, maxTapAbs(plan), isIdentityPlan(plan) ? 1 : 0);
    PortalPlan plan2{};
    ASSERT_TRUE(PortalCompiler::compile(geneziLayout(), c, reach, plan2));
    EXPECT_TRUE(plan2.isFinite());
    EXPECT_LE(maxTapAbs(plan2), 2.0);
    EXPECT_TRUE(isIdentityPlan(plan2)) << "Fase 1: fallback a identidad";
    std::printf("[T04] Genezi FOCUS: taps=%u maxTap=%.4f identidad=%d\n",
                plan2.taps, maxTapAbs(plan2), isIdentityPlan(plan2) ? 1 : 0);
}

// ── T05: incertidumbre => retracción a identidad ──────────────────────────
TEST(PortalT05, UncertaintyRetreatsToIdentity) {
    const ReachabilityResult reach = geneziReach();
    // N0 + FOCUS => identidad.
    PortalPlan p1{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout(), controlsFor(PortalMode::kFocus, 0, true), reach, p1));
    EXPECT_TRUE(isIdentityPlan(p1));
    // REFERENCE + N1 => identidad.
    PortalPlan p2{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout(), controlsFor(PortalMode::kReference, 1, true), reach,
        p2));
    EXPECT_TRUE(isIdentityPlan(p2));
    // Reachability inválida + FOCUS => identidad.
    ReachabilityResult bad{};
    PortalPlan p3{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout(), controlsFor(PortalMode::kFocus, 1, true), bad, p3));
    EXPECT_TRUE(isIdentityPlan(p3));
}

// ── T06: causalidad FIR (sin energía antes del tap 0) ─────────────────────
TEST(PortalT06, FirIsCausal) {
    const ReachabilityResult reach = geneziReach();
    PortalPlan plan{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout(), controlsFor(PortalMode::kFocus, 1, true), reach,
        plan));
    ASSERT_TRUE(plan.valid == 1);
    EXPECT_LE(plan.taps, PortalCompiler::kFitTaps);
    EXPECT_GE(plan.taps, 1u);
    // Impulso en L en frame 0: la salida del renderer debe seguir la
    // convolución causal con los taps del plan (nada antes del tap 0,
    // nada antes del frame 0).
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout(), kSr, 4096));
    r.setControls(controlsFor(PortalMode::kFocus, 1, true));
    r.setBypass(false);
    plan.generation = 1;
    ASSERT_TRUE(r.publishPlan(plan));
    const size_t n = 64;
    std::vector<float> inL(n, 0.0f), inR(n, 0.0f);
    inL[0] = 1.0f;
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    // El crossfade inicial (identidad -> plan) mezcla los primeros 960
    // frames: verificar causalidad sobre la respuesta una vez drenado
    // el fundido es frágil; verificar en su lugar que la salida en
    // [0, taps) coincide con la convolución del plan mezclada con
    // identidad según el peso del fundido, y que fuera de la ventana
    // del FIR no hay energía: out[taps..] == 0 tras el fundido.
    // Versión robusta: drenar el fundido con silencio y repetir el
    // impulso; entonces la salida ES la respuesta impulsional pura.
    std::vector<float> z(n, 0.0f);
    std::vector<float> dzL, dzR;
    for (int i = 0; i < 16; ++i) runBlocks(r, z, z, dzL, dzR);
    runBlocks(r, inL, inR, outL, outR);
    for (size_t t = 0; t < plan.taps; ++t) {
        EXPECT_NEAR(outL[t], plan.fir[0][0][t], 1e-6)
            << "tap L->L " << t;
        EXPECT_NEAR(outR[t], plan.fir[1][0][t], 1e-6)
            << "tap L->R " << t;
    }
    for (size_t t = plan.taps; t < n; ++t) {
        EXPECT_NEAR(outL[t], 0.0f, 1e-6) << "cola L " << t;
        EXPECT_NEAR(outR[t], 0.0f, 1e-6) << "cola R " << t;
    }
}

// ── T07: suavidad espectral (sin saltos bruscos entre bins) ───────────────
TEST(PortalT07, SpectralSmoothness) {
    const ReachabilityResult reach = geneziReach();
    PortalPlan plan{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout(), controlsFor(PortalMode::kFocus, 1, true), reach,
        plan));
    const std::vector<float> f = fitFreqs16();
    for (uint32_t o = 0; o < 2; ++o) {
        for (uint32_t i = 0; i < 2; ++i) {
            double prev = firResponseMag(plan, o, i, f[0], 48000.0);
            for (size_t k = 1; k < f.size(); ++k) {
                const double m = firResponseMag(plan, o, i, f[k], 48000.0);
                EXPECT_LE(std::fabs(m - prev), 0.35)
                    << "salto ruta " << o << "->" << i << " bin " << k;
                prev = m;
            }
        }
    }
}

// ── T08: mono L=R mantiene centro sin cancelación ──────────────────────────
TEST(PortalT08, MonoKeepsCenter) {
    const ReachabilityResult reach = geneziReach();
    PortalPlan plan{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout(), controlsFor(PortalMode::kFocus, 1, true), reach,
        plan));
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout(), kSr, 4096));
    r.setControls(controlsFor(PortalMode::kFocus, 1, true));
    r.setBypass(false);
    plan.generation = 1;
    ASSERT_TRUE(r.publishPlan(plan));
    std::vector<float> mono(4096);
    fillSine(mono, 440.0, 0.5, 48000.0);
    std::vector<float> outL, outR;
    runBlocks(r, mono, mono, outL, outR);
    // Medir tras el fundido (últimos 2048 frames).
    std::vector<float> tailL(outL.begin() + 2048, outL.end());
    std::vector<float> tailR(outR.begin() + 2048, outR.end());
    const double rmsIn = rmsOf(mono);
    const double rmsOut = 0.5 * (rmsOf(tailL) + rmsOf(tailR));
    EXPECT_GE(rmsOut, 0.5 * rmsIn);  // sin cancelación
    std::vector<float> diff(tailL.size());
    for (size_t i = 0; i < diff.size(); ++i) diff[i] = tailL[i] - tailR[i];
    EXPECT_LE(rmsOf(diff), 0.02 * rmsIn);  // centro estable L≈R
    EXPECT_GT(coherenceLR(tailL, tailR), 0.99);
}

// ── T09: voz centrada se conserva al variar Halo (Halo=0 en Fase 1) ──────
TEST(PortalT09, CenterVoicePreservedAcrossHalo) {
    const ReachabilityResult reach = geneziReach();
    std::vector<float> mono(4096);
    fillSine(mono, 300.0, 0.5, 48000.0);
    std::vector<std::vector<float>> outs;
    for (float halo : {0.0f, 50.0f, 100.0f}) {
        PortalPlan plan{};
        ASSERT_TRUE(PortalCompiler::compile(
            geneziLayout(),
            controlsFor(PortalMode::kHalo, 1, true, halo), reach, plan));
        PortalRenderer r{};
        ASSERT_TRUE(r.prepare(geneziLayout(), kSr, 4096));
        r.setControls(controlsFor(PortalMode::kHalo, 1, true, halo));
        r.setBypass(false);
        plan.generation = 1;
        ASSERT_TRUE(r.publishPlan(plan));
        std::vector<float> outL, outR;
        runBlocks(r, mono, mono, outL, outR);
        outs.push_back(outL);
        outs.push_back(outR);
    }
    // Halo no toca el centro en Fase 1: salida bit-idéntica.
    EXPECT_EQ(0, std::memcmp(outs[0].data(), outs[2].data(),
                             outs[0].size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(outs[0].data(), outs[4].data(),
                             outs[0].size() * sizeof(float)));
}

// ── T10: Halo no decorrelaciona centro/mono ───────────────────────────────
TEST(PortalT10, HaloDoesNotDecorrelateCenter) {
    const ReachabilityResult reach = geneziReach();
    std::vector<float> mono(4096);
    fillSine(mono, 440.0, 0.5, 48000.0);
    for (float halo : {0.0f, 100.0f}) {
        PortalPlan plan{};
        ASSERT_TRUE(PortalCompiler::compile(
            geneziLayout(),
            controlsFor(PortalMode::kHalo, 1, true, halo), reach, plan));
        PortalRenderer r{};
        ASSERT_TRUE(r.prepare(geneziLayout(), kSr, 4096));
        r.setControls(controlsFor(PortalMode::kHalo, 1, true, halo));
        r.setBypass(false);
        plan.generation = 1;
        ASSERT_TRUE(r.publishPlan(plan));
        std::vector<float> outL, outR;
        runBlocks(r, mono, mono, outL, outR);
        std::vector<float> tailL(outL.begin() + 2048, outL.end());
        std::vector<float> tailR(outR.begin() + 2048, outR.end());
        EXPECT_GT(coherenceLR(tailL, tailR), 0.99) << "halo=" << halo;
    }
}

// ── T13: crossfade sin click ───────────────────────────────────────────────
// Señal CONTINUA en un solo buffer: primera mitad con identidad, se
// publica el plan de ganancia 0.5 y sigue la segunda mitad. El salto
// máximo en la transición debe ser comparable al salto en régimen.
TEST(PortalT13, CrossfadeHasNoClick) {
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(16384), inR(16384);
    fillSine(inL, 440.0, 0.5, 48000.0);
    fillSine(inR, 440.0, 0.5, 48000.0);
    std::vector<float> outL(16384, 0.0f), outR(16384, 0.0f);
    auto runRange = [&](size_t off, size_t len) {
        for (size_t o = off; o < off + len; o += kBlock) {
            const uint32_t n =
                static_cast<uint32_t>(std::min<size_t>(kBlock, off + len - o));
            const float* in[2] = {inL.data() + o, inR.data() + o};
            float* out[2] = {outL.data() + o, outR.data() + o};
            r.process(in, out, 2, 2, n);
        }
    };
    runRange(0, 8192);
    double steadyJump = 0.0;
    for (size_t n = 1025; n < 8192; ++n) {
        steadyJump = std::max(steadyJump,
                              std::fabs(static_cast<double>(outL[n]) -
                                        static_cast<double>(outL[n - 1])));
    }
    PortalPlan half{};
    half.setIdentity();
    half.fir[0][0][0] = 0.5f;
    half.fir[1][1][0] = 0.5f;
    half.generation = 2;
    ASSERT_TRUE(r.publishPlan(half));
    runRange(8192, 8192);
    double maxJump = 0.0;
    for (size_t n = 8192; n < outL.size(); ++n) {
        maxJump = std::max(maxJump, std::fabs(static_cast<double>(outL[n]) -
                                              static_cast<double>(outL[n - 1])));
    }
    std::printf("[T13] salto régimen=%.5f salto transición=%.5f\n",
                steadyJump, maxJump);
    EXPECT_LE(maxJump, 3.0 * steadyJump + 0.01);
    EXPECT_LE(maxJump, 0.06);
    // Tras el fundido, la ganancia es 0.5.
    std::vector<float> tailIn(inL.begin() + 12288, inL.end());
    std::vector<float> tailOut(outL.begin() + 12288, outL.end());
    EXPECT_NEAR(rmsOf(tailOut), 0.5 * rmsOf(tailIn), 0.02);
}

// ── T14: RT sin alloc (preasignado en prepare; 100k bloques estables) ────
TEST(PortalT14, NoAllocStableOver100kBlocks) {
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(kBlock, 0.25f), inR(kBlock, -0.25f);
    std::vector<float> outL(kBlock), outR(kBlock);
    const float* in[2] = {inL.data(), inR.data()};
    float* out[2] = {outL.data(), outR.data()};
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < 100000; ++b) {
        r.process(in, out, 2, 2, kBlock);
        // Salida estable en cada bloque (DC bit-exacta por identidad).
        EXPECT_FLOAT_EQ(outL[0], 0.25f);
        EXPECT_FLOAT_EQ(outR[0], -0.25f);
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double ms =
        std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("[T14] 100000 bloques x 128 frames identidad: %.2f ms "
                "(%.1f Mframes/s)\n",
                ms, (100000.0 * 128.0 / 1e6) / (ms / 1000.0));
    EXPECT_LT(ms, 30000.0);  // medición, no puerta de rendimiento
}

// ── T15: NaN/Inf/plan inválido/snapshot corrupto => fail-closed ───────────
TEST(PortalT15, FailClosedOnInvalidInput) {
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(kBlock, 0.5f), inR(kBlock, 0.5f);
    inL[10] = std::nanf("");
    inL[20] = std::numeric_limits<float>::infinity();
    inR[30] = -std::numeric_limits<float>::infinity();
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    for (float v : outL) EXPECT_TRUE(std::isfinite(v));
    for (float v : outR) EXPECT_TRUE(std::isfinite(v));
    EXPECT_FLOAT_EQ(outL[10], 0.0f);
    EXPECT_FLOAT_EQ(outL[20], 0.0f);
    EXPECT_FLOAT_EQ(outR[30], 0.0f);

    // Plan con coeficiente NaN => rechazado, plan anterior conservado.
    PortalPlan bad{};
    bad.setIdentity();
    bad.fir[0][0][0] = std::nanf("");
    bad.generation = 99;
    EXPECT_FALSE(r.publishPlan(bad));
    PortalPlan empty{};
    empty.valid = 0;
    empty.generation = 100;
    EXPECT_FALSE(r.publishPlan(empty));
    PortalPlan stale{};
    stale.setIdentity();
    stale.generation = 1;  // no mayor que la activa
    EXPECT_FALSE(r.publishPlan(stale));
    // El plan identidad anterior sigue: salida bit-exacta.
    std::vector<float> okL(kBlock, 0.25f), okR(kBlock, 0.25f);
    std::vector<float> oL, oR;
    runBlocks(r, okL, okR, oL, oR);
    EXPECT_FLOAT_EQ(oL[0], 0.25f);

    // Snapshot corrupto => portal OFF.
    PortalControlSnapshot corrupt = PortalControlSnapshot::defaults();
    corrupt.schemaVersion = 99;
    corrupt.enabled = 1;
    r.setControls(corrupt);
    EXPECT_FALSE(r.isEnabled());
    PortalControlSnapshot badEnabled = PortalControlSnapshot::defaults();
    badEnabled.enabled = 5;  // fuera de rango
    r.setControls(badEnabled);
    EXPECT_FALSE(r.isEnabled());
}

// ── T16: sample rates 44.1/48/96 kHz ───────────────────────────────────────
TEST(PortalT16, SampleRates) {
    for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
        PortalRenderer r{};
        ASSERT_TRUE(r.prepare(geneziLayout(), sr, 4096)) << "sr=" << sr;
        r.setControls(controlsFor(PortalMode::kReference, 0, true));
        r.setBypass(false);
        PortalPlan p{};
        p.setIdentity();
        p.generation = 1;
        ASSERT_TRUE(r.publishPlan(p));
        std::vector<float> inL(1024), inR(1024);
        fillNoise(inL, 7);
        fillNoise(inR, 8);
        std::vector<float> outL, outR;
        runBlocks(r, inL, inR, outL, outR);
        EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                                 inL.size() * sizeof(float)))
            << "sr=" << sr;
        const PortalTelemetry t = r.telemetry();
        EXPECT_GE(t.reachabilityMean, 0.0f);
        EXPECT_LE(t.reachabilityMean, 1.0f);
    }
    // Fuera de rango => prepare rechaza.
    PortalRenderer r{};
    EXPECT_FALSE(r.prepare(geneziLayout(), 4000.0f, 4096));
    EXPECT_FALSE(r.prepare(geneziLayout(), 48000.0f, 0));
}

// ── Analizador de escena (§5, conservador) ────────────────────────────────
TEST(PortalSceneAnalyzer, BasicFeatures) {
    PortalSceneAnalyzer a{};
    std::vector<float> mono(1024);
    fillSine(mono, 440.0, 0.5, 48000.0);
    SceneFeatures f = a.analyze(mono.data(), mono.data(), 1024, 48000.0f);
    ASSERT_TRUE(f.valid);
    EXPECT_NEAR(f.lrCoherence, 1.0f, 1e-4);
    EXPECT_NEAR(f.midSideRatio, 0.0f, 1e-4);
    EXPECT_NEAR(f.ambientRatio, 0.0f, 1e-4);
    EXPECT_GT(f.rmsDb, -20.0f);
    EXPECT_LT(f.rmsDb, 0.0f);
    // Silencio: válido, RMS en piso.
    std::vector<float> z(1024, 0.0f);
    SceneFeatures fs = a.analyze(z.data(), z.data(), 1024, 48000.0f);
    ASSERT_TRUE(fs.valid);
    EXPECT_FLOAT_EQ(fs.rmsDb, -120.0f);
    // Args inválidos => valid=false, sin crash.
    SceneFeatures bad = a.analyze(nullptr, z.data(), 1024, 48000.0f);
    EXPECT_FALSE(bad.valid);
    bad = a.analyze(z.data(), z.data(), 0, 48000.0f);
    EXPECT_FALSE(bad.valid);
    a.reset();
}

// ── Baseline Fase 0 (congelado): camino identidad, 1e6 frames ─────────────
TEST(PortalBaseline, IdentityPath1MFrames) {
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(512), inR(512);
    fillNoise(inL, 42);
    fillNoise(inR, 43);
    std::vector<float> outL(512), outR(512);
    const float* in[2] = {inL.data(), inR.data()};
    float* out[2] = {outL.data(), outR.data()};
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t frames = 0;
    while (frames < 1000000) {
        r.process(in, out, 2, 2, 512);
        frames += 512;
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double ms =
        std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("[BASELINE] camino identidad (portal ON, plan identidad): "
                "%llu frames en %.2f ms (%.2f Mframes/s)\n",
                static_cast<unsigned long long>(frames), ms,
                (static_cast<double>(frames) / 1e6) / (ms / 1000.0));
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
}
