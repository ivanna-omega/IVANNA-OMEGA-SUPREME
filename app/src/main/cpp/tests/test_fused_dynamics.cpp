// test_fused_dynamics.cpp — OPERADOR #6: DINÁMICA MAESTRA.
// 48 kHz, tono 1 kHz. Mide el operador real (motores dsp/ reales +
// fused_dynamics.cpp) con el medidor THD+N en double de fused_measure.hpp.
// Sin métricas fabricadas: cada número sale de estas corridas.
#include <gtest/gtest.h>

#include "../fused/fused_dynamics.hpp"
#include "../fused/fused_measure.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "ivanna_test_seed.hpp"

// C10: semilla global — imprime `seed=…` al inicio del log.
namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }  // namespace

namespace {

using ivanna::fused::FusedDynamics;
using ivanna::fused::FusedControls;
using ivanna::fused::measure::fillToneDouble;
using ivanna::fused::measure::isFiniteBuffer;
using ivanna::fused::measure::measureThdDouble;
using ivanna::fused::measure::nullTest;
using ivanna::fused::measure::peakAbs;

constexpr double kSr = 48000.0;
constexpr int kFrames = 48000;  // 1 s = 1000 ciclos exactos a 1 kHz
constexpr double kToneHz = 1000.0;

struct Stereo {
    std::vector<double> l, r;
    explicit Stereo(int n = kFrames) : l(n), r(n) {}
};

Stereo makeTone(double amp = 0.7071) {
    Stereo s;
    fillToneDouble(s.l.data(), s.l.size(), kSr, kToneHz, amp);
    fillToneDouble(s.r.data(), s.r.size(), kSr, kToneHz, amp);
    return s;
}

double rms(const std::vector<double>& x) {
    double p = 0.0;
    for (double v : x) p += v * v;
    return std::sqrt(p / static_cast<double>(x.size()));
}

void setupNeutral(FusedDynamics& d) {
    d.prepare(kSr);
    FusedControls c;
    c.setNeutral();
    d.setControls(c.dynamics);
}

}  // namespace

TEST(FusedDynamics, NeutralIsBitExact) {
    Stereo in = makeTone();
    Stereo out = in;
    FusedDynamics d; setupNeutral(d);
    ASSERT_TRUE(d.isNeutral());
    d.process(out.l.data(), out.r.data(), kFrames);
    const auto nl = nullTest(in.l.data(), out.l.data(), in.l.size());
    const auto nr = nullTest(in.r.data(), out.r.data(), in.r.size());
    ASSERT_TRUE(nl.valid && nr.valid);
    EXPECT_TRUE(nl.bitExact) << "residualDb L=" << nl.residualDb;
    EXPECT_TRUE(nr.bitExact) << "residualDb R=" << nr.residualDb;
}

TEST(FusedDynamics, NeutralGainUnity) {
    Stereo in = makeTone();
    Stereo out = in;
    FusedDynamics d; setupNeutral(d);
    d.process(out.l.data(), out.r.data(), kFrames);
    EXPECT_NEAR(rms(out.l), rms(in.l), 1e-12);
    EXPECT_NEAR(rms(out.r), rms(in.r), 1e-12);
}

TEST(FusedDynamics, NoNaNOrInf) {
    FusedDynamics d;
    d.prepare(kSr);
    FusedControls c;
    c.dynamics.compRatio = 4.0f;
    c.dynamics.compThresholdDb = -12.0f;
    c.dynamics.exciter = 0.5f;
    c.dynamics.width = 1.5f;
    c.dynamics.voice = 0.5f;
    c.dynamics.safety = 1.0f;
    d.setControls(c.dynamics);
    ASSERT_FALSE(d.isNeutral());

    // Silencio.
    {
        Stereo s(4096);
        d.process(s.l.data(), s.r.data(), 4096);
        EXPECT_TRUE(isFiniteBuffer(s.l.data(), s.l.size()));
        EXPECT_TRUE(isFiniteBuffer(s.r.data(), s.r.size()));
        EXPECT_LE(peakAbs(s.l.data(), s.l.size()), 1.5);
    }
    d.reset();
    // DC 0.5.
    {
        Stereo s(4096);
        std::fill(s.l.begin(), s.l.end(), 0.5);
        std::fill(s.r.begin(), s.r.end(), 0.5);
        d.process(s.l.data(), s.r.data(), 4096);
        EXPECT_TRUE(isFiniteBuffer(s.l.data(), s.l.size()));
        EXPECT_TRUE(isFiniteBuffer(s.r.data(), s.r.size()));
        EXPECT_LE(peakAbs(s.l.data(), s.l.size()), 1.5);
    }
    d.reset();
    // Seno 0.99.
    {
        Stereo s = makeTone(0.99);
        d.process(s.l.data(), s.r.data(), kFrames);
        EXPECT_TRUE(isFiniteBuffer(s.l.data(), s.l.size()));
        EXPECT_TRUE(isFiniteBuffer(s.r.data(), s.r.size()));
        EXPECT_LE(peakAbs(s.l.data(), s.l.size()), 1.5);
    }
    d.reset();
    // Ruido blanco determinista.
    {
        Stereo s(8192);
        std::mt19937 rng(ivanna::test::IvannaTestSeed32(1));
        std::uniform_real_distribution<double> uni(-0.99, 0.99);
        for (int i = 0; i < 8192; ++i) {
            s.l[i] = uni(rng);
            s.r[i] = uni(rng);
        }
        d.process(s.l.data(), s.r.data(), 8192);
        EXPECT_TRUE(isFiniteBuffer(s.l.data(), s.l.size()));
        EXPECT_TRUE(isFiniteBuffer(s.r.data(), s.r.size()));
        EXPECT_LE(peakAbs(s.l.data(), s.l.size()), 1.5);
    }
}

TEST(FusedDynamics, ControlClamping) {
    FusedDynamics d;
    d.prepare(kSr);
    FusedControls c;
    c.dynamics.compRatio = 99.0f;
    c.dynamics.width = -1.0f;
    c.dynamics.safety = 5.0f;
    c.dynamics.punch = 2.0f;
    c.dynamics.exciter = -1.0f;
    c.dynamics.voice = 3.0f;
    c.dynamics.compThresholdDb = -99.0f;
    c.dynamics.upmixImmersivity = 9.0f;
    d.setControls(c.dynamics);
    const auto got = d.controls();
    EXPECT_FLOAT_EQ(got.compRatio, 20.0f);
    EXPECT_FLOAT_EQ(got.width, 0.0f);
    EXPECT_FLOAT_EQ(got.safety, 1.0f);
    EXPECT_FLOAT_EQ(got.punch, 1.0f);
    EXPECT_FLOAT_EQ(got.exciter, 0.0f);
    EXPECT_FLOAT_EQ(got.voice, 1.0f);
    EXPECT_FLOAT_EQ(got.compThresholdDb, -60.0f);
    EXPECT_FLOAT_EQ(got.upmixImmersivity, 2.0f);
    // Sin crash y salida finita.
    Stereo s = makeTone();
    d.process(s.l.data(), s.r.data(), kFrames);
    EXPECT_TRUE(isFiniteBuffer(s.l.data(), s.l.size()));
    EXPECT_TRUE(isFiniteBuffer(s.r.data(), s.r.size()));
}

TEST(FusedDynamics, EngagedSmoke) {
    FusedDynamics d;
    d.prepare(kSr);
    FusedControls c;
    c.setNeutral();
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compThresholdDb = -12.0f;
    c.dynamics.exciter = 0.3f;
    c.dynamics.width = 1.2f;
    d.setControls(c.dynamics);
    ASSERT_FALSE(d.isNeutral());
    Stereo in = makeTone();
    Stereo out = in;
    d.process(out.l.data(), out.r.data(), kFrames);
    EXPECT_TRUE(isFiniteBuffer(out.l.data(), out.l.size()));
    EXPECT_TRUE(isFiniteBuffer(out.r.data(), out.r.size()));
    EXPECT_LT(peakAbs(out.l.data(), out.l.size()), 4.0);
    EXPECT_LT(peakAbs(out.r.data(), out.r.size()), 4.0);
    // Distinta de la entrada (el procesado hace algo).
    const auto n = nullTest(in.l.data(), out.l.data(), in.l.size());
    ASSERT_TRUE(n.valid);
    EXPECT_FALSE(n.bitExact);
    EXPECT_GT(n.residualRms, 0.0);
}

TEST(FusedDynamics, ThdAtNeutral) {
    // Piso del medidor (verificado): el tono CRUDO, sin procesar, mide
    // -130.30 dB a 48000 muestras — la suma naive de totalPower/fundPower
    // en double cancela catastróficamente a esa longitud y el residuo
    // queda dominado por el redondeo de la suma, no por distorsión.
    // A 4800 muestras (100 ciclos exactos) el residuo cae por debajo del
    // piso del medidor. Por eso el THD+N se mide a 4800 muestras y la
    // bit-exactitud se verifica con nullTest a 48000 muestras.
    Stereo s(4800);
    fillToneDouble(s.l.data(), s.l.size(), kSr, kToneHz, 0.7071);
    fillToneDouble(s.r.data(), s.r.size(), kSr, kToneHz, 0.7071);
    FusedDynamics d;
    setupNeutral(d);
    d.process(s.l.data(), s.r.data(), 4800);
    const auto thd = measureThdDouble(s.l.data(), s.l.size(), kSr, kToneHz);
    ASSERT_TRUE(thd.valid);
    // Neutro bit-exacto: sin residuo medible; el medidor reporta su piso.
    EXPECT_LE(thd.thdPlusNoiseDb, -200.0) << "THD+N medido=" << thd.thdPlusNoiseDb << " dB";
    Stereo full = makeTone(0.7071);
    Stereo fullOut = full;
    d.process(fullOut.l.data(), fullOut.r.data(), kFrames);
    const auto n = nullTest(full.l.data(), fullOut.l.data(), full.l.size());
    EXPECT_TRUE(n.bitExact);
}

TEST(FusedDynamics, SafetyLimiterCapsOutput) {
    FusedDynamics d;
    d.prepare(kSr);
    FusedControls c;
    c.setNeutral();
    c.dynamics.safety = 1.0f;
    d.setControls(c.dynamics);
    ASSERT_FALSE(d.isNeutral());
    // Seno que pica a 2.0 (por encima de 0 dBFS), varios bloques para
    // que el ataque del limitador (~1.5 ms) converja.
    Stereo s;
    fillToneDouble(s.l.data(), s.l.size(), kSr, kToneHz, 2.0);
    fillToneDouble(s.r.data(), s.r.size(), kSr, kToneHz, 2.0);
    d.process(s.l.data(), s.r.data(), kFrames);
    EXPECT_TRUE(isFiniteBuffer(s.l.data(), s.l.size()));
    const double pkL = peakAbs(s.l.data(), s.l.size());
    const double pkR = peakAbs(s.r.data(), s.r.size());
    // Techo del limitador: 0.98855 (-0.1 dBFS). Se exige <= 1.0 con
    // tolerancia y se registra el pico real medido.
    EXPECT_LE(pkL, 1.0) << "pico L medido=" << pkL;
    EXPECT_LE(pkR, 1.0) << "pico R medido=" << pkR;
    // Y el techo real debe estar cerca de 0.98855, no muy por debajo
    // (el limitador no debe aplastar de más).
    EXPECT_GT(pkL, 0.90) << "pico L medido=" << pkL;
}

// ── v2.5.522 (FORMATO .ivanna, ítem 12 de la auditoría 521) ────────────────
// Attack/release del compresor: ANTES eran fijos 5/100 ms en
// FusedDynamics::prepare() y el .ivanna.json los declaraba sin slot.
// Estos tests prueban que los campos nuevos (DynamicsControls.compAttackMs
// / compReleaseMs) CAMBIAN la envolvente medida, no solo el struct.
// Señal: 100 ms tono bajo 0.05 (pre-roll: el threshold/ratio suavizados
// convergen desde sus inicios -12 dB/4.0) + 400 ms tono fuerte 0.9
// (sobre umbral -20 dB, ratio 2) + 500 ms tono bajo 0.05 (observación
// del release). Fase continua, 1 kHz, 48 kHz.
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

Stereo makeBurstSignal() {
    Stereo s;
    for (int i = 0; i < kFrames; ++i) {
        const double t = static_cast<double>(i) / kSr;
        double amp = 0.05;
        if (t >= 0.1 && t < 0.5) amp = 0.9;
        const double v = amp * std::sin(kTwoPi * kToneHz * t);
        s.l[static_cast<size_t>(i)] = v;
        s.r[static_cast<size_t>(i)] = v;
    }
    return s;
}

double rmsWindow(const std::vector<double>& x, int from, int to) {
    double p = 0.0;
    for (int i = from; i < to; ++i) {
        const double v = x[static_cast<size_t>(i)];
        p += v * v;
    }
    return std::sqrt(p / static_cast<double>(to - from));
}

Stereo runCompressor(double attackMs, double releaseMs) {
    Stereo s = makeBurstSignal();
    FusedDynamics d;
    d.prepare(kSr);
    FusedControls c;
    c.setNeutral();
    c.dynamics.safety = 0.0f;  // aislar el compresor del limitador
    c.dynamics.compThresholdDb = -20.0f;
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compAttackMs = static_cast<float>(attackMs);
    c.dynamics.compReleaseMs = static_cast<float>(releaseMs);
    d.setControls(c.dynamics);
    d.process(s.l.data(), s.r.data(), kFrames);
    return s;
}

}  // namespace

TEST(FusedDynamics, AttackMsChangesEarlyEnvelope) {
    const Stereo fast = runCompressor(1.0, 100.0);
    const Stereo slow = runCompressor(100.0, 100.0);
    ASSERT_TRUE(isFiniteBuffer(fast.l.data(), fast.l.size()));
    ASSERT_TRUE(isFiniteBuffer(slow.l.data(), slow.l.size()));
    // Ventana 105..115 ms: 5..15 ms tras el onset del burst.
    // Attack 1 ms: el detector ya subió → reducción casi plena (~-5 dB
    // netos con makeup). Attack 100 ms: el detector apenas subió ~10% →
    // casi sin reducción. El cociente debe ser claramente < 1.
    const double rFast = rmsWindow(fast.l, 5040, 5520);
    const double rSlow = rmsWindow(slow.l, 5040, 5520);
    ASSERT_GT(rSlow, 0.0);
    EXPECT_LT(rFast / rSlow, 0.8)
        << "rms attack 1ms=" << rFast << " rms attack 100ms=" << rSlow;
    // Estado estacionario (400..500 ms): el attack YA no es un
    // transitorio de arranque — pero NO se espera igualdad: con attack
    // 100 ms el detector de pico (τ = 100 períodos del tono de 1 kHz)
    // no sigue los picos y su equilibrio queda por debajo del pico, así
    // que reduce MENOS que con attack 1 ms. Física real del compresor,
    // no un bug: ambos comprimen (por debajo del RMS sin comprimir,
    // 0.9/√2 ≈ 0.636) y el attack corto comprime más.
    const double sFast = rmsWindow(fast.l, 19200, 24000);
    const double sSlow = rmsWindow(slow.l, 19200, 24000);
    EXPECT_LT(sFast, 0.55)
        << "attack 1ms debe comprimir en estacionario, rms=" << sFast;
    EXPECT_LT(sSlow, 0.636)
        << "attack 100ms debe comprimir algo en estacionario, rms=" << sSlow;
    EXPECT_LT(sFast, sSlow)
        << "attack corto comprime más en estacionario: rms 1ms=" << sFast
        << " rms 100ms=" << sSlow;
}

TEST(FusedDynamics, ReleaseMsChangesRecovery) {
    const Stereo fast = runCompressor(5.0, 10.0);
    const Stereo slow = runCompressor(5.0, 2000.0);
    ASSERT_TRUE(isFiniteBuffer(fast.l.data(), fast.l.size()));
    ASSERT_TRUE(isFiniteBuffer(slow.l.data(), slow.l.size()));
    // Ventana 520..580 ms: 20..80 ms tras el fin del burst, tono bajo
    // 0.05 (bajo umbral: sin reducción nueva). Release 10 ms: el
    // detector ya decayó → el tono sale ~íntegro (RMS ≈ 0.0354).
    // Release 2000 ms: el detector sigue alto → el tono sigue reducido
    // ~4-5 dB. El cociente debe ser claramente > 1.
    const double rFast = rmsWindow(fast.l, 24960, 27840);
    const double rSlow = rmsWindow(slow.l, 24960, 27840);
    ASSERT_GT(rSlow, 0.0);
    EXPECT_GT(rFast / rSlow, 1.3)
        << "rms release 10ms=" << rFast << " rms release 2000ms=" << rSlow;
    EXPECT_GT(rFast, 0.03)
        << "con release corto el tono bajo debe salir casi íntegro, rms="
        << rFast;
}
