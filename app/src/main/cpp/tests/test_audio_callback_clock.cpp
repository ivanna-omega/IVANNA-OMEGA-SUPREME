#include <gtest/gtest.h>
#include <cmath>
#include "include/audio_callback_clock.hpp"

using ivanna::audio::CallbackClockMonitor;

TEST(CallbackClockMonitor, MeasuresNominalCallbackCadence) {
    CallbackClockMonitor monitor;
    constexpr uint64_t startNs = 1000000000ull;
    constexpr uint64_t stepNs = 10000000ull;
    for (uint64_t i = 0; i <= 10; ++i) {
        const auto state = monitor.observe(startNs + i * stepNs, 480, 48000);
        if (i < 10) EXPECT_FALSE(state.valid);
        else {
            ASSERT_TRUE(state.valid);
            EXPECT_NEAR(state.observedSampleRateHz, 48000.0, 1e-6);
            EXPECT_NEAR(state.driftPpm, 0.0, 1e-3);
        }
    }
}

TEST(CallbackClockMonitor, DetectsCallbackCadenceDriftWithoutChangingAudio) {
    CallbackClockMonitor monitor;
    constexpr uint64_t startNs = 2000000000ull;
    constexpr uint64_t stepNs = 10000100ull; // ~10 ppm slower than nominal cadence
    ivanna::audio::CallbackClockStatus state;
    for (uint64_t i = 0; i <= 10; ++i) {
        state = monitor.observe(startNs + i * stepNs, 480, 48000);
    }
    ASSERT_TRUE(state.valid);
    EXPECT_LT(state.driftPpm, 0.0);
    EXPECT_GT(state.driftPpm, -100.0);
}

TEST(CallbackClockMonitor, RejectsInvalidAndNonMonotonicObservations) {
    CallbackClockMonitor monitor;
    EXPECT_FALSE(monitor.observe(0, 480, 48000).valid);
    EXPECT_FALSE(monitor.observe(1000, 480, 48000).valid);
    EXPECT_FALSE(monitor.observe(900, 480, 48000).valid);
    EXPECT_FALSE(monitor.observe(2000, 480, 48000).valid);
}

// 513-BUG5 (Esse, en vivo: deriva callback -6602.0 ppm con música sonando).
// Antes el monitor era un promedio acumulativo desde el primer bloque: una
// sola pausa de 2 s en 300 s de sesión daba -6667 ppm y 60 s más de música
// perfecta no la devolvían de -5556 ppm. Con la ventana viva de 2 s la
// deriva se recupera en <= 100 ms tras la pausa. Si este test falla con el
// monitor viejo, es la reproducción exacta del bug.
TEST(CallbackClockMonitor, LongPauseDoesNotPoisonDriftForever) {
    CallbackClockMonitor monitor;
    constexpr uint64_t startNs = 1000000000ull;
    constexpr uint64_t stepNs = 10000000ull;  // 480 frames cada 10 ms
    ivanna::audio::CallbackClockStatus state;
    for (uint64_t i = 0; i < 29800; ++i) {  // 298 s de música perfecta
        state = monitor.observe(startNs + i * stepNs, 480, 48000);
    }
    ASSERT_TRUE(state.valid);
    EXPECT_NEAR(state.driftPpm, 0.0, 1.0);
    // Pausa de 2 s sin bloques; el primer bloque tras la pausa re-ancla.
    const uint64_t gapEndNs = startNs + 30000 * stepNs;
    state = monitor.observe(gapEndNs, 480, 48000);
    EXPECT_FALSE(state.valid);  // re-anclaje: estima nueva, sin pasado
    for (uint64_t j = 1; j <= 100; ++j) {  // 1 s más de música perfecta
        state = monitor.observe(gapEndNs + j * stepNs, 480, 48000);
    }
    ASSERT_TRUE(state.valid);
    EXPECT_NEAR(state.driftPpm, 0.0, 1.0);  // viejo: ~-5500 ppm
}

// La ventana se re-ancla cada 2 s también en régimen estacionario: el
// bloque que cierra la ventana es inválido una vez y la estima vuelve a
// ser válida a los 100 ms, sin salto de deriva.
TEST(CallbackClockMonitor, WindowReanchorsEveryTwoSeconds) {
    CallbackClockMonitor monitor;
    constexpr uint64_t startNs = 2000000000ull;
    constexpr uint64_t stepNs = 10000000ull;
    ivanna::audio::CallbackClockStatus state;
    for (uint64_t i = 0; i <= 300; ++i) {  // 3 s de música perfecta
        state = monitor.observe(startNs + i * stepNs, 480, 48000);
        if (i == 200) EXPECT_FALSE(state.valid);  // 2.0 s: cierra ventana
        if (i == 210) {  // 2.1 s: 100 ms en la ventana nueva
            ASSERT_TRUE(state.valid);
            EXPECT_NEAR(state.driftPpm, 0.0, 1e-3);
        }
    }
    ASSERT_TRUE(state.valid);
    EXPECT_NEAR(state.driftPpm, 0.0, 1e-3);
}
