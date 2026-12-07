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
    resonator_.process(left, right, frames);
}

void FusedResonator::reset() noexcept {
    resonator_.reset();
}

}  // namespace ivanna::fused
