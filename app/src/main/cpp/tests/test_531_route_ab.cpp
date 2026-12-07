// test_531_route_ab.cpp — v2.5.531: procedencia por campo, estado efectivo,
// GET_TELEMETRY del espejo, sesión propia (solo-telemetría), LPC en el efecto
// y handover de sesión (Qobuz↔YouTube Music).
//
// Cubre los ítems 1–6 y 8 de la 531 a nivel host (sin NDK, sin teléfono):
// el filtro de procedencia del responder, GET_EFFECTIVE_STATE, la sesión
// propia, el frame LPC en el bus local + el espejo, y el motor LPC
// (silencio → inválido, tono → válido, cambio de sesión → arranque en
// frío). El cableado dentro de omega_process() (alimentar por chunk,
// publicar en la cola, camino solo-telemetría) NO se compila en host: lo
// verifica la CI (NDK) y la escucha en vivo; aquí se fijan el contrato
// (predicados puros, frame, espejo) y el comportamiento del daemon.
// Los tests del portal (HCR learning + trajectoryConfidence, añadido
// 531) viven aquí también: parseHcrControls acepta `learning` y
// GET_HCR_STATUS publica trajectoryConfidence + preferenceLearning.
//
// Estilo: gtest, como test_p2_telemetry_mirror.cpp (bus real sobre /tmp).

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../daemon/control/daemon_command_responder.h"
#include "../daemon/control/effect_telemetry_mirror.h"
#include "../include/omega_control_bus.h"
#include "../predictive_audio_engine.hpp"

using ivanna::OmegaControlBus;
using ivanna::OmegaDspSnapshot;
using ivanna::daemon::CommandPlaneState;
using ivanna::daemon::EffectTelemetryMirror;
using ivanna::daemon::copyDesiredPerceptual;
using ivanna::daemon::handleCommand;
using ivanna::daemon::kEffectTelemetryMaxAgeMs;
using ivanna::daemon::takePendingHcr;
using ivanna::PredictiveAudioEngine;

namespace {

bool contains(const std::string& s, const char* sub) {
    return s.find(sub) != std::string::npos;
}

uint64_t nowMs() {
    struct timespec ts {};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

std::string setPerceptual(const CommandPlaneState& st, const std::string& json,
                          int peerUid = -1, int peerPid = -1) {
    return handleCommand(std::string("{\"action\":\"SET_PERCEPTUAL_STATE\",") +
                             json.substr(1),
                         st, peerUid, peerPid);
}

// Bus local real sobre /tmp (mismo patrón que test_p2_telemetry_mirror):
// writer = el efecto, reader = el espejo del daemon.
struct LocalBus {
    std::string path;
    OmegaControlBus writer;
    OmegaControlBus reader;
    explicit LocalBus(const char* name)
        : path(std::string("/tmp/531_") + name + ".bin") {
        std::remove(path.c_str());
    }
    ~LocalBus() { std::remove(path.c_str()); }
    bool open() {
        return writer.openWriter(path.c_str()) && reader.openReader(path.c_str());
    }
    bool publish(float rms, float peak, uint64_t frames, int32_t seal) {
        OmegaDspSnapshot s = OmegaDspSnapshot::makeNeutral();
        s.raw_rms = rms;
        s.raw_peak = peak;
        s.effect_frames = frames;
        s.reserved_v16 = static_cast<uint32_t>(seal);
        return writer.publish(s);
    }
};

constexpr double kPi = 3.14159265358979323846;
constexpr float kSr = 48000.0f;

std::vector<float> renderTone(int n, float freqHz, float amp) {
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        x[static_cast<size_t>(i)] = static_cast<float>(
            amp * std::sin(2.0 * kPi * (double)freqHz * (double)i / (double)kSr));
    }
    return x;
}

void feedToneStereo(PredictiveAudioEngine& e, int samples) {
    const std::vector<float> x = renderTone(samples, 440.0f, 0.6f);
    for (int off = 0; off < samples; off += 512) {
        const int n = std::min(512, samples - off);
        e.processStereo(x.data() + off, x.data() + off, n);
    }
}

}  // namespace

// ── Ítem 1: procedencia por campo ────────────────────────────────────────────

TEST(Route531Provenance, SocketOrbeSurvivesRestore) {
    CommandPlaneState st;
    // El panel fija orbe 0.528 (perfil vigente).
    std::string r = setPerceptual(
        st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    // Esse lo sube por socket a 0.7.
    r = setPerceptual(st, "{\"sender\":\"socket\",\"orbeAmount\":0.7}", 0, 1);
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.7f);
    // El restore re-empuja el 0.528 del perfil: el socket sobrevive.
    r = setPerceptual(
        st, "{\"sender\":\"restore\",\"orbeAmount\":0.528}");
    EXPECT_TRUE(contains(r, "\"socket_skipped\":1"));
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.7f);
    // GET_EFFECTIVE_STATE lo dice: valor 0.7, origen socket.
    const std::string eff = handleCommand("{\"action\":\"GET_EFFECTIVE_STATE\"}", st);
    EXPECT_TRUE(contains(
        eff, "\"orbeAmount\":{\"value\":0.7000,\"origin\":\"socket\""));
}

TEST(Route531Provenance, SocketOrbeDiesOnProfileApply) {
    CommandPlaneState st;
    EXPECT_TRUE(contains(
        setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}"),
        "\"status\":\"accepted_pending_consumer\""));
    EXPECT_TRUE(contains(
        setPerceptual(st, "{\"sender\":\"socket\",\"orbeAmount\":0.7}", 0, 1),
        "\"status\":\"accepted_pending_consumer\""));
    // Aplicar otro perfil mata el override y sube la generación de perfil.
    const std::string r = setPerceptual(
        st, "{\"sender\":\"profile\",\"profileApply\":1,\"orbeAmount\":0.528}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    EXPECT_TRUE(contains(r, "\"profile_generation\":1"));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.528f);
    const std::string eff = handleCommand("{\"action\":\"GET_EFFECTIVE_STATE\"}", st);
    EXPECT_TRUE(contains(
        eff, "\"orbeAmount\":{\"value\":0.5280,\"origin\":\"profile\",\"profile_gen\":1"));
    const std::string status = handleCommand("{\"action\":\"GET_STATUS\"}", st);
    EXPECT_TRUE(contains(status, "\"profile_generation\":1"));
}

TEST(Route531Provenance, SocketOrbeDiesWhenUserMovesThatSlider) {
    CommandPlaneState st;
    setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    setPerceptual(st, "{\"sender\":\"socket\",\"orbeAmount\":0.7}", 0, 1);
    // El usuario mueve ESE deslizador a 0.6: el valor difiere del último
    // del panel, así que se aplica (sin marca "changed", por valor).
    const std::string r = setPerceptual(
        st, "{\"sender\":\"profile\",\"orbeAmount\":0.6}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.6f);
}

TEST(Route531Provenance, ChangedMarkerAppliesEvenBackToOldValue) {
    CommandPlaneState st;
    setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    setPerceptual(st, "{\"sender\":\"socket\",\"orbeAmount\":0.7}", 0, 1);
    // El usuario vuelve el deslizador a 0.528 (el valor viejo del panel):
    // por valor parecería re-empuje, pero la marca "changed" dice que lo
    // movió él: se aplica.
    const std::string r = setPerceptual(
        st, "{\"sender\":\"profile\",\"orbeAmount\":0.528,\"changed\":[\"orbeAmount\"]}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.528f);
}

TEST(Route531Provenance, SocketOrbeSurvivesSystemNeutral) {
    CommandPlaneState st;
    setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    setPerceptual(st, "{\"sender\":\"socket\",\"orbeAmount\":0.7}", 0, 1);
    // El neutro del sistema (apagado) no mata overrides: el silencio lo
    // hace masterBypass; los valores se quedan para el re-encendido.
    const std::string r = setPerceptual(
        st, "{\"sender\":\"system\",\"orbeAmount\":0.0,\"masterBypass\":1.0}");
    EXPECT_TRUE(contains(r, "\"socket_skipped\":1"));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.7f);
    EXPECT_FLOAT_EQ(d.masterBypass, 1.0f);
}

TEST(Route531Provenance, ClearSocketOverridesReleasesFields) {
    CommandPlaneState st;
    setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    setPerceptual(st, "{\"sender\":\"socket\",\"orbeAmount\":0.7}", 0, 1);
    const std::string c =
        handleCommand("{\"action\":\"CLEAR_SOCKET_OVERRIDES\"}", st, 0, 1);
    EXPECT_TRUE(contains(c, "\"ok\":true"));
    EXPECT_TRUE(contains(c, "\"cleared\":1"));
    // Sin protección, el restore re-empuja el 0.528 del perfil.
    setPerceptual(st, "{\"sender\":\"restore\",\"orbeAmount\":0.528}");
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.528f);
}

TEST(Route531Provenance, BrainFieldsRejectedFromSocketInAuto) {
    CommandPlaneState st;
    const std::string r = setPerceptual(
        st, "{\"sender\":\"socket\",\"spatialWidth\":2.0,\"compressor\":-4.0}", 0, 1);
    EXPECT_TRUE(contains(r, "\"status\":\"rejected\""));
    EXPECT_TRUE(contains(r, "\"brain_rejected\":2"));
    EXPECT_TRUE(contains(r, "\"sender\":\"socket\""));
    // Nada se stasheó: el deseado sigue vacío.
    ivanna::daemon::PendingPerceptual d;
    EXPECT_FALSE(copyDesiredPerceptual(st, d));
    const std::string status = handleCommand("{\"action\":\"GET_STATUS\"}", st);
    EXPECT_TRUE(contains(status, "\"brain_rejected_total\":2"));
    EXPECT_TRUE(contains(status, "\"last_set_sender\":\"socket\""));
}

TEST(Route531Provenance, BrainFieldsRejectedFromPanelInAuto) {
    CommandPlaneState st;
    // El panel en AUTO no escribe los 7 del cerebro (sus valores rancios
    // no pisan al cerebro): se rechazan igual que por socket.
    const std::string r = setPerceptual(
        st, "{\"sender\":\"profile\",\"spatialWidth\":2.0,\"orbeAmount\":0.5}");
    EXPECT_TRUE(contains(r, "\"brain_rejected\":1"));
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.orbeAmount, 0.5f);
    EXPECT_TRUE(std::isnan(d.spatialWidth));
}

TEST(Route531Provenance, BrainDispatchAppliesItsFields) {
    CommandPlaneState st;
    // Despacho del cerebro (explícito): sus 7 campos se aplican.
    const std::string r = setPerceptual(
        st, "{\"sender\":\"brain\",\"spatialWidth\":1.55,\"compressor\":-5.5,"
            "\"harmonicGain\":0.78,\"exciterRed\":0.0,\"highCutHz\":19500.0,"
            "\"loudnessTarget\":-16.0,\"antiDolby\":0.85}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    EXPECT_TRUE(contains(r, "\"brain_rejected\":0"));
    const std::string eff = handleCommand("{\"action\":\"GET_EFFECTIVE_STATE\"}", st);
    EXPECT_TRUE(contains(
        eff, "\"spatialWidth\":{\"value\":1.5500,\"origin\":\"brain\""));
    EXPECT_TRUE(contains(eff, "\"last_set_sender\":\"brain\""));
}

TEST(Route531Provenance, BrainDispatchInferredWhenOnlyBrainFields) {
    CommandPlaneState st;
    // Sin "sender" explícito, un comando con SOLO campos del cerebro se
    // reconoce como despacho del cerebro (el panel trae el mapa completo).
    const std::string r = setPerceptual(
        st, "{\"spatialWidth\":1.55,\"harmonicGain\":0.78}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    EXPECT_TRUE(contains(r, "\"sender\":\"brain\""));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.spatialWidth, 1.55f);
}

TEST(Route531Provenance, BrainFieldsAllowedFromSocketInManual) {
    CommandPlaneState st;
    // En MANUAL el cerebro no es el único escritor: el socket puede
    // fijar sus campos (y el modo recordado NO lo cambia un socket: el
    // siguiente comando sin brainMode vuelve a AUTO y se rechaza).
    std::string r = setPerceptual(
        st, "{\"sender\":\"socket\",\"brainMode\":\"manual\",\"spatialWidth\":2.0}", 0, 1);
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    ivanna::daemon::PendingPerceptual d;
    ASSERT_TRUE(copyDesiredPerceptual(st, d));
    EXPECT_FLOAT_EQ(d.spatialWidth, 2.0f);
    r = setPerceptual(
        st, "{\"sender\":\"socket\",\"spatialWidth\":2.5}", 0, 1);
    EXPECT_TRUE(contains(r, "\"status\":\"rejected\""));
    EXPECT_TRUE(contains(r, "\"brain_rejected\":1"));
}

TEST(Route531Provenance, RestoreDoesNotBumpProfileGeneration) {
    CommandPlaneState st;
    setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    setPerceptual(st, "{\"sender\":\"restore\",\"orbeAmount\":0.528}");
    std::string status = handleCommand("{\"action\":\"GET_STATUS\"}", st);
    EXPECT_TRUE(contains(status, "\"profile_generation\":0"));
    setPerceptual(
        st, "{\"sender\":\"profile\",\"profileApply\":1,\"orbeAmount\":0.528}");
    status = handleCommand("{\"action\":\"GET_STATUS\"}", st);
    EXPECT_TRUE(contains(status, "\"profile_generation\":1"));
}

// ── Ítem 2: estado efectivo ──────────────────────────────────────────────────

TEST(Route531EffectiveState, ReportsValuesOriginsAndGeneration) {
    CommandPlaneState st;
    setPerceptual(st, "{\"sender\":\"profile\",\"orbeAmount\":0.528}");
    setPerceptual(st, "{\"sender\":\"socket\",\"holosAmount\":1.0}", 0, 1);
    const std::string eff = handleCommand("{\"action\":\"GET_EFFECTIVE_STATE\"}", st);
    EXPECT_TRUE(contains(eff, "\"ok\":true"));
    EXPECT_TRUE(contains(eff, "\"command\":\"GET_EFFECTIVE_STATE\""));
    EXPECT_TRUE(contains(eff, "\"profile_generation\":0"));
    EXPECT_TRUE(contains(eff, "\"brain_mode\":\"auto\""));
    EXPECT_TRUE(contains(
        eff, "\"orbeAmount\":{\"value\":0.5280,\"origin\":\"profile\""));
    EXPECT_TRUE(contains(
        eff, "\"holosAmount\":{\"value\":1.0000,\"origin\":\"socket\""));
    // Campo ausente = null, origen unknown.
    EXPECT_TRUE(contains(eff, "\"omniAmount\":{\"value\":null,\"origin\":\"unknown\""));
}

// ── Ítem 4: sesión propia ────────────────────────────────────────────────────

TEST(Route531OwnSession, SetOwnSessionAction) {
    CommandPlaneState st;
    const std::string r =
        handleCommand("{\"action\":\"SET_OWN_SESSION\",\"sessionId\":4242}", st, 0, 1);
    EXPECT_TRUE(contains(r, "\"ok\":true"));
    EXPECT_TRUE(contains(r, "\"own_session_id\":4242"));
    const std::string status = handleCommand("{\"action\":\"GET_STATUS\"}", st);
    EXPECT_TRUE(contains(status, "\"own_session_id\":4242"));
    const std::string eff = handleCommand("{\"action\":\"GET_EFFECTIVE_STATE\"}", st);
    EXPECT_TRUE(contains(eff, "\"own_session_id\":4242"));
}

TEST(Route531OwnSession, OwnSessionIdFieldInSetPerceptualState) {
    CommandPlaneState st;
    const std::string r = setPerceptual(
        st, "{\"sender\":\"profile\",\"ownSessionId\":5151,\"orbeAmount\":0.5}");
    EXPECT_TRUE(contains(r, "\"status\":\"accepted_pending_consumer\""));
    const std::string status = handleCommand("{\"action\":\"GET_STATUS\"}", st);
    EXPECT_TRUE(contains(status, "\"own_session_id\":5151"));
}

// ── Ítem 8 + añadido portal: HCR learning + trajectoryConfidence ────────────

TEST(Route531HcrLearning, LearningAcceptedAndReported) {
    CommandPlaneState st;
    const std::string r = handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"learning\":1,\"trajectoryConfidence\":0.8}",
        st, 0, 1);
    EXPECT_TRUE(contains(r, "\"ok\":true"));
    portal::hcr::HcrControlsV2 taken;
    ASSERT_TRUE(takePendingHcr(st, taken));
    EXPECT_EQ(taken.preferenceLearning, 1u);
    EXPECT_EQ(taken.transducerGuard, 1u);
    const std::string hs = handleCommand("{\"action\":\"GET_HCR_STATUS\"}", st);
    EXPECT_TRUE(contains(hs, "\"trajectoryConfidence\":0.8000"));
    EXPECT_TRUE(contains(hs, "\"preferenceLearning\":1"));
    EXPECT_TRUE(contains(hs, "\"transducerGuard\":1"));
    // Apagarlo vuelve a 0 (el flag viaja con el merge, ausente = se conserva).
    handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"learning\":0}",
        st, 0, 1);
    const std::string hs2 = handleCommand("{\"action\":\"GET_HCR_STATUS\"}", st);
    EXPECT_TRUE(contains(hs2, "\"preferenceLearning\":0"));
}

// ── Ítem 3: GET_TELEMETRY del espejo ─────────────────────────────────────────

TEST(Route531Telemetry, MirrorFieldsInGetTelemetry) {
    CommandPlaneState st;
    st.telemetryRms.store(0.0234f, std::memory_order_relaxed);
    st.telemetryPeak.store(0.0657f, std::memory_order_relaxed);
    st.telemetrySessionId.store(4057, std::memory_order_relaxed);
    st.telemetryGeneration.store(12u, std::memory_order_relaxed);
    st.telemetryLpcConfidence.store(0.87f, std::memory_order_relaxed);
    st.telemetryLpcSessionId.store(4057, std::memory_order_relaxed);
    st.telemetryLpcGeneration.store(7u, std::memory_order_relaxed);
    const std::string t = handleCommand("{\"action\":\"GET_TELEMETRY\"}", st);
    EXPECT_TRUE(contains(t, "\"rms\":0.0234"));
    EXPECT_TRUE(contains(t, "\"peak\":0.0657"));
    EXPECT_TRUE(contains(t, "\"telemetry_session_id\":4057"));
    EXPECT_TRUE(contains(t, "\"telemetry_generation\":12"));
    EXPECT_TRUE(contains(t, "\"lpc_confidence\":0.8700"));
    EXPECT_TRUE(contains(t, "\"lpc_session_id\":4057"));
    EXPECT_TRUE(contains(t, "\"lpc_generation\":7"));
    // Sin espejo: los centinelas honestos (-1.0), no ceros inventados.
    CommandPlaneState fresh;
    const std::string t2 = handleCommand("{\"action\":\"GET_TELEMETRY\"}", fresh);
    EXPECT_TRUE(contains(t2, "\"rms\":-1.0000"));
    EXPECT_TRUE(contains(t2, "\"peak\":-1.0000"));
    EXPECT_TRUE(contains(t2, "\"lpc_confidence\":-1.0000"));
}

// ── Ítem 4 (predicados puros) + ABI del snapshot ────────────────────────────

TEST(Route531Predicates, TelemetryOnlyAndFocus) {
    EXPECT_TRUE(ivanna::omega_is_own_session_telemetry_only(100, 100));
    EXPECT_FALSE(ivanna::omega_is_own_session_telemetry_only(100, 0));
    EXPECT_FALSE(ivanna::omega_is_own_session_telemetry_only(100, 200));
    EXPECT_FALSE(ivanna::omega_is_own_session_telemetry_only(0, 0));
    EXPECT_TRUE(ivanna::omega_route_b_lpc_is_focus(100, 100));
    EXPECT_FALSE(ivanna::omega_route_b_lpc_is_focus(100, 0));
    EXPECT_FALSE(ivanna::omega_route_b_lpc_is_focus(0, 100));
    EXPECT_FALSE(ivanna::omega_route_b_lpc_is_focus(100, 200));
    // El snapshot no se toca: 912 bytes, reserved_v16 en 784, y el
    // accessor de sesión propia lee el mismo campo que el sello.
    EXPECT_EQ(sizeof(OmegaDspSnapshot), 912u);
    EXPECT_EQ(offsetof(OmegaDspSnapshot, reserved_v16), 784u);
    OmegaDspSnapshot s = OmegaDspSnapshot::makeNeutral();
    s.reserved_v16 = static_cast<uint32_t>(4242);
    EXPECT_EQ(ivanna::omega_own_session_id(s), 4242);
    EXPECT_EQ(ivanna::omega_telemetry_session_id(s), 4242);
    s.reserved_v16 = 0;
    EXPECT_EQ(ivanna::omega_own_session_id(s), 0);
}

// ── Ítem 5: frame LPC en el bus local ────────────────────────────────────────

TEST(Route531LpcBus, FrameRoundTripAndGuards) {
    LocalBus bus("lpc531");
    ASSERT_TRUE(bus.open());
    ivanna::OmegaRouteBLpcFrame f{};
    f.magic = ivanna::kOmegaRouteBLpcMagic;
    f.version = ivanna::kOmegaRouteBLpcVersion;
    f.generation = 1;
    f.sessionId = 4057;
    f.timestampMs = nowMs();
    f.valid = 1;
    f.confidence = 0.87f;
    f.predictionGainDb = 12.5f;
    f.predictedPeak = 0.5f;
    f.zeroCrossHz = 440.0f;
    f.transientFlag = 0;
    f.onsetCount = 3;
    f.forecastsGenerated = 10;
    f.forecastsRejected = 1;
    ASSERT_TRUE(bus.writer.publishLocalLpc(f));
    // El reader no puede publicar (solo el writer del bus local).
    EXPECT_FALSE(bus.reader.publishLocalLpc(f));
    ivanna::OmegaRouteBLpcFrame out{};
    uint64_t gen = 0;
    ASSERT_TRUE(bus.reader.readLocalLpc(out, gen));
    EXPECT_EQ(out.sessionId, 4057);
    EXPECT_FLOAT_EQ(out.confidence, 0.87f);
    EXPECT_FLOAT_EQ(out.predictionGainDb, 12.5f);
    EXPECT_FLOAT_EQ(out.zeroCrossHz, 440.0f);
    EXPECT_EQ(out.onsetCount, 3u);
    EXPECT_EQ(out.forecastsGenerated, 10u);
    EXPECT_EQ(gen, 1u);
    // Sin frame nuevo no se re-lee.
    EXPECT_FALSE(bus.reader.readLocalLpc(out, gen));
    // Segunda generación sí se lee.
    f.generation = 2;
    f.confidence = 0.91f;
    f.timestampMs = nowMs();
    ASSERT_TRUE(bus.writer.publishLocalLpc(f));
    ASSERT_TRUE(bus.reader.readLocalLpc(out, gen));
    EXPECT_FLOAT_EQ(out.confidence, 0.91f);
    EXPECT_EQ(gen, 2u);
}

TEST(Route531LpcBus, FreshBusHasNoFrame) {
    LocalBus bus("lpc531fresh");
    ASSERT_TRUE(bus.open());
    ivanna::OmegaRouteBLpcFrame out{};
    uint64_t gen = 0;
    // Área en ceros (magic == 0): el lector la ignora.
    EXPECT_FALSE(bus.reader.readLocalLpc(out, gen));
}

// ── Ítem 5: motor LPC (silencio / tono / arranque en frío) ──────────────────

TEST(Route531LpcEngine, SilenceIsInvalid) {
    PredictiveAudioEngine e;
    e.prepare(kSr);
    std::vector<float> zeros(24000, 0.0f);
    e.processStereo(zeros.data(), zeros.data(), static_cast<int>(zeros.size()));
    EXPECT_FALSE(e.frame().valid);
    EXPECT_EQ(e.frame().confidence, 0.0f);
}

TEST(Route531LpcEngine, ToneIsValid) {
    PredictiveAudioEngine e;
    e.prepare(kSr);
    feedToneStereo(e, 48000);
    const auto& f = e.frame();
    EXPECT_TRUE(f.valid);
    EXPECT_GE(f.confidence, 0.5f);
    EXPECT_GT(f.predictionGainDb, 0.0f);
}

TEST(Route531LpcEngine, SessionChangeIsColdStart) {
    PredictiveAudioEngine e;
    e.prepare(kSr);
    feedToneStereo(e, 48000);
    ASSERT_TRUE(e.frame().valid);
    // Cambio de sesión: prepare() resetea (arranque en frío honesto).
    e.prepare(kSr);
    EXPECT_FALSE(e.frame().valid);
    EXPECT_EQ(e.frame().confidence, 0.0f);
    // Y con señal de la sesión nueva, el modelo vuelve a ser válido.
    feedToneStereo(e, 48000);
    EXPECT_TRUE(e.frame().valid);
    EXPECT_GE(e.frame().confidence, 0.5f);
}

// ── Ítem 6: handover de sesión en el espejo ──────────────────────────────────

TEST(Route531Handover, SealMismatchIsIgnored) {
    LocalBus bus("handover531");
    ASSERT_TRUE(bus.open());
    EffectTelemetryMirror mirror;
    mirror.setExpectedSession(222);
    // La instancia vieja (sello 111) sigue publicando tras el cambio:
    // el espejo la ignora (ni niveles ni frames).
    ASSERT_TRUE(bus.publish(0.05f, 0.09f, 1000, 111));
    EXPECT_FALSE(mirror.poll(bus.reader, nowMs()));
    EXPECT_EQ(mirror.levelSessionId(), 0);
    // La nueva (sello 222, foco) sí se espeja.
    ASSERT_TRUE(bus.publish(0.06f, 0.10f, 2000, 222));
    EXPECT_TRUE(mirror.poll(bus.reader, nowMs()));
    EXPECT_FLOAT_EQ(mirror.levelRms(true), 0.06f);
    EXPECT_EQ(mirror.levelSessionId(), 222);
}

TEST(Route531Handover, ResetOnSessionChangeCoolsMirror) {
    LocalBus bus("handover531b");
    ASSERT_TRUE(bus.open());
    EffectTelemetryMirror mirror;
    mirror.setExpectedSession(111);
    ASSERT_TRUE(bus.publish(0.05f, 0.09f, 1000, 111));
    ASSERT_TRUE(mirror.poll(bus.reader, nowMs()));
    // Frame LPC fresco de la sesión vieja.
    ivanna::OmegaRouteBLpcFrame f{};
    f.magic = ivanna::kOmegaRouteBLpcMagic;
    f.version = ivanna::kOmegaRouteBLpcVersion;
    f.generation = 1;
    f.sessionId = 111;
    f.timestampMs = nowMs();
    f.valid = 1;
    f.confidence = 0.88f;
    ASSERT_TRUE(bus.writer.publishLocalLpc(f));
    ASSERT_TRUE(mirror.poll(bus.reader, nowMs()));
    ASSERT_NE(mirror.lpcFrameIfFresh(nowMs()), nullptr);
    // Cambio de sesión: el espejo se enfría (niveles y LPC) hasta que la
    // instancia nueva publique. El total de frames NO se resetea.
    const uint64_t framesBefore = mirror.totalFrames;
    mirror.resetOnSessionChange();
    mirror.setExpectedSession(222);
    EXPECT_FALSE(mirror.poll(bus.reader, nowMs()));
    EXPECT_TRUE(mirror.lpcFrameIfFresh(nowMs()) == nullptr);
    EXPECT_EQ(mirror.totalFrames, framesBefore);
    // La nueva publica: niveles y LPC vuelven.
    ASSERT_TRUE(bus.publish(0.07f, 0.11f, 3000, 222));
    f.generation = 2;
    f.sessionId = 222;
    f.timestampMs = nowMs();
    ASSERT_TRUE(bus.writer.publishLocalLpc(f));
    EXPECT_TRUE(mirror.poll(bus.reader, nowMs()));
    EXPECT_FLOAT_EQ(mirror.levelRms(true), 0.07f);
    ASSERT_NE(mirror.lpcFrameIfFresh(nowMs()), nullptr);
    EXPECT_EQ(mirror.lpcFrameIfFresh(nowMs())->sessionId, 222);
}

TEST(Route531Handover, StaleLpcFrameIsNotFresh) {
    LocalBus bus("handover531c");
    ASSERT_TRUE(bus.open());
    EffectTelemetryMirror mirror;
    ivanna::OmegaRouteBLpcFrame f{};
    f.magic = ivanna::kOmegaRouteBLpcMagic;
    f.version = ivanna::kOmegaRouteBLpcVersion;
    f.generation = 1;
    f.sessionId = 111;
    f.timestampMs = nowMs() - (kEffectTelemetryMaxAgeMs + 3000u);
    f.valid = 1;
    f.confidence = 0.88f;
    ASSERT_TRUE(bus.writer.publishLocalLpc(f));
    // poll() devuelve false sin snapshot local (no hay niveles), pero el
    // frame LPC sí se ingiere; al ser rancio no es modelo vigente.
    EXPECT_FALSE(mirror.poll(bus.reader, nowMs()));
    EXPECT_TRUE(mirror.lpcFrameIfFresh(nowMs()) == nullptr);
}
