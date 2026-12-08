// test_hcr_planner.cpp — PHA-6 V2 HCR, PASO 3 (§17): planificador + compilador.
// Cubre T020, T023, T024, T025 del spec §12, más el cerrojo validatePlan,
// el plan activo N0 (M2) y la publicación por doble slot (§9.8).
// Estilo: gtest, como el resto de test_*.cpp del árbol.
//
// Números fijados (medidos, no afirmados):
//   - ξ del Gramiano §10 reproduce los ratios M1 a 8 decimales
//     (0.11858475 / 0.06569729 / 0.04845157 a 20/50/120 ms).
//   - ξ(60 ms, apertura N0) = 0.06014541, dentro del bracket
//     (0.04845157, 0.06569729) de los ratios §10.
//   - Plan N0: mezcla 0.35, taps 1 (identidad), ξ ~0.06 < 0.65.
//   - Degradación M2 en compile(): mezcla N1 = 0.35 · ξ/0.65 ≈ 0.0324.
#include <atomic>
#include <cmath>
#include <complex>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/hcr/HcrActionPlanner.hpp"
#include "../portal/hcr/HcrPlanCompiler.hpp"
#include "../portal/hcr/RoomModalStateSpace.hpp"

using namespace portal::hcr;

namespace {

constexpr float kSr48 = 48000.0f;
constexpr float kSr441 = 44100.0f;

// Layout 2.0 Genezi (como test_portal_pha6.cpp): 2 entradas, 2 salidas.
portal::PortalLayout layout20() {
    portal::PortalLayout l{};
    l.kind = portal::PortalLayoutKind::kStereo2_0;
    l.inputChannels = 2;
    l.outputChannels = 2;
    l.speakerCount = 2;
    l.speakers[0] = portal::SpeakerPosition{-1.30f, 3.00f, 0.0f, 3.2696f};
    l.speakers[1] = portal::SpeakerPosition{1.30f, 3.00f, 0.0f, 3.2696f};
    return l;
}

// Controles activos N0 (lo primero que Esse va a probar).
HcrControlsV2 active20() { return HcrControlsV2::defaultsActive20(); }

RoomModalStateSpace prior() { return RoomModalStateSpace::syntheticPrior(); }

// Convolución causal del plan 2×2 sobre un buffer: y[n] = Σ_t fir[t]·x[n-t].
// El impulso se coloca en el índice kImp; causalidad = y[n] == 0 para n < kImp.
void convolvePlan(const HcrPlan& plan, const float in[2][64], float out[2][64],
                  uint32_t n, uint32_t kImp) {
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < n; ++i) out[o][i] = 0.0f;
    for (uint32_t o = 0; o < 2; ++o) {
        for (uint32_t i = 0; i < n; ++i) {
            double acc = 0.0;
            for (uint32_t t = 0; t < plan.taps; ++t) {
                const int32_t src = static_cast<int32_t>(i) -
                                    static_cast<int32_t>(t);
                if (src < 0) continue;
                for (uint32_t ch = 0; ch < 2; ++ch)
                    acc += static_cast<double>(plan.fir[o][ch][t]) *
                           static_cast<double>(in[ch][static_cast<uint32_t>(src)]);
            }
            out[o][i] = static_cast<float>(acc);
        }
    }
    (void)kImp;
}

// Respuesta compleja de una ruta a una frecuencia dada.
std::complex<double> responseAt(const HcrPlan& plan, uint32_t o, uint32_t i,
                                double freqHz, double sampleRate) {
    const double w = 2.0 * 3.14159265358979323846 * freqHz / sampleRate;
    std::complex<double> h{0.0, 0.0};
    for (uint32_t t = 0; t < plan.taps; ++t) {
        const double a = w * static_cast<double>(t);
        h += static_cast<double>(plan.fir[o][i][t]) *
             std::complex<double>(std::cos(a), -std::sin(a));
    }
    return h;
}

// Plan FIR causal no trivial que SÍ pasa el cerrojo: diagonal [0.8, 0.2],
// resto 0. L1 por salida = 1.0, mono DC = 1.0, side DC = 1.0, tap 0 = 0.8.
HcrPlan passingFir() {
    HcrPlan p{};
    p.profileLevel = 1;
    p.taps = 2;
    p.mix = 0.35f;
    p.xi = 0.05f;
    p.fir[0][0][0] = 0.8f;
    p.fir[0][0][1] = 0.2f;
    p.fir[1][1][0] = 0.8f;
    p.fir[1][1][1] = 0.2f;
    p.generation = 777;
    p.seal();
    return p;
}

}  // namespace

// ── ξ del Gramiano §10 (base del plan N0) ───────────────────────────────────
TEST(HcrPlanner, XiReproducesSection10) {
    const RoomModalStateSpace m = prior();
    ASSERT_TRUE(m.isValid());
    // Ratios M1 idénticos a 8 decimales (verificación V2.1 M1).
    EXPECT_NEAR(computePlanXi(m, 0.020), kS10Ratio[0], 1e-8);
    EXPECT_NEAR(computePlanXi(m, 0.050), kS10Ratio[1], 1e-8);
    EXPECT_NEAR(computePlanXi(m, 0.120), kS10Ratio[2], 1e-8);
    // Horizonte N0 (60 ms): entre los ratios de 50 y 120 ms, monótono.
    const double xi60 = computePlanXi(m, 0.060);
    EXPECT_GT(xi60, kS10Ratio[2]);
    EXPECT_LT(xi60, kS10Ratio[1]);
    EXPECT_NEAR(xi60, 0.06014541, 1e-6);
    EXPECT_LT(xi60, 0.65);  // N0: ξ por debajo del umbral (sin medición)
    // Entradas inválidas → 0, nunca NaN.
    RoomModalStateSpace bad{};
    EXPECT_EQ(computePlanXi(bad, 0.060), 0.0);
    EXPECT_EQ(computePlanXi(m, 0.0), 0.0);
    EXPECT_EQ(computePlanXi(m, -0.060), 0.0);
}

// ── Plan activo N0 (M2): lo primero que Esse va a probar ────────────────────
TEST(HcrPlanner, N0PlanSpec) {
    const HcrPlan p = compileN0Plan(kSr48);
    EXPECT_TRUE(p.isValid());
    EXPECT_TRUE(validatePlan(p, kSr48));
    EXPECT_EQ(p.profileLevel, 0u);
    EXPECT_EQ(p.taps, 1u);              // identidad de base (lección v1.0)
    EXPECT_FLOAT_EQ(p.mix, 0.35f);      // mezcla HCR inicial 35
    EXPECT_NEAR(p.xi, 0.06014541, 1e-6);
    EXPECT_GE(p.generation, 1u);
    // FIR identidad bit-exacta: diagonal delta en tap 0.
    EXPECT_FLOAT_EQ(p.fir[0][0][0], 1.0f);
    EXPECT_FLOAT_EQ(p.fir[1][1][0], 1.0f);
    EXPECT_FLOAT_EQ(p.fir[0][1][0], 0.0f);
    EXPECT_FLOAT_EQ(p.fir[1][0][0], 0.0f);
    // Los controles N0 son los especificados: FOCUS, sin curvatura/flujo.
    const HcrControlsV2 c = active20();
    EXPECT_EQ(c.enabled, 1u);
    EXPECT_EQ(c.mode, static_cast<uint32_t>(HcrMode::kFocus));
    EXPECT_FLOAT_EQ(c.temporalMix, 35.0f);
    EXPECT_FLOAT_EQ(c.temporalApertureMs, 60.0f);
    EXPECT_FLOAT_EQ(c.wavefrontCurvature, 0.0f);
    EXPECT_FLOAT_EQ(c.energyFlow, 0.0f);
    EXPECT_FLOAT_EQ(c.boundaryMemory, 0.0f);
    EXPECT_FLOAT_EQ(c.roomCorrection, 0.0f);
    EXPECT_FLOAT_EQ(c.maxBoostDb, 0.0f);
    // sampleRate inválido → identidad mezcla 0, nunca un plan roto.
    const HcrPlan bad = compileN0Plan(0.0f);
    EXPECT_TRUE(bad.isValid());
    EXPECT_FLOAT_EQ(bad.mix, 0.0f);
    EXPECT_EQ(bad.taps, 1u);
}

// ── T020 CausalFIR ──────────────────────────────────────────────────────────
TEST(HcrPlanner, T020_CausalFIR) {
    const HcrPlan p = compileN0Plan(kSr48);
    ASSERT_TRUE(validatePlan(p, kSr48));
    // Impulso en kImp=8: nada antes del arribo causal, directo en tap 0.
    float in[2][64] = {};
    float out[2][64] = {};
    constexpr uint32_t kImp = 8;
    in[0][kImp] = 1.0f;
    in[1][kImp] = 1.0f;
    convolvePlan(p, in, out, 64, kImp);
    for (uint32_t n = 0; n < kImp; ++n) {
        EXPECT_FLOAT_EQ(out[0][n], 0.0f) << "energía antes de causalidad, n=" << n;
        EXPECT_FLOAT_EQ(out[1][n], 0.0f) << "energía antes de causalidad, n=" << n;
    }
    EXPECT_FLOAT_EQ(out[0][kImp], 1.0f);  // tap 0 = directo
    EXPECT_FLOAT_EQ(out[1][kImp], 1.0f);
    for (uint32_t n = kImp + 1; n < 64; ++n) {
        EXPECT_FLOAT_EQ(out[0][n], 0.0f);
        EXPECT_FLOAT_EQ(out[1][n], 0.0f);
    }
    // Un FIR causal no trivial también respeta la causalidad: su energía
    // empieza en tap 0 y decae; nada precede al impulso.
    const HcrPlan f = passingFir();
    ASSERT_TRUE(validatePlan(f, kSr48));
    float outF[2][64] = {};
    convolvePlan(f, in, outF, 64, kImp);
    for (uint32_t n = 0; n < kImp; ++n) EXPECT_FLOAT_EQ(outF[0][n], 0.0f);
    EXPECT_FLOAT_EQ(outF[0][kImp], 0.8f);      // directo
    EXPECT_FLOAT_EQ(outF[0][kImp + 1], 0.2f);  // cola causal
    EXPECT_FLOAT_EQ(outF[0][kImp + 2], 0.0f);  // sin pre-ringing ni cola infinita
    // Un plan con el directo anulado en tap 0 no pasa el cerrojo.
    HcrPlan noDirect = passingFir();
    noDirect.fir[0][0][0] = 0.0f;
    noDirect.seal();
    EXPECT_FALSE(validatePlan(noDirect, kSr48));
}

// ── T023 MonoInput ──────────────────────────────────────────────────────────
TEST(HcrPlanner, T023_MonoInput) {
    const HcrPlan p = compileN0Plan(kSr48);
    ASSERT_TRUE(validatePlan(p, kSr48));
    // Mono L=R: centro intacto, sin artefactos laterales (L-R == 0 exacto).
    constexpr uint32_t kN = 64;
    float in[2][64] = {};
    float out[2][64] = {};
    for (uint32_t n = 0; n < kN; ++n) {
        const float s = std::sin(2.0f * 3.14159265f * 440.0f *
                                 static_cast<float>(n) / kSr48);
        in[0][n] = s;
        in[1][n] = s;
    }
    convolvePlan(p, in, out, kN, 0);
    for (uint32_t n = 0; n < kN; ++n) {
        EXPECT_FLOAT_EQ(out[0][n], in[0][n]) << "mono no preservado, n=" << n;
        EXPECT_FLOAT_EQ(out[1][n], in[1][n]);
        EXPECT_FLOAT_EQ(out[0][n] - out[1][n], 0.0f) << "artefacto lateral, n=" << n;
    }
    // El cerrojo rechaza planes que rompen el mono: fila asimétrica con
    // mono DC 0.5 (< 0.7) y fila con side DC 0.4 (< 0.5).
    HcrPlan asym = passingFir();
    asym.fir[1][1][0] = 0.3f;  // mono DC fila 1 = 0.3+0.2 = 0.5
    asym.seal();
    EXPECT_FALSE(validatePlan(asym, kSr48));
    HcrPlan sideLoss = passingFir();
    sideLoss.fir[0][0][0] = 0.7f;
    sideLoss.fir[0][0][1] = 0.0f;  // fila 0: L1 = 0.7+0.3 = 1.0 (pasa headroom)
    sideLoss.fir[0][1][0] = 0.3f;  // side DC fila 0 = 0.7-0.3 = 0.4
    sideLoss.fir[1][0][0] = 0.3f;
    sideLoss.fir[1][1][0] = 0.7f;  // side DC fila 1 = 0.3-0.7 = -0.4
    sideLoss.fir[1][1][1] = 0.0f;  // fila 1: L1 = 0.3+0.7 = 1.0 (pasa headroom)
    sideLoss.seal();
    EXPECT_FALSE(validatePlan(sideLoss, kSr48));
}

// ── T024 2.0Topology ────────────────────────────────────────────────────────
TEST(HcrPlanner, T024_Topology20) {
    const portal::PortalLayout l = layout20();
    EXPECT_EQ(l.inputChannels, 2u);   // C = 2 canales de entrada
    EXPECT_EQ(l.outputChannels, 2u);  // N = 2 salidas reales
    EXPECT_EQ(l.speakerCount, 2u);
    const HcrPlan p = compileN0Plan(kSr48);
    ASSERT_TRUE(validatePlan(p, kSr48));
    // Matriz N×C correcta: FIR 2×2, sin tercera salida ni canal duplicado.
    EXPECT_EQ(p.taps, 1u);
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i)
            EXPECT_TRUE(std::isfinite(p.fir[o][i][0]));
    // El plan compila y valida a 48 kHz y a 44.1 kHz.
    EXPECT_TRUE(validatePlan(compileN0Plan(kSr48), kSr48));
    EXPECT_TRUE(validatePlan(compileN0Plan(kSr441), kSr441));
    // Doble slot §9.8: publicar y leer devuelve el mismo plan.
    HcrPlanDoubleSlot slot{};
    HcrPlan loaded{};
    EXPECT_FALSE(slot.load(loaded));  // vacío: sin plan aún
    EXPECT_EQ(slot.generation(), 0u);
    ASSERT_TRUE(slot.publish(p, kSr48));
    ASSERT_TRUE(slot.load(loaded));
    EXPECT_EQ(loaded.generation, p.generation);
    EXPECT_FLOAT_EQ(loaded.mix, p.mix);
    EXPECT_NEAR(loaded.xi, p.xi, 1e-9);
    EXPECT_EQ(slot.generation(), p.generation);
    EXPECT_TRUE(validatePlan(loaded, kSr48));
}

// ── T025 2.1Topology ────────────────────────────────────────────────────────
TEST(HcrPlanner, T025_Topology21) {
    // Topología Genezi N1 precargada: 3 altavoces (L, R + sub), 2 salidas
    // renderizadas en la 520; el sub es topología, no una salida DSP.
    const portal::PortalLayout g = geneziN1Layout();
    EXPECT_EQ(g.kind, portal::PortalLayoutKind::kStereo2_1);
    EXPECT_EQ(g.speakerCount, 3u);
    EXPECT_EQ(g.inputChannels, 2u);
    EXPECT_EQ(g.outputChannels, 2u);  // la 520 renderiza 2 salidas
    // UNA sola ruta crossover/sub: un único crossoverHz escalar (80 Hz
    // por defecto) y bass management AUTO; no hay crossover por ruta.
    HcrControlsV2 c = active20();
    c.layout = static_cast<uint32_t>(HcrLayout::kStereo2_1);
    EXPECT_FLOAT_EQ(c.crossoverHz, 80.0f);
    EXPECT_EQ(c.bassManagement,
              static_cast<uint32_t>(HcrBassManagement::kAuto));
    // Suma compleja coherente en el crossover: a 80 Hz ambas rutas
    // responden 1+0j (identidad): fase relativa 0, suma = 2+0j.
    const HcrPlan p = compileN0Plan(kSr48);
    ASSERT_TRUE(validatePlan(p, kSr48));
    const std::complex<double> hL = responseAt(p, 0, 0, 80.0, 48000.0);
    const std::complex<double> hR = responseAt(p, 1, 1, 80.0, 48000.0);
    EXPECT_NEAR(std::abs(hL), 1.0, 1e-9);
    EXPECT_NEAR(std::abs(hR), 1.0, 1e-9);
    EXPECT_NEAR(std::arg(hL) - std::arg(hR), 0.0, 1e-9);
    EXPECT_NEAR(std::abs(hL + hR), 2.0, 1e-9);
    EXPECT_NEAR((hL + hR).imag(), 0.0, 1e-9);
    // El plan 2.1 sigue siendo FIR 2×2 (sin tercera salida DSP).
    EXPECT_EQ(p.taps, 1u);
    EXPECT_FLOAT_EQ(p.fir[0][0][0], 1.0f);
    EXPECT_FLOAT_EQ(p.fir[1][1][0], 1.0f);
}

// ── Cerrojo validatePlan: rechaza lo inválido, acepta lo válido ────────────
TEST(HcrPlanner, ValidatePlanLock) {
    const HcrPlan good = compileN0Plan(kSr48);
    ASSERT_TRUE(validatePlan(good, kSr48));
    EXPECT_TRUE(validatePlan(passingFir(), kSr48));  // FIR no trivial válido

    // Coeficiente NaN / Inf (dentro y fuera del rango activo).
    HcrPlan nan = passingFir();
    nan.fir[0][0][1] = std::nan("");
    nan.seal();
    EXPECT_FALSE(validatePlan(nan, kSr48));
    HcrPlan inf = passingFir();
    inf.fir[1][1][63] = std::numeric_limits<float>::infinity();  // fuera de taps
    inf.seal();
    EXPECT_FALSE(validatePlan(inf, kSr48));

    // Headroom: Σ|fir| por salida > 1.0 (0.8+0.5 = 1.3 en la fila 0).
    HcrPlan hot = passingFir();
    hot.fir[0][0][1] = 0.5f;
    hot.seal();
    EXPECT_FALSE(validatePlan(hot, kSr48));

    // Checksum manipulado tras sellar.
    HcrPlan tampered = passingFir();
    tampered.fir[0][0][0] = 0.81f;  // sin re-sellar
    EXPECT_FALSE(tampered.isValid());
    EXPECT_FALSE(validatePlan(tampered, kSr48));

    // taps fuera de rango y mezcla/ξ fuera de [0,1].
    HcrPlan zeroTaps = passingFir();
    zeroTaps.taps = 0;
    zeroTaps.seal();
    EXPECT_FALSE(validatePlan(zeroTaps, kSr48));
    HcrPlan manyTaps = passingFir();
    manyTaps.taps = 65;
    manyTaps.seal();
    EXPECT_FALSE(validatePlan(manyTaps, kSr48));
    HcrPlan badMix = passingFir();
    badMix.mix = 1.5f;
    badMix.seal();
    EXPECT_FALSE(validatePlan(badMix, kSr48));
    HcrPlan badXi = passingFir();
    badXi.xi = -0.1f;
    badXi.seal();
    EXPECT_FALSE(validatePlan(badXi, kSr48));

    // sampleRate inválido.
    EXPECT_FALSE(validatePlan(good, 0.0f));
    EXPECT_FALSE(validatePlan(good, 7999.0f));
    EXPECT_FALSE(validatePlan(good, 192001.0f));
    EXPECT_FALSE(validatePlan(good, std::nan("")));
    EXPECT_TRUE(validatePlan(good, 8000.0f));
    EXPECT_TRUE(validatePlan(good, 192000.0f));
}

// ── Planificador: delegación N0 / N1 / bypass ───────────────────────────────
TEST(HcrPlanner, PlannerDelegation) {
    HcrActionPlanner planner;
    const RoomModalStateSpace m = prior();

    // Desactivado → identidad, mezcla 0, válido.
    HcrControlsV2 off = active20();
    off.enabled = 0;
    const HcrPlan pOff = planner.plan(off, m, kSr48);
    EXPECT_TRUE(pOff.isValid());
    EXPECT_TRUE(validatePlan(pOff, kSr48));
    EXPECT_FLOAT_EQ(pOff.mix, 0.0f);
    EXPECT_EQ(pOff.taps, 1u);

    // N0 activo → plan N0 exacto (mezcla 0.35), sin tocar el modelo.
    const HcrPlan pN0 = planner.plan(active20(), m, kSr48);
    EXPECT_FLOAT_EQ(pN0.mix, 0.35f);
    EXPECT_EQ(pN0.profileLevel, 0u);
    EXPECT_NEAR(pN0.xi, 0.06014541, 1e-6);

    // N1 FOCUS con mezcla 35: degradación M2 por ξ < umbral.
    // mezcla = 0.35 · ξ/0.65 ≈ 0.0324 (ξ ≈ 0.0601, umbral 0.65).
    HcrControlsV2 n1 = active20();
    const HcrPlan pN1 = planner.plan(n1, m, 1, 0.0f, kSr48);
    EXPECT_TRUE(pN1.isValid());
    EXPECT_TRUE(validatePlan(pN1, kSr48));
    EXPECT_EQ(pN1.profileLevel, 1u);
    EXPECT_GT(pN1.mix, 0.0f);
    EXPECT_LT(pN1.mix, 0.35f);
    EXPECT_NEAR(pN1.mix, 0.35f * (pN1.xi / 0.65f), 1e-6);

    // REFERENCE → mezcla 0 aunque temporalMix pida 35.
    HcrControlsV2 ref = active20();
    ref.mode = static_cast<uint32_t>(HcrMode::kReference);
    const HcrPlan pRef = planner.plan(ref, m, 1, 0.0f, kSr48);
    EXPECT_FLOAT_EQ(pRef.mix, 0.0f);

    // Modelo inválido → identidad, nunca un plan roto.
    RoomModalStateSpace bad{};
    const HcrPlan pBad = planner.plan(active20(), bad, 1, 0.0f, kSr48);
    EXPECT_TRUE(pBad.isValid());
    EXPECT_EQ(pBad.taps, 1u);
}

// ── Doble slot §9.8: generaciones crecientes + lector concurrente ───────────
TEST(HcrPlanner, DoubleSlotPublishLoad) {
    HcrPlanDoubleSlot slot{};
    const HcrPlan a = compileN0Plan(kSr48);
    const HcrPlan b = compileN0Plan(kSr48);
    ASSERT_TRUE(slot.publish(a, kSr48));
    HcrPlan loaded{};
    ASSERT_TRUE(slot.load(loaded));
    EXPECT_EQ(loaded.generation, a.generation);
    ASSERT_TRUE(slot.publish(b, kSr48));
    ASSERT_TRUE(slot.load(loaded));
    EXPECT_EQ(loaded.generation, b.generation);
    EXPECT_GT(b.generation, a.generation);  // generaciones crecientes
    EXPECT_EQ(slot.generation(), b.generation);
    // Publicar un plan inválido no desplaza el activo.
    HcrPlan tampered = passingFir();
    tampered.fir[0][0][0] = 0.81f;  // sin re-sellar: checksum roto
    EXPECT_FALSE(slot.publish(tampered, kSr48));
    ASSERT_TRUE(slot.load(loaded));
    EXPECT_EQ(loaded.generation, b.generation);

    // Humo concurrente: un escritor publica 200 planes mientras un
    // lector carga en bucle; todo plan leído verifica (o load() es false
    // y el lector conserva el anterior). Sin aserciones de tiempo.
    std::atomic<bool> stop{false};
    std::atomic<int> badLoads{0};
    std::atomic<int> goodLoads{0};
    std::thread reader([&] {
        HcrPlan r{};
        while (!stop.load(std::memory_order_acquire)) {
            if (slot.load(r)) {
                if (!r.isValid()) badLoads.fetch_add(1);
                else goodLoads.fetch_add(1);
            }
        }
    });
    for (int i = 0; i < 200; ++i) {
        const HcrPlan p = compileN0Plan(kSr48);
        ASSERT_TRUE(slot.publish(p, kSr48));
    }
    stop.store(true, std::memory_order_release);
    reader.join();
    EXPECT_EQ(badLoads.load(), 0);
    EXPECT_GT(goodLoads.load(), 0);
}

// ── 2.5.537: MODOS (control 01) y CORTE MÁXIMO (control 23) ────────────────
// Antes: FOCUS/HALO/IMPACT/CINEMA daban el mismo plan bit a bit y el
// control 23 no lo leía nadie. Ahora cada modo modula mezcla/apertura/
// FIR con factores v1 y el 23 pone el tope de recorte del FIR.
// Controles con FIR no identidad: curvatura 50 + peso 100 + flujo 50
// (estimaciones APROX por defecto: κ̂=0.8323, φ=0.4679).
//   a = 0.10·0.5·1.0·0.8323 = 0.041615; b = 0.20·0.5·0.4679 = 0.04679
//   (dirección 50 = simétrico); tap retardado k = 48 (1 ms @ 48 kHz).
namespace {
HcrControlsV2 modeControls(HcrMode mode, float maxCutDb) {
    HcrControlsV2 c = HcrControlsV2::defaultsActive20();
    c.mode = static_cast<uint32_t>(mode);
    c.wavefrontCurvature = 50.0f;
    c.curvatureWeight = 100.0f;
    c.energyFlow = 50.0f;
    c.flowDirection = 50.0f;
    c.maxCutDb = maxCutDb;
    return c;
}
}  // namespace

TEST(HcrPlanner537, ModesDifferFocusIsReference) {
    const RoomModalStateSpace m = prior();
    const HcrAproxEstimates est{};
    HcrPlan focus{}, halo{}, impact{}, cinema{};
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kFocus, 12.0f), m,
                                     kSr48, est, focus));
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kHalo, 12.0f), m,
                                     kSr48, est, halo));
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kImpact, 12.0f), m,
                                     kSr48, est, impact));
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kCinema, 12.0f), m,
                                     kSr48, est, cinema));
    for (const HcrPlan* p : {&focus, &halo, &impact, &cinema}) {
        EXPECT_TRUE(p->isValid());
        EXPECT_TRUE(validatePlan(*p, kSr48));
    }
    // FOCUS es la referencia: cola y crossfeed sin escalar (valores
    // pre-537, bit-idénticos a los de antes del cambio de modos).
    const uint32_t k = 48;
    EXPECT_NEAR(focus.fir[0][0][k], 0.041615f, 0.002f);
    EXPECT_NEAR(focus.fir[0][1][0], 0.04679f, 0.002f);
    EXPECT_GT(focus.mix, 0.0f);
    // Cada modo mueve mezcla y FIR en su dirección documentada.
    EXPECT_NEAR(halo.mix, focus.mix * 1.25f, 0.01f);
    EXPECT_NEAR(halo.fir[0][0][k], focus.fir[0][0][k] * 1.2f, 0.002f);
    EXPECT_NEAR(halo.fir[0][1][0], focus.fir[0][1][0] * 1.3f, 0.002f);
    EXPECT_NEAR(impact.mix, focus.mix * 1.15f, 0.01f);
    EXPECT_NEAR(impact.fir[0][0][k], focus.fir[0][0][k] * 0.5f, 0.002f);
    EXPECT_NEAR(impact.fir[0][1][0], focus.fir[0][1][0] * 0.7f, 0.002f);
    EXPECT_NEAR(cinema.mix, focus.mix * 1.3f, 0.01f);
    EXPECT_NEAR(cinema.fir[0][0][k], focus.fir[0][0][k] * 1.1f, 0.002f);
    EXPECT_NEAR(cinema.fir[0][1][0], focus.fir[0][1][0] * 1.5f, 0.002f);
    // REFERENCE sigue en mezcla 0 aunque los sliders pidan 35.
    HcrPlan ref{};
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kReference, 12.0f),
                                     m, kSr48, est, ref));
    EXPECT_FLOAT_EQ(ref.mix, 0.0f);
}

TEST(HcrPlanner537, MaxCutCap) {
    const RoomModalStateSpace m = prior();
    const HcrAproxEstimates est{};
    // 23 = 0 dB → sin recorte: FIR identidad, la corrección se apaga.
    HcrPlan off{};
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kFocus, 0.0f), m,
                                     kSr48, est, off));
    EXPECT_TRUE(off.isValid());
    EXPECT_TRUE(validatePlan(off, kSr48));
    EXPECT_EQ(off.taps, 1u);
    EXPECT_FLOAT_EQ(off.fir[0][0][0], 1.0f);
    EXPECT_FLOAT_EQ(off.fir[0][1][0], 0.0f);
    EXPECT_FLOAT_EQ(off.roomCutCapDb, 0.0f);
    // 23 = 12 dB → la corrección cabe: cola y crossfeed presentes.
    HcrPlan deep{};
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kFocus, 12.0f), m,
                                     kSr48, est, deep));
    EXPECT_TRUE(deep.isValid());
    EXPECT_TRUE(validatePlan(deep, kSr48));
    EXPECT_EQ(deep.taps, 49u);
    EXPECT_GT(deep.fir[0][0][48], 0.0f);
    EXPECT_GT(deep.fir[0][1][0], 0.0f);
    EXPECT_FLOAT_EQ(deep.roomCutCapDb, 12.0f);
    // 23 = 6 dB (default): el tope 0.499 no muerde en los valores APROX
    // actuales (a+b ≈ 0.088) → mismo FIR que con 12 dB.
    HcrPlan def{};
    ASSERT_TRUE(compileWithEstimates(modeControls(HcrMode::kFocus, 6.0f), m,
                                     kSr48, est, def));
    EXPECT_NEAR(def.fir[0][0][48], deep.fir[0][0][48], 1e-6f);
    EXPECT_NEAR(def.fir[0][1][0], deep.fir[0][1][0], 1e-6f);
}

TEST(HcrPlanner537, PlanCarriesBifurcationAndReserve) {
    const RoomModalStateSpace m = prior();
    const HcrAproxEstimates est{};
    HcrControlsV2 c = modeControls(HcrMode::kFocus, 6.0f);
    c.perceptualTransition = 40.0f;
    c.transitionHysteresis = 30.0f;
    c.reserveMargin = 55.0f;
    HcrPlan p{};
    ASSERT_TRUE(compileWithEstimates(c, m, kSr48, est, p));
    EXPECT_TRUE(p.isValid());
    EXPECT_NEAR(p.bifurcationTransition, 0.40f, 1e-6f);
    EXPECT_NEAR(p.bifurcationHysteresis, 0.30f, 1e-6f);
    EXPECT_FLOAT_EQ(p.reserveMargin, 55.0f);
}
