// RoomModalStateSpace.cpp — PHA-6 V2, PASO 1. Ver header para el modelo.

#include "RoomModalStateSpace.hpp"

#include <cmath>
#include <limits>

namespace portal::hcr {

namespace {
constexpr double kTwoPi = 6.283185307179586476925286766559;
}

bool RoomModalStateSpace::build(const double* freqHz, const double* zeta,
                                const double* g, uint32_t modes,
                                uint32_t inputs) noexcept {
    valid_ = false;
    modes_ = 0;
    inputs_ = 0;
    a_.clear();
    b_.clear();
    freqHz_.clear();
    zeta_.clear();
    if (freqHz == nullptr || zeta == nullptr || g == nullptr) return false;
    if (modes == 0 || modes > kHcrMaxModes) return false;
    if (inputs == 0 || inputs > kHcrMaxInputs) return false;
    for (uint32_t m = 0; m < modes; ++m) {
        const double f = freqHz[m];
        const double z = zeta[m];
        if (!std::isfinite(f) || !std::isfinite(z)) return false;
        if (!(f > 0.0) || !(z > 0.0)) return false;  // polo no estable
        for (uint32_t j = 0; j < inputs; ++j) {
            if (!std::isfinite(g[m * inputs + j])) return false;
        }
    }
    const uint32_t n = 2 * modes;
    a_.assign(static_cast<size_t>(n) * n, 0.0);
    b_.assign(static_cast<size_t>(n) * inputs, 0.0);
    freqHz_.assign(freqHz, freqHz + modes);
    zeta_.assign(zeta, zeta + modes);
    for (uint32_t m = 0; m < modes; ++m) {
        const double w = kTwoPi * freqHz[m];
        const double z = zeta[m];
        const uint32_t r0 = 2 * m;
        // Bloque A_m = [[0, ω], [-ω, -2ζω]].
        a_[static_cast<size_t>(r0) * n + (r0 + 1)] = w;
        a_[static_cast<size_t>(r0 + 1) * n + r0] = -w;
        a_[static_cast<size_t>(r0 + 1) * n + (r0 + 1)] = -2.0 * z * w;
        // B_m = [[0 ...], [g_m1 g_m2 ...]].
        for (uint32_t j = 0; j < inputs; ++j) {
            b_[static_cast<size_t>(r0 + 1) * inputs + j] =
                g[static_cast<size_t>(m) * inputs + j];
        }
    }
    modes_ = modes;
    inputs_ = inputs;
    valid_ = true;
    return true;
}

RoomModalStateSpace RoomModalStateSpace::syntheticPrior() noexcept {
    RoomModalStateSpace s;
    // Las constantes §10 cumplen las guardas; si build() fallara, el
    // objeto queda inválido y eso es detectable por isValid().
    (void)s.build(kS10FreqHz, kS10Zeta, &kS10G[0][0], kS10Modes, kS10Inputs);
    return s;
}

bool RoomModalStateSpace::isStable() const noexcept {
    if (!valid_) return false;
    for (uint32_t m = 0; m < modes_; ++m) {
        // Re(polo) = -ζ·ω < 0 ⟺ ζ>0 y ω>0 (garantizado por build()).
        if (!(zeta_[m] > 0.0) || !(freqHz_[m] > 0.0)) return false;
    }
    return true;
}

double RoomModalStateSpace::modalFrequencyHz(uint32_t mode) const noexcept {
    if (!valid_ || mode >= modes_) return 0.0;
    return freqHz_[mode];
}

double RoomModalStateSpace::modalZeta(uint32_t mode) const noexcept {
    if (!valid_ || mode >= modes_) return 0.0;
    return zeta_[mode];
}

double RoomModalStateSpace::modalDecayTimeS(uint32_t mode) const noexcept {
    if (!valid_ || mode >= modes_) {
        return std::numeric_limits<double>::infinity();
    }
    const double zw = zeta_[mode] * kTwoPi * freqHz_[mode];
    if (!(zw > 0.0)) return std::numeric_limits<double>::infinity();
    return 1.0 / zw;
}

}  // namespace portal::hcr
