// BoundaryMemoryAtlas.cpp — PHA-6 V2 LMRF (§2) + T011 (§12).
// Ver BoundaryMemoryAtlas.hpp para el contrato y las referencias.
// Matemática verbatim del spec; sin alloc, sin lock, sin IO.

#include "BoundaryMemoryAtlas.hpp"

namespace portal::hcr {

namespace {

[[nodiscard]] bool finiteNonNegative(float v) noexcept {
    return std::isfinite(v) && v >= 0.0f;
}

[[nodiscard]] float clamp01(float v) noexcept {
    if (!std::isfinite(v)) return 0.0f;
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

}  // namespace

bool BoundaryMemoryAtlas::addPath(const HcrEarlyPath& path) noexcept {
    if (!finiteNonNegative(path.energy) || !finiteNonNegative(path.delaySpreadS) ||
        !finiteNonNegative(path.phaseSpreadRad) || !std::isfinite(path.confidence))
        return false;
    if (pathCount_ >= kHcrMaxEarlyPaths) return false;
    HcrEarlyPath p = path;
    p.confidence = clamp01(p.confidence);
    paths_[pathCount_++] = p;
    return true;
}

bool BoundaryMemoryAtlas::removePath(uint32_t index) noexcept {
    if (index >= pathCount_) return false;
    // Compactación por desplazamiento (n ≤ 64, fuera de RT).
    for (uint32_t i = index + 1; i < pathCount_; ++i) paths_[i - 1] = paths_[i];
    --pathCount_;
    paths_[pathCount_] = HcrEarlyPath{};
    return true;
}

bool BoundaryMemoryAtlas::addMode(const HcrModalMode& mode) noexcept {
    if (!std::isfinite(mode.freqHz) || !std::isfinite(mode.zeta) ||
        mode.freqHz <= 0.0f || mode.zeta <= 0.0f)
        return false;
    if (modeCount_ >= kHcrMaxModes) return false;
    modes_[modeCount_++] = mode;
    return true;
}

void BoundaryMemoryAtlas::clear() noexcept {
    paths_.fill(HcrEarlyPath{});
    modes_.fill(HcrModalMode{});
    pathCount_ = 0;
    modeCount_ = 0;
}

bool BoundaryMemoryAtlas::setReferences(float tauRefS, float phaseRefRad) noexcept {
    if (!std::isfinite(tauRefS) || !std::isfinite(phaseRefRad) || tauRefS <= 0.0f ||
        phaseRefRad <= 0.0f)
        return false;
    tauRefS_ = tauRefS;
    phaseRefRad_ = phaseRefRad;
    return true;
}

float BoundaryMemoryAtlas::pathReliability(const HcrEarlyPath& path) const noexcept {
    // r_q = exp(−σ_τ²/τ_ref²) · exp(−σ_φ²/φ_ref²) · c_q  (spec §2, verbatim).
    // Entradas inválidas (negativas / no finitas) no son trayectorias
    // medidas: fiabilidad 0, nunca NaN.
    if (!finiteNonNegative(path.delaySpreadS) || !finiteNonNegative(path.phaseSpreadRad) ||
        !std::isfinite(path.confidence))
        return 0.0f;
    const double tau = static_cast<double>(path.delaySpreadS) / static_cast<double>(tauRefS_);
    const double phi = static_cast<double>(path.phaseSpreadRad) / static_cast<double>(phaseRefRad_);
    const double r = std::exp(-tau * tau) * std::exp(-phi * phi) *
                     static_cast<double>(clamp01(path.confidence));
    return static_cast<float>(r);  // exp() ≤ 1 y c_q ≤ 1 ⇒ r ∈ [0, 1]
}

float BoundaryMemoryAtlas::pathReliability(uint32_t index) const noexcept {
    if (index >= pathCount_) return 0.0f;
    return pathReliability(paths_[index]);
}

float BoundaryMemoryAtlas::boundaryReliability() const noexcept {
    // β_R = Σ E_q·r_q / (Σ E_q + ε). Sin trayectorias o sin energía: 0.
    double weighted = 0.0;
    double total = 0.0;
    for (uint32_t i = 0; i < pathCount_; ++i) {
        const double e = static_cast<double>(paths_[i].energy);
        total += e;
        weighted += e * static_cast<double>(pathReliability(paths_[i]));
    }
    if (total <= 0.0) return 0.0f;
    const double beta = weighted / (total + static_cast<double>(kHcrBoundaryEpsilon));
    return static_cast<float>(beta < 0.0 ? 0.0 : (beta > 1.0 ? 1.0 : beta));
}

float BoundaryMemoryAtlas::meanPathConfidence() const noexcept {
    // Media de c_q ponderada por energía. Sin trayectorias o sin
    // energía total: 0 exacto (sin trayectorias medidas no hay
    // confianza que promediar, nunca se inventa).
    double weighted = 0.0;
    double total = 0.0;
    for (uint32_t i = 0; i < pathCount_; ++i) {
        const double e = static_cast<double>(paths_[i].energy);
        total += e;
        weighted += e * static_cast<double>(clamp01(paths_[i].confidence));
    }
    if (total <= 0.0) return 0.0f;
    const double mean = weighted / total;
    return static_cast<float>(mean < 0.0 ? 0.0 : (mean > 1.0 ? 1.0 : mean));
}

float BoundaryMemoryAtlas::totalEnergy() const noexcept {
    double total = 0.0;
    for (uint32_t i = 0; i < pathCount_; ++i)
        total += static_cast<double>(paths_[i].energy);
    return static_cast<float>(total);
}

float BoundaryMemoryAtlas::usableEnergy() const noexcept {
    double usable = 0.0;
    for (uint32_t i = 0; i < pathCount_; ++i)
        usable += static_cast<double>(paths_[i].energy) *
                  static_cast<double>(pathReliability(paths_[i]));
    return static_cast<float>(usable);
}

float BoundaryMemoryAtlas::appliedMemory(float boundaryMemory01) const noexcept {
    return boundaryReliability() * clamp01(boundaryMemory01);
}

double BoundaryMemoryAtlas::modalTauS(float freqHz, float zeta) noexcept {
    // τ_m = 1/(ζ_m·ω_m), ω_m = 2π·f_m. Inválido ⇒ 0.
    if (!std::isfinite(freqHz) || !std::isfinite(zeta) || freqHz <= 0.0f || zeta <= 0.0f)
        return 0.0;
    return 1.0 / (static_cast<double>(zeta) * kHcrTwoPi * static_cast<double>(freqHz));
}

double BoundaryMemoryAtlas::modalTauS(uint32_t modeIndex) const noexcept {
    if (modeIndex >= modeCount_) return 0.0;
    return modalTauS(modes_[modeIndex].freqHz, modes_[modeIndex].zeta);
}

double BoundaryMemoryAtlas::modalAmplitudeFactor(float freqHz, float zeta,
                                                 double timeS) noexcept {
    // Amplitud modal exp(−ζ·ω·t) = exp(−t/τ_m). Inválido ⇒ 0; t ≤ 0 ⇒ 1.
    const double tau = modalTauS(freqHz, zeta);
    if (tau <= 0.0) return 0.0;
    if (!std::isfinite(timeS) || timeS <= 0.0) return 1.0;
    return std::exp(-timeS / tau);
}

double BoundaryMemoryAtlas::modalAmplitudeFactor(uint32_t modeIndex, double timeS) const noexcept {
    if (modeIndex >= modeCount_) return 0.0;
    return modalAmplitudeFactor(modes_[modeIndex].freqHz, modes_[modeIndex].zeta, timeS);
}

}  // namespace portal::hcr
