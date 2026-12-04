// test_fused_split.cpp — SPLIT ESTRUCTURAL HPSS (v2.5.522, FORMATO .ivanna).
// Señales sintéticas: un transitorio debe ir mayormente a la vía
// transitoria y un tono sostenido a la vía tonal; con ganancias (1,1)
// la reconstrucción es la entrada retrasada 384 muestras; en bypass
// la salida es bit-idéntica a la entrada.
#include <gtest/gtest.h>

#include "../fused/fused_split.hpp"

#include <cmath>
#include <limits>
#include <vector>

#include "ivanna_test_seed.hpp"

// C10: semilla global — imprime `seed=…` al inicio del log.
namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }  // namespace

namespace {

using ivanna::fused::FusedSplit;
using ivanna::fused::SplitControls;

constexpr double kSr = 48000.0;
constexpr int kFrames = 48000;  // 1 s
constexpr int kLatency = FusedSplit::kLatencySamples;  // 384

double rmsRange(const std::vector<double>& x, int from, int to) {
    double p = 0.0;
    for (int i = from; i < to; ++i) p += x[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(i)];
    return std::sqrt(p / static_cast<double>(to - from));
}

double energyRange(const std::vector<double>& x, int from, int to) {
    double p = 0.0;
    for (int i = from; i < to; ++i) p += x[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(i)];
    return p;
}

std::vector<double> makeTone(double amp = 0.5, double hz = 1000.0) {
    std::vector<double> x(static_cast<std::size_t>(kFrames));
    for (int i = 0; i < kFrames; ++i) {
        x[static_cast<std::size_t>(i)] =
            amp * std::sin(2.0 * 3.14159265358979323846 * hz *
                           static_cast<double>(i) / kSr);
    }
    return x;
}

std::vector<double> makeClick(double amp = 1.0, int pos = 24000) {
    std::vector<double> x(static_cast<std::size_t>(kFrames), 0.0);
    x[static_cast<std::size_t>(pos)] = amp;
    return x;
}

void setupSplit(FusedSplit& s, float transientAmount, float tonalAmount) {
    s.prepare(kSr);
    SplitControls c;
    c.transientAmount = transientAmount;
    c.tonalAmount = tonalAmount;
    s.setControls(c);
}

}  // namespace

TEST(FusedSplit, BypassIsBitExact) {
    // Default (0.0, 1.0): la etapa no toca el buffer.
    std::vector<double> inL = makeTone();
    std::vector<double> inR = makeTone();
    std::vector<double> outL = inL, outR = inR;
    FusedSplit s;
    s.prepare(kSr);
    ASSERT_TRUE(s.isNeutral());
    s.process(outL.data(), outR.data(), kFrames);
    for (int i = 0; i < kFrames; ++i) {
        EXPECT_DOUBLE_EQ(outL[static_cast<std::size_t>(i)], inL[static_cast<std::size_t>(i)]);
        EXPECT_DOUBLE_EQ(outR[static_cast<std::size_t>(i)], inR[static_cast<std::size_t>(i)]);
        if (testing::Test::HasFailure()) break;
    }
}

TEST(FusedSplit, ToneGoesToTonalStream) {
    // Tono sostenido 1 kHz: ≥85% de su energía en la vía tonal.
    std::vector<double> in = makeTone();
    std::vector<double> tL(kFrames), tR(kFrames), hL(kFrames), hR(kFrames);
    FusedSplit s;
    setupSplit(s, 1.0f, 1.0f);
    std::vector<double> inL = in, inR = in;
    s.separate(inL.data(), inR.data(), tL.data(), tR.data(), hL.data(),
               hR.data(), kFrames);
    // Región estable (cebado + fundido fuera): a partir de 8192.
    const double eT = energyRange(tL, 8192, kFrames);
    const double eH = energyRange(hL, 8192, kFrames);
    const double total = eT + eH;
    ASSERT_GT(total, 0.0);
    const double tonalShare = eH / total;
    EXPECT_GE(tonalShare, 0.85) << "tonal=" << tonalShare
                                << " eT=" << eT << " eH=" << eH;
}

TEST(FusedSplit, ClickGoesToTransientStream) {
    // Click aislado: ≥85% de su energía en la vía transitoria.
    // (La energía se mide en todo el segundo: la STFT reparte el click
    // ±384 muestras alrededor de su posición, no en una ventana estrecha.)
    std::vector<double> in = makeClick();
    std::vector<double> tL(kFrames), tR(kFrames), hL(kFrames), hR(kFrames);
    FusedSplit s;
    setupSplit(s, 1.0f, 1.0f);
    std::vector<double> inL = in, inR = in;
    s.separate(inL.data(), inR.data(), tL.data(), tR.data(), hL.data(),
               hR.data(), kFrames);
    const double eT = energyRange(tL, 4096, kFrames);
    const double eH = energyRange(hL, 4096, kFrames);
    const double total = eT + eH;
    ASSERT_GT(total, 0.0);
    const double transShare = eT / total;
    EXPECT_GE(transShare, 0.85) << "trans=" << transShare
                                << " eT=" << eT << " eH=" << eH;
}

TEST(FusedSplit, StreamsReconstructInput) {
    // T + H = entrada retrasada 384 muestras (diseño §6: error ≤ −80 dB).
    std::vector<double> in = makeTone();
    std::vector<double> click = makeClick(0.8, 30000);
    for (int i = 0; i < kFrames; ++i)
        in[static_cast<std::size_t>(i)] += click[static_cast<std::size_t>(i)];
    std::vector<double> tL(kFrames), tR(kFrames), hL(kFrames), hR(kFrames);
    FusedSplit s;
    setupSplit(s, 1.0f, 1.0f);
    std::vector<double> inL = in, inR = in;
    s.separate(inL.data(), inR.data(), tL.data(), tR.data(), hL.data(),
               hR.data(), kFrames);
    double sigP = 0.0, resP = 0.0;
    for (int i = 8192; i < kFrames; ++i) {
        const std::size_t ii = static_cast<std::size_t>(i);
        const double recon = tL[ii] + hL[ii];
        const double delayed = in[static_cast<std::size_t>(i - kLatency)];
        sigP += delayed * delayed;
        const double d = recon - delayed;
        resP += d * d;
    }
    const double residDb = 10.0 * std::log10(resP / sigP + 1e-32);
    EXPECT_LE(residDb, -80.0) << "residDb=" << residDb;
}

TEST(FusedSplit, ProcessWithUnityGainsIsDelayedInput) {
    // Ganancias (1,1): las máscaras suman 1 → la STFT es un retardo
    // puro de 384 muestras (sin pre-eco: el camino es LTI).
    std::vector<double> in = makeClick(1.0, 10000);
    std::vector<double> outL = in, outR = in;
    FusedSplit s;
    setupSplit(s, 1.0f, 1.0f);
    s.process(outL.data(), outR.data(), kFrames);
    // Silencio antes de la llegada del impulso retrasado (cebado fuera).
    double maxBefore = 0.0;
    for (int i = 4096; i < 10000 + kLatency - 64; ++i)
        maxBefore = std::max(maxBefore, std::abs(outL[static_cast<std::size_t>(i)]));
    EXPECT_LT(maxBefore, 1e-6) << "maxBefore=" << maxBefore;
    // El pico cae en la posición retrasada (±2 muestras).
    int peakPos = -1;
    double peak = 0.0;
    for (int i = 0; i < kFrames; ++i) {
        const double a = std::abs(outL[static_cast<std::size_t>(i)]);
        if (a > peak) {
            peak = a;
            peakPos = i;
        }
    }
    EXPECT_NEAR(peakPos, 10000 + kLatency, 2)
        << "peak=" << peak << " peakPos=" << peakPos;
    EXPECT_GT(peak, 0.5) << "el impulso retrasado debe conservar amplitud";
}

TEST(FusedSplit, VoodooGainsAttenuateTransientNotTone) {
    // (0.46, 1.0) — voodoo_child.ivanna.json: el tono sostenido pasa
    // intacto y el click se atenúa a ~0.46 en amplitud (~0.21 en energía).
    std::vector<double> tone = makeTone();
    std::vector<double> outToneL = tone, outToneR = tone;
    FusedSplit s1;
    setupSplit(s1, 0.46f, 1.0f);
    s1.process(outToneL.data(), outToneR.data(), kFrames);
    const double toneRatio =
        rmsRange(outToneL, 8192, kFrames) / rmsRange(tone, 8192 - kLatency, kFrames - kLatency);
    EXPECT_NEAR(toneRatio, 1.0, 0.1) << "toneRatio=" << toneRatio;

    std::vector<double> click = makeClick();
    std::vector<double> outClickL = click, outClickR = click;
    FusedSplit s2;
    setupSplit(s2, 0.46f, 1.0f);
    s2.process(outClickL.data(), outClickR.data(), kFrames);
    const double eIn = energyRange(click, 4096, kFrames);
    const double eOut = energyRange(outClickL, 4096, kFrames);
    const double energyRatio = eOut / eIn;
    EXPECT_NEAR(energyRatio, 0.46 * 0.46, 0.06)
        << "energyRatio=" << energyRatio << " (esperado ~0.21)";
}

TEST(FusedSplit, NonFiniteInputIsFiniteOutput) {
    // Fail-closed: un NaN a la entrada no contamina la salida.
    std::vector<double> in = makeTone();
    in[20000] = std::numeric_limits<double>::quiet_NaN();
    in[20001] = std::numeric_limits<double>::infinity();
    std::vector<double> outL = in, outR = in;
    FusedSplit s;
    setupSplit(s, 0.5f, 1.0f);
    s.process(outL.data(), outR.data(), kFrames);
    for (int i = 0; i < kFrames; ++i) {
        EXPECT_TRUE(std::isfinite(outL[static_cast<std::size_t>(i)]));
        EXPECT_TRUE(std::isfinite(outR[static_cast<std::size_t>(i)]));
        if (testing::Test::HasFailure()) break;
    }
}

TEST(FusedSplit, DefaultsAreBypass) {
    // El default del struct es (0.0, 1.0) = bypass, y el wet nace en 0.
    FusedSplit s;
    s.prepare(kSr);
    EXPECT_TRUE(s.isNeutral());
    EXPECT_DOUBLE_EQ(s.wet(), 0.0);
    EXPECT_EQ(s.latencySamples(), 384);
    const SplitControls c = s.controls();
    EXPECT_FLOAT_EQ(c.transientAmount, 0.0f);
    EXPECT_FLOAT_EQ(c.tonalAmount, 1.0f);
}
