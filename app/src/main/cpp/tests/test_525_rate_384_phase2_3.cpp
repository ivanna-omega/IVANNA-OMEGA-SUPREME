// test_525_rate_384_phase2_3.cpp — 2.5.525 Fases 2–3 (384 kHz).
//
// Criterio de aceptación (auditoría Gemini, ítem 4 — Fases 2–3 sobre la
// Fase 1 de la 523, que ya dejó ASRC con tasa del contexto y clamp
// Laguerre 0.9999):
//
//   Fase 2 — Polo np483 consciente de tasa: kNp483LagPoleApprox (0.9983)
//   es el polo @48 kHz y se pasaba literal a cualquier tasa; a 192k/384k
//   acortaba τ de 12.5 ms a ~3.1/~1.5 ms (el kernel corría con otro
//   banco). wakeV3Organs() ahora deriva el polo de eng.sampleRate()
//   (exp(-1/(0.0125·fs))); loadGeneziVolterra ya lo hacía en la Fase 1.
//   El test verifica τ en ms constante (≈12.5 ms) a 48/96/192/384 kHz.
//
//   Fase 3 — Protección HPSS por tasa: FusedSplit N=512/hop=128 no
//   puede escalar (kMaxUnifiedFft = 512); a fs > 96 kHz la ventana cae
//   a <5.33 ms y la FFT corre 8× más veces por segundo. Por encima de
//   96 kHz la etapa se BYPASEA (process() bit-exacto, sin STFT);
//   a ≤96 kHz sigue activa. El bypass es reversible con prepare().
//
// Residual conocido (NO se arregla aquí): TΩ STFT (kVolFft=512) tiene
// el mismo colapso de ventana a fs alta; su mitigación es el slot TΩ
// (apagado para renders). Los prepare(48000.0) de constructores y
// fallbacks perezosos NO se tocan (defaults fail-closed, igual que en
// la Fase 1).

#include <cmath>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_split.hpp"
#include "../fused/new_physics_engine.hpp"
#include "../fused/np483_defaults.hpp"

namespace {

using ivanna::fused::FusedSplit;
using ivanna::fused::SplitControls;
using ivanna::newphys::kNp483LagPoleApprox;
using ivanna::newphys::kNp483Tri21Approx;
using ivanna::newphys::NewPhysicsEngine;
using ivanna::newphys::wakeV3Organs;

// τ en ms del polo Laguerre a una tasa (τ = −1/(fs·ln(polo))).
double lagTauMs(double pole, double fs) {
    return -1.0 / (fs * std::log(pole)) * 1000.0;
}

// Controles split NO neutros (transitoria real + tonal atenuada).
SplitControls activeSplitControls() {
    SplitControls c;
    c.transientAmount = 0.8f;
    c.tonalAmount = 0.3f;
    return c;
}

// Señal con transitorio fuerte: impulso en el centro + seno de fondo.
void fillTransient(std::vector<double>& v, double fs) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v[i] = 0.3 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 *
                              static_cast<double>(i) / fs);
    }
    v[v.size() / 2] = 1.0;
    v[v.size() / 2 + 1] = -0.8;
}

// ── Fase 2 ───────────────────────────────────────────────────────────────

TEST(Rate384Phase2, GeneziTauConstantAcrossRates) {
    // loadGeneziVolterra deriva el polo de sampleRate_ (Fase 1): τ debe
    // ser ≈12.5 ms a todas las tasas, no 4×/8× más corto a 192k/384k.
    const double rates[] = {48000.0, 96000.0, 192000.0, 384000.0};
    for (double fs : rates) {
        NewPhysicsEngine eng;
        eng.prepare(static_cast<float>(fs));
        ASSERT_TRUE(eng.loadGeneziVolterra(kNp483Tri21Approx, kNp483Tri21Approx));
        const double tau = lagTauMs(eng.lagPole(), fs);
        EXPECT_NEAR(tau, 12.5, 0.2) << "fs=" << fs << " pole=" << eng.lagPole();
    }
}

TEST(Rate384Phase2, WakeV3PoleRateAware) {
    // wakeV3Organs deriva el polo de eng.sampleRate() (Fase 2).
    {
        NewPhysicsEngine eng;
        eng.prepare(192000.0f);
        ASSERT_TRUE(wakeV3Organs(eng));
        const double expected = std::exp(-1.0 / (0.0125 * 192000.0));
        EXPECT_NEAR(eng.lagPole(), expected, 1e-6);
        EXPECT_NEAR(lagTauMs(eng.lagPole(), 192000.0), 12.5, 0.2);
    }
    {
        NewPhysicsEngine eng;
        eng.prepare(384000.0f);
        ASSERT_TRUE(wakeV3Organs(eng));
        EXPECT_NEAR(lagTauMs(eng.lagPole(), 384000.0), 12.5, 0.2);
    }
}

TEST(Rate384Phase2, WakeV3PoleUnchangedAt48k) {
    // Sin regresión: a 48k el polo derivado es 0.998335 (≈ el literal
    // 0.9983 redondeado; τ 12.5 ms exactos en vez de los 12.25 ms del
    // literal — 2% en τ, dentro del error de la aproximación).
    NewPhysicsEngine eng;
    eng.prepare(48000.0f);
    ASSERT_TRUE(wakeV3Organs(eng));
    EXPECT_NEAR(eng.lagPole(), kNp483LagPoleApprox, 1e-4);
    EXPECT_NEAR(lagTauMs(eng.lagPole(), 48000.0), 12.5, 0.2);
}

TEST(Rate384Phase2, DefaultSampleRateIs48k) {
    // Sin prepare() previo, sampleRate() es 48000: el default
    // fail-closed que hace que el polo derivado sea el de 48k. (Llamar
    // a wakeV3Organs sin prepare es fuera de contrato — su doc exige
    // prepare() antes — y devuelve false por fail-closed; aquí no se
    // llama.)
    NewPhysicsEngine eng;
    ASSERT_FLOAT_EQ(eng.sampleRate(), 48000.0f);
    EXPECT_NEAR(std::exp(-1.0 / (0.0125 * eng.sampleRate())),
                kNp483LagPoleApprox, 1e-4);
}

// ── Fase 3 ───────────────────────────────────────────────────────────────

TEST(HpssRateGuard, BypassAt192kBitExact) {
    FusedSplit split;
    split.prepare(192000.0);
    split.setControls(activeSplitControls());
    EXPECT_TRUE(split.rateBypassed());
    EXPECT_TRUE(split.isNeutral());
    std::vector<double> l(2048), r(2048);
    fillTransient(l, 192000.0);
    fillTransient(r, 192000.0);
    const std::vector<double> l0 = l, r0 = r;
    split.process(l.data(), r.data(), 2048);
    EXPECT_EQ(l, l0);
    EXPECT_EQ(r, r0);
}

TEST(HpssRateGuard, BypassAt384kBitExact) {
    FusedSplit split;
    split.prepare(384000.0);
    split.setControls(activeSplitControls());
    EXPECT_TRUE(split.rateBypassed());
    std::vector<double> l(2048), r(2048);
    fillTransient(l, 384000.0);
    fillTransient(r, 384000.0);
    const std::vector<double> l0 = l, r0 = r;
    split.process(l.data(), r.data(), 2048);
    EXPECT_EQ(l, l0);
    EXPECT_EQ(r, r0);
}

TEST(HpssRateGuard, ActiveAt48k) {
    FusedSplit split;
    split.prepare(48000.0);
    split.setControls(activeSplitControls());
    EXPECT_FALSE(split.rateBypassed());
    EXPECT_FALSE(split.isNeutral());
    // Con controles activos y un transitorio, el split DEBE tocar el
    // buffer (si no lo tocara, estaría en bypass o muerto).
    std::vector<double> l(2048), r(2048);
    fillTransient(l, 48000.0);
    fillTransient(r, 48000.0);
    const std::vector<double> l0 = l, r0 = r;
    split.process(l.data(), r.data(), 2048);
    bool changed = false;
    for (std::size_t i = 0; i < l.size(); ++i) {
        if (l[i] != l0[i] || r[i] != r0[i]) { changed = true; break; }
    }
    EXPECT_TRUE(changed);
}

TEST(HpssRateGuard, Boundary96kStillActive) {
    // A 96 kHz exactos sigue activa (el umbral es estrictamente mayor).
    FusedSplit split;
    split.prepare(96000.0);
    split.setControls(activeSplitControls());
    EXPECT_FALSE(split.rateBypassed());
    EXPECT_FALSE(split.isNeutral());
}

TEST(HpssRateGuard, ControlsPreservedWhileBypassed) {
    // El bypass no borra los controles: el readback sigue intacto.
    FusedSplit split;
    split.prepare(192000.0);
    split.setControls(activeSplitControls());
    EXPECT_FLOAT_EQ(split.controls().transientAmount, 0.8f);
    EXPECT_FLOAT_EQ(split.controls().tonalAmount, 0.3f);
}

TEST(HpssRateGuard, ReactivationAfterReprepare) {
    // Volver a ≤96 kHz re-activa la etapa con prepare(). Ojo: prepare()
    // resetea los controles a neutro (la cadena los re-aplica después
    // vía setControls), así que aquí se re-aplican antes de verificar.
    FusedSplit split;
    split.prepare(192000.0);
    split.setControls(activeSplitControls());
    EXPECT_TRUE(split.rateBypassed());
    split.prepare(48000.0);
    EXPECT_FALSE(split.rateBypassed());
    EXPECT_TRUE(split.isNeutral());  // controles reseteados por prepare()
    split.setControls(activeSplitControls());
    EXPECT_FALSE(split.isNeutral());
}

}  // namespace
