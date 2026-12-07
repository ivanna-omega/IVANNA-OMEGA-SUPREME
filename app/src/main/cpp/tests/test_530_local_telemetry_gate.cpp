// test_530_local_telemetry_gate.cpp — v2.5.530 (2026-12-06): puerta de
// señal + sello de sesión del bus local de telemetría de Ruta B.
//
// REGRESIÓN de la causa raíz confirmada en vivo (2026-12-06 ~13:30):
// dos instancias del efecto IVANNA Omega vivas en audioserver (203 en
// sesión viva 545 con YouTube Music, 131 en huérfana 521 sin música)
// publicaban en el MISMO bus local; la huérfana procesa silencio y
// publicaba ceros en cada bloque, y el último que escribe gana: los
// medidores de la app se quedaban en 0 con música sonando. El arreglo
// es que una instancia sin señal real NO publique
// (omega_local_telemetry_gate.h) y que cada publicación lleve el sello
// de su sesión (reserved_v16 como int32_t telemetry_session_id, ABI
// v22). Este test fija el contrato sobre el bus REAL (writer/reader
// seqlock + CRC32 en /tmp, mismo patrón que test_p2_telemetry_mirror)
// y verifica el cableado con un test ESTRUCTURAL sobre omega_effect.cpp
// e ivanna_omega_jni.cpp (precedente: test_omega_effect_creation_block;
// omega_effect.cpp está BLOQUEADO para host, REPORT 0021):
//
//   1. Puerta pura: silencio (rms y peak <= 1e-6f) no publica; señal sí;
//      el umbral es estricto (exactamente 1e-6f no publica).
//   2. Sello: prepare_publish estampa la sesión de la instancia en
//      reserved_v16 (545 vive, 521 huérfana, 0 sin atribuir); se estampa
//      también cuando la puerta bloquea (describe quién midió).
//   3. Puente real: la huérfana en silencio NO avanza la generación del
//      bus (el lector sigue viendo los niveles vivos); la viva sí
//      publica y el lector ve sus niveles CON su sello; una huérfana
//      sola antes de cualquier publicación viva deja el bus vacío.
//   4. ABI intacta: sizeof sigue 912, reserved_v16 sigue @784 (la nota
//      v22 no mueve offsets ni cambia el tamaño).
//   5. Cableado: omega_create_effect guarda sessionId; las DOS
//      publicaciones al bus local pasan por omega_publish_local_
//      telemetry(ctx) con la puerta dentro; el beacon NO se toca
//      (onBlock sigue ahí: el vigilante de re-enganche depende de él);
//      el puente JNI descarta ceros sin sello.
//
// Lo que NO se verifica en host es el comportamiento en el callback
// real de AudioFlinger (dos efectos vivos peleando): se verifica en el
// teléfono con YouTube Music sonando (medidores moviéndose, RUTA B).
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "../include/omega_control_bus.h"
#include "../include/omega_local_telemetry_gate.h"

using ivanna::OmegaControlBus;
using ivanna::OmegaDspSnapshot;

namespace {

// Sesiones del caso real en vivo (2026-12-06): 545 viva (YTM), 521 huérfana.
constexpr int32_t kLiveSession = 545;
constexpr int32_t kOrphanSession = 521;

std::string tmpPath(const char* name) {
    return std::string("/tmp/530_gate_") + name + ".bin";
}

std::string readFile(const char* path) {
    std::ifstream in(path);
    if (!in) return std::string();
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

size_t countOccurrences(const std::string& haystack, const std::string& needle) {
    size_t count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

struct LocalBus {
    std::string path;
    OmegaControlBus writer;
    OmegaControlBus reader;
    explicit LocalBus(const char* name) : path(tmpPath(name)) {
        std::remove(path.c_str());
    }
    ~LocalBus() { std::remove(path.c_str()); }
    bool open() {
        return writer.openWriter(path.c_str()) && reader.openReader(path.c_str());
    }
    // Publica como lo haría una instancia del efecto: la puerta decide.
    // Devuelve false cuando la instancia NO publica (silencio).
    bool publishAs(int32_t sessionId, float rms, float peak, uint64_t frames) {
        OmegaDspSnapshot s = OmegaDspSnapshot::makeNeutral();
        s.raw_rms = rms;
        s.raw_peak = peak;
        s.effect_frames = frames;
        if (!ivanna::omega_local_telemetry_prepare_publish(s, sessionId)) return false;
        return writer.publish(s);
    }
    bool readLatest(OmegaDspSnapshot& out, uint64_t& lastGen) {
        return reader.readLatest(out, lastGen);
    }
};

}  // namespace

TEST(LocalTelemetryGate530, SilenceDoesNotPublish) {
    EXPECT_FALSE(ivanna::omega_local_telemetry_has_signal(0.0f, 0.0f));
    EXPECT_FALSE(ivanna::omega_local_telemetry_has_signal(0.0f, 1e-6f));
    EXPECT_FALSE(ivanna::omega_local_telemetry_has_signal(1e-6f, 0.0f));
    // Umbral estricto: exactamente 1e-6f sigue siendo silencio.
    EXPECT_FALSE(ivanna::omega_local_telemetry_has_signal(1e-6f, 1e-6f));
}

TEST(LocalTelemetryGate530, SignalPublishes) {
    EXPECT_TRUE(ivanna::omega_local_telemetry_has_signal(0.0234f, 0.0657f));
    EXPECT_TRUE(ivanna::omega_local_telemetry_has_signal(2e-6f, 0.0f));
    EXPECT_TRUE(ivanna::omega_local_telemetry_has_signal(0.0f, 2e-6f));
    // Mismo umbral que el publish de RawAudioMetrics y el hasSignal JNI.
    EXPECT_FLOAT_EQ(ivanna::kOmegaLocalTelemetrySignalThreshold, 1e-6f);
}

TEST(LocalTelemetryGate530, PrepareStampsSessionSeal) {
    OmegaDspSnapshot live = OmegaDspSnapshot::makeNeutral();
    live.raw_rms = 0.0234f;
    live.raw_peak = 0.0657f;
    EXPECT_TRUE(ivanna::omega_local_telemetry_prepare_publish(live, kLiveSession));
    EXPECT_EQ(ivanna::omega_telemetry_session_id(live), kLiveSession);
    EXPECT_EQ(live.reserved_v16, 545u);

    // La huérfana en silencio NO publica, pero el sello describe
    // quién midió: se estampa igual.
    OmegaDspSnapshot orphan = OmegaDspSnapshot::makeNeutral();
    orphan.raw_rms = 0.0f;
    orphan.raw_peak = 0.0f;
    EXPECT_FALSE(ivanna::omega_local_telemetry_prepare_publish(orphan, kOrphanSession));
    EXPECT_EQ(ivanna::omega_telemetry_session_id(orphan), kOrphanSession);

    // Default: sin atribuir (snapshot del daemon o de efecto viejo).
    OmegaDspSnapshot def = OmegaDspSnapshot::makeNeutral();
    EXPECT_EQ(ivanna::omega_telemetry_session_id(def), 0);
    EXPECT_EQ(def.reserved_v16, 0u);
}

TEST(LocalTelemetryGate530, AbiUnchanged) {
    EXPECT_EQ(sizeof(OmegaDspSnapshot), 912u);
    EXPECT_EQ(offsetof(OmegaDspSnapshot, reserved_v16), 784u);
    EXPECT_EQ(offsetof(OmegaDspSnapshot, raw_rms), 412u);
    EXPECT_EQ(offsetof(OmegaDspSnapshot, raw_peak), 416u);
}

TEST(LocalTelemetryGate530, SilentOrphanDoesNotStompLiveLevels) {
    LocalBus bus("orphan-vs-live");
    ASSERT_TRUE(bus.open());
    uint64_t lastGen = 0;
    OmegaDspSnapshot seen{};

    // La viva publica primero: el lector ve sus niveles con su sello.
    ASSERT_TRUE(bus.publishAs(kLiveSession, 0.0234f, 0.0657f, 15360ULL));
    ASSERT_TRUE(bus.readLatest(seen, lastGen));
    EXPECT_FLOAT_EQ(seen.raw_rms, 0.0234f);
    EXPECT_FLOAT_EQ(seen.raw_peak, 0.0657f);
    EXPECT_EQ(ivanna::omega_telemetry_session_id(seen), kLiveSession);

    // La huérfana en silencio intenta publicar: la puerta la frena y
    // la generación del bus NO avanza — el lector no ve nada nuevo y
    // los niveles vivos siguen intactos.
    EXPECT_FALSE(bus.publishAs(kOrphanSession, 0.0f, 0.0f, 999999ULL));
    EXPECT_FALSE(bus.readLatest(seen, lastGen));
    EXPECT_FLOAT_EQ(seen.raw_rms, 0.0234f);
    EXPECT_EQ(ivanna::omega_telemetry_session_id(seen), kLiveSession);

    // La viva publica de nuevo con niveles nuevos: llegan con su sello.
    ASSERT_TRUE(bus.publishAs(kLiveSession, 0.0310f, 0.0801f, 15872ULL));
    ASSERT_TRUE(bus.readLatest(seen, lastGen));
    EXPECT_FLOAT_EQ(seen.raw_rms, 0.0310f);
    EXPECT_FLOAT_EQ(seen.raw_peak, 0.0801f);
    EXPECT_EQ(ivanna::omega_telemetry_session_id(seen), kLiveSession);
}

TEST(LocalTelemetryGate530, OrphanAloneLeavesBusEmpty) {
    LocalBus bus("orphan-alone");
    ASSERT_TRUE(bus.open());
    uint64_t lastGen = 0;
    OmegaDspSnapshot seen{};

    // Solo la huérfana, sin música: nunca publica, el bus queda vacío
    // (antes del fix publicaba ceros y el lector los tomaba por señal).
    EXPECT_FALSE(bus.publishAs(kOrphanSession, 0.0f, 0.0f, 512ULL));
    EXPECT_FALSE(bus.readLatest(seen, lastGen));
}

TEST(LocalTelemetryGate530, WiringInOmegaEffect) {
    const std::string src = readFile(IVANNA_OMEGA_EFFECT_PATH);
    ASSERT_FALSE(src.empty()) << "no se pudo leer omega_effect.cpp";

    // 1. La sesión se guarda en el contexto al crear el efecto.
    EXPECT_NE(src.find("int32_t sessionId = 0;"), std::string::npos);
    EXPECT_NE(src.find("ctx->sessionId = sessionId;"), std::string::npos);
    // 2. Las TRES publicaciones al bus local pasan por la puerta con el ctx
    // (2.5.531: la tercera es omega_effect_telemetry_only_block, la sesión
    // propia solo-telemetría, que mide y publica sin DSP).
    EXPECT_EQ(countOccurrences(src, "omega_publish_local_telemetry(ctx)"), 3u);
    EXPECT_EQ(countOccurrences(src, "omega_publish_local_telemetry(ctx->pendingSnap)"), 0u);
    // 3. La puerta + sello viven en la función común de publicación.
    EXPECT_NE(src.find("omega_local_telemetry_prepare_publish(ctx->pendingSnap, ctx->sessionId)"),
              std::string::npos);
    // 4. El beacon NO se toca: el vigilante de re-enganche depende de él.
    EXPECT_NE(src.find("effectBeacon().onBlock("), std::string::npos);
}

TEST(LocalTelemetryGate530, WiringInJniBridge) {
    const std::string src = readFile(IVANNA_OMEGA_JNI_PATH);
    ASSERT_FALSE(src.empty()) << "no se pudo leer ivanna_omega_jni.cpp";

    // Defensa 3b: el puente descarta ceros sin sello de sesión.
    EXPECT_NE(src.find("omega_telemetry_session_id(snap) == 0"), std::string::npos);
    // La puerta de señal que ya tenía el puente sigue intacta.
    EXPECT_NE(src.find("const bool hasSignal = rms > 1e-6f || peak > 1e-6f;"),
              std::string::npos);
}
