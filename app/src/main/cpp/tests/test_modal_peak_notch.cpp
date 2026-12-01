// test_modal_peak_notch.cpp — Notch modal estrecho P1 (171.5 Hz) + cableado
// de controles (Frente B 517, FISICA-NUEVA-MATEMATICA.md §1/§15).
//   1. Ganancia 0 → bypass bit-exacto (float y double).
//   2. Con −3 dB a 171.5 Hz (Q ≈ 26.4): tono a 171.5 Hz atenuado ~3 dB en
//      régimen permanente; tonos vecinos 147/196 Hz atenuados < 0.5 dB
//      (el notch es estrecho: no toca a los vecinos del criterio P1).
//   3. La frecuencia sigue a la temperatura (174.5 Hz a 30 °C).
//   4. Cut-only: ganancia +6 dB se clampa a 0 (inactivo); frecuencia o Q
//      inválidas → inactivo (fail-closed).
//   5. Controles ListenerRoomControls: prominencia 0 = neutro; clamp de
//      prominencia [0, 12] y temperatura [−10, 45].
// Las amplitudes se miden en régimen permanente: tras el slew (0.25 dB
// por bloque) y el asentamiento del biquad (Q/f0 ≈ 0.15 s), se mide la
// RMS del último tramo y se compara con la RMS de la entrada.
#include <cmath>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "fused/fused_controls.hpp"
#include "fused/living_room/living_room.hpp"
#include "spatial/ModalPeakNotch.hpp"

namespace {

using namespace ivanna::fused::living_room;

constexpr double kSr = 48000.0;
constexpr double kPi = 3.14159265358979323846;

std::vector<double> makeTone(double freqHz, double amp, int n,
                             double sr = kSr) {
    std::vector<double> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t>(i)] =
            amp * std::sin(2.0 * kPi * freqHz * i / sr);
    return x;
}

double rmsTail(const std::vector<double>& v, int tail) {
    const int n = static_cast<int>(v.size());
    double s = 0.0;
    for (int i = n - tail; i < n; ++i) s += v[static_cast<size_t>(i)] * v[static_cast<size_t>(i)];
    return std::sqrt(s / tail);
}

// Procesa el tono por el notch y devuelve la atenuación (dB) en régimen
// permanente: 1 s de asentamiento + medida en los últimos 0.2 s.
double attenuationDb(double toneHz, double gainDb, double notchHz,
                     double q) {
    ivanna::dsp::ModalPeakNotch notch;
    notch.prepare(kSr);
    notch.setTarget(notchHz, q, gainDb);
    auto L = makeTone(toneHz, 0.5, 48000);
    auto R = makeTone(toneHz, 0.5, 48000);
    const int block = 128;
    for (int off = 0; off + block <= 48000; off += block)
        notch.process(L.data() + off, R.data() + off, block);
    const double inRms = rmsTail(makeTone(toneHz, 0.5, 48000), 9600);
    const double outRms = rmsTail(L, 9600);
    return 20.0 * std::log10(outRms / inRms);
}

}  // namespace

TEST(ModalPeakNotch, BypassIsBitExact) {
    ivanna::dsp::ModalPeakNotch notch;
    notch.prepare(kSr);
    // Sin setTarget: ganancia 0 → bypass.
    auto L = makeTone(171.5, 0.5, 4096);
    auto R = makeTone(440.0, 0.5, 4096);
    const auto inL = L, inR = R;
    notch.process(L.data(), R.data(), 4096);
    EXPECT_FALSE(notch.isActive());
    EXPECT_EQ(L, inL);
    EXPECT_EQ(R, inR);
    // Con setTarget en 0 dB: también bypass.
    notch.setTarget(171.5, 26.4, 0.0);
    notch.process(L.data(), R.data(), 4096);
    EXPECT_FALSE(notch.isActive());
    EXPECT_EQ(L, inL);
    EXPECT_EQ(R, inR);
    // Envoltorio float: también bit-exacto en bypass.
    std::vector<float> fL(1024, 0.25f), fR(1024, -0.25f);
    const auto fInL = fL, fInR = fR;
    notch.process(fL.data(), fR.data(), 1024);
    EXPECT_EQ(fL, fInL);
    EXPECT_EQ(fR, fInR);
}

TEST(ModalPeakNotch, NotchAt171HzAndNarrow) {
    // Espec. verificada: prominencia 3 dB medida → −3 dB a 171.5 Hz.
    RoomGeometry room;  // 7.0 x 4.0 x 2.5 (nominal): doble coincidencia
    ModalNotchSpec spec = modalNotchSpec(room, 3.0, 20.0);
    ASSERT_TRUE(spec.valid);
    EXPECT_NEAR(spec.freqHz, 171.5, 1e-9);
    EXPECT_NEAR(spec.q, 171.5 / 6.5, 0.05);
    EXPECT_NEAR(spec.gainDb, -3.0, 1e-9);
    // El tono en el pico se atenúa ~3 dB...
    EXPECT_NEAR(attenuationDb(171.5, spec.gainDb, spec.freqHz, spec.q),
                -3.0, 0.3);
    // ...y los vecinos del criterio P1 casi nada (< 0.5 dB).
    EXPECT_GT(attenuationDb(147.0, spec.gainDb, spec.freqHz, spec.q), -0.5);
    EXPECT_GT(attenuationDb(196.0, spec.gainDb, spec.freqHz, spec.q), -0.5);
    // A 1 kHz el notch no existe (< 0.01 dB).
    EXPECT_GT(attenuationDb(1000.0, spec.gainDb, spec.freqHz, spec.q), -0.01);
}

TEST(ModalPeakNotch, FrequencyFollowsTemperature) {
    RoomGeometry room;
    ModalNotchSpec spec30 = modalNotchSpec(room, 3.0, 30.0);
    ASSERT_TRUE(spec30.valid);
    EXPECT_NEAR(spec30.freqHz, 174.5, 0.2);
    // A 30 °C el notch está en 174.5 Hz: ahí atenúa ~3 dB...
    EXPECT_NEAR(attenuationDb(174.5, spec30.gainDb, spec30.freqHz, spec30.q),
                -3.0, 0.3);
    // ...y en el viejo 171.5 Hz ya atenúa claramente menos de 3 dB.
    EXPECT_GT(attenuationDb(171.5, spec30.gainDb, spec30.freqHz, spec30.q),
              -2.0);
}

TEST(ModalPeakNotch, CutOnlyAndFailClosed) {
    ivanna::dsp::ModalPeakNotch notch;
    notch.prepare(kSr);
    // Realce pedido: se clampa a 0 → inactivo, nunca realza un modo.
    notch.setTarget(171.5, 26.4, 6.0);
    EXPECT_DOUBLE_EQ(notch.targetGainDb(), 0.0);
    auto L = makeTone(171.5, 0.5, 4096);
    auto R = makeTone(171.5, 0.5, 4096);
    const auto inL = L;
    notch.process(L.data(), R.data(), 4096);
    EXPECT_FALSE(notch.isActive());
    EXPECT_EQ(L, inL);
    // Frecuencia / Q inválidas → inactivo.
    notch.setTarget(0.0, 26.4, -3.0);
    notch.process(L.data(), R.data(), 4096);
    EXPECT_FALSE(notch.isActive());
    notch.setTarget(171.5, 0.0, -3.0);
    notch.process(L.data(), R.data(), 4096);
    EXPECT_FALSE(notch.isActive());
    // NaN → inactivo.
    notch.setTarget(std::nan(""), 26.4, -3.0);
    notch.process(L.data(), R.data(), 4096);
    EXPECT_FALSE(notch.isActive());
    // Corte profundo: se clampa a −12 dB.
    notch.setTarget(171.5, 26.4, -30.0);
    EXPECT_DOUBLE_EQ(notch.targetGainDb(), -12.0);
}

TEST(ModalPeakNotch, ListenerRoomControlsPlumbing) {
    using namespace ivanna::fused;
    ListenerRoomControls c;
    c.roomWet = 0.0f;  // el default 0.22 es el valor vivo, no neutro
    // Sin prominencia → neutro (el notch no existe).
    EXPECT_TRUE(c.isNeutral());
    EXPECT_DOUBLE_EQ(c.modalPeakProminenceDb, 0.0f);
    EXPECT_DOUBLE_EQ(c.modalPeakTempC, 20.0f);
    // Con prominencia medida: ya no es neutro.
    c.modalPeakProminenceDb = 3.0f;
    EXPECT_FALSE(c.isNeutral());
    // Clamp: prominencia [0, 12], temperatura [−10, 45].
    c.modalPeakProminenceDb = 99.0f;
    c.modalPeakTempC = 99.0f;
    c.clamp();
    EXPECT_FLOAT_EQ(c.modalPeakProminenceDb, 12.0f);
    EXPECT_FLOAT_EQ(c.modalPeakTempC, 45.0f);
    c.modalPeakProminenceDb = -5.0f;
    c.modalPeakTempC = -99.0f;
    c.clamp();
    EXPECT_FLOAT_EQ(c.modalPeakProminenceDb, 0.0f);
    EXPECT_FLOAT_EQ(c.modalPeakTempC, -10.0f);
    // FusedControls::setNeutral() apaga el notch.
    FusedControls all;
    all.setNeutral();
    EXPECT_TRUE(all.listenerRoom.isNeutral());
    EXPECT_FLOAT_EQ(all.listenerRoom.modalPeakProminenceDb, 0.0f);
}
