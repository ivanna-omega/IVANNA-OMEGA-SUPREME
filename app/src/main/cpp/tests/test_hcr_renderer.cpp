// test_hcr_renderer.cpp — PHA-6 V2 §12: HcrRenderer + PortalProfileStore.
// Frente 9 (§17 PASO 3 + PASO 9 parcial).
//   T028 NoRTAlloc: cero asignaciones/locks/IO/JNI en el callback.
//   T030 Crossfade: cambio de plan sin click, drop ni contenido repetido.
//   T031 CPUBudget: p99 dentro del budget del callback HAL (host; G85 pendiente).
//   T032 ThermalShed: la máquina de tiers degrada en orden antes de perder seguridad.
//   T033 HoldoutSpatial: sin perfil medido en la 520, camino de degradación + pendiente.
// Además: guardas de prepare/publishPlan, bypass sin plan, reset, y
// round-trip + validación fail-closed del PortalProfileStore (§5.4).
// Estilo: gtest, como el resto de test_*.cpp del árbol. Driver standalone
// (su propio main vía gtest_main) para correr en host sin tocar CMakeLists.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/hcr/HcrPlanCompiler.hpp"
#include "../portal/hcr/HcrRenderer.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"
#include "../portal/hcr/PortalProfileStore.hpp"
#include "../portal/hcr/RoomModalStateSpace.hpp"

using namespace portal;
using namespace portal::hcr;

namespace {

// ── Detector de asignación en RT (patrón de test_rt_no_alloc.cpp) ───────────
// El flag solo se levanta alrededor de process(): cualquier operator new
// dentro del callback incrementa el contador. gtest fuera del flag no cuenta.
std::atomic<bool> g_inRt{false};
std::atomic<size_t> g_rtAllocCount{0};

}  // namespace

void* operator new(std::size_t size) {
    if (g_inRt.load(std::memory_order_relaxed)) {
        g_rtAllocCount.fetch_add(1, std::memory_order_relaxed);
    }
    if (size == 0) size = 1;
    if (void* p = std::malloc(size)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) {
    if (g_inRt.load(std::memory_order_relaxed)) {
        g_rtAllocCount.fetch_add(1, std::memory_order_relaxed);
    }
    if (size == 0) size = 1;
    if (void* p = std::malloc(size)) return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    if (g_inRt.load(std::memory_order_relaxed)) {
        g_rtAllocCount.fetch_add(1, std::memory_order_relaxed);
    }
    if (size == 0) size = 1;
    return std::malloc(size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    if (g_inRt.load(std::memory_order_relaxed)) {
        g_rtAllocCount.fetch_add(1, std::memory_order_relaxed);
    }
    if (size == 0) size = 1;
    return std::malloc(size);
}
void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete[](void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { std::free(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { std::free(ptr); }

namespace {

constexpr float kSr = 48000.0f;
constexpr uint32_t kBlock = 128;
constexpr uint32_t kMaxFrames = 8192;  // > buffers de test (4800)

// Layout Genezi N1 precargado (M4): 2.1 topológico, 2 salidas DSP.
PortalLayout geneziLayout() { return geneziN1Layout(); }

HcrPlan makePlan(uint64_t generation, float mix, float xi, float directGain,
                 float tap1Gain = 0.0f, uint32_t taps = 1,
                 uint32_t profileLevel = 0) {
    HcrPlan p{};
    p.generation = generation;
    p.profileLevel = profileLevel;
    p.taps = taps;
    p.mix = mix;
    p.xi = xi;
    p.setIdentity(mix, xi);  // resetea FIR a identidad y fija mix/xi
    p.taps = taps;
    for (uint32_t o = 0; o < 2; ++o) {
        p.fir[o][o][0] = directGain;
        if (taps > 1) p.fir[o][o][1] = tap1Gain;
    }
    p.generation = generation;
    p.profileLevel = profileLevel;
    p.seal();
    return p;
}

struct StereoBuffers {
    std::vector<float> inL, inR, outL, outR;
    const float* in[2]{};
    float* out[2]{};
    explicit StereoBuffers(uint32_t frames)
        : inL(frames, 0.0f), inR(frames, 0.0f), outL(frames, 0.0f),
          outR(frames, 0.0f) {
        in[0] = inL.data();
        in[1] = inR.data();
        out[0] = outL.data();
        out[1] = outR.data();
    }
    void fillSine(float freqHz, float amp, uint32_t frames, float phase0 = 0.0f) {
        for (uint32_t n = 0; n < frames; ++n) {
            const float ph = phase0 + 2.0f * 3.14159265358979f * freqHz *
                                         static_cast<float>(n) / kSr;
            inL[n] = amp * std::sin(ph);
            inR[n] = amp * std::sin(ph);
        }
    }
    void fillDc(float v, uint32_t frames) {
        std::fill(inL.begin(), inL.begin() + static_cast<ptrdiff_t>(frames), v);
        std::fill(inR.begin(), inR.begin() + static_cast<ptrdiff_t>(frames), v);
    }
};

void prepareReady(HcrRenderer& r) {
    EXPECT_TRUE(r.prepare(geneziLayout(), kSr, kMaxFrames));
}

float maxAbs(const std::vector<float>& v, uint32_t n) {
    float m = 0.0f;
    for (uint32_t i = 0; i < n; ++i) m = std::max(m, std::fabs(v[i]));
    return m;
}

bool allFinite(const std::vector<float>& v, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i)
        if (!std::isfinite(v[i])) return false;
    return true;
}

std::string readFile(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) return {};
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::string s(static_cast<size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) std::fread(s.data(), 1, s.size(), f);
    std::fclose(f);
    return s;
}

bool writeFile(const char* path, const std::string& s) {
    std::FILE* f = std::fopen(path, "wb");
    if (f == nullptr) return false;
    const size_t w = std::fwrite(s.data(), 1, s.size(), f);
    std::fclose(f);
    return w == s.size();
}

// ── Guardas básicas ─────────────────────────────────────────────────────────

TEST(HcrRendererGuards, PrepareRejectsBadArgs) {
    HcrRenderer r;
    PortalLayout bad = geneziLayout();
    bad.inputChannels = 1;
    EXPECT_FALSE(r.prepare(bad, kSr, kMaxFrames));
    EXPECT_FALSE(r.prepare(geneziLayout(), 100.0f, kMaxFrames));
    EXPECT_FALSE(r.prepare(geneziLayout(), kSr, 0));
    EXPECT_FALSE(r.planActive());
}

TEST(HcrRendererGuards, PublishRejectsInvalidPlan) {
    HcrRenderer r; prepareReady(r);
    HcrPlan p = makePlan(0, 0.35f, 0.5f, 1.0f);  // generación 0: inválida
    EXPECT_FALSE(r.publishPlan(p));
    HcrPlan bad = makePlan(1, 0.35f, 0.5f, 1.0f);
    bad.fir[0][0][0] = std::nanf("");
    bad.seal();  // checksum válido, coeficiente NaN
    EXPECT_FALSE(r.publishPlan(bad));
    HcrPlan badMix = makePlan(1, 1.5f, 0.5f, 1.0f);  // mix fuera de [0,1]
    EXPECT_FALSE(r.publishPlan(badMix));
    HcrPlan badSum = makePlan(1, 0.35f, 0.5f, 1.0f);
    badSum.checksum ^= 0xdeadbeefu;  // checksum roto
    EXPECT_FALSE(r.publishPlan(badSum));
    EXPECT_FALSE(r.planActive());
}

TEST(HcrRendererGuards, NoPlanMeansIdentityBypass) {
    HcrRenderer r; prepareReady(r);
    r.setBypass(false);  // aun con bypass OFF, sin plan ⇒ identidad
    StereoBuffers b(kBlock);
    b.fillSine(440.0f, 0.9f, kBlock);
    r.process(b.in, b.out, 2, 2, kBlock);
    for (uint32_t n = 0; n < kBlock; ++n) {
        EXPECT_FLOAT_EQ(b.outL[n], b.inL[n]);
        EXPECT_FLOAT_EQ(b.outR[n], b.inR[n]);
    }
    EXPECT_EQ(r.telemetry().hcrActive, 0u);
    EXPECT_EQ(r.telemetry().activeOutputs, 0u);
}

TEST(HcrRendererGuards, NonFiniteInputFailsClosed) {
    HcrRenderer r; prepareReady(r);
    EXPECT_TRUE(r.publishPlan(makePlan(1, 0.35f, 0.5f, 1.0f)));
    r.setBypass(false);
    StereoBuffers b(kBlock);
    b.fillDc(0.5f, kBlock);
    b.inL[10] = std::nanf("");
    b.inR[20] = std::numeric_limits<float>::infinity();
    r.process(b.in, b.out, 2, 2, kBlock);
    EXPECT_TRUE(allFinite(b.outL, kBlock));
    EXPECT_TRUE(allFinite(b.outR, kBlock));
    EXPECT_FLOAT_EQ(b.outL[10], 0.0f);
}

// ── T028: cero asignaciones en el callback ──────────────────────────────────

TEST(HcrT028, NoRtAllocOver100kBlocks) {
    HcrRenderer r; prepareReady(r);
    ASSERT_TRUE(r.publishPlan(makePlan(1, 0.35f, 0.5f, 1.0f, 0.25f, 2, 1)));
    r.setBypass(false);
    StereoBuffers b(kBlock);
    b.fillSine(440.0f, 0.9f, kBlock);

    constexpr uint32_t kBlocks = 100000;
    g_rtAllocCount.store(0, std::memory_order_relaxed);
    float peak = 0.0f;
    const auto t0 = std::chrono::steady_clock::now();
    for (uint32_t blk = 0; blk < kBlocks; ++blk) {
        // Cambio de tier off-RT entre bloques (no cuenta como RT).
        if (blk == 50000) r.setTier(HcrTier::kFewerModes);
        if (blk == 75000) r.setTier(HcrTier::kFull);
        g_inRt.store(true, std::memory_order_relaxed);
        r.process(b.in, b.out, 2, 2, kBlock);
        g_inRt.store(false, std::memory_order_relaxed);
        peak = std::max(peak, maxAbs(b.outL, kBlock));
        peak = std::max(peak, maxAbs(b.outR, kBlock));
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double totalMs =
        std::chrono::duration<double, std::milli>(t1 - t0).count();

    EXPECT_EQ(g_rtAllocCount.load(), 0u) << "asignaciones dentro de process()";
    EXPECT_TRUE(allFinite(b.outL, kBlock));
    EXPECT_TRUE(allFinite(b.outR, kBlock));
    EXPECT_LE(peak, 1.0f) << "salida acotada con entrada 0.9 y FIR |g|<=1.25";
    EXPECT_EQ(r.telemetry().xruns, 0u);
    std::printf("[T028] 100000 bloques x 128f @48k: %.2f ms total, "
                "%.4f us/bloque, pico salida %.4f, allocs RT %zu\n",
                totalMs, totalMs * 1000.0 / kBlocks, static_cast<double>(peak),
                g_rtAllocCount.load());
}

// ── T030: cambio de plan sin click, drop ni contenido repetido ──────────────

TEST(HcrT030, PlanChangeHasNoClickDropOrRepeat) {
    HcrRenderer r; prepareReady(r);
    ASSERT_TRUE(r.publishPlan(makePlan(1, 0.35f, 0.5f, 1.0f)));
    r.setBypass(false);
    constexpr uint32_t kFrames = 4800;  // 100 ms @48k
    StereoBuffers b(kFrames);
    b.fillSine(440.0f, 0.5f, kFrames);
    r.process(b.in, b.out, 2, 2, kFrames);
    // Publica plan B (ganancia directa 0.5 + tap1 0.25) y procesa 100 ms.
    ASSERT_TRUE(r.publishPlan(makePlan(2, 0.35f, 0.5f, 0.5f, 0.25f, 2, 1)));
    StereoBuffers b2(kFrames);
    b2.fillSine(440.0f, 0.5f, kFrames, 2.0f * 3.14159265358979f * 440.0f *
                                             static_cast<float>(kFrames) / kSr);
    r.process(b2.in, b2.out, 2, 2, kFrames);

    // Sin click: el salto máximo entre muestras consecutivas no supera
    // ~4× el salto máximo de la entrada senoidal (0.5·2π·440/48000 ≈ 0.029).
    float maxStep = 0.0f;
    float prev = b.outL[kFrames - 1];
    for (uint32_t n = 0; n < kFrames; ++n) {
        maxStep = std::max(maxStep, std::fabs(b2.outL[n] - prev));
        prev = b2.outL[n];
    }
    EXPECT_LE(maxStep, 0.12f) << "salto entre muestras = click";
    EXPECT_TRUE(allFinite(b2.outL, kFrames));

    // Sin drop ni contenido repetido: con DC, tras el crossfade (20 ms)
    // la salida converge al valor estacionario del plan B:
    // out = (1−0.35)·0.5 + 0.35·0.5·(0.5+0.25) = 0.45625.
    StereoBuffers d(4800);
    d.fillDc(0.5f, 4800);
    r.process(d.in, d.out, 2, 2, 4800);  // asienta el plan B
    d.fillDc(0.5f, 4800);
    r.process(d.in, d.out, 2, 2, 4800);
    for (uint32_t n = 2400; n < 4800; ++n) {
        EXPECT_NEAR(d.outL[n], 0.45625f, 1e-3f);
        EXPECT_NEAR(d.outR[n], 0.45625f, 1e-3f);
    }
    // Sin repetición: la segunda mitad no es una copia de la primera
    // (el crossfade ya terminó; la salida es estacionaria, no un bucle).
    float maxStepDc = 0.0f;
    for (uint32_t n = 2401; n < 4800; ++n)
        maxStepDc = std::max(maxStepDc, std::fabs(d.outL[n] - d.outL[n - 1]));
    EXPECT_LE(maxStepDc, 1e-4f);
    std::printf("[T030] maxStep seno %.5f (limite 0.12), DC estacionario "
                "%.5f (esperado 0.45625)\n",
                static_cast<double>(maxStep),
                static_cast<double>(d.outL[4799]));
}

// ── T031: p99 dentro del budget del callback HAL (host) ─────────────────────

TEST(HcrT031, CpuBudgetP99WithinHalBudget) {
    HcrRenderer r; prepareReady(r);
    ASSERT_TRUE(
        r.publishPlan(makePlan(1, 0.35f, 0.5f, 1.0f, 0.25f, 2, 1)));
    r.setBypass(false);
    StereoBuffers b(kBlock);
    b.fillSine(1000.0f, 0.9f, kBlock);

    constexpr uint32_t kBlocks = 100000;
    std::vector<float> times;
    times.reserve(kBlocks);
    for (uint32_t blk = 0; blk < kBlocks; ++blk) {
        const auto t0 = std::chrono::steady_clock::now();
        r.process(b.in, b.out, 2, 2, kBlock);
        const auto t1 = std::chrono::steady_clock::now();
        times.push_back(static_cast<float>(
            std::chrono::duration<double, std::milli>(t1 - t0).count()));
    }
    std::sort(times.begin(), times.end());
    const auto pct = [&times](double p) {
        size_t idx = static_cast<size_t>(p * static_cast<double>(times.size()));
        if (idx >= times.size()) idx = times.size() - 1;
        return times[idx];
    };
    double sum = 0.0;
    for (float v : times) sum += v;
    const double meanMs = sum / static_cast<double>(times.size());
    const double p95 = pct(0.95);
    const double p99 = pct(0.99);
    const double maxMs = times.back();
    // Budget HAL: un bloque de 128 frames @48 kHz dura 2.6667 ms.
    const double budgetMs = 1000.0 * static_cast<double>(kBlock) / kSr;
    const HcrTelemetryV2 tel = r.telemetry();
    std::printf("[T031] HOST x86_64: bloques=%u media=%.4f ms p95=%.4f ms "
                "p99=%.4f ms max=%.4f ms budget HAL=%.4f ms | telemetria "
                "media=%.4f p95=%.4f p99=%.4f ms xruns=%llu\n",
                kBlocks, meanMs, p95, p99, maxMs, budgetMs,
                static_cast<double>(tel.callbackMeanMs),
                static_cast<double>(tel.callbackP95Ms),
                static_cast<double>(tel.callbackP99Ms),
                static_cast<unsigned long long>(tel.xruns));
    EXPECT_LT(p99, budgetMs) << "p99 fuera del budget del callback HAL";
    EXPECT_LT(tel.callbackP99Ms, static_cast<float>(budgetMs));
    EXPECT_EQ(tel.xruns, 0u);
    // MEDICIÓN EN EL G85 PENDIENTE: estos números son de host x86_64
    // (clang++-18, VM). El budget real del HAL en el Moto G85 (48 kHz,
    // 128 frames) debe medirse en el dispositivo antes de la 521.
}

// ── T032: degradación por tiers en orden ────────────────────────────────────

TEST(HcrT032, ThermalShedDegradesInOrder) {
    HcrRenderer r; prepareReady(r);
    // Plan con mix 1.0 y FIR ganancia 0.5: DC 1.0 -> salida = mezcla.
    ASSERT_TRUE(r.publishPlan(makePlan(1, 1.0f, 0.5f, 0.5f, 0.0f, 1, 1)));
    r.setBypass(false);
    StereoBuffers b(4800);
    b.fillDc(1.0f, 4800);

    // Salida estacionaria esperada por tier (mix efectivo × 0.5 + resto):
    //   tier 0/1: m=1.00 -> 0.50 | tier 2: m=0.50 -> 0.75
    //   tier 3: m=0.25 -> 0.875 | tier 4: m=0.10 -> 0.95 | tier 5: m=0 -> 1.00
    const float expected[6] = {0.50f, 0.50f, 0.75f, 0.875f, 0.95f, 1.00f};
    const uint32_t modes[6] = {16, 16, 8, 8, 8, 0};
    float prevOut = 1.0f;
    for (uint32_t tier = 0; tier < 6; ++tier) {
        r.setTier(static_cast<HcrTier>(tier));
        EXPECT_EQ(r.tier(), static_cast<HcrTier>(tier));
        EXPECT_EQ(r.activeModes(), modes[tier]);
        b.fillDc(1.0f, 4800);
        r.process(b.in, b.out, 2, 2, 4800);  // asienta slew (5 ms)
        b.fillDc(1.0f, 4800);
        r.process(b.in, b.out, 2, 2, 4800);
        EXPECT_NEAR(b.outL[4799], expected[tier], 1e-3f)
            << "tier " << tier;
        EXPECT_EQ(r.telemetry().thermalTier, tier);
        // La degradación es monótona hacia la referencia (sin saltos):
        EXPECT_LE(std::fabs(b.outL[4799] - prevOut), 0.5f);
        prevOut = b.outL[4799];
        if (tier < 5) {
            EXPECT_EQ(r.telemetry().hcrActive, 1u);
        } else {
            EXPECT_EQ(r.telemetry().hcrActive, 0u);
            EXPECT_EQ(r.telemetry().activeOutputs, 0u);
        }
    }
    // degradeOneStep / recoverOneStep caminan en orden y se detienen.
    r.setTier(HcrTier::kFull);
    for (uint32_t i = 0; i < 5; ++i) {
        EXPECT_TRUE(r.degradeOneStep());
        EXPECT_EQ(static_cast<uint32_t>(r.tier()), i + 1);
    }
    EXPECT_FALSE(r.degradeOneStep());
    EXPECT_EQ(r.tier(), HcrTier::kOff);
    for (uint32_t i = 0; i < 5; ++i) {
        EXPECT_TRUE(r.recoverOneStep());
        EXPECT_EQ(static_cast<uint32_t>(r.tier()), 4 - i);
    }
    EXPECT_FALSE(r.recoverOneStep());
    EXPECT_EQ(r.tier(), HcrTier::kFull);
    // Curvatura/flujo se apagan en tier 3; frontera en tier 4.
    r.setTier(HcrTier::kNoCurvatureFlux);
    EXPECT_FALSE(r.curvatureActive());
    EXPECT_FALSE(r.fluxActive());
    EXPECT_TRUE(r.boundaryActive());
    r.setTier(HcrTier::kNoBoundary);
    EXPECT_FALSE(r.boundaryActive());
    // El SafetyLimiter NO vive en el renderer: la salida nunca se
    // bloquea al degradar (sigue habiendo audio = entrada, tier 5).
    r.setTier(HcrTier::kOff);
    b.fillDc(0.7f, 4800);
    r.process(b.in, b.out, 2, 2, 4800);
    EXPECT_NEAR(b.outL[4799], 0.7f, 1e-3f);
    std::printf("[T032] tiers 0..5: salidas DC 0.50/0.50/0.75/0.875/0.95/1.00 "
                "verificadas; degrade/recover ordenados\n");
}

// ── T033: holdout espacial sin perfil medido + store §5.4 ──────────────────

TEST(HcrT033, HoldoutPathWithoutMeasuredProfile) {
    // Sin perfil medido en la 520: N0 y N1 reportan holdout pendiente y
    // el renderer usa el plan N0 (mix 0.35, sin curvatura/flujo).
    PortalProfileStore store;
    EXPECT_EQ(store.currentLevel(), 0u);
    EXPECT_TRUE(store.holdoutPending());
    EXPECT_FALSE(store.hasProfile());

    HcrProfile genezi = PortalProfileStore::makeGeneziN1(48000.0f);
    EXPECT_EQ(genezi.profileLevel, 1u);
    EXPECT_EQ(genezi.layout.speakerCount, 3u);
    EXPECT_FLOAT_EQ(genezi.layout.speakers[0].x_m, -1.30f);
    EXPECT_FLOAT_EQ(genezi.layout.speakers[1].x_m, 1.30f);
    EXPECT_EQ(genezi.holdoutPoints, 0u);
    EXPECT_TRUE(PortalProfileStore::validate(genezi, nullptr));
    ASSERT_TRUE(store.setCurrent(genezi));
    EXPECT_EQ(store.currentLevel(), 1u);
    EXPECT_TRUE(store.hasProfile());
    EXPECT_TRUE(store.holdoutPending());  // N1: topología, sin medición

    // El plan N0 con el perfil N1 sigue siendo el camino activo.
    HcrRenderer r; prepareReady(r);
    EXPECT_TRUE(r.publishPlan(makePlan(1, 0.35f, 0.5f, 1.0f, 0.0f, 1, 1)));
    r.setBypass(false);
    StereoBuffers b(kBlock);
    b.fillDc(0.5f, kBlock);
    r.process(b.in, b.out, 2, 2, kBlock);
    EXPECT_EQ(r.telemetry().profileLevel, 1u);
    EXPECT_EQ(r.telemetry().hcrActive, 1u);
    std::printf("[T033] holdout PENDIENTE en la 520: N0/N1 sin puntos "
                "medidos; la medicion espacial en el G85 (5-9 puntos, "
                "sweeps con Esse presente) queda pendiente\n");
}

TEST(HcrProfileStore, RoundTripAndFailClosed) {
    const char* path = "/tmp/test_hcr_profile_genezi.json";
    PortalProfileStore store;
    HcrProfile genezi =
        PortalProfileStore::makeGeneziN1ForDevice(48000.0f, "dev-g85-hash");
    ASSERT_TRUE(store.setCurrent(genezi));
    ASSERT_TRUE(store.save(path));

    PortalProfileStore loaded;
    ASSERT_TRUE(loaded.load(path));
    EXPECT_EQ(loaded.currentLevel(), 1u);
    EXPECT_EQ(loaded.current().layout.speakerCount, 3u);
    EXPECT_FLOAT_EQ(loaded.current().layout.speakers[0].x_m, -1.30f);
    EXPECT_FLOAT_EQ(loaded.current().layout.speakers[2].x_m, -0.58f);
    EXPECT_STREQ(loaded.current().profileId, genezi.profileId);
    EXPECT_EQ(loaded.current().checksum, genezi.checksum);
    EXPECT_FLOAT_EQ(loaded.current().sampleRate, 48000.0f);

    // Ligadura de dispositivo: otro hash ⇒ rechazo; mismo hash ⇒ ok.
    PortalProfileStore other;
    EXPECT_FALSE(other.loadForDevice(path, "otro-dispositivo"));
    EXPECT_EQ(other.currentLevel(), 0u);  // conserva N0
    EXPECT_TRUE(other.loadForDevice(path, "dev-g85-hash"));
    // Perfil sin ligar: loadForDevice lo rechaza (fail-closed).
    PortalProfileStore store2;
    ASSERT_TRUE(store2.setCurrent(PortalProfileStore::makeGeneziN1(48000.0f)));
    ASSERT_TRUE(store2.save("/tmp/test_hcr_profile_unbound.json"));
    PortalProfileStore unbound;
    EXPECT_FALSE(unbound.loadForDevice("/tmp/test_hcr_profile_unbound.json",
                                       "dev-g85-hash"));
    EXPECT_TRUE(unbound.load("/tmp/test_hcr_profile_unbound.json"));

    // Checksum corrupto ⇒ rechazo y se conserva el actual.
    std::string text = readFile(path);
    ASSERT_FALSE(text.empty());
    const size_t pos = text.find("\"checksum\": ");
    ASSERT_NE(pos, std::string::npos);
    text[pos + 12] = (text[pos + 12] == '0' ? '1' : '0');
    ASSERT_TRUE(writeFile("/tmp/test_hcr_profile_bad.json", text));
    PortalProfileStore bad;
    ASSERT_TRUE(bad.load(path));
    EXPECT_FALSE(bad.load("/tmp/test_hcr_profile_bad.json"));
    EXPECT_EQ(bad.currentLevel(), 1u);

    // Sample rate fuera de rango ⇒ rechazo.
    std::string text2 = readFile(path);
    const size_t sr = text2.find("\"sample_rate\": ");
    ASSERT_NE(sr, std::string::npos);
    text2.replace(sr, 22, "\"sample_rate\": 10,");
    ASSERT_TRUE(writeFile("/tmp/test_hcr_profile_badsr.json", text2));
    PortalProfileStore badSr;
    EXPECT_FALSE(badSr.load("/tmp/test_hcr_profile_badsr.json"));

    // N2 sin modos medidos ⇒ rechazo (coherencia de nivel).
    HcrProfile fakeN2 = PortalProfileStore::makeGeneziN1(48000.0f);
    fakeN2.profileLevel = 2;
    fakeN2.seal();
    EXPECT_FALSE(PortalProfileStore::validate(fakeN2, nullptr));
    PortalProfileStore s3;
    EXPECT_FALSE(s3.setCurrent(fakeN2));

    // N0 round-trip.
    PortalProfileStore n0;
    n0.clearToN0(48000.0f);
    ASSERT_TRUE(n0.save("/tmp/test_hcr_profile_n0.json"));
    PortalProfileStore n0b;
    ASSERT_TRUE(n0b.load("/tmp/test_hcr_profile_n0.json"));
    EXPECT_EQ(n0b.currentLevel(), 0u);
    EXPECT_TRUE(n0b.holdoutPending());
    std::printf("[Store] round-trip Genezi N1 + N0 OK; checksum/SR/nivel/"
                "dispositivo rechazados fail-closed\n");
}

TEST(HcrTelemetry, FieldsForPanel) {
    HcrRenderer r; prepareReady(r);
    ASSERT_TRUE(r.publishPlan(makePlan(7, 0.35f, 0.5f, 1.0f, 0.0f, 1, 1)));
    r.setBypass(false);
    StereoBuffers b(kBlock);
    b.fillDc(0.5f, kBlock);
    r.process(b.in, b.out, 2, 2, kBlock);
    const HcrTelemetryV2 t = r.telemetry();
    EXPECT_EQ(t.experimental, 1u);
    EXPECT_EQ(t.hcrActive, 1u);
    EXPECT_EQ(t.activeOutputs, 2u);
    EXPECT_EQ(t.profileLevel, 1u);
    EXPECT_FLOAT_EQ(t.xiMean, 0.5f);
    EXPECT_FLOAT_EQ(t.minReserveDb, 0.0f);  // FIR identidad: 0 dB
    EXPECT_EQ(t.thermalTier, 0u);
    EXPECT_GE(t.callbackMeanMs, 0.0f);
}

// ── 2.5.528 ítem 1: render offline, prueba nula (control 0 vs en X) ─────
// La skill offline_render_verification exige aislar el operador con
// ablación: mismo material, misma cadena, solo cambia 10–13. El plan
// con curvatura/flujo en 0 es identidad: la salida debe ser la entrada
// (salvo redondeo float, < 1e-6). Con curvatura 50 + flujo 50 (topes
// APROX), la salida DEBE diferir de forma medible: si no difiriera, los
// sliders seguirían siendo solo números (el fallo del mapa 528 §1.6).
// Material: L seno 440 Hz, R seno 660 Hz (decorrelados: el crossfeed del
// flujo se ve; el tap retardado de la curvatura se ve en ambos canales).
// Se mide solo tras 50 ms (fuera del crossfade de 20 ms del cambio de
// plan y del slew de mezcla de 5 ms).
namespace {

HcrPlan compileAproxPlan(float curvature, float flow, float direction) {
    HcrControlsV2 c = HcrControlsV2::defaultsActive20();
    c.wavefrontCurvature = curvature;
    c.energyFlow = flow;
    c.flowDirection = direction;
    const RoomModalStateSpace model = RoomModalStateSpace::syntheticPrior();
    HcrPlan plan{};
    if (!compile(c, model, kSr, plan)) return HcrPlan{};
    plan.profileLevel = 2;  // estampado APROX N2, como refreshHcrPlan
    plan.seal();
    return plan;
}

void fillTwoTone(StereoBuffers& b, uint32_t frames) {
    for (uint32_t n = 0; n < frames; ++n) {
        const float t = static_cast<float>(n) / kSr;
        b.inL[n] = 0.5f * std::sin(2.0f * 3.14159265358979f * 440.0f * t);
        b.inR[n] = 0.5f * std::sin(2.0f * 3.14159265358979f * 660.0f * t);
    }
}

double rmsDiff(const std::vector<float>& out, const std::vector<float>& in,
               uint32_t from, uint32_t n) {
    double s = 0.0;
    for (uint32_t i = from; i < n; ++i) {
        const double d = static_cast<double>(out[i]) - static_cast<double>(in[i]);
        s += d * d;
    }
    return std::sqrt(s / static_cast<double>(n - from));
}

float maxDiff(const std::vector<float>& out, const std::vector<float>& in,
              uint32_t from, uint32_t n) {
    float m = 0.0f;
    for (uint32_t i = from; i < n; ++i)
        m = std::max(m, std::fabs(out[i] - in[i]));
    return m;
}

}  // namespace

TEST(HcrRendererAprox528, NullTestCurvatureZeroIsBitExact) {
    HcrPlan plan = compileAproxPlan(0.0f, 0.0f, 50.0f);
    ASSERT_TRUE(plan.isValid());
    ASSERT_EQ(plan.taps, 1u);
    HcrRenderer r; prepareReady(r);
    ASSERT_TRUE(r.publishPlan(plan));
    r.setBypass(false);
    constexpr uint32_t kFrames = 48000;  // 1 s @48k
    StereoBuffers b(kFrames);
    fillTwoTone(b, kFrames);
    // En bloques de 128 como el HAL; la medida salta los primeros 50 ms.
    for (uint32_t off = 0; off < kFrames; off += kBlock) {
        const float* in[2] = {b.inL.data() + off, b.inR.data() + off};
        float* out[2] = {b.outL.data() + off, b.outR.data() + off};
        r.process(in, out, 2, 2, kBlock);
    }
    constexpr uint32_t kSkip = 2400;  // 50 ms
    EXPECT_LT(maxDiff(b.outL, b.inL, kSkip, kFrames), 1e-6f)
        << "plan identidad: la salida es la entrada (redondeo float)";
    EXPECT_LT(maxDiff(b.outR, b.inR, kSkip, kFrames), 1e-6f);
    EXPECT_TRUE(allFinite(b.outL, kFrames));
    EXPECT_TRUE(allFinite(b.outR, kFrames));
    std::printf("[528-null] curvatura 0 / flujo 0: max|out-in| L=%.3g R=%.3g\n",
                static_cast<double>(maxDiff(b.outL, b.inL, kSkip, kFrames)),
                static_cast<double>(maxDiff(b.outR, b.inR, kSkip, kFrames)));
}

TEST(HcrRendererAprox528, CurvatureAndFlowChangeTheRender) {
    HcrPlan plan = compileAproxPlan(50.0f, 50.0f, 50.0f);
    ASSERT_TRUE(plan.isValid());
    ASSERT_GT(plan.taps, 1u);
    HcrRenderer r; prepareReady(r);
    ASSERT_TRUE(r.publishPlan(plan));
    r.setBypass(false);
    constexpr uint32_t kFrames = 48000;  // 1 s @48k
    StereoBuffers b(kFrames);
    fillTwoTone(b, kFrames);
    for (uint32_t off = 0; off < kFrames; off += kBlock) {
        const float* in[2] = {b.inL.data() + off, b.inR.data() + off};
        float* out[2] = {b.outL.data() + off, b.outR.data() + off};
        r.process(in, out, 2, 2, kBlock);
    }
    constexpr uint32_t kSkip = 2400;  // 50 ms
    const double rmsL = rmsDiff(b.outL, b.inL, kSkip, kFrames);
    const double rmsR = rmsDiff(b.outR, b.inR, kSkip, kFrames);
    const float maxL = maxDiff(b.outL, b.inL, kSkip, kFrames);
    const float maxR = maxDiff(b.outR, b.inR, kSkip, kFrames);
    EXPECT_TRUE(allFinite(b.outL, kFrames));
    EXPECT_TRUE(allFinite(b.outR, kFrames));
    EXPECT_LE(maxAbs(b.outL, kFrames), 1.0f) << "salida acotada";
    EXPECT_LE(maxAbs(b.outR, kFrames), 1.0f);
    // El efecto es sutil por diseño (mezcla ~0.16, tap 0.042, crossfeed
    // 0.047), pero debe ser MEDIBLE: umbrales con un orden de magnitud
    // de margen bajo los valores medidos en la corrida de referencia.
    EXPECT_GT(rmsL, 1e-3) << "la curvatura/flujo debe sonar (canal L)";
    EXPECT_GT(rmsR, 1e-3) << "la curvatura/flujo debe sonar (canal R)";
    EXPECT_GT(maxL, 2e-3);
    EXPECT_GT(maxR, 2e-3);
    std::printf("[528-render] curvatura 50 + flujo 50: mix=%.4f xi=%.4f "
                "RMSdiff L=%.6f R=%.6f maxdiff L=%.6f R=%.6f\n",
                static_cast<double>(plan.mix), static_cast<double>(plan.xi),
                rmsL, rmsR, static_cast<double>(maxL),
                static_cast<double>(maxR));
}

}  // namespace

// ── 2.5.537: BIFURCACIÓN (26/27) y RESERVA (30) en el renderer ─────────────
// Antes: PerceptualBifurcation y TransducerReserveModel existían pero
// nadie las instanciaba en producción; los controles 26/27/30 no sonaban.
// Ahora el renderer las lleva y el plan les trae los parámetros.
// FIR 0.5/0.5 (taps=2): con un impulso, out[1] = 0.5·mezcla_efectiva.
//   · transición=0 → mezcla = 0.35 → out[1] ≈ 0.175.
//   · transición=100 + entrada mono (h=−2) → m→−1, mezcla 0.35·0.5=0.175
//     → out[1] ≈ 0.0875.
//   · transición=100 + entrada lado puro (h=+2) → m→+1, mezcla 0.35·1.5=0.525
//     → out[1] ≈ 0.2625.
// Reserva: DC 1.5 (pico +3.5 dBFS, RMS +3.5 dBFS; límite pico 0 dBFS,
// RMS −6 dBFS) → headroom −9.52 dB → allowGain 0.334 → salida ≈ 0.50
// con slew (el primer bloque aún está cerca de 1.5); DC 0.5 no cambia.
namespace {

HcrPlan makePlan537(uint64_t generation, float mix, float xi,
                    float transition, float hysteresis, float reserveMargin) {
    HcrPlan p{};
    p.generation = generation;
    p.profileLevel = 1;
    p.taps = 2;
    p.mix = mix;
    p.xi = xi;
    p.setIdentity(mix, xi);
    p.taps = 2;
    for (uint32_t o = 0; o < 2; ++o) {
        p.fir[o][o][0] = 0.5f;
        p.fir[o][o][1] = 0.5f;
    }
    p.bifurcationTransition = transition;
    p.bifurcationHysteresis = hysteresis;
    p.reserveMargin = reserveMargin;
    p.seal();
    return p;
}

void fillImpulse(StereoBuffers& b, uint32_t frames, bool side) {
    std::fill(b.inL.begin(), b.inL.end(), 0.0f);
    std::fill(b.inR.begin(), b.inR.end(), 0.0f);
    b.inL[0] = 1.0f;
    b.inR[0] = side ? -1.0f : 1.0f;
    (void)frames;
}

}  // namespace

TEST(HcrRenderer537, BifurcationTransitionZeroIsNoop) {
    HcrRenderer r;
    prepareReady(r);
    ASSERT_TRUE(r.publishPlan(makePlan537(1, 0.35f, 0.5f, 0.0f, 0.5f, 70.0f)));
    r.setBypass(false);  // 537-fix2: prepare() deja bypass=1
    StereoBuffers b(kBlock);
    for (int i = 0; i < 10; ++i) {
        fillImpulse(b, kBlock, /*side=*/true);
        r.process(b.in, b.out, 2, 2, kBlock);
    }
    EXPECT_NEAR(b.outL[1], 0.175f, 0.01f);
    EXPECT_NEAR(b.outR[1], -0.175f, 0.01f);
    EXPECT_TRUE(allFinite(b.outL, kBlock));
    EXPECT_TRUE(allFinite(b.outR, kBlock));
}

TEST(HcrRenderer537, BifurcationMonoDrivesFocusSideDrivesHalo) {
    // Mono (h=−2): la mezcla baja a la mitad.
    // 537-fix3: la dinámica es lenta por diseño (τ_m = 0.5 s, dm/dt ≈
    // 4/s con h=±2 y transition=1): m solo llega a ±0.11 en 10 bloques
    // (27 ms) y la mezcla queda en 0.945/1.055 en vez de 0.5/1.5. m
    // satura en ±1 a los ~0.25 s (≈95 bloques); 200 bloques (0.53 s)
    // dan margen. La dinámica es correcta (τ_m conservador del spec);
    // el error era del test, que pedía convergencia en 27 ms.
    {
        HcrRenderer r;
        prepareReady(r);
        ASSERT_TRUE(r.publishPlan(makePlan537(1, 0.35f, 0.5f, 1.0f, 0.0f, 70.0f)));
    r.setBypass(false);  // 537-fix2: prepare() deja bypass=1
        StereoBuffers b(kBlock);
        for (int i = 0; i < 200; ++i) {
            fillImpulse(b, kBlock, /*side=*/false);
            r.process(b.in, b.out, 2, 2, kBlock);
        }
        EXPECT_NEAR(b.outL[1], 0.0875f, 0.01f);
        EXPECT_NEAR(b.outR[1], 0.0875f, 0.01f);
    }
    // Lado puro (h=+2): la mezcla sube a 1.5×.
    {
        HcrRenderer r;
        prepareReady(r);
        ASSERT_TRUE(r.publishPlan(makePlan537(1, 0.35f, 0.5f, 1.0f, 0.0f, 70.0f)));
    r.setBypass(false);  // 537-fix2: prepare() deja bypass=1
        StereoBuffers b(kBlock);
        for (int i = 0; i < 200; ++i) {
            fillImpulse(b, kBlock, /*side=*/true);
            r.process(b.in, b.out, 2, 2, kBlock);
        }
        EXPECT_NEAR(b.outL[1], 0.2625f, 0.01f);
        EXPECT_NEAR(b.outR[1], -0.2625f, 0.01f);
    }
}

TEST(HcrRenderer537, ReserveClampsHotBlockAndLeavesNormalAlone) {
    // Bloque caliente (DC 1.5): la reserva baja la salida a ≈0.50 con
    // slew — el primer bloque aún está cerca de 1.5 (sin corte brusco).
    {
        HcrRenderer r;
        prepareReady(r);
        ASSERT_TRUE(r.publishPlan(makePlan537(1, 0.35f, 0.5f, 0.0f, 0.5f, 70.0f)));
    r.setBypass(false);  // 537-fix2: prepare() deja bypass=1
        StereoBuffers b(kBlock);
        b.fillDc(1.5f, kBlock);
        r.process(b.in, b.out, 2, 2, kBlock);
        EXPECT_GT(maxAbs(b.outL, kBlock), 1.4f);
        for (int i = 0; i < 30; ++i) r.process(b.in, b.out, 2, 2, kBlock);
        EXPECT_NEAR(maxAbs(b.outL, kBlock), 0.50f, 0.06f);
        EXPECT_NEAR(maxAbs(b.outR, kBlock), 0.50f, 0.06f);
        EXPECT_TRUE(allFinite(b.outL, kBlock));
        EXPECT_TRUE(allFinite(b.outR, kBlock));
    }
    // Bloque normal (DC 0.5): bit-idéntico (la reserva es 1.0 exacto).
    {
        HcrRenderer r;
        prepareReady(r);
        ASSERT_TRUE(r.publishPlan(makePlan537(1, 0.35f, 0.5f, 0.0f, 0.5f, 70.0f)));
    r.setBypass(false);  // 537-fix2: prepare() deja bypass=1
        StereoBuffers b(kBlock);
        b.fillDc(0.5f, kBlock);
        for (int i = 0; i < 5; ++i) r.process(b.in, b.out, 2, 2, kBlock);
        EXPECT_NEAR(maxAbs(b.outL, kBlock), 0.5f, 1e-6f);
        EXPECT_NEAR(maxAbs(b.outR, kBlock), 0.5f, 1e-6f);
    }
}
