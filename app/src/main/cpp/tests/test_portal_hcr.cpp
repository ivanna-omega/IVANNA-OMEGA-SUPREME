// test_portal_hcr.cpp — PHA-6 V2 Holografía Causal Resonante (2.5.520).
// Tests de integración del portal HCR: T001, T026, T027, T029, T033,
// T036–T038 del spec V2 §12 (+ M6 de V2.1).
//
// ESTRATEGIA (Frente 12, FASE A): los frentes 1–11 trabajan en paralelo y
// HcrRenderer / HcrPlanCompiler aún NO existen en el árbol (2026-12-03
// 06:58 CST: solo PortalHcrTypes.hpp + BoundaryMemoryAtlas +
// AcousticEnergyFlux + CausalPhaseTransport + PerceptualBifurcation).
// Por eso los casos que NO dependen del renderer HCR se prueban HOY contra
// lo que existe y está verificado:
//   - PortalHcrTypes.hpp (contrato compartido, namespace portal::hcr):
//     HcrSnapshotV2::isValid, HcrPlan::isValid, geneziN1Layout(),
//     HcrControlsV2::sanitize / defaultsActive20.
//   - PortalRenderer / PortalCompiler v1.0 (Fase 0+1, 17/17 en
//     test_portal_pha6.cpp): bypass bit-exacto, fallback a identidad,
//     rechazo de layouts no 2.0. La semántica de bypass/fail-closed es la
//     misma que exige la V2 §9.4 (N0, fallo de perfil, NaN/Inf o plan
//     inválido ⇒ ruta de referencia).
// Los casos contra HcrRenderer (§9.3) y hcr::compileN0Plan (función libre
// viven en bloques #if __has_include y se ACTIVAN solos cuando los
// frentes entreguen esos headers (FASE B). Nada aquí inventa archivos
// de otros frentes ni toca sus rutas.
//
// REUSO de test_portal_pha6.cpp (v1.0, sin commitear): helpers de señal
// determinista (LCG, seno, RMS), runBlocks, setupIdentityRenderer y los
// patrones T01 (bypass/identidad bit-exactos), T06 (causalidad FIR),
// T13 (sin click), T15 (fail-closed) y T16 (sample rates). Adaptados a
// V2: el plan N0 es HcrPlan (no PortalPlan) y el handshake es
// HcrSnapshotV2 (no PortalControlSnapshot).
//
// T033 (HoldoutSpatial): sin H medida no hay puntos hold-out reales; el
// test fija el camino de degradación (sanitize N0 + compilador ⇒
// identidad) y documenta la medición hold-out pendiente en sala real.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/HolographicReachability.hpp"
#include "../portal/PortalCompiler.hpp"
#include "../portal/PortalRenderer.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"

using namespace portal;
using namespace portal::hcr;

namespace {

constexpr float kSr = 48000.0f;
constexpr uint32_t kBlock = 128;

// ── Layouts ────────────────────────────────────────────────────────────────
PortalLayout geneziLayout20() {
    PortalLayout l{};
    l.kind = PortalLayoutKind::kStereo2_0;
    l.inputChannels = 2;
    l.outputChannels = 2;
    l.speakerCount = 2;
    l.speakers[0] = SpeakerPosition{-1.30f, 3.00f, 0.0f, 3.2696f};
    l.speakers[1] = SpeakerPosition{1.30f, 3.00f, 0.0f, 3.2696f};
    return l;
}

PortalLayout surround51Layout() {
    PortalLayout l{};
    l.kind = PortalLayoutKind::kSurround5_1;
    l.inputChannels = 6;
    l.outputChannels = 6;
    l.speakerCount = 6;
    for (uint32_t c = 0; c < 6; ++c)
        l.speakers[c] = SpeakerPosition{static_cast<float>(c) - 2.5f, 3.00f,
                                        0.0f, 3.0f};
    return l;
}

PortalLayout arrayLayout() {
    PortalLayout l{};
    l.kind = PortalLayoutKind::kArrayN;
    l.inputChannels = 2;
    l.outputChannels = 2;
    l.speakerCount = 4;
    for (uint32_t c = 0; c < 4; ++c)
        l.speakers[c] = SpeakerPosition{-1.5f + static_cast<float>(c), 3.00f,
                                        0.0f, 3.0f};
    return l;
}

PortalControlSnapshot controlsFor(PortalMode mode, uint32_t profileGen,
                                  bool enabled = true) {
    PortalControlSnapshot c = PortalControlSnapshot::defaults();
    c.enabled = enabled ? 1 : 0;
    c.mode = static_cast<uint8_t>(mode);
    c.profileGeneration = profileGen;
    c.focus = 50.0f;
    return c;
}

// ── Señales deterministas (reuso v1.0) ─────────────────────────────────────
void fillNoise(std::vector<float>& x, uint32_t seed) {
    uint32_t s = seed;
    for (float& v : x) {
        s = s * 1664525u + 1013904223u;
        v = (static_cast<float>((s >> 9) & 0x7FFFFFu) / 8388608.0f - 0.5f);
    }
}

void fillSine(std::vector<float>& x, double freqHz, double amp, double sr) {
    for (size_t n = 0; n < x.size(); ++n)
        x[n] = static_cast<float>(amp * std::sin(2.0 * 3.141592653589793 *
                                                 freqHz * n / sr));
}

double rmsOf(const std::vector<float>& x) {
    double s = 0.0;
    for (float v : x) s += static_cast<double>(v) * v;
    return std::sqrt(s / static_cast<double>(x.size()));
}

double peakOf(const std::vector<float>& x) {
    double m = 0.0;
    for (float v : x) m = std::max(m, std::fabs(static_cast<double>(v)));
    return m;
}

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

void setupIdentityRenderer(PortalRenderer& r, float sr = kSr) {
    EXPECT_TRUE(r.prepare(geneziLayout20(), sr, 4096));
    r.setControls(controlsFor(PortalMode::kReference, 0, true));
    r.setBypass(false);
    PortalPlan p{};
    p.setIdentity();
    p.generation = 1;
    EXPECT_TRUE(r.publishPlan(p));
    std::vector<float> z(kBlock, 0.0f);
    const float* in[2] = {z.data(), z.data()};
    std::vector<float> o(kBlock, 0.0f);
    float* out[2] = {o.data(), o.data()};
    for (int i = 0; i < 16; ++i) r.process(in, out, 2, 2, kBlock);
}

// ── FIR HcrPlan en el test (mezcla N0) ─────────────────────────────────────
// out = (1-mix)*x + mix*y ; y[n] = sum_t fir[out][in][t] * x[n-t].
// Es la misma convolución causal que debe hacer el renderer; el test la
// ejecuta en el host para fijar las propiedades del PLAN N0 (acotado,
// causal, sin NaN/Inf, sin clipping más allá del SafetyLimiter) sin
// depender del renderer HCR, que aún no existe.
void applyHcrPlan(const HcrPlan& plan, const std::vector<float>& inL,
                  const std::vector<float>& inR, std::vector<float>& outL,
                  std::vector<float>& outR) {
    const size_t n = inL.size();
    outL.assign(n, 0.0f);
    outR.assign(n, 0.0f);
    const std::vector<float>* in[2] = {&inL, &inR};
    std::vector<float>* out[2] = {&outL, &outR};
    for (uint32_t o = 0; o < 2; ++o) {
        for (size_t m = 0; m < n; ++m) {
            double y = 0.0;
            for (uint32_t i = 0; i < 2; ++i)
                for (uint32_t t = 0; t < plan.taps && t <= m; ++t)
                    y += static_cast<double>(plan.fir[o][i][t]) *
                         static_cast<double>((*in[i])[m - t]);
            const double x = static_cast<double>((*in[o])[m]);
            (*out[o])[m] = static_cast<float>((1.0 - plan.mix) * x +
                                              plan.mix * y);
        }
    }
}

double maxTapAbs(const HcrPlan& plan) {
    double m = 0.0;
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i)
            for (uint32_t t = 0; t < plan.taps; ++t)
                m = std::max(m, std::fabs(static_cast<double>(plan.fir[o][i][t])));
    return m;
}

bool isIdentityHcrPlan(const HcrPlan& plan) {
    if (plan.taps != 1) return false;
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i) {
            const float want = (o == i) ? 1.0f : 0.0f;
            if (plan.fir[o][i][0] != want) return false;
        }
    return true;
}

// Puerta HCR (glue SOLO de test): el consumidor (Route B) aplica un
// snapshot únicamente si magic + schema + checksum + controles son
// válidos; en cualquier otro caso NO toca el renderer y deja el bypass.
// El cableado real app↔audioserver es de otro frente; aquí se fija la
// decisión que ese cableado debe tomar (T029/T038).
bool applyHcrSnapshot(PortalRenderer& r, const HcrSnapshotV2& snap) {
    if (!snap.isValid()) return false;  // bypass: no se toca el renderer
    (void)r;
    return true;
}

std::vector<float> fitFreqs16() {
    std::vector<float> f(16);
    const double lo = std::log(63.0);
    const double hi = std::log(8000.0);
    for (int k = 0; k < 16; ++k)
        f[static_cast<size_t>(k)] =
            static_cast<float>(std::exp(lo + (hi - lo) * k / 15.0));
    return f;
}

ReachabilityResult geneziReach() {
    ReachabilityResult r{};
    const std::vector<float> f = fitFreqs16();
    EXPECT_TRUE(HolographicReachability::analyze(geneziLayout20(), f.data(),
                                                 16, 0.0f, r));
    return r;
}

}  // namespace

// ── T001: portal OFF = ruta original, bit-exacta (V2 §12, v1.0 T01) ─────────
TEST(HcrT001, BypassOffIsBitExact) {
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout20(), kSr, 4096));
    // Default seguro: bypass ON aunque los controles pidan enabled.
    r.setControls(controlsFor(PortalMode::kFocus, 0, true));
    EXPECT_FALSE(r.isEnabled()) << "bypass por defecto: portal OFF";
    std::vector<float> inL(4096), inR(4096);
    fillNoise(inL, 11);
    fillNoise(inR, 12);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
    // Bypass explícito tras publicar identidad: sigue bit-exacto.
    PortalPlan p{};
    p.setIdentity();
    p.generation = 1;
    ASSERT_TRUE(r.publishPlan(p));
    r.setBypass(true);
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
}

TEST(HcrT001, IdentityPlanIsBitExact) {
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(4096), inR(4096);
    fillNoise(inL, 21);
    fillNoise(inR, 22);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
}

// ── T026: multicanal no soportado en 520 ⇒ bypass sin duplicar canales ────
// V2 §9.4: MULTICHANNEL = HCR N×C; en la 520 solo existe 2×2, así que el
// arbitraje NO duplica ni re-decodifica: prepare rechaza 5.1 y process
// copia legacy canal a canal.
TEST(HcrT026, MultichannelNoDuplication) {
    PortalRenderer r51{};
    EXPECT_FALSE(r51.prepare(surround51Layout(), kSr, 4096))
        << "5.1 no se prepara en la 520: no hay renderer N×C";
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout20(), kSr, 4096));
    r.setControls(controlsFor(PortalMode::kFocus, 0, true));
    r.setBypass(false);
    constexpr uint32_t kCh = 6, kFrames = 256;
    std::vector<std::vector<float>> in(kCh, std::vector<float>(kFrames));
    std::vector<std::vector<float>> out(kCh, std::vector<float>(kFrames, -7.0f));
    for (uint32_t c = 0; c < kCh; ++c)
        fillSine(in[c], 100.0 * (c + 1), 0.1 * (c + 1), 48000.0);
    const float* inPtr[kCh];
    float* outPtr[kCh];
    for (uint32_t c = 0; c < kCh; ++c) {
        inPtr[c] = in[c].data();
        outPtr[c] = out[c].data();
    }
    r.process(inPtr, outPtr, kCh, kCh, kFrames);
    for (uint32_t c = 0; c < kCh; ++c)
        EXPECT_EQ(0, std::memcmp(in[c].data(), out[c].data(),
                                 kFrames * sizeof(float)))
            << "canal " << c << " debe copiarse, no duplicarse ni mezclarse";
    EXPECT_NE(0, std::memcmp(out[0].data(), out[2].data(),
                             kFrames * sizeof(float)))
        << "canales distintos no se duplican entre sí";
    // NOTA: la telemetría v1.0 reporta activeOutputs=2 por el slot 2.0
    // (isEnabled + plan válido + bypass OFF), aunque process() tomó la
    // ruta legacy 6ch; es un quirk de telemetría del frente v1.0, fuera
    // del alcance de este frente. La evidencia de T026 es el audio: cada
    // canal se copia a sí mismo, sin duplicar ni mezclar (arriba).
}

// ── T027: array sin perfil ⇒ bypass ────────────────────────────────────────
// V2 §12 T027 + §9.4 ARRAY: exige perfil y límites propios; sin perfil
// (N0) el array no se prepara ni se compila, y LiveArray cae a FOCUS.
TEST(HcrT027, ArrayWithoutProfileIsBypass) {
    PortalRenderer r{};
    EXPECT_FALSE(r.prepare(arrayLayout(), kSr, 4096))
        << "array sin perfil no se prepara";
    const ReachabilityResult reach = geneziReach();
    PortalPlan plan{};
    EXPECT_FALSE(PortalCompiler::compile(
        arrayLayout(), controlsFor(PortalMode::kLiveArray, 0, true), reach,
        plan))
        << "array sin perfil no compila";
    HcrControlsV2 c = HcrControlsV2::defaultsActive20();
    c.mode = static_cast<uint32_t>(HcrMode::kLiveArray);
    c.sanitize(0, 0.0f);  // N0, sin confianza de trayectoria
    EXPECT_EQ(static_cast<uint32_t>(HcrMode::kFocus), c.mode)
        << "LiveArray en N0 cae a FOCUS (sanitize)";
    HcrControlsV2 a{};
    a.layout = static_cast<uint32_t>(HcrLayout::kArrayN);
    a.mode = static_cast<uint32_t>(HcrMode::kLiveArray);
    a.sanitize(0, 0.0f);
    EXPECT_EQ(static_cast<uint32_t>(HcrMode::kFocus), a.mode);
}

// ── T029: snapshot inválido (versión/checksum/NaN) ⇒ bypass ───────────────
TEST(HcrT029, InvalidSnapshotIsBypass) {
    HcrSnapshotV2 good{};
    good.controls = HcrControlsV2::defaultsActive20();
    good.generation = 1;
    good.seal();
    ASSERT_TRUE(good.isValid());

    // (a) versión futura sin re-sellar: checksum ya no coincide.
    HcrSnapshotV2 v = good;
    v.schemaVersion = 2;
    EXPECT_FALSE(v.isValid());
    // (b) versión futura re-sellada: la rechaza el chequeo de versión.
    HcrSnapshotV2 v2 = good;
    v2.schemaVersion = 2;
    v2.seal();
    EXPECT_FALSE(v2.isValid());
    // (c) magic corrupto re-sellado.
    HcrSnapshotV2 m = good;
    m.magic = 0xDEADBEEFu;
    m.seal();
    EXPECT_FALSE(m.isValid());
    // (d) NaN en controles re-sellado: controls.isValid() lo caza.
    HcrSnapshotV2 n = good;
    n.controls.focus = std::nanf("");
    n.seal();
    EXPECT_FALSE(n.controls.isValid());
    EXPECT_FALSE(n.isValid());
    // (e) un bit cambiado tras el sellado: checksum.
    HcrSnapshotV2 c = good;
    c.controls.temporalMix = 35.5f;
    EXPECT_FALSE(c.isValid());
    // Controles con schema desconocido.
    HcrControlsV2 badCtl{};
    badCtl.schemaVersion = 99;
    EXPECT_FALSE(badCtl.isValid());

    // La puerta NO toca el renderer: sigue en bypass y el audio pasa
    // bit-exacto, sin crash.
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout20(), kSr, 4096));
    EXPECT_FALSE(applyHcrSnapshot(r, v));
    EXPECT_FALSE(applyHcrSnapshot(r, v2));
    EXPECT_FALSE(applyHcrSnapshot(r, m));
    EXPECT_FALSE(applyHcrSnapshot(r, n));
    EXPECT_FALSE(applyHcrSnapshot(r, c));
    EXPECT_TRUE(applyHcrSnapshot(r, good));
    EXPECT_FALSE(r.isEnabled());  // el renderer v1.0 sigue en defaults OFF
    std::vector<float> inL(1024), inR(1024);
    fillNoise(inL, 31);
    fillNoise(inR, 32);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
}

// ── T033: camino de degradación (sin perfil medido ⇒ referencia) ───────────
// V2 §12 T033 HoldoutSpatial: sin H medida no hay puntos hold-out reales;
// lo que se fija aquí es que el plan se RETIRA hacia referencia en vez
// de extrapolar: sanitize N0 apaga curvatura/flujo/corrección/boost, el
// compilador cae a identidad con reachability inválida, y el plan de
// referencia (mix 0) pasa bit-exacto.
// MEDICIÓN HOLD-OUT PENDIENTE (no inventada): RIR / respuesta medida en
// sala real con mic en oído en ≥2 puntos no usados en el fit; hasta
// entonces el N0 NO promete mejora espacial, solo no-degradación.
TEST(HcrT033, DegradationRetreatsToReference) {
    std::printf("[T033] HOLD-OUT PENDIENTE: sin H medida no hay puntos "
                "hold-out reales; el plan N0 se retira a referencia.\n");
    HcrControlsV2 c = HcrControlsV2::defaultsActive20();
    c.wavefrontCurvature = 80.0f;
    c.energyFlow = 70.0f;
    c.roomCorrection = 50.0f;
    c.maxBoostDb = 3.0f;
    c.temporalApertureMs = 120.0f;
    c.sanitize(0, 0.0f);  // N0: sin perfil medido
    EXPECT_FLOAT_EQ(0.0f, c.wavefrontCurvature);
    EXPECT_FLOAT_EQ(0.0f, c.energyFlow);
    EXPECT_FLOAT_EQ(0.0f, c.roomCorrection);
    EXPECT_FLOAT_EQ(0.0f, c.maxBoostDb);
    EXPECT_FLOAT_EQ(60.0f, c.temporalApertureMs) << "N0: apertura bloqueada";
    EXPECT_FLOAT_EQ(35.0f, c.temporalMix) << "la mezcla N0 se conserva";
    EXPECT_EQ(1u, c.transducerGuard);

    const ReachabilityResult reach = geneziReach();
    ReachabilityResult bad{};  // sin reachability: incertidumbre total
    PortalPlan p{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout20(), controlsFor(PortalMode::kFocus, 1, true), bad, p));
    EXPECT_TRUE(p.valid == 1);
    EXPECT_TRUE(p.isFinite());
    bool identity = (p.taps == 1);
    for (uint32_t o = 0; o < 2 && identity; ++o)
        for (uint32_t i = 0; i < 2 && identity; ++i)
            identity = (p.fir[o][i][0] == ((o == i) ? 1.0f : 0.0f));
    EXPECT_TRUE(identity) << "sin reachability el plan es identidad";
    (void)reach;

    // Plan HCR de referencia (mix 0) + renderer identidad: bit-exacto.
    HcrPlan ref{};
    ref.setIdentity(0.0f, 0.0f);
    ref.profileLevel = 0;
    ref.generation = 1;
    ref.seal();
    ASSERT_TRUE(ref.isValid());
    ASSERT_TRUE(isIdentityHcrPlan(ref));
    PortalRenderer r{};
    setupIdentityRenderer(r);
    std::vector<float> inL(2048), inR(2048);
    fillNoise(inL, 33);
    fillNoise(inR, 34);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
}

// ── T036: N0 activo — salida acotada, causal, sin NaN/Inf, sin clipping ───
// M6/V2.1: con el modelo sintético (§10) el plan N0 (mezcla 0.35,
// identidad de base) no puede clipar más allá del SafetyLimiter (techo
// 1.0 = 0 dBFS) ni producir no-finitos, y su FIR es causal.
TEST(HcrT036, N0ActiveBoundedCausalClean) {
    HcrPlan n0{};
    n0.setIdentity(kHcrN0Mix, 0.0f);  // mix 0.35 (M2), xi 0 en N0
    n0.profileLevel = 0;
    n0.generation = 1;
    n0.seal();
    ASSERT_TRUE(n0.isValid());
    ASSERT_TRUE(isIdentityHcrPlan(n0));
    EXPECT_FLOAT_EQ(kHcrN0Mix, n0.mix);
    EXPECT_EQ(1u, n0.taps);

    // Señal fuerte: ruido ±0.5 + senos a 0.9 en ambas vías.
    std::vector<float> inL(8192), inR(8192);
    fillNoise(inL, 41);
    fillNoise(inR, 42);
    std::vector<float> sL(8192), sR(8192);
    fillSine(sL, 440.0, 0.9, 48000.0);
    fillSine(sR, 880.0, 0.9, 48000.0);
    for (size_t i = 0; i < inL.size(); ++i) {
        inL[i] = 0.5f * inL[i] + 0.5f * sL[i];
        inR[i] = 0.5f * inR[i] + 0.5f * sR[i];
    }
    EXPECT_LE(peakOf(inL), 1.0);
    EXPECT_LE(peakOf(inR), 1.0);
    std::vector<float> outL, outR;
    applyHcrPlan(n0, inL, inR, outL, outR);
    for (float v : outL) EXPECT_TRUE(std::isfinite(v));
    for (float v : outR) EXPECT_TRUE(std::isfinite(v));
    EXPECT_LE(peakOf(outL), 1.0) << "techo SafetyLimiter 0 dBFS";
    EXPECT_LE(peakOf(outR), 1.0);
    // FIR identidad + mezcla: la salida es la entrada (a 1e-6 por el
    // redondeo del blend) — acotada y sin ganancia oculta.
    for (size_t i = 0; i < inL.size(); ++i) {
        EXPECT_NEAR(outL[i], inL[i], 1e-6);
        EXPECT_NEAR(outR[i], inR[i], 1e-6);
    }

    // Causalidad con FIR de 3 taps: impulso en n=100, nada antes del
    // onset, respuesta exacta en [100,102], silencio después.
    HcrPlan fir3{};
    fir3.setIdentity(1.0f, 0.0f);
    fir3.taps = 3;
    fir3.fir[0][0][0] = 0.5f;
    fir3.fir[0][0][1] = 0.3f;
    fir3.fir[0][0][2] = 0.2f;
    fir3.fir[1][1][0] = 0.5f;
    fir3.fir[1][1][1] = 0.3f;
    fir3.fir[1][1][2] = 0.2f;
    fir3.seal();
    ASSERT_TRUE(fir3.isValid());
    std::vector<float> impL(256, 0.0f), impR(256, 0.0f);
    impL[100] = 1.0f;
    impR[100] = 1.0f;
    std::vector<float> oL, oR;
    applyHcrPlan(fir3, impL, impR, oL, oR);
    for (size_t n = 0; n < 100; ++n) {
        EXPECT_FLOAT_EQ(0.0f, oL[n]) << "energía antes del directo, n=" << n;
        EXPECT_FLOAT_EQ(0.0f, oR[n]);
    }
    EXPECT_FLOAT_EQ(0.5f, oL[100]);
    EXPECT_FLOAT_EQ(0.3f, oL[101]);
    EXPECT_FLOAT_EQ(0.2f, oL[102]);
    for (size_t n = 103; n < oL.size(); ++n) {
        EXPECT_FLOAT_EQ(0.0f, oL[n]) << "cola tras FIR causal, n=" << n;
        EXPECT_FLOAT_EQ(0.0f, oR[n]);
    }
    // Plan corrupto (NaN en un tap) ⇒ isValid() falso.
    HcrPlan bad = fir3;
    bad.fir[0][0][1] = std::nanf("");
    EXPECT_FALSE(bad.isValid());
    // Límite de taps del contrato.
    EXPECT_LE(n0.taps, kHcrMaxFirTaps);
    EXPECT_LE(fir3.taps, kHcrMaxFirTaps);
    std::printf("[T036] N0 mix=%.2f peakIn=%.4f peakOut=%.4f (techo 1.0)\n",
                n0.mix, peakOf(inL), peakOf(outL));
}

// ── T037: topología Genezi N1 — el plan compila, FIR causal, headroom ──────
TEST(HcrT037, GeneziN1PlanCompiles) {
    const PortalLayout g = geneziN1Layout();
    EXPECT_EQ(PortalLayoutKind::kStereo2_1, g.kind);
    EXPECT_EQ(2u, g.inputChannels);
    EXPECT_EQ(2u, g.outputChannels) << "la 520 renderiza 2 salidas (FIR 2×2)";
    EXPECT_EQ(3u, g.speakerCount) << "L, R + sub (topología, no salida DSP)";
    // Distancias consistentes con la geometría medida (M4): L/R a 3.27 m,
    // sub a 3.25 m (incluye la caída de 1.10 m al piso).
    const double dL = std::sqrt(1.30 * 1.30 + 3.00 * 3.00);
    const double dSub =
        std::sqrt(0.58 * 0.58 + 3.00 * 3.00 + 1.10 * 1.10);
    EXPECT_NEAR(dL, g.speakers[0].distance_m, 0.01);
    EXPECT_NEAR(dL, g.speakers[1].distance_m, 0.01);
    EXPECT_NEAR(dSub, g.speakers[2].distance_m, 0.01);
    EXPECT_FLOAT_EQ(-1.30f, g.speakers[0].x_m);
    EXPECT_FLOAT_EQ(1.30f, g.speakers[1].x_m);
    EXPECT_FLOAT_EQ(3.00f, g.speakers[0].y_m);
    EXPECT_FLOAT_EQ(0.0f, g.speakers[0].z_m);
    EXPECT_FLOAT_EQ(-1.10f, g.speakers[2].z_m);

    // Plan N0 sobre la topología N1: identidad de base + mezcla 0.35,
    // FIR causal, coeficientes con headroom (<= 1.0), sellado válido.
    HcrPlan plan{};
    plan.setIdentity(kHcrN0Mix, 0.0f);
    plan.profileLevel = 1;  // N1: topología conocida, sin H medida
    plan.generation = 1;
    plan.seal();
    ASSERT_TRUE(plan.isValid());
    EXPECT_GE(plan.taps, 1u);
    EXPECT_LE(plan.taps, kHcrMaxFirTaps);
    EXPECT_LE(maxTapAbs(plan), 1.0) << "headroom: ningún coeficiente > 1";
    EXPECT_LE(plan.mix, 1.0f);
    EXPECT_FLOAT_EQ(0.0f, plan.fir[0][1][0]) << "sin diafonía en tap 0 N0";
    EXPECT_FLOAT_EQ(0.0f, plan.fir[1][0][0]);

    // El compilador v1.0 sobre el Genezi 2.0 (misma geometría L/R) cae a
    // identidad en N0/FOCUS: el plan compila y no inventa ganancia.
    const ReachabilityResult reach = geneziReach();
    PortalPlan p{};
    ASSERT_TRUE(PortalCompiler::compile(
        geneziLayout20(), controlsFor(PortalMode::kFocus, 0, true), reach,
        p));
    EXPECT_TRUE(p.valid == 1);
    EXPECT_TRUE(p.isFinite());
    EXPECT_LE(p.taps, 128u);
    bool identity = (p.taps == 1);
    for (uint32_t o = 0; o < 2 && identity; ++o)
        for (uint32_t i = 0; i < 2 && identity; ++i)
            identity = (p.fir[o][i][0] == ((o == i) ? 1.0f : 0.0f));
    EXPECT_TRUE(identity) << "N0/FOCUS Genezi ⇒ identidad (sin H medida)";
    std::printf("[T037] Genezi N1: L/R %.2f m, sub %.2f m, taps=%u mix=%.2f\n",
                dL, dSub, plan.taps, plan.mix);
}

// ── T038: handshake ABI — consumidor viejo + snapshot nuevo ⇒ bypass ───────
// El consumidor viejo solo conoce el prefijo (magic, schema, generation:
// 12 bytes). Un snapshot de schema nuevo debe leerse sin tocar campos
// nuevos y rechazarse sin crash; el audio sigue bit-exacto por bypass.
TEST(HcrT038, AbiHandshakeOldConsumer) {
    struct HcrLegacyPrefix {
        uint32_t magic;
        uint32_t schemaVersion;
        uint32_t generation;
    };
    static_assert(sizeof(HcrLegacyPrefix) == 12, "prefijo legacy de 12 B");
    EXPECT_EQ(144u, sizeof(HcrSnapshotV2)) << "ABI congelado: 144 B";
    EXPECT_EQ(140u, offsetof(HcrSnapshotV2, checksum));

    HcrSnapshotV2 snap{};
    snap.controls = HcrControlsV2::defaultsActive20();
    snap.generation = 7;
    snap.seal();
    ASSERT_TRUE(snap.isValid());

    // El lector viejo lee SOLO el prefijo del snapshot nuevo.
    HcrLegacyPrefix prefix{};
    std::memcpy(&prefix, &snap, sizeof(prefix));
    EXPECT_EQ(kHcrSnapshotMagic, prefix.magic);
    EXPECT_EQ(kHcrSchemaVersion, prefix.schemaVersion);
    EXPECT_EQ(7u, prefix.generation);

    // Snapshot de schema futuro: el prefijo se lee igual (sin tocar
    // campos nuevos), pero la puerta lo rechaza.
    HcrSnapshotV2 future = snap;
    future.schemaVersion = 2;
    future.seal();
    HcrLegacyPrefix prefix2{};
    std::memcpy(&prefix2, &future, sizeof(prefix2));
    EXPECT_EQ(kHcrSnapshotMagic, prefix2.magic);
    EXPECT_EQ(2u, prefix2.schemaVersion);
    EXPECT_FALSE(future.isValid()) << "schema 2 no lo entiende el consumidor";

    // Bypass sin crash: la puerta rechaza y el renderer no se toca.
    PortalRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout20(), kSr, 4096));
    EXPECT_FALSE(applyHcrSnapshot(r, future));
    EXPECT_FALSE(r.isEnabled());
    const PortalTelemetry t = r.telemetry();
    EXPECT_EQ(0u, t.activeOutputs);
    std::vector<float> inL(2048), inR(2048);
    fillNoise(inL, 51);
    fillNoise(inR, 52);
    std::vector<float> outL, outR;
    runBlocks(r, inL, inR, outL, outR);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
    // Y el snapshot válido de schema 1 sí pasa la puerta.
    EXPECT_TRUE(applyHcrSnapshot(r, snap));
}

// ── HCR Renderer / PlanCompiler (§9.3, API REAL entregada por los ─────────
// frentes): se activan cuando HcrRenderer.hpp / HcrPlanCompiler.hpp
// existen en el árbol (FASE A: no existían; FASE B: entregados 13:00–
// 13:04 CST). API REAL (verificada contra los headers, NO supuesta):
//   hcr::compileN0Plan(float sampleRate) -> HcrPlan (función libre)
//   hcr::compile(controls, RoomModalStateSpace, sr, out) -> bool
//   hcr::validatePlan(plan, sr) -> bool
//   hcr::HcrPlanDoubleSlot::publish/load/generation
//   hcr::HcrRenderer::prepare/publishPlan(const HcrPlan&)/process/
//     setBypass/reset/telemetry/planActive/setTier/degradeOneStep/...
// La firma del spec §9.3 publishPlan(HcrPlanHandle) quedó adaptada por
// el frente 9 a publishPlan(const HcrPlan&) — documentado en su header.
#if __has_include("../portal/hcr/HcrRenderer.hpp")
#include "../portal/hcr/HcrRenderer.hpp"

namespace {
// Procesa `blocks` bloques de kBlock por el renderer HCR.
void runHcrBlocks(hcr::HcrRenderer& r, const std::vector<float>& inL,
                  const std::vector<float>& inR, std::vector<float>& outL,
                  std::vector<float>& outR, int blocks) {
    const size_t total = inL.size();
    outL.assign(total, 0.0f);
    outR.assign(total, 0.0f);
    for (int b = 0; b < blocks; ++b) {
        const float* in[2] = {inL.data(), inR.data()};
        float* out[2] = {outL.data(), outR.data()};
        r.process(in, out, 2, 2, static_cast<uint32_t>(total));
    }
}

// Plan N0-equivalente construido EN EL TEST (identidad + mezcla 0.35 +
// ξ 0.05, sellado): los tests del renderer prueban el RENDERER, no el
// compilador; el plan N0 real de hcr::compileN0Plan se prueba en
// HcrPlanCompiler.CompileN0Plan (bloque siguiente).
HcrPlan makeTestN0Plan() {
    HcrPlan p{};
    p.setIdentity(kHcrN0Mix, 0.05f);
    p.profileLevel = 0;
    p.generation = 1;
    p.seal();
    return p;
}
}  // namespace

TEST(HcrRenderer, BypassIsBitExact) {
    hcr::HcrRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout20(), kSr, 4096));
    EXPECT_FALSE(r.planActive());
    std::vector<float> inL(kBlock), inR(kBlock);
    fillNoise(inL, 61);
    fillNoise(inR, 62);
    std::vector<float> outL, outR;
    runHcrBlocks(r, inL, inR, outL, outR, 4);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(inR.data(), outR.data(),
                             inR.size() * sizeof(float)));
    // Sin plan y con bypass OFF: sigue en referencia (sin plan ⇒ bypass).
    r.setBypass(false);
    runHcrBlocks(r, inL, inR, outL, outR, 4);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    // Con plan N0 publicado pero bypass ON: ruta original.
    const HcrPlan n0 = makeTestN0Plan();
    ASSERT_TRUE(n0.isValid());
    ASSERT_TRUE(r.publishPlan(n0));
    EXPECT_TRUE(r.planActive());
    r.setBypass(true);
    runHcrBlocks(r, inL, inR, outL, outR, 4);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
    r.reset();
    runHcrBlocks(r, inL, inR, outL, outR, 4);
    EXPECT_EQ(0, std::memcmp(inL.data(), outL.data(),
                             inL.size() * sizeof(float)));
}

TEST(HcrRenderer, TelemetryDefaults) {
    hcr::HcrRenderer r{};
    ASSERT_TRUE(r.prepare(geneziLayout20(), kSr, 4096));
    const HcrTelemetryV2 t = r.telemetry();
    EXPECT_EQ(0u, t.hcrActive) << "sin plan no hay HCR activo";
    EXPECT_EQ(kHcrExperimental, t.experimental) << "build 520 experimental";
    EXPECT_EQ(0u, t.profileLevel);
    EXPECT_EQ(0u, t.activeOutputs);
    EXPECT_EQ(static_cast<uint32_t>(HcrTier::kFull), t.thermalTier);
}

// N0 activo por el renderer real: plan Genezi N1 (2.1 con 2 salidas DSP)
// prepara, publica, renderiza acotado y sin NaN/Inf; telemetría dice
// hcrActive; el tier Off devuelve a referencia sin silenciar (T036+T037
// a nivel de renderer).
TEST(HcrRenderer, N0PlanRendersBounded) {
    hcr::HcrRenderer r{};
    ASSERT_TRUE(r.prepare(geneziN1Layout(), kSr, 4096))
        << "Genezi N1 (2.1 topológico, 2 salidas DSP) prepara";
    const HcrPlan n0 = makeTestN0Plan();
    ASSERT_TRUE(n0.isValid());
    EXPECT_FLOAT_EQ(kHcrN0Mix, n0.mix);
    ASSERT_TRUE(r.publishPlan(n0));
    EXPECT_TRUE(r.planActive());
    r.setBypass(false);
    std::vector<float> inL(1024), inR(1024);
    fillNoise(inL, 63);
    fillNoise(inR, 64);
    std::vector<float> sL(1024), sR(1024);
    fillSine(sL, 440.0, 0.9, 48000.0);
    fillSine(sR, 880.0, 0.9, 48000.0);
    for (size_t i = 0; i < inL.size(); ++i) {
        inL[i] = 0.5f * inL[i] + 0.5f * sL[i];
        inR[i] = 0.5f * inR[i] + 0.5f * sR[i];
    }
    std::vector<float> outL, outR;
    runHcrBlocks(r, inL, inR, outL, outR, 8);  // el slew de mezcla sube
    for (float v : outL) EXPECT_TRUE(std::isfinite(v));
    for (float v : outR) EXPECT_TRUE(std::isfinite(v));
    EXPECT_LE(peakOf(outL), 1.0) << "techo SafetyLimiter 0 dBFS";
    EXPECT_LE(peakOf(outR), 1.0);
    const HcrTelemetryV2 t = r.telemetry();
    EXPECT_EQ(1u, t.hcrActive) << "plan N0 + bypass OFF ⇒ HCR activo";
    EXPECT_EQ(2u, t.activeOutputs);
    EXPECT_EQ(0u, t.profileLevel) << "plan N0";
    EXPECT_GT(t.xiMean, 0.0f);
    EXPECT_LT(t.xiMean, 1.0f);
    EXPECT_GE(t.minReserveDb, -0.01f) << "headroom: sin boost";
    // Tier Off: PHA OFF, sin silenciar (la salida sigue finita y acotada).
    r.setTier(HcrTier::kOff);
    EXPECT_FALSE(r.boundaryActive());
    runHcrBlocks(r, inL, inR, outL, outR, 8);
    for (float v : outL) EXPECT_TRUE(std::isfinite(v));
    EXPECT_LE(peakOf(outL), 1.0);
    EXPECT_EQ(0u, r.telemetry().hcrActive);
    EXPECT_EQ(0u, r.activeModes());
    r.setTier(HcrTier::kFull);
    EXPECT_TRUE(r.boundaryActive());
    EXPECT_EQ(16u, r.activeModes());
    // Degradación por pasos: Off es el tope, no bloquea la salida.
    for (int i = 0; i < 5; ++i) EXPECT_TRUE(r.degradeOneStep());
    EXPECT_FALSE(r.degradeOneStep()) << "ya en Off";
    EXPECT_EQ(HcrTier::kOff, r.tier());
    for (int i = 0; i < 5; ++i) EXPECT_TRUE(r.recoverOneStep());
    EXPECT_FALSE(r.recoverOneStep()) << "ya en Full";
}

#endif  // __has_include HcrRenderer.hpp

#if __has_include("../portal/hcr/HcrPlanCompiler.hpp")
#include "../portal/hcr/HcrPlanCompiler.hpp"

// API REAL (funciones libres en portal::hcr, verificadas en el header
// entregado por el frente del compilador): compileN0Plan(sr) -> HcrPlan;
// compile(controls, model, sr, out); validatePlan(plan, sr);
// HcrPlanDoubleSlot::publish/load/generation.
TEST(HcrPlanCompiler, CompileN0Plan) {
    const HcrPlan plan = hcr::compileN0Plan(kSr);
    ASSERT_TRUE(plan.isValid());
    EXPECT_FLOAT_EQ(kHcrN0Mix, plan.mix) << "mezcla N0 0.35 (M2)";
    EXPECT_EQ(0u, plan.profileLevel) << "plan N0";
    EXPECT_GE(plan.taps, 1u);
    EXPECT_LE(plan.taps, kHcrMaxFirTaps);
    EXPECT_TRUE(isIdentityHcrPlan(plan)) << "sin H medida: FIR identidad";
    // ξ a 60 ms cae entre los ratios §10 de 50 ms (0.06569729) y 120 ms
    // (0.04845157): el plan publica su ξ real, no un 0.65 inventado.
    EXPECT_GT(plan.xi, 0.03f);
    EXPECT_LT(plan.xi, 0.10f);
    EXPECT_TRUE(hcr::validatePlan(plan, kSr)) << "cerrojo del compilador";
    EXPECT_LE(maxTapAbs(plan), 1.0) << "headroom";
    EXPECT_FALSE(hcr::validatePlan(plan, 4000.0f)) << "sr fuera de rango";
    // El plan N0 aplicado no clipa ni produce no-finitos (T036 a nivel
    // de compilador).
    std::vector<float> inL(4096), inR(4096);
    fillNoise(inL, 71);
    fillNoise(inR, 72);
    std::vector<float> outL, outR;
    applyHcrPlan(plan, inL, inR, outL, outR);
    for (float v : outL) EXPECT_TRUE(std::isfinite(v));
    for (float v : outR) EXPECT_TRUE(std::isfinite(v));
    EXPECT_LE(peakOf(outL), 1.0);
    EXPECT_LE(peakOf(outR), 1.0);
    std::printf("[T036-compiler] N0 xi=%.5f mix=%.2f peakOut=%.4f\n",
                plan.xi, plan.mix, peakOf(outL));
}

TEST(HcrPlanCompiler, CompileAndDoubleSlot) {
    HcrControlsV2 c = HcrControlsV2::defaultsActive20();
    c.sanitize(0, 0.0f);  // N0, como los recibe compile()
    const RoomModalStateSpace model = RoomModalStateSpace::syntheticPrior();
    ASSERT_TRUE(model.isValid());
    HcrPlan out{};
    ASSERT_TRUE(hcr::compile(c, model, kSr, out));
    EXPECT_TRUE(out.isValid());
    EXPECT_TRUE(hcr::validatePlan(out, kSr));
    // Degradación M2: ξ (~0.06) < umbral (0.65) ⇒ mezcla 0.35·ξ/0.65.
    EXPECT_GT(out.mix, 0.0f);
    EXPECT_LE(out.mix, kHcrN0Mix);
    EXPECT_GT(out.xi, 0.03f);
    EXPECT_LT(out.xi, 0.10f);
    // Controles inválidos ⇒ false + identidad (fail-closed).
    HcrControlsV2 bad = c;
    bad.enabled = 5;
    HcrPlan outBad{};
    EXPECT_FALSE(hcr::compile(bad, model, kSr, outBad));
    EXPECT_FLOAT_EQ(0.0f, outBad.mix);
    // Plan corrupto ⇒ el cerrojo lo rechaza.
    HcrPlan tampered = hcr::compileN0Plan(kSr);
    tampered.fir[0][0][0] = std::nanf("");
    EXPECT_FALSE(hcr::validatePlan(tampered, kSr));
    // Doble slot §9.8: publica N0, carga la misma generación; un plan
    // inválido no desplaza al activo.
    hcr::HcrPlanDoubleSlot slot{};
    EXPECT_EQ(0u, slot.generation());
    const HcrPlan n0 = hcr::compileN0Plan(kSr);
    ASSERT_TRUE(slot.publish(n0, kSr));
    EXPECT_EQ(n0.generation, slot.generation());
    HcrPlan loaded{};
    ASSERT_TRUE(slot.load(loaded));
    EXPECT_EQ(n0.generation, loaded.generation);
    EXPECT_TRUE(loaded.isValid());
    EXPECT_FALSE(slot.publish(tampered, kSr));
    ASSERT_TRUE(slot.load(loaded));
    EXPECT_EQ(n0.generation, loaded.generation) << "el activo se conserva";
}

#endif  // __has_include HcrPlanCompiler.hpp
