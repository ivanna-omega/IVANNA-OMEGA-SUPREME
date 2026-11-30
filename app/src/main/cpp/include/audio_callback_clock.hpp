#pragma once

#include <cmath>
#include <cstdint>

namespace ivanna::audio {

// Measures the callback's observed frame cadence against CLOCK_MONOTONIC.
// This is a software callback clock monitor, NOT a DAC/hardware clock sensor.
// It must not be used as a hardware phase reference for the geometric PLL.
//
// FIX 513-BUG5 (2026-11-30): la estima es una VENTANA VIVA de ~2 s, no un
// promedio acumulativo desde el primer bloque. Antes startNs_ se fijaba una
// vez y jamás se re-anclaba: cualquier hueco sin bloques (pausa, cambio de
// stream) crecía `elapsed` sin crecer `windowFrames_` y empujaba la deriva
// a negativo para siempre (en vivo: -6602 ppm con música sonando; una sola
// pausa de 2 s en 300 s de sesión da -6667 ppm y 60 s más de música perfecta
// no la devuelven de -5556 ppm). Ahora, al cerrar la ventana, el bloque
// actual abre una ventana nueva (misma semántica que el primer observe) y
// la estima se recupera en <= 100 ms + una ventana. Solo alimenta
// diagnóstico y chooseEffectSampleRate en la creación del núcleo (ventana
// de 200 ms, anterior a cualquier re-anclaje): sin cambio audible.
struct CallbackClockStatus {
    bool valid = false;
    uint64_t elapsedNs = 0;
    uint64_t frames = 0;
    double observedSampleRateHz = 0.0;
    double driftPpm = 0.0;
};

class CallbackClockMonitor {
public:
    CallbackClockStatus observe(uint64_t monotonicNs, uint64_t frameCount,
                                uint32_t nominalSampleRateHz) noexcept {
        if (monotonicNs == 0 || frameCount == 0 ||
            nominalSampleRateHz < 8000 || nominalSampleRateHz > 768000) {
            reset();
            return {};
        }
        if (!initialized_) {
            initialized_ = true;
            startNs_ = monotonicNs;
            lastNs_ = monotonicNs;
                windowFrames_ = 0;
            return {};
        }
        if (monotonicNs <= lastNs_ || monotonicNs < startNs_) {
            reset();
            return {};
        }

        lastNs_ = monotonicNs;
        // Ventana cerrada (>= 2 s desde su apertura): la estima vieja caduca.
        // El bloque actual abre la ventana nueva (no se cuenta, igual que el
        // primer observe): una pausa ya no envenena la deriva para siempre.
        if (monotonicNs - startNs_ >= kWindowNs) {
            startNs_ = monotonicNs;
            lastNs_ = monotonicNs;
            windowFrames_ = 0;
            return {};
        }
        windowFrames_ += frameCount;
        const uint64_t elapsed = monotonicNs - startNs_;
        // Ignore short windows: scheduling jitter dominates sub-100ms estimates.
        if (elapsed < kMinWindowNs) return {};

        const double rate = static_cast<double>(windowFrames_) * 1.0e9 /
                            static_cast<double>(elapsed);
        const double drift = (rate / static_cast<double>(nominalSampleRateHz) - 1.0) *
                             1.0e6;
        if (!std::isfinite(rate) || !std::isfinite(drift)) {
            reset();
            return {};
        }
        return {true, elapsed, windowFrames_, rate, drift};
    }

    void reset() noexcept {
        initialized_ = false;
        startNs_ = lastNs_ = windowFrames_ = 0;
    }

private:
    static constexpr uint64_t kMinWindowNs = 100000000ull;
    static constexpr uint64_t kWindowNs = 2000000000ull;  // 513-BUG5: ventana viva de deriva
    bool initialized_ = false;
    uint64_t startNs_ = 0;
    uint64_t lastNs_ = 0;
    uint64_t windowFrames_ = 0;
};

} // namespace ivanna::audio
