// test_hcr_reserve.cpp — PHA-6 V2 Reserva Física del Transductor (LBPRF §2
// + §8, PASO 6 §17) + tests de aceptación T021/T022 (§12).
//
// T021 TransducerReserve: ninguna condición permite superar los límites del
//   perfil. Barrido de niveles/temperaturas/frecuencias/márgenes: la salida
//   permitida (clampSample / allowGain / clampGain) nunca excede
//   U_max/P_max/X_max/D_max, la ganancia permitida nunca supera 1 (el
//   controlador NO compensa un límite físico aumentando la excursión) y la
//   temperatura sigue la dinámica térmica del spec sin divergir.
// T022 NoMeasuredKernel: sin kernel medido la corrección no lineal permanece
//   identidad (K_n = identidad bit-exacta) en todo nivel y temperatura.
//
// Estilo: gtest, como el resto de test_*.cpp del árbol. El registro en
// CMakeLists es del frente 12; este archivo compila standalone en host con
// el gtest vendoreado (tests/third_party/googletest).

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "../portal/hcr/TransducerReserveModel.hpp"

using namespace portal::hcr;

namespace {

constexpr float kEps = 1.0e-4f;       // tolerancia absoluta en dB / lineal
constexpr float kDbTol = 5.0e-2f;     // tolerancia en dB para headroom
constexpr float kUmax0 = 1.0f;        // 10^(0/20): maxPeakDbfs default 0
constexpr float kPmax0 = 0.25118864f;  // 10^(-6/10): maxRmsDbfs default -6
constexpr float kXmax = 1.0f;         // excursionProxyMax default
constexpr float kDmax = 0.01f;        // thdMax default
constexpr float kTmax = 85.0f;        // thermalMaxC default
constexpr float kTamb = 25.0f;        // ambiente default

// Distorsión proxy del modelo para una excursión permitida r (≤ 1):
// D = D_max · r². Se usa para verificar que la salida permitida respeta D_max.
float distortionOf(float excursionRatio) {
    return kDmax * excursionRatio * excursionRatio;
}

}  // namespace

// ── T021: barrido de niveles — la salida permitida nunca excede límites ────
TEST(HcrReserveT021, SweepLevelsNeverExceedsProfileLimits) {
    const float freqs[] = {40.0f, 68.5f, 1000.0f, 10000.0f};
    const float margins[] = {0.0f, 70.0f, 100.0f};
    int cases = 0;
    for (float margin : margins) {
        for (float freq : freqs) {
            for (float peak = 0.0f; peak <= 2.0001f; peak += 0.05f) {
                const float rms = peak * 0.70710678f;
                TransducerReserveModel m(SpeakerLimit{});
                m.setReserveMargin(margin);
                m.update(peak, rms, 0.01f);
                const float uMax = m.allowedPeak(freq);
                const float pMax = m.allowedPower();
                const float xMax = m.allowedExcursion(freq);
                // Límites permitidos nunca por encima del perfil.
                EXPECT_LE(uMax, kUmax0 + kEps);
                EXPECT_LE(pMax, kPmax0 + kEps);
                EXPECT_LE(xMax, kXmax + kEps);
                EXPECT_LE(m.allowedThd(), kDmax + kEps);
                EXPECT_GE(uMax, 0.0f);
                EXPECT_GE(pMax, 0.0f);
                // Ganancia permitida: nunca boost, nunca negativa.
                const float g = m.allowGain();
                EXPECT_GE(g, 0.0f);
                EXPECT_LE(g, 1.0f);
                EXPECT_EQ(m.clampGain(2.0f), g);       // boost pedido → denegado
                EXPECT_EQ(m.clampGain(1.0f), g);       // unidad → como mucho g
                EXPECT_LE(m.clampGain(0.5f), 0.5f + kEps);
                // clampSample: |salida| ≤ U_max(ω,T) en todo el barrido.
                for (float x : {-2.0f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 2.0f}) {
                    const float y = m.clampSample(x, freq);
                    EXPECT_LE(std::fabs(y), uMax + kEps);
                    EXPECT_TRUE(std::isfinite(y));
                }
                // Salida con ganancia permitida: pico, potencia, excursión
                // y distorsión dentro de los límites del perfil.
                const float peakOut = g * peak;
                const float powerOut = (g * rms) * (g * rms);
                const float excOut = peakOut / kUmax0;
                EXPECT_LE(peakOut, uMax + kEps);
                EXPECT_LE(powerOut, pMax + 1.0e-6f);
                EXPECT_LE(excOut, xMax + kEps);
                EXPECT_LE(distortionOf(excOut / kXmax), kDmax + kEps);
                ++cases;
            }
        }
    }
    EXPECT_GT(cases, 400);  // 3 márgenes × 4 freqs × 41 niveles = 492
}

// T021: en frío y a nivel moderado la ganancia es 1 y el headroom es exacto.
TEST(HcrReserveT021, ModerateLevelHeadroomIsExact) {
    TransducerReserveModel m(SpeakerLimit{});
    // Pico 0.5, RMS 0.5/√2 ⇒ P = 0.125; P_max = 0.2512 ⇒ headP = 3.03 dB
    // (es el límite que manda: headU = headX = 6.02 dB, headD = 12.04 dB).
    m.update(0.5f, 0.5f * 0.70710678f, 0.01f);
    EXPECT_NEAR(m.headroomDb(), 10.0f * std::log10(kPmax0 / 0.125f), kDbTol);
    EXPECT_NEAR(m.reserveDb(), m.headroomDb() * 0.30f, kDbTol);  // margen 70 %
    EXPECT_FLOAT_EQ(m.allowGain(), 1.0f);
    EXPECT_FALSE(m.overLimit());
    EXPECT_NEAR(m.temperatureC(), kTamb, 0.05f);  // dt 10 ms ≪ τ_th: casi nada
    EXPECT_EQ(m.thermalTier(), 0u);
    // Silencio: headroom en cap (+120 dB), reserva 36 dB con margen 70 %.
    TransducerReserveModel quiet(SpeakerLimit{});
    quiet.update(0.0f, 0.0f, 0.01f);
    EXPECT_FLOAT_EQ(quiet.headroomDb(), 120.0f);
    EXPECT_FLOAT_EQ(quiet.reserveDb(), 36.0f);
    EXPECT_FLOAT_EQ(quiet.allowGain(), 1.0f);
}

// T021: dinámica térmica verbatim del spec + derating fail-closed.
TEST(HcrReserveT021, ThermalDynamicsAndDerating) {
    TransducerReserveModel m(SpeakerLimit{});
    EXPECT_FLOAT_EQ(m.temperatureC(), kTamb);
    // Un paso exacto: P = P_max ⇒ T_ss = 85 °C; dt = 1 s, τ_th = 10 s.
    // T1 = 25 + 0.1·(85 − 25) = 31.
    m.update(0.0f, std::sqrt(kPmax0), 1.0f);
    EXPECT_NEAR(m.temperatureC(), 31.0f, kEps);
    // dt = 0 y dt negativo no avanzan la temperatura.
    const float tBefore = m.temperatureC();
    m.update(0.0f, std::sqrt(kPmax0), 0.0f);
    m.update(0.0f, std::sqrt(kPmax0), -1.0f);
    EXPECT_FLOAT_EQ(m.temperatureC(), tBefore);

    // Sobrecarga sostenida: T sube monótonamente hacia T_ss, los límites
    // permitidos solo bajan y la ganancia se cierra (fail-closed).
    TransducerReserveModel hot(SpeakerLimit{});
    float prevT = hot.temperatureC();
    float prevU = hot.allowedPeak();
    float prevP = hot.allowedPower();
    uint32_t maxTier = 0;
    for (int i = 0; i < 2000; ++i) {  // 200 s a P = 4·P_max (rms = 1.0)
        hot.update(1.0f, 1.0f, 0.1f);
        EXPECT_GE(hot.temperatureC(), prevT - kEps);  // monótona no decreciente
        EXPECT_LE(hot.allowedPeak(), prevU + kEps);   // límites no suben
        EXPECT_LE(hot.allowedPower(), prevP + kEps);
        EXPECT_LE(hot.allowedPeak(), kUmax0 + kEps);
        EXPECT_LE(hot.allowedPower(), kPmax0 + kEps);
        EXPECT_TRUE(std::isfinite(hot.temperatureC()));
        EXPECT_TRUE(std::isfinite(hot.allowedPeak()));
        EXPECT_TRUE(std::isfinite(hot.allowGain()));
        prevT = hot.temperatureC();
        prevU = hot.allowedPeak();
        prevP = hot.allowedPower();
        maxTier = std::max(maxTier, hot.thermalTier());
    }
    // T_ss(1.0) = 25 + 60·(1/0.2512) ≈ 263.8 °C; 200 s ≈ 20τ ⇒ casi T_ss,
    // muy por encima de T_max: el modelo cierra la ganancia casi a cero.
    EXPECT_GT(hot.temperatureC(), kTmax);
    EXPECT_EQ(maxTier, 2u);
    EXPECT_LT(hot.allowGain(), 0.01f);
    EXPECT_LT(hot.allowedPeak(), 0.01f);
    EXPECT_TRUE(hot.overLimit());
    // Tras reset vuelve a ambiente, tier 0, ganancia 1.
    hot.reset();
    EXPECT_FLOAT_EQ(hot.temperatureC(), kTamb);
    EXPECT_EQ(hot.thermalTier(), 0u);
    EXPECT_FLOAT_EQ(hot.allowGain(), 1.0f);
    EXPECT_FALSE(hot.overLimit());

    // Convergencia a T_ss con P = P_max: tras 100 s (≈10τ) T ≈ 85 °C.
    TransducerReserveModel warm(SpeakerLimit{});
    for (int i = 0; i < 1000; ++i) warm.update(0.0f, std::sqrt(kPmax0), 0.1f);
    EXPECT_NEAR(warm.temperatureC(), kTmax, 0.5f);
    EXPECT_EQ(warm.thermalTier(), 2u);
}

// T021: perfil estrecho — los límites del perfil mandan, no los defaults.
TEST(HcrReserveT021, TightProfileLimitsBind) {
    SpeakerLimit tight{};
    tight.maxPeakDbfs = -6.0f;    // U_max = 0.5012
    tight.maxRmsDbfs = -12.0f;    // P_max = 0.0631
    tight.excursionProxyMax = 0.5f;
    tight.thermalMaxC = 60.0f;
    tight.thdMax = 0.005f;
    TransducerReserveModel m(tight);
    EXPECT_NEAR(m.allowedPeak(), 0.50118723f, kEps);
    EXPECT_NEAR(m.allowedPower(), 0.06309573f, kEps);
    EXPECT_FLOAT_EQ(m.allowedExcursion(), 0.5f);
    EXPECT_FLOAT_EQ(m.allowedThd(), 0.005f);
    for (float peak = 0.0f; peak <= 2.0f; peak += 0.1f) {
        m.update(peak, peak * 0.70710678f, 0.01f);
        EXPECT_LE(std::fabs(m.clampSample(peak)), 0.50118723f + kEps);
        EXPECT_LE(std::fabs(m.clampSample(-peak)), 0.50118723f + kEps);
        EXPECT_LE(m.allowGain() * peak, 0.50118723f + kEps);
        EXPECT_LE(m.allowGain(), 1.0f);
        // La distorsión del drive CRUDO puede superar D_max (es el detector
        // de sobrecarga); la que debe respetar D_max es la salida PERMITIDA.
        const float rPermitted = (m.allowGain() * peak / 0.50118723f) / 0.5f;
        EXPECT_LE(0.005f * rPermitted * rPermitted, 0.005f + kEps);
        if (peak >= 1.0f) EXPECT_TRUE(m.overLimit());
    }
}

// T021: entradas extremas / no finitas no rompen el modelo (fail-closed).
TEST(HcrReserveT021, ExtremeInputsFailClosed) {
    TransducerReserveModel m(SpeakerLimit{});
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    m.update(inf, inf, 1.0f);
    m.update(nan, nan, nan);
    m.update(1.0e6f, 1.0e6f, 1.0e6f);
    m.update(-5.0f, -5.0f, -5.0f);
    const HcrReserveState s = m.state();
    EXPECT_TRUE(std::isfinite(s.temperatureC));
    EXPECT_TRUE(std::isfinite(s.excursionProxy));
    EXPECT_TRUE(std::isfinite(s.powerLinear));
    EXPECT_TRUE(std::isfinite(s.distortion));
    EXPECT_TRUE(std::isfinite(s.headroomDb));
    EXPECT_TRUE(std::isfinite(s.reserveDb));
    EXPECT_GE(m.allowGain(), 0.0f);
    EXPECT_LE(m.allowGain(), 1.0f);
    EXPECT_LE(std::fabs(m.clampSample(1.0e6f)), kUmax0 + kEps);
    EXPECT_LE(std::fabs(m.clampSample(inf)), kUmax0 + kEps);
    EXPECT_FLOAT_EQ(m.clampSample(nan), 0.0f);
    EXPECT_FLOAT_EQ(m.clampGain(nan), 0.0f);
    EXPECT_FLOAT_EQ(m.clampGain(-1.0f), 0.0f);
    EXPECT_FLOAT_EQ(m.clampGain(inf), m.allowGain());
}

// T021: setLimits sanea perfiles imposibles (nunca sube un límite).
TEST(HcrReserveT021, SetLimitsSanitizesImpossibleProfiles) {
    SpeakerLimit bad{};
    bad.maxPeakDbfs = 6.0f;    // > 0 dBFS ⇒ recortado a 0
    bad.maxRmsDbfs = 3.0f;     // > pico ⇒ recortado al pico
    bad.excursionProxyMax = 0.0f;  // imposible ⇒ 1.0
    bad.thermalMaxC = std::numeric_limits<float>::quiet_NaN();  // ⇒ 85
    bad.thdMax = -1.0f;        // ⇒ 0.01
    TransducerReserveModel m(bad);
    EXPECT_FLOAT_EQ(m.limits().maxPeakDbfs, 0.0f);
    EXPECT_FLOAT_EQ(m.limits().maxRmsDbfs, 0.0f);
    EXPECT_FLOAT_EQ(m.limits().excursionProxyMax, 1.0f);
    EXPECT_FLOAT_EQ(m.limits().thermalMaxC, 85.0f);
    EXPECT_FLOAT_EQ(m.limits().thdMax, 0.01f);
    EXPECT_LE(m.allowedPeak(), kUmax0 + kEps);
}

// ── T022: sin kernel medido, K_n = identidad bit-exacta ─────────────────────
TEST(HcrReserveT022, NoMeasuredKernelStaysIdentity) {
    TransducerReserveModel m(SpeakerLimit{});
    EXPECT_FALSE(m.hasMeasuredKernel());
    const std::vector<float> values = {
        0.0f, -0.0f, 1.0f, -1.0f, 0.5f, -0.5f, 2.0f, -2.0f,
        1.0e-30f, -1.0e-30f, 12345.678f, -12345.678f, 0.70710678f,
        std::numeric_limits<float>::min(), std::numeric_limits<float>::max(),
        std::numeric_limits<float>::denorm_min(),
    };
    int checked = 0;
    for (float v : values) {
        const float k = m.applyNonlinearCorrection(v);
        EXPECT_EQ(std::bit_cast<uint32_t>(k), std::bit_cast<uint32_t>(v))
            << "K_n ≠ identidad bit-exacta para v = " << v;
        ++checked;
    }
    // Identidad en todo nivel y temperatura: tras sobrecarga térmica y con
    // el perfil Genezi conservador, K_n sigue siendo identidad.
    TransducerReserveModel hot(SpeakerLimit{});
    for (int i = 0; i < 500; ++i) hot.update(1.0f, 1.0f, 0.1f);
    EXPECT_GT(hot.temperatureC(), kTmax);
    EXPECT_FALSE(hot.hasMeasuredKernel());
    for (float v : values) {
        EXPECT_EQ(std::bit_cast<uint32_t>(hot.applyNonlinearCorrection(v)),
                  std::bit_cast<uint32_t>(v));
        ++checked;
    }
    TransducerReserveModel genezi(geneziConservativeLimit());
    EXPECT_FALSE(genezi.hasMeasuredKernel());
    for (float v : values) {
        EXPECT_EQ(std::bit_cast<uint32_t>(genezi.applyNonlinearCorrection(v)),
                  std::bit_cast<uint32_t>(v));
        ++checked;
    }
    EXPECT_EQ(checked, 3 * static_cast<int>(values.size()));
}

// T022 + §14: el perfil Genezi es conservador y no certifica valores medidos.
TEST(HcrReserveT022, GeneziProfileIsConservativeDefaults) {
    const SpeakerLimit g = geneziConservativeLimit();
    EXPECT_FLOAT_EQ(g.maxPeakDbfs, 0.0f);
    EXPECT_FLOAT_EQ(g.maxRmsDbfs, -6.0f);
    EXPECT_FLOAT_EQ(g.excursionProxyMax, 1.0f);
    EXPECT_FLOAT_EQ(g.thermalMaxC, 85.0f);
    EXPECT_FLOAT_EQ(g.thdMax, 0.01f);
    // 68.5 Hz es candidato de modelo, no medición HCR ni límite operativo:
    // el modelo lo expone como referencia y NO lo usa como límite.
    EXPECT_FLOAT_EQ(kGeneziPortTuningHzCandidate, 68.5f);
    TransducerReserveModel m(g);
    EXPECT_FLOAT_EQ(m.allowedPeak(68.5f), m.allowedPeak(1000.0f));
    EXPECT_FLOAT_EQ(m.allowedExcursion(68.5f), m.allowedExcursion(1000.0f));
    EXPECT_FLOAT_EQ(m.confidence(), kHcrReserveDefaultConfidence);
}

// T021/T022: confianza del modelo sin medir es 0.5 (no se finge certeza).
TEST(HcrReserve, ConfidenceIsLimitedWithoutMeasurement) {
    TransducerReserveModel m(SpeakerLimit{});
    EXPECT_FLOAT_EQ(m.confidence(), 0.5f);
    EXPECT_FLOAT_EQ(m.state().confidence, 0.5f);
    EXPECT_FLOAT_EQ(m.reserveMarginPercent(), 70.0f);  // control 30, default
    m.setReserveMargin(0.0f);
    EXPECT_FLOAT_EQ(m.reserveMarginPercent(), 0.0f);
    m.setReserveMargin(150.0f);  // fuera de rango ⇒ recorte a 100
    EXPECT_FLOAT_EQ(m.reserveMarginPercent(), 100.0f);
    m.setReserveMargin(std::numeric_limits<float>::quiet_NaN());
    EXPECT_FLOAT_EQ(m.reserveMarginPercent(), 0.0f);  // NaN ⇒ piso 0
}
