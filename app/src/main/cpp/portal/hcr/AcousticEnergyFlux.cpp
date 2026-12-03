// AcousticEnergyFlux.cpp — PHA-6 V2, LEY IV (LCFE). Ver header para la
// especificación, la convención de fasores pico y la regla dura: sin v
// medida no hay flujo, nunca se inventa.

#include "AcousticEnergyFlux.hpp"

#include <cmath>

namespace portal::hcr {

namespace {

[[nodiscard]] bool allFinite(std::complex<double> p,
                             const std::array<std::complex<double>, 3>& v) noexcept {
    if (!std::isfinite(p.real()) || !std::isfinite(p.imag())) return false;
    for (const auto& vi : v) {
        if (!std::isfinite(vi.real()) || !std::isfinite(vi.imag())) return false;
    }
    return true;
}

}  // namespace

AcousticFlux fluxFromPV(std::complex<double> p,
                        const std::array<std::complex<double>, 3>& v, double rho0,
                        double c) noexcept {
    AcousticFlux out{};  // available=false por defecto: fail-closed.
    if (!allFinite(p, v)) return out;
    if (!std::isfinite(rho0) || !std::isfinite(c) || rho0 <= 0.0 || c <= 0.0)
        return out;

    const double p2 = std::norm(p);  // |p|²
    double v2 = 0.0;                 // |v|²
    for (const auto& vi : v) v2 += std::norm(vi);

    // E_ac = |p|²/(4 ρ₀ c²) + ρ₀ |v|²/4
    const double energy = p2 / (4.0 * rho0 * c * c) + rho0 * v2 / 4.0;

    // I_ac = (1/2)·Re{p·v*}, I_reac = (1/2)·Im{p·v*} (por eje).
    double activeNorm2 = 0.0;
    for (size_t i = 0; i < 3; ++i) {
        const std::complex<double> pv = p * std::conj(v[i]);
        out.activeIntensityWm2[i] = 0.5 * pv.real();
        out.reactiveIntensityWm2[i] = 0.5 * pv.imag();
        activeNorm2 += out.activeIntensityWm2[i] * out.activeIntensityWm2[i];
    }

    out.energyDensityJm3 = energy;
    // F_ac = |I_ac| / (c·E_ac + ε), recortado a [0, 1]. Por AM-GM el cociente
    // sin recortar ya es ≤ 1 para entradas físicas; el recorte es el cerrojo
    // numérico que exige el spec.
    double f = std::sqrt(activeNorm2) / (c * energy + kHcrFluxEpsilon);
    if (!std::isfinite(f)) f = 0.0;
    out.flowIndex = f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
    out.available = true;
    return out;
}

AcousticFlux fluxUnavailable() noexcept {
    // available=false, todo cero: LCFE apagada, flujo = 0, nada estimado.
    return AcousticFlux{};
}

}  // namespace portal::hcr
