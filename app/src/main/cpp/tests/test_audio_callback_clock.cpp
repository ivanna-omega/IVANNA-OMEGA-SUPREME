#include <gtest/gtest.h>
#include <algorithm>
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

// 514-T05 (repro del drift en vivo 2026-11-30: +9482 ppm a las 16:14 y
// +10324 ppm a las 16:25, con la música sonando y los frames avanzando a
// 48000/s exactos). El monitor viejo publicaba el ratio crudo de UNA
// ventana de 100 ms–2 s: con jitter de entrega de ±1,5 ms por callback,
// una ventana de 100 ms recién re-anclada mide 4800 frames / 98,99 ms =
// 48495 Hz (+10324 ppm). El jitter es real y no se puede quitar; lo que
// se puede quitar es medir con ventanas cortas. Este test alimenta
// jitter de llegada INDEPENDIENTE por bloque (cada callback cae en su
// instante ideal ±1,5 ms; la rejilla no deriva) durante 60 s y exige que
// TODA publicación válida tras 40 s de línea base esté dentro de ±100 ppm
// (la tolerancia del gate T05, sin ensanchar). Con el monitor viejo este
// test FALLA (ventanas cortas con miles de ppm); con la línea base larga
// pasa: el error es |ε_N − ε_0| / baseline ≤ 3 ms / 40 s = 75 ppm.
TEST(CallbackClockMonitor, JitteredCallbacksStayWithin100Ppm) {
    CallbackClockMonitor monitor;
    // LCG determinista (sin <random>): misma secuencia en cada run/CI.
    uint64_t rng = 0x9E3779B97F4A7C15ull;
    auto nextJitterNs = [&rng]() -> int64_t {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<int64_t>(rng % 3000001ull) - 1500000;  // ±1,5 ms
    };
    constexpr uint64_t startNs = 1000000000ull;
    constexpr uint64_t stepNs = 10000000ull;  // 480 frames cada 10 ms
    ivanna::audio::CallbackClockStatus state;
    double maxAbsDriftAfterWarmup = 0.0;
    bool sawValidAfterWarmup = false;
    for (uint64_t i = 0; i < 6000; ++i) {  // 60 s
        // Rejilla ideal + jitter independiente por bloque (no acumulado:
        // el jitter de llegada no es deriva del reloj).
        const uint64_t tNs = startNs + i * stepNs +
                             static_cast<uint64_t>(nextJitterNs() + 1500000);
        state = monitor.observe(tNs, 480, 48000);
        if (state.valid && i >= 4000) {  // últimos 20 s (baseline ≥ 40 s)
            sawValidAfterWarmup = true;
            maxAbsDriftAfterWarmup =
                std::max(maxAbsDriftAfterWarmup, std::abs(state.driftPpm));
        }
    }
    ASSERT_TRUE(sawValidAfterWarmup);
    EXPECT_LE(maxAbsDriftAfterWarmup, 100.0);
    ASSERT_TRUE(state.valid);
    EXPECT_LE(std::abs(state.driftPpm), 100.0);
}

// 514-T05: una pausa de 2 s no debe envenenar la estima (la lección del
// -6602 ppm de la 513, ahora sobre la línea base larga: la ventana
// envenenada se descarta y la historia cerrada y limpia se conserva).
TEST(CallbackClockMonitor, PauseDoesNotPoisonLongBaseline) {
    CallbackClockMonitor monitor;
    constexpr uint64_t startNs = 1000000000ull;
    constexpr uint64_t stepNs = 10000000ull;
    ivanna::audio::CallbackClockStatus state;
    for (uint64_t i = 0; i < 3000; ++i)  // 30 s perfectos
        state = monitor.observe(startNs + i * stepNs, 480, 48000);
    ASSERT_TRUE(state.valid);
    EXPECT_NEAR(state.driftPpm, 0.0, 1.0);
    const uint64_t gapEndNs = startNs + 3200 * stepNs;  // pausa de 2 s
    state = monitor.observe(gapEndNs, 480, 48000);
    EXPECT_FALSE(state.valid);  // re-anclaje: estima nueva, sin pasado
    double maxAbsDrift = 0.0;
    bool sawValid = false;
    ivanna::audio::CallbackClockStatus lastValid{};
    for (uint64_t j = 1; j <= 1000; ++j) {  // 10 s más de música perfecta
        state = monitor.observe(gapEndNs + j * stepNs, 480, 48000);
        if (state.valid) {
            sawValid = true;
            lastValid = state;
            maxAbsDrift = std::max(maxAbsDrift, std::abs(state.driftPpm));
        }
    }
    ASSERT_TRUE(sawValid);
    EXPECT_LE(maxAbsDrift, 100.0);
    EXPECT_NEAR(lastValid.driftPpm, 0.0, 1.0);
}

// 514-T05: UN solo intervalo de 70 ms (atasco de planificación, no pausa
// larga) no debe envenenar la estima: es un hueco, se descarta la
// ventana en curso y la historia cerrada se conserva. Con el monitor
// viejo el intervalo inflaba la ventana 2 s en +60 ms y la deriva
// publicada caía a ~−30000 ppm hasta el siguiente re-anclaje.
TEST(CallbackClockMonitor, SingleStallDoesNotPoisonBaseline) {
    CallbackClockMonitor monitor;
    constexpr uint64_t startNs = 1000000000ull;
    constexpr uint64_t stepNs = 10000000ull;
    ivanna::audio::CallbackClockStatus state;
    for (uint64_t i = 0; i < 3000; ++i)  // 30 s perfectos
        state = monitor.observe(startNs + i * stepNs, 480, 48000);
    ASSERT_TRUE(state.valid);
    EXPECT_NEAR(state.driftPpm, 0.0, 1.0);
    // Un intervalo de 70 ms (7 periodos): hueco, no cadencia.
    const uint64_t stallNs = startNs + 3000 * stepNs + 70000000ull;
    state = monitor.observe(stallNs, 480, 48000);
    EXPECT_FALSE(state.valid);  // re-anclaje por hueco
    double maxAbsDrift = 0.0;
    bool sawValid = false;
    ivanna::audio::CallbackClockStatus lastValid{};
    for (uint64_t j = 1; j <= 1000; ++j) {  // 10 s más perfectos
        state = monitor.observe(stallNs + j * stepNs, 480, 48000);
        if (state.valid) {
            sawValid = true;
            lastValid = state;
            maxAbsDrift = std::max(maxAbsDrift, std::abs(state.driftPpm));
        }
    }
    ASSERT_TRUE(sawValid);
    EXPECT_LE(maxAbsDrift, 100.0);
    EXPECT_NEAR(lastValid.driftPpm, 0.0, 1.0);
}
