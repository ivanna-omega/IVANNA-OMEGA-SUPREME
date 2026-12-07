// test_hcr_bus_roundtrip.cpp — PHA-6 V2 HCR (2.5.522): round-trip del
// productor app/JNI al consumidor Ruta B y de la telemetría del renderer
// de vuelta a la app.
//
// Cubre el cableado que la auditoría 521 §3.11 encontró roto (0 llamadas
// a HcrSnapshotBus::openWriter/publish y a hcrJniPublishTelemetry):
//   · HcrSnapshotBus writer -> reader: los controles que publica el JNI
//     (hcrFanOut) son los que adopta el efecto (omega_hcr_adopt_snapshot):
//     defaults N0, cambio de mezcla, OFF explícito.
//   · readLatest() solo entrega generaciones nuevas + válidas (magic +
//     schema + checksum + controles): un snapshot con controles
//     inválidos se rechaza y el último válido se conserva.
//   · HcrTelemetryBus writer -> reader: la telemetría que publica el
//     renderer del efecto (hcrActive=1 al renderizar) llega a la app
//     con su timestamp; la frescura la juzga el lector con
//     kHcrTelemetryFreshMs (3000 ms).
//   · HcrRenderer::telemetry() real: plan N0 publicado + process() =>
//     hcrActive=1, activeOutputs=2 (no ceros).
//
// Estilo: gtest, como el resto de test_hcr_*.cpp. Solo buses + renderer;
// no toca FusedChain (su target propio es test_fused_chain) ni JNI.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

#include "../portal/hcr/HcrPlanCompiler.hpp"
#include "../portal/hcr/HcrRenderer.hpp"
#include "../portal/hcr/HcrSnapshotBus.hpp"
#include "../portal/hcr/HcrTelemetryBus.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"

using namespace portal::hcr;

namespace {

std::string uniquePath(const char* tag) {
    return "/tmp/test_hcr_bus_" + std::string(tag) + "_" +
           std::to_string(static_cast<long long>(::getpid()));
}

void removeFile(const std::string& path) { std::remove(path.c_str()); }

// Publica controles por el bus (lado productor app/JNI) y los adopta por
// el lado lector (efecto). Devuelve el snapshot adoptado.
bool publishAndAdopt(const std::string& path, const HcrControlsV2& controls,
                     HcrSnapshotV2* adopted, uint64_t* lastSeenGen) {
    HcrSnapshotBus writer;
    if (!writer.openWriter(path.c_str())) return false;
    HcrSnapshotV2 snap{};
    snap.controls = controls;
    snap.seal();
    if (!writer.publish(snap)) return false;
    writer.close();
    HcrSnapshotBus reader;
    if (!reader.openReader(path.c_str())) return false;
    const bool ok = reader.readLatest(*adopted, *lastSeenGen);
    reader.close();
    return ok;
}

}  // namespace

TEST(HcrSnapshotBusRoundTrip, DefaultsActive20Adopted) {
    const std::string path = uniquePath("n0");
    HcrSnapshotV2 adopted{};
    uint64_t lastSeenGen = 0;
    ASSERT_TRUE(publishAndAdopt(path, HcrControlsV2::defaultsActive20(),
                                &adopted, &lastSeenGen));
    EXPECT_EQ(adopted.controls.enabled, 1u);
    // 2.5.531: la política activa es 2.1 (Genezi); defaultsActive20 es
    // nombre LEGACY, su layout es kStereo2_1.
    EXPECT_EQ(adopted.controls.layout,
              static_cast<uint32_t>(HcrLayout::kStereo2_1));
    EXPECT_EQ(adopted.controls.mode, static_cast<uint32_t>(HcrMode::kFocus));
    EXPECT_FLOAT_EQ(adopted.controls.temporalMix, 35.0f);
    EXPECT_GT(lastSeenGen, 0u);
    EXPECT_TRUE(adopted.isValid());
    removeFile(path);
}

TEST(HcrSnapshotBusRoundTrip, ControlChangeAdoptedWithGrowingGeneration) {
    const std::string path = uniquePath("mix");
    HcrSnapshotBus writer;
    ASSERT_TRUE(writer.openWriter(path.c_str()));
    HcrSnapshotBus reader;
    ASSERT_TRUE(reader.openReader(path.c_str()));
    uint64_t lastSeenGen = 0;

    HcrSnapshotV2 snap{};
    snap.controls = HcrControlsV2::defaultsActive20();
    snap.seal();
    ASSERT_TRUE(writer.publish(snap));
    HcrSnapshotV2 first{};
    ASSERT_TRUE(reader.readLatest(first, lastSeenGen));
    const uint64_t gen1 = lastSeenGen;

    HcrControlsV2 changed = HcrControlsV2::defaultsActive20();
    changed.temporalMix = 60.0f;  // el slider de mezcla de la UI
    changed.focus = 80.0f;
    snap.controls = changed;
    snap.seal();
    ASSERT_TRUE(writer.publish(snap));
    HcrSnapshotV2 second{};
    ASSERT_TRUE(reader.readLatest(second, lastSeenGen));
    EXPECT_FLOAT_EQ(second.controls.temporalMix, 60.0f);
    EXPECT_FLOAT_EQ(second.controls.focus, 80.0f);
    EXPECT_GT(lastSeenGen, gen1);  // la generación crece en cada cambio
    writer.close();
    reader.close();
    removeFile(path);
}

TEST(HcrSnapshotBusRoundTrip, NothingNewReturnsFalse) {
    const std::string path = uniquePath("nonew");
    HcrSnapshotBus writer;
    ASSERT_TRUE(writer.openWriter(path.c_str()));
    HcrSnapshotBus reader;
    ASSERT_TRUE(reader.openReader(path.c_str()));
    uint64_t lastSeenGen = 0;
    HcrSnapshotV2 snap{};
    snap.controls = HcrControlsV2::defaultsActive20();
    snap.seal();
    ASSERT_TRUE(writer.publish(snap));
    HcrSnapshotV2 adopted{};
    ASSERT_TRUE(reader.readLatest(adopted, lastSeenGen));
    // Sin publicación nueva, el lector no re-entrega el mismo snapshot.
    HcrSnapshotV2 again{};
    EXPECT_FALSE(reader.readLatest(again, lastSeenGen));
    writer.close();
    reader.close();
    removeFile(path);
}

TEST(HcrSnapshotBusRoundTrip, InvalidControlsRejectedKeepsLastValid) {
    const std::string path = uniquePath("invalid");
    HcrSnapshotBus writer;
    ASSERT_TRUE(writer.openWriter(path.c_str()));
    HcrSnapshotBus reader;
    ASSERT_TRUE(reader.openReader(path.c_str()));
    uint64_t lastSeenGen = 0;
    HcrSnapshotV2 snap{};
    snap.controls = HcrControlsV2::defaultsActive20();
    snap.seal();
    ASSERT_TRUE(writer.publish(snap));
    HcrSnapshotV2 adopted{};
    ASSERT_TRUE(reader.readLatest(adopted, lastSeenGen));
    const uint64_t genValid = lastSeenGen;

    // Controles con NaN: el checksum se sella bien (publish re-sella),
    // pero isValid() de los controles falla => readLatest rechaza.
    HcrControlsV2 bad = HcrControlsV2::defaultsActive20();
    bad.focus = std::nanf("");
    snap.controls = bad;
    snap.seal();
    ASSERT_TRUE(writer.publish(snap));
    HcrSnapshotV2 rejected{};
    EXPECT_FALSE(reader.readLatest(rejected, lastSeenGen));
    EXPECT_EQ(lastSeenGen, genValid);  // la generación válida no avanza
    writer.close();
    reader.close();
    removeFile(path);
}

TEST(HcrSnapshotBusRoundTrip, ExplicitOffTravels) {
    const std::string path = uniquePath("off");
    HcrSnapshotV2 adopted{};
    uint64_t lastSeenGen = 0;
    HcrControlsV2 off = HcrControlsV2::defaultsActive20();
    off.enabled = 0;  // OFF explícito desde la UI: DEBE apagar el HCR
    ASSERT_TRUE(publishAndAdopt(path, off, &adopted, &lastSeenGen));
    EXPECT_EQ(adopted.controls.enabled, 0u);
    EXPECT_TRUE(adopted.isValid());
    removeFile(path);
}

TEST(HcrTelemetryBusRoundTrip, RendererTelemetryReachesApp) {
    // El renderer real, con plan N0 publicado y un bloque procesado,
    // reporta hcrActive=1 (antes de la 522 la tarjeta solo veía ceros).
    HcrRenderer renderer;
    ASSERT_TRUE(renderer.prepare(geneziN1Layout(), 48000.0f, 128));
    const HcrPlan plan = compileN0Plan(48000.0f);
    ASSERT_TRUE(validatePlan(plan, 48000.0f));
    ASSERT_TRUE(renderer.publishPlan(plan));
    renderer.setBypass(false);
    float inL[128] = {};
    float inR[128] = {};
    float outL[128] = {};
    float outR[128] = {};
    inL[0] = 0.5f;
    inR[0] = -0.5f;
    const float* in[2] = {inL, inR};
    float* out[2] = {outL, outR};
    renderer.process(in, out, 2, 2, 128);
    const HcrTelemetryV2 telem = renderer.telemetry();
    EXPECT_EQ(telem.hcrActive, 1u);
    EXPECT_EQ(telem.activeOutputs, 2u);

    const std::string path = uniquePath("telem");
    HcrTelemetryBus writer;
    ASSERT_TRUE(writer.openWriter(path.c_str()));
    ASSERT_TRUE(writer.publish(telem, 1000));
    writer.close();
    HcrTelemetryBus reader;
    ASSERT_TRUE(reader.openReader(path.c_str()));
    HcrTelemetryV2 back{};
    uint64_t publishedMs = 0;
    ASSERT_TRUE(reader.readLatest(back, publishedMs));
    EXPECT_EQ(publishedMs, 1000u);
    EXPECT_EQ(back.hcrActive, 1u);
    EXPECT_EQ(back.activeOutputs, 2u);
    EXPECT_FLOAT_EQ(back.xiMean, telem.xiMean);
    reader.close();
    removeFile(path);
}

TEST(HcrTelemetryBusRoundTrip, InvalidTelemetryRejected) {
    const std::string path = uniquePath("telembad");
    HcrTelemetryBus writer;
    ASSERT_TRUE(writer.openWriter(path.c_str()));
    HcrTelemetryV2 good{};
    good.hcrActive = 1;
    good.xiMean = 0.06f;
    ASSERT_TRUE(writer.publish(good, 1000));
    // NaN: publish() lo rechaza y el último válido sigue legible.
    HcrTelemetryV2 bad{};
    bad.hcrActive = 1;
    bad.xiMean = std::nanf("");
    EXPECT_FALSE(writer.publish(bad, 2000));
    writer.close();
    HcrTelemetryBus reader;
    ASSERT_TRUE(reader.openReader(path.c_str()));
    HcrTelemetryV2 back{};
    uint64_t publishedMs = 0;
    ASSERT_TRUE(reader.readLatest(back, publishedMs));
    EXPECT_EQ(publishedMs, 1000u);
    EXPECT_FLOAT_EQ(back.xiMean, 0.06f);
    reader.close();
    removeFile(path);
}

TEST(HcrTelemetryBusRoundTrip, FreshnessWindowIs3000Ms) {
    // La frescura la juzga el lector con kHcrTelemetryFreshMs: el bus
    // entrega el timestamp y la app decide si la telemetría está viva.
    EXPECT_EQ(kHcrTelemetryFreshMs, 3000u);
    const uint64_t publishedMs = 1000;
    EXPECT_LE(3500u - publishedMs, kHcrTelemetryFreshMs);  // 2500 ms: fresca
    EXPECT_GT(4500u - publishedMs, kHcrTelemetryFreshMs);  // 3500 ms: rancia
}
