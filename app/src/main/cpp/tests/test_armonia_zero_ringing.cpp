// test_armonia_zero_ringing.cpp — OPERACIÓN 518 (opción C): drenaje inteligente
// del estado de los biquads de ARMONÍA durante silencio real.
//
// El defecto (diagnóstico Grupo B, fix-grupo-b-diagnostico-sonda-2026-12-02.md):
// el peaking de 31.5 Hz del RoomCorrectionEq (+2 dB lowDb, Q=1.41, polo
// r=0.9987) suena ~100–200 ms tras el fin de la señal; residual P1 −83.979
// dBFS (hotmix) / −88.821 (bass), guarda ≤ −90 dBFS. El fix NO toca la
// respuesta: durante señal activa el EQ es bit-idéntico (el drenaje solo
// actúa con la entrada en silencio confirmado) y solo amortigua el estado
// de los biquads cuando la entrada lleva ≥25 ms por debajo de −90 dBFS.
//
// Estos tests AFIRMAN el mecanismo (no solo Bass/HotMix): cola drenada,
// tono preservado bit-exacto, sin clics al entrar/salir del silencio,
// independencia por canal, umbral en su sitio, impulso, y los dos casos P1
// en la cadena completa con las mismas condiciones de medición del
// diagnóstico (ventana [fin+100 ms, fin de la señal], RMS ≤ −90 dBFS).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../spatial/RoomCorrectionEq.hpp"
// Núcleo de medición del banco adversarial (igual que test_p1_adversarial_matrix).
#include "../../../../../tests/adversarial/src/adversarial_core.hpp"

using namespace ivanna::fused;
using namespace adv;

namespace {

constexpr double kSr = 48000.0;
constexpr int kBlock = 128;

double ampFromDb(double db) { return std::pow(10.0, db / 20.0); }
double toDbfs(double amp) { return 20.0 * std::log10(std::max(amp, 1e-300)); }

double rmsDbfs(const std::vector<double>& x, size_t a, size_t b) {
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += x[i] * x[i];
    return toDbfs(std::sqrt(s / static_cast<double>(b - a)));
}

// EQ de ARMONÍA con las ganancias del caso P1 (lowDb +2 dB en bandas 0-2).
void setupRoomEq(ivanna::dsp::RoomCorrectionEq& eq, bool drain) {
    eq.prepare(48000.0f);
    const float gains[ivanna::room::kBands] = {2.0f, 2.0f, 2.0f, 0.0f, 0.0f,
                                               0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    eq.setTarget(gains);
    eq.setDrainEnabled(drain);
}

// Procesa en hops de 128 (el camino real) por el EQ.
void processEq(ivanna::dsp::RoomCorrectionEq& eq, std::vector<double>& l,
               std::vector<double>& r) {
    const size_t n = l.size();
    for (size_t off = 0; off < n; off += static_cast<size_t>(kBlock)) {
        const int chunk = static_cast<int>(std::min<size_t>(kBlock, n - off));
        eq.process(l.data() + off, r.data() + off, chunk);
    }
}

// Seno de `durS` segundos a `levelDb` dBFS y `freqHz`, seguido de `silS`
// segundos de silencio exacto. Devuelve el vector (L=R).
std::vector<double> toneThenSilence(double freqHz, double levelDb, double durS,
                                    double silS) {
    const size_t nSig = static_cast<size_t>(durS * kSr);
    const size_t nSil = static_cast<size_t>(silS * kSr);
    std::vector<double> x(nSig + nSil, 0.0);
    const double g = ampFromDb(levelDb);
    for (size_t i = 0; i < nSig; ++i)
        x[i] = g * std::sin(2.0 * 3.14159265358979323846 * freqHz *
                            static_cast<double>(i) / kSr);
    return x;
}

// RMS de la cola en la ventana P1: [fin+100 ms, fin de la señal].
double tailRmsP1(const std::vector<double>& out, size_t sigEnd) {
    const size_t a = sigEnd + 4800;  // 100 ms a 48 kHz
    if (a + 480 > out.size()) return -300.0;
    return rmsDbfs(out, a, out.size());
}

// IVANNA completa: mismos valores que test_p1_adversarial_matrix::engagedControls().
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
    c.brain.mode = 0;
    c.brain.adaptation = 1.0f;
    c.clamp();
    return c;
}

// Residual P1 de un caso en la cadena completa (config ivanna), con la
// misma medición que el diagnóstico (ventana [fin+100 ms, fin]).
double chainResidualDbfs(const std::string& caseId) {
    GenOptions opt;
    opt.seed = 0;
    opt.variant = Variant::Mono;
    const Signal ref = generate_case(caseId, opt);
    const size_t n = ref.frames();
    FusedChain chain;
    chain.prepare(kSr);
    chain.setControls(engagedControls());
    std::vector<double> l = ref.l, r = ref.r;
    for (size_t off = 0; off < n; off += static_cast<size_t>(kBlock)) {
        const int chunk = static_cast<int>(std::min<size_t>(kBlock, n - off));
        chain.process(l.data() + off, r.data() + off, chunk);
    }
    Signal dut;
    dut.channels = 2;
    dut.sampleRate = kSr;
    dut.l = l;
    dut.r = r;
    MeasureOptions mopt;
    mopt.freq_hz = (caseId == "bass_01") ? 20.0 : 1000.0;
    mopt.case_id = caseId;
    const MeasureReport rep = measure(ref, dut, Thresholds{}, mopt);
    const MetricResult* sil = rep.find("residual_silence_dbfs");
    EXPECT_TRUE(sil != nullptr && sil->applicable)
        << caseId << ": la métrica residual_silence_dbfs no aplica";
    if (sil == nullptr || !sil->applicable) return 0.0;
    std::printf("[CHAIN-RESID] %s residual_silence_dbfs=%.3f dBFS (guarda -90)\n",
                caseId.c_str(), sil->value);
    return sil->value;
}

}  // namespace

// A. El drenaje mata la cola del biquad de 31.5 Hz (tono 20 Hz, como bass_01).
TEST(ArmoniaZeroRinging, DrainKillsTail20Hz) {
    const size_t nSig = static_cast<size_t>(2.0 * kSr);
    std::vector<double> in = toneThenSilence(20.0, -6.0, 2.0, 2.0);
    std::vector<double> lOn = in, rOn = in, lOff = in, rOff = in;
    ivanna::dsp::RoomCorrectionEq eqOn, eqOff;
    setupRoomEq(eqOn, true);
    setupRoomEq(eqOff, false);
    processEq(eqOn, lOn, rOn);
    processEq(eqOff, lOff, rOff);
    const double on = tailRmsP1(lOn, nSig);
    const double off = tailRmsP1(lOff, nSig);
    std::printf("[DRAIN-20Hz] cola ON=%.3f OFF=%.3f dBFS (guarda -90)\n", on, off);
    EXPECT_LE(on, -90.0) << "la cola drenada debe quedar bajo -90 dBFS";
    EXPECT_GT(off - on, 20.0) << "el drenaje debe recortar la cola >= 20 dB";
    EXPECT_GT(eqOn.drainEngagedCount(), 0) << "el drenaje debe haberse enganchado";
    EXPECT_TRUE(eqOn.drainActiveL())
        << "mientras siga el silencio el drenaje sigue enganchado (el estado ya es ~0)";
}

// B. Lo mismo a 63 Hz (segundo biquad grave).
TEST(ArmoniaZeroRinging, DrainKillsTail63Hz) {
    const size_t nSig = static_cast<size_t>(2.0 * kSr);
    std::vector<double> in = toneThenSilence(63.0, -6.0, 2.0, 2.0);
    std::vector<double> lOn = in, rOn = in;
    ivanna::dsp::RoomCorrectionEq eqOn;
    setupRoomEq(eqOn, true);
    processEq(eqOn, lOn, rOn);
    const double on = tailRmsP1(lOn, nSig);
    std::printf("[DRAIN-63Hz] cola ON=%.3f dBFS (guarda -90)\n", on);
    EXPECT_LE(on, -90.0) << "la cola de 63 Hz drenada debe quedar bajo -90 dBFS";
    EXPECT_GT(eqOn.drainEngagedCount(), 0);
}

// C. Durante señal activa el drenaje NO cambia el sonido: bit-exacto.
TEST(ArmoniaZeroRinging, DrainPreservesToneBitExact) {
    const size_t n = static_cast<size_t>(2.0 * kSr);
    std::vector<double> in(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kSr;
        in[i] = ampFromDb(-12.0) *
                (std::sin(2.0 * 3.14159265358979323846 * 31.5 * t) * 0.5 +
                 std::sin(2.0 * 3.14159265358979323846 * 63.0 * t) * 0.3 +
                 std::sin(2.0 * 3.14159265358979323846 * 125.0 * t) * 0.2 +
                 std::sin(2.0 * 3.14159265358979323846 * 1000.0 * t) * 0.4);
    }
    std::vector<double> lOn = in, rOn = in, lOff = in, rOff = in;
    ivanna::dsp::RoomCorrectionEq eqOn, eqOff;
    setupRoomEq(eqOn, true);
    setupRoomEq(eqOff, false);
    processEq(eqOn, lOn, rOn);
    processEq(eqOff, lOff, rOff);
    EXPECT_EQ(eqOn.drainEngagedCount(), 0)
        << "con señal continua el drenaje no debe engancharse nunca";
    for (size_t i = 0; i < n; ++i) {
        EXPECT_DOUBLE_EQ(lOn[i], lOff[i]) << "L difiere en la muestra " << i;
        EXPECT_DOUBLE_EQ(rOn[i], rOff[i]) << "R difiere en la muestra " << i;
        if (lOn[i] != lOff[i] || rOn[i] != rOff[i]) break;
    }
}

// D. Sin clics al entrar ni al salir del silencio; recuperación rápida.
TEST(ArmoniaZeroRinging, DrainNoClickOnEngageAndRecover) {
    // Tono 1 s, silencio 1 s (drena), tono 1 s (reanudación).
    std::vector<double> in = toneThenSilence(100.0, -6.0, 1.0, 1.0);
    const size_t n1 = static_cast<size_t>(1.0 * kSr);
    const size_t n2 = static_cast<size_t>(2.0 * kSr);
    in.resize(static_cast<size_t>(3.0 * kSr), 0.0);
    for (size_t i = n2; i < in.size(); ++i)
        in[i] = ampFromDb(-6.0) * std::sin(2.0 * 3.14159265358979323846 * 100.0 *
                                           static_cast<double>(i) / kSr);
    std::vector<double> lOn = in, rOn = in, lOff = in, rOff = in;
    ivanna::dsp::RoomCorrectionEq eqOn, eqOff;
    setupRoomEq(eqOn, true);
    setupRoomEq(eqOff, false);
    processEq(eqOn, lOn, rOn);
    processEq(eqOff, lOff, rOff);
    EXPECT_GT(eqOn.drainEngagedCount(), 0) << "el drenaje debe engancharse en el silencio";
    // Envolvente por ventanas de 1 ms no creciente tras engancharse el
    // drenaje (la cola decae monótona; un clic sería un salto hacia arriba).
    const size_t win = 48;
    double prevEnv = 1e300;
    for (size_t a = n1 + 4800; a + win <= n2; a += win) {
        double env = 0.0;
        for (size_t i = a; i < a + win; ++i) env = std::max(env, std::fabs(lOn[i]));
        EXPECT_LE(env, prevEnv * 1.01 + 1e-9)
            << "la envolvente de la cola no debe crecer tras el drenaje (ventana "
            << a << ")";
        prevEnv = env;
    }
    // Recuperación: la diferencia con el EQ sin drenaje debe caer bajo
    // -90 dBFS en 200 ms tras la reanudación (el estado se reconstruye).
    double maxDiff = 0.0;
    for (size_t i = n2 + static_cast<size_t>(0.2 * kSr); i < in.size(); ++i)
        maxDiff = std::max(maxDiff, std::fabs(lOn[i] - lOff[i]));
    std::printf("[DRAIN-RECOVER] |ON-OFF| tras 200 ms de reanudación: %.3f dBFS\n",
                toDbfs(maxDiff));
    EXPECT_LE(toDbfs(maxDiff), -90.0)
        << "tras la reanudación el drenaje no debe dejar huella audible";
    // Sin muestras no finitas ni pico por encima del techo.
    for (size_t i = 0; i < in.size(); ++i) {
        EXPECT_TRUE(std::isfinite(lOn[i])) << "no finito en " << i;
        EXPECT_LE(std::fabs(lOn[i]), 0.99) << "pico excesivo en " << i;
    }
}

// E. Estado independiente por canal: L drena, R no se entera.
TEST(ArmoniaZeroRinging, DrainPerChannelIndependent) {
    const size_t n = static_cast<size_t>(3.0 * kSr);
    std::vector<double> l(n, 0.0), r(n, 0.0);
    for (size_t i = 0; i < static_cast<size_t>(1.0 * kSr); ++i)
        l[i] = ampFromDb(-6.0) * std::sin(2.0 * 3.14159265358979323846 * 20.0 *
                                          static_cast<double>(i) / kSr);
    for (size_t i = 0; i < n; ++i)
        r[i] = ampFromDb(-12.0) * std::sin(2.0 * 3.14159265358979323846 * 1000.0 *
                                           static_cast<double>(i) / kSr);
    std::vector<double> lOn = l, rOn = r, lOff = l, rOff = r;
    ivanna::dsp::RoomCorrectionEq eqOn, eqOff;
    setupRoomEq(eqOn, true);
    setupRoomEq(eqOff, false);
    processEq(eqOn, lOn, rOn);
    processEq(eqOff, lOff, rOff);
    const double tailL = tailRmsP1(lOn, static_cast<size_t>(1.0 * kSr));
    std::printf("[DRAIN-CH] cola L=%.3f dBFS (guarda -90)\n", tailL);
    EXPECT_LE(tailL, -90.0) << "L debe drenar su cola";
    for (size_t i = 0; i < n; ++i) {
        EXPECT_DOUBLE_EQ(rOn[i], rOff[i]) << "R difiere en la muestra " << i;
        if (rOn[i] != rOff[i]) break;
    }
}

// F. Umbral en su sitio: un pasaje quedo a -80 dBFS NO drena; a -95 dBFS sí.
TEST(ArmoniaZeroRinging, DrainIgnoresQuietPassage) {
    const size_t n = static_cast<size_t>(2.0 * kSr);
    std::vector<double> in(n);
    for (size_t i = 0; i < n; ++i)
        in[i] = ampFromDb(-80.0) * std::sin(2.0 * 3.14159265358979323846 * 1000.0 *
                                            static_cast<double>(i) / kSr);
    std::vector<double> lOn = in, rOn = in, lOff = in, rOff = in;
    ivanna::dsp::RoomCorrectionEq eqOn, eqOff;
    setupRoomEq(eqOn, true);
    setupRoomEq(eqOff, false);
    processEq(eqOn, lOn, rOn);
    processEq(eqOff, lOff, rOff);
    EXPECT_EQ(eqOn.drainEngagedCount(), 0)
        << "un pasaje a -80 dBFS (por encima del umbral -90) no debe drenar";
    for (size_t i = 0; i < n; ++i) {
        EXPECT_DOUBLE_EQ(lOn[i], lOff[i]) << "L difiere en la muestra " << i;
        if (lOn[i] != lOff[i]) break;
    }
    // Y a -95 dBFS el drenaje SÍ se engancha (el umbral está donde se dice).
    std::vector<double> in2(n);
    for (size_t i = 0; i < n; ++i)
        in2[i] = ampFromDb(-95.0) * std::sin(2.0 * 3.14159265358979323846 * 1000.0 *
                                             static_cast<double>(i) / kSr);
    ivanna::dsp::RoomCorrectionEq eq2;
    setupRoomEq(eq2, true);
    std::vector<double> l2 = in2, r2 = in2;
    processEq(eq2, l2, r2);
    EXPECT_GT(eq2.drainEngagedCount(), 0)
        << "contenido a -95 dBFS (bajo el umbral) sí debe drenar";
}

// G. Impulso: la respuesta impulsional también se drena.
TEST(ArmoniaZeroRinging, DrainImpulse) {
    const size_t n = static_cast<size_t>(2.0 * kSr);
    std::vector<double> in(n, 0.0);
    in[48000] = 1.0;  // impulso a 1.0 s
    std::vector<double> lOn = in, rOn = in;
    ivanna::dsp::RoomCorrectionEq eqOn;
    setupRoomEq(eqOn, true);
    processEq(eqOn, lOn, rOn);
    const double tail = tailRmsP1(lOn, 48001);
    std::printf("[DRAIN-IMP] cola impulso=%.3f dBFS (guarda -90)\n", tail);
    EXPECT_LE(tail, -90.0) << "la cola del impulso drenada debe quedar bajo -90 dBFS";
    EXPECT_GT(eqOn.drainEngagedCount(), 0);
}

// H/I. Casos P1 en la cadena completa (mismas condiciones del diagnóstico).
TEST(ArmoniaZeroRinging, ChainBassResidual) {
    const double r = chainResidualDbfs("bass_01");
    EXPECT_LE(r, -90.0) << "Bass (cadena completa) debe quedar bajo -90 dBFS";
}

// El drenaje debe enganchar en la cola de HotMix ANTES de que se abra la
// ventana P1 (9.600 s): si engancha dentro de la ventana, el residual ya
// lleva la cola sin drenar y la guarda falla. (Medido: el detector de
// silencio solo enganchaba a 9.624 s; con la vía rápida predictiva
// engancha a ~9.592 s, 8 ms antes de la ventana.)
TEST(ArmoniaZeroRinging, ChainDrainEngagementHotMix) {
    GenOptions opt;
    opt.seed = 0;
    opt.variant = Variant::Mono;
    const Signal ref = generate_case("hotmix_01", opt);
    const size_t n = ref.frames();
    FusedChain chain;
    chain.prepare(kSr);
    chain.setControls(engagedControls());
    std::vector<double> l = ref.l, r = ref.r;
    long tailEngageHop = -1;  // primera vez DESPUÉS del fin de la señal (9.5 s)
    for (size_t off = 0; off < n; off += static_cast<size_t>(kBlock)) {
        const int chunk = static_cast<int>(std::min<size_t>(kBlock, n - off));
        chain.process(l.data() + off, r.data() + off, chunk);
        if (off >= static_cast<size_t>(9.5 * kSr) && tailEngageHop < 0 &&
            chain.tonal().roomEqDrainActive()) {
            tailEngageHop = static_cast<long>(off / static_cast<size_t>(kBlock));
        }
    }
    ASSERT_GE(tailEngageHop, 0) << "el drenaje debe enganchar en la cola de HotMix";
    const double tEngage = static_cast<double>(tailEngageHop * kBlock) / kSr;
    printf("[DRAIN-ENGAGE] hotmix drenaje engancha en la cola en t=%.3f s (+%.0f ms tras el fin)\n",
           tEngage, (tEngage - 9.5) * 1000.0);
    EXPECT_LT(tEngage, 9.6) << "el drenaje debe enganchar ANTES de que se abra la ventana P1 (9.600 s)";
}

TEST(ArmoniaZeroRinging, ChainHotMixResidual) {
    const double r = chainResidualDbfs("hotmix_01");
    EXPECT_LE(r, -90.0) << "HotMix (cadena completa) debe quedar bajo -90 dBFS";
}
