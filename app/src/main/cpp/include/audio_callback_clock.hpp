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
//
// FIX 514-T05 (2026-11-30): la ventana viva de 2 s NO bastó. En vivo el
// beacon publicó +9482 ppm (16:14) y +10324 ppm (16:25) con la música
// sonando y los frames avanzando a 48000/s exactos: el monitor publicaba
// el ratio CRUDO de UNA ventana, y una ventana de 100 ms recién
// re-anclada con ~1 ms de jitter de entrega mide 4800 frames / 98,99 ms
// = 48495 Hz (+10324 ppm). El jitter de AudioFlinger es real y no se
// quita; lo que se quita es medir con ventanas cortas. Ahora la deriva
// publicada sale de una LÍNEA BASE LARGA: cada intervalo entre bloques
// (salvo huecos) suma sus frames y su tiempo a un acumulado único, sin
// re-anclajes: el transcurrido total es telescópico (t_último − t_primero)
// y su error es |ε_N − ε_0| ≤ 3 ms por toda la sesión, no 1 ms por
// ventana (≤75 ppm a los 40 s, ≤50 ppm a los 60 s). La ventana de 2 s
// queda solo como PULSO de validez (inválido una vez por cierre,
// contrato 513-BUG5): cerrar una ventana ya no tira ni re-ancla nada.
// Un HUECO (intervalo entre bloques > 5 periodos, piso 50 ms, techo
// 1 s: pausa, cambio de pista, atasco del hilo) no se cuenta: el bloque
// tras el hueco re-ancla (no se cuenta, como el primer observe) y la
// línea base se CONSERVA (el reloj no cambió por la pausa; el hueco no
// aporta tiempo sin frames). La estima sigue siendo solo diagnóstico
// de cadencia (nunca referencia de fase DAC) y la creación del núcleo
// la ve idéntica en sus primeros 200 ms (entonces la línea base ES la
// primera ventana).
struct CallbackClockStatus {
    bool valid = false;
    uint64_t elapsedNs = 0;   // transcurrido TOTAL de la línea base (ventanas cerradas + actual)
    uint64_t frames = 0;      // frames TOTALES de la línea base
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
            lastNs_ = monotonicNs;
            windowElapsedNs_ = 0;
            return {};
        }
        if (monotonicNs <= lastNs_) {
            reset();
            return {};
        }

        const uint64_t intervalNs = monotonicNs - lastNs_;
        // 514-T05, hueco: el stream se detuvo (pausa, cambio de pista,
        // atasco del hilo). El intervalo no es cadencia y no se cuenta:
        // el bloque re-ancla (no se cuenta, como el primer observe) y la
        // línea base se CONSERVA (el reloj no cambió por la pausa).
        if (intervalNs > gapThresholdNs(frameCount, nominalSampleRateHz)) {
            lastNs_ = monotonicNs;
            windowElapsedNs_ = 0;
            return {};
        }
        lastNs_ = monotonicNs;
        // 514-T05: la línea base acumula CADA intervalo contado, sin
        // re-anclajes: el transcurrido total es telescópico
        // (t_último − t_primero, menos los huecos excluidos) y su error
        // es |ε_N − ε_0| ≤ 3 ms por toda la sesión.
        baseFrames_ += frameCount;
        baseElapsedNs_ += intervalNs;
        windowElapsedNs_ += intervalNs;
        // Pulso de cierre de ventana (contrato 513-BUG5): inválido una
        // vez cada 2 s. Cerrar la ventana ya no tira ni re-ancla nada:
        // la línea base sigue acumulando en el bloque siguiente.
        if (windowElapsedNs_ >= kWindowNs) {
            windowElapsedNs_ = 0;
            return {};
        }
        // Ignore short baselines: scheduling jitter dominates sub-100ms estimates.
        if (baseElapsedNs_ < kMinWindowNs) return {};

        const double rate = static_cast<double>(baseFrames_) * 1.0e9 /
                            static_cast<double>(baseElapsedNs_);
        const double drift = (rate / static_cast<double>(nominalSampleRateHz) - 1.0) *
                             1.0e6;
        if (!std::isfinite(rate) || !std::isfinite(drift)) {
            reset();
            return {};
        }
        return {true, baseElapsedNs_, baseFrames_, rate, drift};
    }

    void reset() noexcept {
        initialized_ = false;
        lastNs_ = 0;
        windowElapsedNs_ = 0;
        baseFrames_ = 0;
        baseElapsedNs_ = 0;
    }

private:
    // Umbral de hueco: 5 periodos de bloque (piso 50 ms, techo 1 s).
    // Un intervalo mayor significa que el stream se detuvo; uno menor es
    // jitter de planificación y se cuenta como transcurrido (es tiempo
    // real con el stream vivo). Enteros u64, sin desbordamiento para
    // frameCount real (periodMs = frames*1000/nominal).
    static uint64_t gapThresholdNs(uint64_t frameCount, uint32_t nominalHz) noexcept {
        uint64_t thresholdMs = (frameCount * 1000ULL / nominalHz) * 5ULL;
        if (thresholdMs < 50ULL) thresholdMs = 50ULL;
        if (thresholdMs > 1000ULL) thresholdMs = 1000ULL;
        return thresholdMs * 1000000ULL;
    }

    static constexpr uint64_t kMinWindowNs = 100000000ull;
    static constexpr uint64_t kWindowNs = 2000000000ull;  // 513-BUG5: ventana viva de deriva
    bool initialized_ = false;
    uint64_t lastNs_ = 0;
    uint64_t windowElapsedNs_ = 0;  // transcurrido desde el último cierre de ventana (solo pulso)
    uint64_t baseFrames_ = 0;       // 514-T05: frames de la línea base (acumulado único)
    uint64_t baseElapsedNs_ = 0;    // 514-T05: transcurrido de la línea base (telescópico)
};

} // namespace ivanna::audio
