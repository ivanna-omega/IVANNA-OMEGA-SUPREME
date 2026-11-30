// Pruebas de la corrección acústica de sala: lock-in, diseño de la corrección y su respuesta real.
#include <gtest/gtest.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "spatial/RoomProbe.hpp"

#include "ivanna_test_seed.hpp"

// C10: semilla global — imprime `seed=…` al inicio del log.
namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }  // namespace

using namespace ivanna::room;
static constexpr float kSr = 48000.f;
static constexpr float kPi = 3.14159265358979f;

TEST(RoomProbe, LockInRecoversAmplitudeUnderNoise) {
    for (float f : {40.f, 125.f, 1000.f, 5000.f}) {
        std::vector<float> x(24000);
        std::srand(ivanna::test::IvannaTestSeed32(1));
        for (size_t i = 0; i < x.size(); ++i) {
            const float noise = 0.05f * (float(std::rand()) / RAND_MAX - 0.5f) * 2.f;       // ruido blanco ±0.05
            x[i] = 0.3f * std::sin(2 * kPi * f * i / kSr + 0.7f) + noise;
        }
        EXPECT_NEAR(toDb(lockInAmplitude(x.data(), x.size(), kSr, f)), toDb(0.3f), 0.25f) << f << " Hz";
    }
    std::vector<float> n(24000, 0.f);
    EXPECT_LT(lockInAmplitude(n.data(), n.size(), kSr, 1000.f), 1e-6f);
    EXPECT_EQ(lockInAmplitude(nullptr, 100, kSr, 1000.f), 0.f);
}

TEST(RoomProbe, PeakingResponseMatchesRequestedGainAtCenter) {
    EXPECT_NEAR(peakingMagDb(1000.f, -6.f, kBandQ, 1000.f, kSr), -6.f, 0.01f);
    EXPECT_NEAR(peakingMagDb(125.f, 3.f, kBandQ, 125.f, kSr), 3.f, 0.01f);
    EXPECT_NEAR(peakingMagDb(1000.f, -6.f, kBandQ, 30.f, kSr), 0.f, 0.3f);   // lejos del centro: ~0 dB
}

static void synthRoom(float* level, float* snr) {
    for (int i = 0; i < kProbePoints; ++i) {
        const float f = probeHz(i);
        const float rolloff = -10.f * std::log10(1.f + std::pow(60.f / f, 4.f));            // bocina: caída bajo ~60 Hz
        const float lo = std::log2(f / 120.f);
        const float boom = 5.f * std::exp(-lo * lo / (2.f * 0.35f * 0.35f));                // +5 dB "boom" a 120 Hz
        const float hi = std::log2(f / 2000.f);
        const float dip = -3.f * std::exp(-hi * hi / (2.f * 0.3f * 0.3f));                  // valle de presencia
        level[i] = -20.f + rolloff + boom + dip;
        snr[i] = 40.f;
    }
}
static double rmsDev(const float* level, const float* corr) {
    double ref = 0; int rn = 0;
    for (int i = 0; i < kProbePoints; ++i) { const float f = probeHz(i); if (f >= 250 && f <= 2000) { ref += level[i]; ++rn; } }
    ref /= rn;
    double s = 0; int n = 0;
    for (int i = 0; i < kProbePoints; ++i) {
        const float f = probeHz(i);
        if (f < 63.f || f > 4000.f) continue;
        const double d = level[i] - ref + (corr ? cascadeMagDb(corr, f, kSr) : 0.f);
        s += d * d; ++n;
    }
    return std::sqrt(s / n);
}

TEST(RoomProbe, CorrectionReducesToneImbalanceOfASyntheticRoom) {
    float level[kProbePoints], snr[kProbePoints], g[kBands];
    synthRoom(level, snr);
    ASSERT_TRUE(designCorrection(level, snr, kSr, g));
    const double before = rmsDev(level, nullptr), after = rmsDev(level, g);
    EXPECT_LT(after, 0.6 * before) << "desviación RMS antes " << before << " dB, después " << after << " dB";
    for (int b = 0; b < kBands; ++b) {
        EXPECT_GE(g[b], kMaxCutDb - 1e-3f); EXPECT_LE(g[b], kMaxBoostDb + 1e-3f);
    }
    EXPECT_EQ(g[0], 0.f); EXPECT_EQ(g[8], 0.f); EXPECT_EQ(g[9], 0.f);        // fuera de 50 Hz-6 kHz: intactas
    EXPECT_LT(g[2], -1.f) << "el boom de 125 Hz se recorta";
}

TEST(RoomProbe, FlatRoomGivesNoCorrectionAndUnreliablePointsAreIgnored) {
    float level[kProbePoints], snr[kProbePoints], g[kBands];
    for (int i = 0; i < kProbePoints; ++i) { level[i] = -25.f; snr[i] = 40.f; }
    ASSERT_TRUE(designCorrection(level, snr, kSr, g));
    for (int b = 0; b < kBands; ++b) EXPECT_EQ(g[b], 0.f);

    synthRoom(level, snr);
    for (int i = 0; i < kProbePoints; ++i) if (probeHz(i) < 200.f) snr[i] = 3.f;           // graves ahogados por ruido
    ASSERT_TRUE(designCorrection(level, snr, kSr, g));
    EXPECT_EQ(g[1], 0.f); EXPECT_EQ(g[2], 0.f) << "sin SNR no se corrige (no se inventa)";

    for (int i = 0; i < kProbePoints; ++i) snr[i] = 3.f;
    EXPECT_FALSE(designCorrection(level, snr, kSr, g));                                    // sin referencia fiable
    for (int b = 0; b < kBands; ++b) EXPECT_EQ(g[b], 0.f);
}

TEST(RoomProbe, NeverBoostsAboveLimitEvenForDeepNulls) {
    float level[kProbePoints], snr[kProbePoints], g[kBands];
    synthRoom(level, snr);
    for (int i = 0; i < kProbePoints; ++i) if (std::fabs(probeHz(i) - 500.f) < 120.f) level[i] -= 20.f;   // valle profundo a 500 Hz
    ASSERT_TRUE(designCorrection(level, snr, kSr, g));
    EXPECT_LE(g[4], kMaxBoostDb + 1e-3f) << "un valle de sala no se rellena con ganancia";
}

#include "spatial/RoomCorrectionEq.hpp"
using ivanna::dsp::RoomCorrectionEq;

TEST(RoomCorrectionEq, DisabledIsBitExactAndEnablingIsClickFree) {
    RoomCorrectionEq q; q.prepare(kSr);
    std::vector<float> L(4096), R(4096);
    for (size_t i = 0; i < L.size(); ++i) { L[i] = std::sin(0.02f * i); R[i] = std::cos(0.03f * i); }
    auto L0 = L, R0 = R;
    float zero[kBands] = {};
    q.setTarget(zero);
    for (size_t i = 0; i < L.size(); i += 256) q.process(&L[i], &R[i], 256);
    EXPECT_EQ(L, L0); EXPECT_EQ(R, R0);

    float g[kBands] = {}; g[5] = -6.f; q.setTarget(g);                      // activar -6 dB a 1 kHz
    std::vector<float> a(49152), b(49152);
    for (size_t i = 0; i < a.size(); ++i) a[i] = b[i] = 0.5f * std::sin(2 * kPi * 1000.f * i / kSr);
    auto a0 = a;
    for (size_t i = 0; i < a.size(); i += 256) q.process(&a[i], &b[i], 256);
    float maxStep = 0; for (size_t i = 1; i < a.size(); ++i) maxStep = std::max(maxStep, std::fabs((a[i] - a0[i]) - (a[i - 1] - a0[i - 1])));
    EXPECT_LT(maxStep, 0.05f) << "sin saltos al activar";
    EXPECT_NEAR(toDb(lockInAmplitude(&a[24000], 12000, kSr, 1000.f)), toDb(0.5f) - 6.f, 0.3f);
}

TEST(RoomCorrectionEq, EndToEndMeasuredWithRealTonesFlattensASimulatedRoom) {
    // "Sala" real en dominio temporal: cascada de peaking (boom +5 dB a 120 Hz, valle -3 dB a 2 kHz).
    auto roomRun = [](const std::vector<float>& in, RoomCorrectionEq* pre) {
        ivanna::spatial::AutoEqFilter room; room.init(kSr); room.setEnabled(true);
        room.setBand(0, 120.f, 5.f, 2.0f); room.setBand(1, 2000.f, -3.f, 1.5f);
        for (int b = 2; b < 10; ++b) room.setBand(b, 1000.f, 0.f, 1.f);
        std::vector<float> L = in, R = in;
        if (pre) for (size_t i = 0; i < L.size(); i += 256) pre->process(&L[i], &R[i], std::min<size_t>(256, L.size() - i));
        room.process(L.data(), R.data(), (int)L.size());
        return L;
    };
    auto measure = [&](RoomCorrectionEq* pre, float* level) {
        for (int i = 0; i < kProbePoints; ++i) {
            const float f = probeHz(i);
            std::vector<float> tone(36000);
            for (size_t k = 0; k < tone.size(); ++k) tone[k] = 0.25f * std::sin(2 * kPi * f * k / kSr);
            const auto y = roomRun(tone, pre);
            level[i] = toDb(lockInAmplitude(&y[12000], 24000, kSr, f));         // descarta el transitorio inicial
        }
    };
    float level[kProbePoints], snr[kProbePoints], g[kBands];
    measure(nullptr, level);
    for (int i = 0; i < kProbePoints; ++i) snr[i] = 40.f;
    ASSERT_TRUE(designCorrection(level, snr, kSr, g));
    const double before = rmsDev(level, nullptr);

    RoomCorrectionEq q; q.prepare(kSr); q.setTarget(g);
    std::vector<float> warm(49152, 0.f), warmR(49152, 0.f);
    for (size_t i = 0; i < warm.size(); i += 256) q.process(&warm[i], &warmR[i], 256);   // deja que el deslizamiento termine
    float after[kProbePoints];
    measure(&q, after);
    const double aft = rmsDev(after, nullptr);
    std::printf("[ROOM] desviacion RMS 63Hz-4kHz medida con tonos reales: %.2f dB -> %.2f dB\n", before, aft);
    EXPECT_LT(aft, 0.6 * before) << "medido con tonos reales: antes " << before << " dB, después " << aft << " dB";
}

// EQ del usuario en Ruta B: antes solo la media de las 10 ganancias llegaba al audio. Con la etapa real, una banda
// moldea SU zona y no mueve el resto.
TEST(RoomCorrectionEq, UserBandShapesItsOwnRegionOnly) {
    RoomCorrectionEq q; q.prepare(kSr);
    float g[10] = {}; g[5] = 6.0f;                           // +6 dB en 1 kHz
    auto gainAt = [&](float f) {
        std::vector<float> L(48000), R;
        for (size_t i = 0; i < L.size(); ++i) L[i] = 0.1f * std::sin(2.0 * 3.14159265358979 * f * i / kSr);
        R = L;
        for (int k = 0; k < 40; ++k) { q.setTarget(g); q.process(L.data() + k * 1024, R.data() + k * 1024, 1024); }
        const float a = ivanna::room::lockInAmplitude(L.data() + 24000, 16384, kSr, f);
        return ivanna::room::toDb(a / 0.1f);
    };
    EXPECT_NEAR(gainAt(1000.f), 6.0f, 0.6f);
    EXPECT_LT(std::fabs(gainAt(100.f)), 0.5f);
}


TEST(RoomCorrectionEq, ActiveCorrectionSanitizesAndKeepsStereoPeakBelowCeiling) {
    RoomCorrectionEq q;
    q.prepare(kSr);
    float gains[10];
    for (float& gain : gains) gain = 12.0f;
    q.setTarget(gains);

    std::vector<float> left(8192), right(8192);
    for (size_t i = 0; i < left.size(); ++i) {
        const float sample = 1.2f * std::sin(2.0f * kPi * 1000.0f * static_cast<float>(i) / kSr);
        left[i] = sample;
        right[i] = -sample;
    }
    for (size_t offset = 0; offset < left.size(); offset += 256) {
        q.process(left.data() + offset, right.data() + offset, 256);
    }
    for (size_t i = 0; i < left.size(); ++i) {
        EXPECT_TRUE(std::isfinite(left[i]));
        EXPECT_TRUE(std::isfinite(right[i]));
        EXPECT_LE(std::fabs(left[i]), 0.9801f);
        EXPECT_LE(std::fabs(right[i]), 0.9801f);
    }
}

// Fase 4 (cut-only): con setCutOnly(true), un realce de +6 dB se rechaza
// (~0 dB) pero un corte de -6 dB se aplica (~-6 dB). La corrección de sala
// solo recorta picos, nunca levanta valles.
TEST(RoomCorrectionEq, CutOnlyRefusesBoostsButKeepsCuts) {
    auto gainAt = [&](float targetDb, float f) {
        RoomCorrectionEq q; q.prepare(kSr); q.setCutOnly(true);
        float g[10] = {}; g[5] = targetDb;  // 1 kHz
        std::vector<float> L(48000), R;
        for (size_t i = 0; i < L.size(); ++i) L[i] = 0.1f * std::sin(2.0 * kPi * f * i / kSr);
        R = L;
        for (int k = 0; k < 40; ++k) { q.setTarget(g); q.process(L.data() + k * 1024, R.data() + k * 1024, 1024); }
        const float a = ivanna::room::lockInAmplitude(L.data() + 24000, 16384, kSr, f);
        return ivanna::room::toDb(a / 0.1f);
    };
    EXPECT_NEAR(gainAt(6.0f, 1000.f), 0.0f, 0.3f) << "cut-only: +6 dB debe rechazarse (~0 dB)";
    EXPECT_NEAR(gainAt(-6.0f, 1000.f), -6.0f, 0.6f) << "cut-only: -6 dB debe aplicarse";
}

// Fase 4 (Ley 3): el biquad en float64 mantiene la ganancia en régimen
// permanente a 31.5 Hz y la cola decae limpia (sin deriva por redondeo
// float32 en el estado IIR de baja frecuencia).
TEST(BiquadFloat64, LowBandSteadyStateAndCleanDecay) {
    ivanna::spatial::AutoEqFilter eq;
    eq.init(kSr);
    eq.setEnabled(true);
    eq.setBand(0, 31.5f, -6.0f, 1.41f);
    for (int b = 1; b < 10; ++b) eq.setBand(b, 1000.f, 0.f, 1.f);
    // Tono a 31.5 Hz, 1 s: ganancia en régimen permanente (muestras 36000-48000).
    std::vector<float> L(48000), R(48000);
    for (size_t i = 0; i < L.size(); ++i) L[i] = R[i] = 0.5f * std::sin(2.0 * kPi * 31.5f * i / kSr);
    eq.process(L.data(), R.data(), (int)L.size());
    const float a = ivanna::room::lockInAmplitude(L.data() + 36000, 12000, kSr, 31.5f);
    EXPECT_NEAR(ivanna::room::toDb(a / 0.5f), -6.0f, 0.3f) << "peaking -6 dB a 31.5 Hz en régimen permanente";
    // Silencio 1 s después: la cola debe decaer por debajo de 1e-4.
    std::vector<float> z(48000, 0.0f), zR(48000, 0.0f);
    eq.process(z.data(), zR.data(), (int)z.size());
    float tailMax = 0.0f;
    for (size_t i = 36000; i < z.size(); ++i) tailMax = std::max(tailMax, std::fabs(z[i]));
    EXPECT_LT(tailMax, 1e-4f) << "la cola de silencio debe decaer limpia";
}

// ── Bug #6 (513): puerta de la ráfaga ──────────────────────────────────────
// La puerta histórica era muda: el mismo "No se oyó la señal de prueba" para
// mic en silencio, música sonando o volumen bajo. RoomProbe::burstGate
// clasifica la causa con los valores medidos; estos tests fijan que la
// condición de "se oyó" es EXACTAMENTE la histórica (nada audible cambia)
// y que cada causa de fallo se distingue.

TEST(RoomProbeBurstGate, HeardMatchesHistoricGateExactly) {
    // Heard <=> nivel >= 1e-4 Y margen >= 12 dB, en toda la rejilla.
    // Ambos lados usan el mismo toDb(), así que la comparación es exacta.
    const float levels[] = {0.f, 1e-5f, 9.9e-5f, 1e-4f, 1.01e-4f, 1e-3f, 0.05f};
    const float noises[] = {0.f, 1e-6f, 1e-4f, 1e-3f, 0.01f, 0.02f, 0.05f};
    for (float mx : levels) {
        for (float nk : noises) {
            const bool historic = mx >= kBurstMinLevel && (toDb(mx) - toDb(nk)) >= kBurstMinMarginDb;
            EXPECT_EQ(burstGate(mx, nk) == BurstGate::kHeard, historic)
                << "maxLevel=" << mx << " noise1k=" << nk;
        }
    }
}

TEST(RoomProbeBurstGate, ClassifiesTheThreeFailureCauses) {
    EXPECT_EQ(burstGate(0.f, 0.f), BurstGate::kSilentMic);                    // mic mudo
    EXPECT_EQ(burstGate(1e-5f, 1e-6f), BurstGate::kSilentMic);                // bajo el piso absoluto
    EXPECT_EQ(burstGate(0.05f, 0.02f), BurstGate::kNoisyBackground);          // música: margen ~8 dB, ruido -34 dBFS
    EXPECT_EQ(burstGate(0.0004f, 0.0005f), BurstGate::kTooQuiet);             // ráfaga débil, ruido -66 dBFS
    EXPECT_EQ(burstGate(0.05f, 2.8e-6f), BurstGate::kHeard);                  // sala en silencio
    EXPECT_EQ(burstGate(0.05f, 0.05f * std::pow(10.f, -12.5f / 20.f)), BurstGate::kHeard);  // margen 12.5 dB
    EXPECT_EQ(burstGate(0.05f, 0.05f * std::pow(10.f, -11.5f / 20.f)), BurstGate::kNoisyBackground);  // margen 11.5 dB, ruido -37.5 dBFS
    EXPECT_EQ(burstGate(std::nanf(""), 0.f), BurstGate::kSilentMic);         // NaN -> mudo, nunca Heard
}

// Réplica exacta del escaneo de RoomMeasurement.analyze(): ventana de ruido
// 0.1-0.9 s, envolvente de 20 ms con paso de 10 ms por lock-in a 1 kHz.
static void scanBurstGate(const std::vector<float>& rec, float* maxLevel, float* noise1k) {
    const int win = static_cast<int>(0.02f * kSr), hop = static_cast<int>(0.01f * kSr);
    const std::vector<float> noiseWin(rec.begin() + static_cast<int>(0.1f * kSr),
                                      rec.begin() + static_cast<int>(0.9f * kSr));
    *noise1k = lockInAmplitude(noiseWin.data(), noiseWin.size(), kSr, 1000.f);
    *maxLevel = 0.f;
    for (int p = 0; p + win <= static_cast<int>(rec.size()) - static_cast<int>(0.3f * kSr); p += hop) {
        *maxLevel = std::max(*maxLevel, lockInAmplitude(rec.data() + p, win, kSr, 1000.f));
    }
}

static std::vector<float> synthRoomRecording(bool musicPlaying, bool silentMic) {
    // Secuencia real: 1.0 s silencio + 0.3 s ráfaga 1 kHz (amp 0.2) + 0.5 s gap
    // + tonos 27x(0.9 s + 0.1 s) + 2.0 s cola. La ráfaga llega al mic atenuada a 0.05.
    // Con música sonando, la música está durante TODA la grabación (como en vivo).
    const int total = static_cast<int>((1.0f + 0.3f + 0.5f + 27 * 1.0f + 2.0f) * kSr);
    std::vector<float> rec(total, 0.f);
    std::srand(ivanna::test::IvannaTestSeed32(6));
    auto noise = [] { return 0.0002f * (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX) - 0.5f) * 2.f; };
    auto music1k = [](int i) { return 0.02f * std::sin(2 * kPi * 1000.f * i / kSr + 1.3f); };
    for (int i = 0; i < total; ++i) {
        if (silentMic) { rec[i] = 0.f; continue; }
        const float t = i / kSr;
        float v = noise();
        if (musicPlaying) v += music1k(i);
        if (t >= 1.0f && t < 1.3f) v += 0.05f * std::sin(2 * kPi * 1000.f * i / kSr);
        rec[i] = v;
    }
    return rec;
}

TEST(RoomProbeBurstGate, EndToEndEmittedBurstIsDetected) {
    const auto rec = synthRoomRecording(false, false);
    float mx = 0.f, nk = 0.f;
    scanBurstGate(rec, &mx, &nk);
    std::printf("[ROOM] ráfaga emitida->detectada: maxLevel=%.4f (%.1f dBFS) ruido=%.2e (%.1f dBFS) margen=%.1f dB\n",
                mx, toDb(mx), nk, toDb(nk), toDb(mx) - toDb(nk));
    EXPECT_NEAR(mx, 0.05f, 0.005f) << "la ráfaga atenuada a 0.05 debe recuperarse por lock-in";
    EXPECT_GT(toDb(mx) - toDb(nk), 12.f);
    EXPECT_EQ(burstGate(mx, nk), BurstGate::kHeard);
}

TEST(RoomProbeBurstGate, EndToEndMusicFailsAsNoisyBackground) {
    // Escenario de Esse (decisión #5): la ráfaga se emitió y llegó al mic,
    // pero la música sonando contamina la ventana de "silencio" y la puerta
    // de 12 dB falla. El sistema debe decir FONDO RUIDOSO, no silencio mudo.
    const auto rec = synthRoomRecording(true, false);
    float mx = 0.f, nk = 0.f;
    scanBurstGate(rec, &mx, &nk);
    std::printf("[ROOM] con música: maxLevel=%.4f (%.1f dBFS) ruido=%.4f (%.1f dBFS) margen=%.1f dB\n",
                mx, toDb(mx), nk, toDb(nk), toDb(mx) - toDb(nk));
    EXPECT_GE(mx, 1e-4f) << "la ráfaga SÍ llegó al mic (pasa el piso absoluto)";
    EXPECT_LT(toDb(mx) - toDb(nk), 12.f) << "el margen contra la música no llega a 12 dB";
    EXPECT_EQ(burstGate(mx, nk), BurstGate::kNoisyBackground);
}

TEST(RoomProbeBurstGate, EndToEndSilentMicReportsSilentMic) {
    // Ruta de entrada equivocada (mic del audífono USB vacío con el DAC
    // conectado): grabación en silencio aunque la ráfaga sonó.
    const auto rec = synthRoomRecording(false, true);
    float mx = 0.f, nk = 0.f;
    scanBurstGate(rec, &mx, &nk);
    EXPECT_LT(mx, 1e-4f);
    EXPECT_EQ(burstGate(mx, nk), BurstGate::kSilentMic);
}
