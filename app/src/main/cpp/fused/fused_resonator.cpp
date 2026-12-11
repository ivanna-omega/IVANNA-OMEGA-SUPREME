// © 2026 Luis Uriel Pimentel Pérez — GORE TNS. All rights reserved.
// fused_resonator.cpp — OPERADOR #7: CUERPO RESONANTE (2.5.532).
// Envuelve ModalResonator sin tocarlo: solo traduce ResonatorControls a
// ResonatorParams y delega. Ver fused_resonator.hpp.
#include "fused/fused_resonator.hpp"

#include <cmath>

namespace ivanna::fused {

void FusedResonator::prepare(double sampleRate) noexcept {
    const double sr = (std::isfinite(sampleRate) && sampleRate >= 8000.0 &&
                       sampleRate <= 192000.0)
                          ? sampleRate
                          : 48000.0;
    sampleRate_ = sr;
    resonator_.prepare(static_cast<float>(sr));
    prepared_ = true;
    pushParamsToEngine();
}

void FusedResonator::setControls(const ResonatorControls& c) noexcept {
    controls_ = c;
    controls_.clamp();
    pushParamsToEngine();
}

void FusedResonator::pushParamsToEngine() noexcept {
    spatial::ResonatorParams p;
    p.amount = controls_.amount;
    p.material = controls_.material;
    p.resonance = controls_.resonance;
    p.brightness = controls_.brightness;
    p.bodyHz = controls_.bodyHz;
    p.mix = controls_.mix;
    resonator_.setParams(p);
}

void FusedResonator::process(double* left, double* right, int frames) noexcept {
    if (left == nullptr || right == nullptr || frames <= 0) return;
    if (!prepared_) prepare(sampleRate_);
    // PART1-3 (auditoría 2026-12-10, E-NAN-1): sanear la entrada ANTES de
    // delegar. Un NaN envenena envSlow_ del detector de golpes de
    // ModalResonator de forma permanente (la recurrencia NaN nunca se
    // recupera: el detector deja de disparar para siempre hasta reset) y
    // sale por la salida (la mezcla suma el dry crudo). Patrón de la casa
    // (FusedDynamics: no finito -> 0.0).
    for (int i = 0; i < frames; ++i) {
        if (!std::isfinite(left[i])) left[i] = 0.0;
        if (!std::isfinite(right[i])) right[i] = 0.0;
    }
    resonator_.process(left, right, frames);
    // Saneo de salida (cinturón y tirantes: el banco modal solo ve entrada
    // finita, pero un estado interno corrupto no debe salir jamás).
    for (int i = 0; i < frames; ++i) {
        if (!std::isfinite(left[i])) left[i] = 0.0;
        if (!std::isfinite(right[i])) right[i] = 0.0;
    }
}

void FusedResonator::reset() noexcept {
    resonator_.reset();
}

}  // namespace ivanna::fused
