// test_applied_status.cpp — BUG #2 release 513 (FÉLIX).
//
// Reproduce el escenario de Esse en vivo (v2.5.512, música sonando):
// 4 conmutadores ATLAS ON + Predicción 4D ARMADO, pero Applied 0% y
// Adaptive active 0.0, con RMS 0.0005 / Peak 0.0021.
//
// Lo que el test demuestra (en host, con el motor real):
//  1. El resolutor puro (applied_status.hpp) da UN motivo explícito para
//     cada forma de Applied == 0 — nunca un 0% mudo — y APPLYING solo
//     cuando el contador avanza.
//  2. La FusedChain SÍ aplica cuando corre: con controles enganchados
//     (8/8 operadores no neutros) appliedOperatorCount() == 8 y los
//     activeBlocks crecen; en neutro es 0. El 0% no es la cadena.
//  3. Reproducción del bug con el ADE real: con música (métricas Ruta B)
//     el motor publica estados, pero si nadie los consume (escucha por
//     Ruta B: nativeProcess no corre) el contador queda en 0 y el motivo
//     es kRouteBNoConsumer. Si se consume (Ruta A), el contador avanza y
//     el motivo es kApplying.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_measure.hpp"
#include "../jni/applied_status.hpp"
#include "adaptive_decision_engine.hpp"

using namespace ivanna::applied;
using namespace ivanna::experimental;
using namespace ivanna::fused;
using namespace ivanna::fused::measure;

namespace {
constexpr double kFs = 48000.0;
constexpr std::uint64_t kNever = UINT64_MAX;

AppliedStatusInput baseInput() {
    AppliedStatusInput in;
    in.engineStarted = true;
    in.engineRunning = true;
    in.publishedEver = true;
    in.appliedCount = 0;
    in.activeRoute = 1;
    in.routeALastProcessAgeMs = 10;
    in.rmsSource = 1;
    in.rmsAgeMs = 30;
    in.fusedActiveOps = 7;
    in.fusedTotalBlocks = 100;
    return in;
}

// Métrica de "música sonando" (rms/peak de nivel normal, bandas válidas).
RawAudioMetrics musicMetrics() {
    RawAudioMetrics m{};
    m.rms = 0.15f;
    m.peak = 0.5f;
    m.band_low_energy = 0.3f;
    m.band_mid_energy = 0.5f;
    m.band_high_energy = 0.2f;
    m.band_energy_valid = true;
    m.gain_reduction_db = 0.0f;
    m.voice_score = 0.2f;
    m.voice_score_valid = true;
    return m;
}

// Espera hasta 2 s a que el ADE publique un estado nuevo (sonda pasiva
// con secuencia propia, igual que la sonda JNI de nativeGetAppliedStatus).
bool waitPublished(AdaptiveDecisionEngine& engine) {
    std::uint64_t seq = 0;
    AdaptiveState st{};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (engine.adaptiveState.consumeIfNewer(st, seq)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

FusedControls engagedControls() {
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
    c.brain.mode = 0;  // AUTO
    c.brain.adaptation = 1.0f;
    c.clamp();
    return c;
}
}  // namespace

// ── 1. Resolutor: cada forma de Applied == 0 tiene motivo explícito ────────

TEST(AppliedStatus, ApplyingWhenCounterAdvances) {
    auto in = baseInput();
    in.appliedCount = 3;
    const AppliedStatus st = resolveAppliedStatus(in);
    EXPECT_EQ(st.reason, AppliedReason::kApplying);
    EXPECT_EQ(st.appliedCount, 3u);
}

TEST(AppliedStatus, AdeNotStartedWhenEngineDown) {
    auto in = baseInput();
    in.engineStarted = false;
    in.engineRunning = false;
    in.publishedEver = false;
    in.activeRoute = 0;
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kAdeNotStarted);
}

TEST(AppliedStatus, RouteBNoConsumerBeatsNoRoute) {
    // Escucha por Ruta B con motor arrancado: el motivo es la ausencia de
    // consumidor en este proceso, no "sin ruta" (la ruta B SÍ está activa).
    auto in = baseInput();
    in.activeRoute = 2;
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kRouteBNoConsumer);
}

TEST(AppliedStatus, NoRouteWhenIdle) {
    auto in = baseInput();
    in.activeRoute = 0;
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kNoRoute);
}

TEST(AppliedStatus, AdeNoPublishWhenStartedButSilent) {
    auto in = baseInput();
    in.publishedEver = false;
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kAdeNoPublish);
}

TEST(AppliedStatus, RouteAIdleWhenPublishedButNotConsumed) {
    // Motor publica, Ruta A activa, pero el contador no avanza: nadie
    // consume (nativeProcess sin correr, o corre la captura, que no consume).
    auto in = baseInput();
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kRouteAIdle);
}

TEST(AppliedStatus, ApplyingBeatsRouteB) {
    // Precedencia: si el contador avanza, el motivo es APPLYING aunque la
    // ruta activa sea B (p. ej. restos de una sesión A anterior).
    auto in = baseInput();
    in.appliedCount = 1;
    in.activeRoute = 2;
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kApplying);
}

TEST(AppliedStatus, ReasonTextNeverEmpty) {
    for (int i = 0; i <= 5; ++i) {
        const char* t = appliedReasonText(static_cast<AppliedReason>(i));
        ASSERT_NE(t, nullptr);
        EXPECT_GT(std::strlen(t), 0u) << "razón " << i << " sin texto";
    }
    EXPECT_STREQ(appliedRmsSourceText(1), "Ruta A");
    EXPECT_STREQ(appliedRmsSourceText(2), "Ruta B");
    EXPECT_STREQ(appliedRmsSourceText(3), "Captura");
    EXPECT_STREQ(appliedRmsSourceText(0), "Sin fuente");
}

TEST(AppliedStatus, RmsAgeNeverIsPreserved) {
    auto in = baseInput();
    in.rmsAgeMs = kNever;
    in.rmsSource = 0;
    const AppliedStatus st = resolveAppliedStatus(in);
    EXPECT_EQ(st.rmsAgeMs, kNever);
    EXPECT_EQ(st.rmsSource, 0);
}

// ── 2. FusedChain: con controles enganchados aplica 8/8; en neutro 0 ──────

TEST(AppliedStatus, FusedChainAppliesWhenEngaged) {
    FusedChain chain;
    chain.prepare(kFs);
    FusedControls c = engagedControls();
    c.resonator.amount = 0.5f;  // 7. CUERPO RESONANTE (2.5.532).
    chain.setControls(c);
    std::vector<double> l(4800), r(4800);
    fillToneDouble(l.data(), l.size(), kFs, 1000.0, 0.5);
    fillToneDouble(r.data(), r.size(), kFs, 1000.0, 0.5);
    chain.process(l.data(), r.data(), static_cast<int>(l.size()));
    EXPECT_EQ(chain.appliedOperatorCount(), 8);
    const FusedChainStats s = chain.stats();
    EXPECT_GT(s.totalBlocks, 0u);
    for (int i = 0; i < 8; ++i) {
        EXPECT_GT(s.activeBlocks[i], 0u) << "operador " << i << " sin bloques activos";
        EXPECT_EQ(s.activeBlocks[i], s.blocksProcessed[i]) << "operador " << i;
    }
}

TEST(AppliedStatus, FusedChainAppliesNothingWhenNeutral) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setNeutral();
    std::vector<double> l(4800), r(4800);
    fillToneDouble(l.data(), l.size(), kFs, 1000.0, 0.5);
    fillToneDouble(r.data(), r.size(), kFs, 1000.0, 0.5);
    chain.process(l.data(), r.data(), static_cast<int>(l.size()));
    EXPECT_EQ(chain.appliedOperatorCount(), 0);
    EXPECT_TRUE(chain.isNeutral());
}

// ── 3. Reproducción con el ADE real ────────────────────────────────────────

TEST(AppliedStatus, RouteBListeningKeepsAppliedAtZeroWithReason) {
    // Escenario vivo de Esse: música por Ruta B. El ADE publica estados
    // (el puente alimenta rawMetrics), pero nadie los consume en este
    // proceso → contador 0 + motivo kRouteBNoConsumer (no un 0% mudo).
    AdaptiveDecisionEngine engine;
    ASSERT_TRUE(engine.start());
    ASSERT_TRUE(engine.running());
    // Publicar métricas de música como lo haría el puente de Ruta B.
    for (int i = 0; i < 10; ++i) {
        engine.rawMetrics.publish(RawMetricsBus::Source::RouteB_OmegaEffect,
                                  musicMetrics());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ASSERT_TRUE(waitPublished(engine)) << "el ADE no publicó con música por Ruta B";
    std::uint64_t appliedCount = 0;  // nadie consume: nativeProcess no corre
    AppliedStatusInput in;
    in.engineStarted = true;
    in.engineRunning = engine.running();
    in.publishedEver = true;
    in.appliedCount = appliedCount;
    in.activeRoute = 2;
    in.routeALastProcessAgeMs = kNever;
    const AppliedStatus st = resolveAppliedStatus(in);
    EXPECT_EQ(st.appliedCount, 0u);
    EXPECT_EQ(st.reason, AppliedReason::kRouteBNoConsumer);
    engine.stop();
}

TEST(AppliedStatus, RouteAConsumeAdvancesApplied) {
    // Mismo motor, misma música, pero consumiendo como nativeProcess
    // (Ruta A): el contador avanza y el motivo es kApplying.
    AdaptiveDecisionEngine engine;
    ASSERT_TRUE(engine.start());
    for (int i = 0; i < 10; ++i) {
        engine.rawMetrics.publish(RawMetricsBus::Source::RouteA_BridgePlayer,
                                  musicMetrics());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::uint64_t appliedCount = 0;
    std::uint64_t seq = 0;
    AdaptiveState st{};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline && appliedCount == 0) {
        if (engine.adaptiveState.consumeIfNewer(st, seq)) ++appliedCount;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_GT(appliedCount, 0u) << "nativeProcess simulado no consumió ningún estado";
    AppliedStatusInput in;
    in.engineStarted = true;
    in.engineRunning = engine.running();
    in.publishedEver = true;
    in.appliedCount = appliedCount;
    in.activeRoute = 1;
    in.routeALastProcessAgeMs = 10;
    EXPECT_EQ(resolveAppliedStatus(in).reason, AppliedReason::kApplying);
    engine.stop();
}
