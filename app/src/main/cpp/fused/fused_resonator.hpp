#pragma once
// fused_resonator.hpp — OPERADOR #7: CUERPO RESONANTE (2.5.532).
//
// Envuelve SIN TOCAR: ModalResonator (spatial/) — banco modal de 8 modos +
// resonador corporal, excitado por los transientes de la música en vivo.
// Fuente de verdad: ResonatorControls (fused_controls.hpp).
//
// Orden de la cadena (fijo): tras PULSO (índice 7 de 8 canónicos).
// Neutro = bit-transparente: con amount 0 y la cola silenciada, process()
// no toca el buffer. Sin malloc / locks / I-O en process().
#include "fused/fused_controls.hpp"

#include "spatial/ModalResonator.hpp"

#include <cstddef>

namespace ivanna::fused {

class FusedResonator {
public:
    FusedResonator() = default;
    FusedResonator(const FusedResonator&) = delete;
    FusedResonator& operator=(const FusedResonator&) = delete;

    void prepare(double sampleRate) noexcept;
    void setControls(const ResonatorControls& c) noexcept;
    ResonatorControls controls() const noexcept { return controls_; }
    void process(double* left, double* right, int frames) noexcept;
    bool isNeutral() const noexcept { return controls_.isNeutral() && !resonator_.hasActiveTail(); }
    // Tasa efectiva vigente (AUDITORÍA 3MUSES PARTE 3): prepare() la
    // fija a [8000, 192000] y cae a 48000 fuera de rango — a 384k el
    // operador corre con coeficientes de 48k sobre muestras de 384k.
    // Accesor para tests/telemetría de tasa.
    double sampleRate() const noexcept { return sampleRate_; }
    void reset() noexcept;
    static const char* name() noexcept { return "CUERPO RESONANTE"; }

    // Acceso al núcleo (telemetría / tests).
    spatial::ModalResonator& core() noexcept { return resonator_; }

private:
    void pushParamsToEngine() noexcept;

    ResonatorControls controls_{};
    spatial::ModalResonator resonator_{};
    double sampleRate_ = 48000.0;
    bool prepared_ = false;
};

}  // namespace ivanna::fused
