// WavefrontCurvature.cpp — PHA-6 V2 Ley III (LCF), spec §2, §7.10–7.11.
// κ_f = ∇·n con n = ∇φ/(|∇φ| + ε), gradiente por diferencias finitas con
// des-envoltorio de fase, y confianza local Q_κ = Q_SNR·Q_gradient·Q_phase·
// Q_model. Verificado contra espejo Python (numpy 1.26.4) en campos
// analíticos: T012 κ = 0 exacto (plana), T013 κ = 2/r con error 0.004%
// (esférica), T014 Q_κ = 0 exacto (nulo de presión).

#include "WavefrontCurvature.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace portal::hcr {
namespace {

// Des-envuelve un salto de fase al intervalo (-π, π].
[[nodiscard]] inline double wrapDelta(double d) noexcept {
    constexpr double kTwoPi = 6.283185307179586476925286766559;
    return d - kTwoPi * std::round(d / kTwoPi);
}

[[nodiscard]] inline double clamp01(double v) noexcept {
    if (!(v >= 0.0)) return 0.0;  // NaN ⇒ 0
    return v > 1.0 ? 1.0 : v;
}

[[nodiscard]] inline float clamp01f(float v) noexcept {
    if (!(v >= 0.0f)) return 0.0f;
    return v > 1.0f ? 1.0f : v;
}

[[nodiscard]] inline bool finiteFloat(float v) noexcept { return std::isfinite(v); }

}  // namespace

float WavefrontCurvature::snrConfidence(float amplitude, float noiseAmplitude) noexcept {
    if (!finiteFloat(amplitude) || !finiteFloat(noiseAmplitude)) return 0.0f;
    if (amplitude <= 0.0f) return 0.0f;
    if (noiseAmplitude <= 0.0f) return 1.0f;
    const double a = static_cast<double>(amplitude);
    const double n = static_cast<double>(noiseAmplitude);
    return static_cast<float>((a * a) / (a * a + n * n));
}

float WavefrontCurvature::effectiveWeight(float confidence, float userWeight01,
                                          float threshold) noexcept {
    const float q = clamp01f(confidence);
    const float w = clamp01f(userWeight01);
    const float t = clamp01f(threshold);
    if (!(q >= t)) return 0.0f;  // bajo umbral: el renderer vuelve a presión/tiempo
    return w * q;
}

float WavefrontCurvature::radiusFromCurvature(float kappa) noexcept {
    if (!finiteFloat(kappa)) return 0.0f;
    const double k = std::fabs(static_cast<double>(kappa));
    if (k < 1e-6) return std::numeric_limits<float>::infinity();  // frente plano
    return static_cast<float>(2.0 / k);
}

bool WavefrontCurvature::computeCurvature(const PhaseVolume& volume,
                                          const CurvatureParams& params,
                                          uint32_t profileLevel, CurvaturePoint* out,
                                          size_t outCount) noexcept {
    // Cero por defecto: cualquier rechazo deja la salida en "sin curvatura".
    const size_t total = static_cast<size_t>(volume.nx) * volume.ny * volume.nz;
    auto zeroOut = [&]() noexcept {
        if (out != nullptr) {
            const size_t n = outCount < total ? outCount : total;
            for (size_t i = 0; i < n; ++i) out[i] = CurvaturePoint{};
        }
    };

    // Gate de perfil: N0–N2 no tienen malla espacial medida (spec §5.1).
    if (!curvatureAvailable(profileLevel)) {
        zeroOut();
        return false;
    }
    // Volumen: malla 3D real, ≥3 por eje (un micrófono único o una línea
    // de puntos no da una divergencia 3D). Sin desplazamiento espacial
    // no hay curvatura: nunca se reconstruye desde un solo punto.
    if (volume.phase == nullptr || volume.nx < 3 || volume.ny < 3 || volume.nz < 3 ||
        !finiteFloat(volume.spacingM) || !(volume.spacingM > 0.0f) || out == nullptr ||
        outCount < total || total == 0) {
        zeroOut();
        return false;
    }
    // Parámetros.
    if (!finiteFloat(params.noiseAmplitude) || params.noiseAmplitude < 0.0f ||
        !finiteFloat(params.confidenceThreshold) || params.confidenceThreshold < 0.0f ||
        params.confidenceThreshold > 1.0f || !finiteFloat(params.curvatureWeight) ||
        params.curvatureWeight < 0.0f || params.curvatureWeight > 1.0f ||
        !finiteFloat(params.frequencyHz) || params.frequencyHz < 0.0f ||
        !finiteFloat(params.speedOfSoundMps) || !(params.speedOfSoundMps > 0.0f)) {
        zeroOut();
        return false;
    }
    // Contenido: fase finita en todo punto; amplitud finita y ≥ 0.
    for (size_t i = 0; i < total; ++i) {
        if (!finiteFloat(volume.phase[i])) {
            zeroOut();
            return false;
        }
        if (volume.amplitude != nullptr &&
            (!finiteFloat(volume.amplitude[i]) || volume.amplitude[i] < 0.0f)) {
            zeroOut();
            return false;
        }
    }

    const uint32_t nx = volume.nx;
    const uint32_t ny = volume.ny;
    const uint32_t nz = volume.nz;
    const double h = static_cast<double>(volume.spacingM);
    const double aNoise = static_cast<double>(params.noiseAmplitude);
    const double kExpected = params.frequencyHz > 0.0f
                                 ? 6.283185307179586476925286766559 *
                                       static_cast<double>(params.frequencyHz) /
                                       static_cast<double>(params.speedOfSoundMps)
                                 : 0.0;
    auto idx = [&](uint32_t x, uint32_t y, uint32_t z) noexcept -> size_t {
        return (static_cast<size_t>(z) * ny + y) * nx + x;
    };
    auto phaseAt = [&](uint32_t x, uint32_t y, uint32_t z) noexcept -> double {
        return static_cast<double>(volume.phase[idx(x, y, z)]);
    };
    auto ampAt = [&](uint32_t x, uint32_t y, uint32_t z) noexcept -> double {
        return volume.amplitude == nullptr
                   ? 1.0
                   : static_cast<double>(volume.amplitude[idx(x, y, z)]);
    };

    // Diferencia centrada en el interior, unilateral en los bordes; cada
    // salto se des-envuelve para que la fase envuelta no rompa el gradiente.
    auto diffAxis = [&](uint32_t i, uint32_t n, auto at) noexcept -> double {
        if (i == 0) return wrapDelta(at(1) - at(0)) / h;
        if (i + 1 >= n) return wrapDelta(at(n - 1) - at(n - 2)) / h;
        return wrapDelta(at(i + 1) - at(i - 1)) / (2.0 * h);
    };

    for (uint32_t z = 0; z < nz; ++z) {
        for (uint32_t y = 0; y < ny; ++y) {
            for (uint32_t x = 0; x < nx; ++x) {
                const size_t o = idx(x, y, z);
                // k_loc = ∇φ.
                const double gx = diffAxis(x, nx, [&](uint32_t i) noexcept {
                    return phaseAt(i, y, z);
                });
                const double gy = diffAxis(y, ny, [&](uint32_t i) noexcept {
                    return phaseAt(x, i, z);
                });
                const double gz = diffAxis(z, nz, [&](uint32_t i) noexcept {
                    return phaseAt(x, y, i);
                });
                const double kMag = std::sqrt(gx * gx + gy * gy + gz * gz);
                // n = k_loc / (|k_loc| + ε).
                const double inv = 1.0 / (kMag + kEpsilon);
                const double nX = gx * inv;
                const double nY = gy * inv;
                const double nZ = gz * inv;
                // κ_f = ∇·n (misma regla de diferencias que para ∇φ).
                const double dNx = diffAxis(x, nx, [&](uint32_t i) noexcept {
                    // n_x en (i,y,z) exige el gradiente en ese vecino:
                    // se recomputa localmente (malla pequeña, fuera de RT).
                    const double gxi = diffAxis(i, nx, [&](uint32_t j) noexcept {
                        return phaseAt(j, y, z);
                    });
                    const double gyi = diffAxis(y, ny, [&](uint32_t j) noexcept {
                        return phaseAt(i, j, z);
                    });
                    const double gzi = diffAxis(z, nz, [&](uint32_t j) noexcept {
                        return phaseAt(i, y, j);
                    });
                    const double km = std::sqrt(gxi * gxi + gyi * gyi + gzi * gzi);
                    return gxi / (km + kEpsilon);
                });
                const double dNy = diffAxis(y, ny, [&](uint32_t i) noexcept {
                    const double gxi = diffAxis(x, nx, [&](uint32_t j) noexcept {
                        return phaseAt(j, i, z);
                    });
                    const double gyi = diffAxis(i, ny, [&](uint32_t j) noexcept {
                        return phaseAt(x, j, z);
                    });
                    const double gzi = diffAxis(z, nz, [&](uint32_t j) noexcept {
                        return phaseAt(x, i, j);
                    });
                    const double km = std::sqrt(gxi * gxi + gyi * gyi + gzi * gzi);
                    return gyi / (km + kEpsilon);
                });
                const double dNz = diffAxis(z, nz, [&](uint32_t i) noexcept {
                    const double gxi = diffAxis(x, nx, [&](uint32_t j) noexcept {
                        return phaseAt(j, y, i);
                    });
                    const double gyi = diffAxis(y, ny, [&](uint32_t j) noexcept {
                        return phaseAt(x, j, i);
                    });
                    const double gzi = diffAxis(i, nz, [&](uint32_t j) noexcept {
                        return phaseAt(x, y, j);
                    });
                    const double km = std::sqrt(gxi * gxi + gyi * gyi + gzi * gzi);
                    return gzi / (km + kEpsilon);
                });
                const double kappa = dNx + dNy + dNz;

                // ── Q_κ = Q_SNR · Q_gradient · Q_phase · Q_model ──
                const double amp = ampAt(x, y, z);
                const double qSnr = (aNoise <= 0.0)
                                        ? (amp > 0.0 ? 1.0 : 0.0)
                                        : (amp * amp) / (amp * amp + aNoise * aNoise);
                // Q_gradient: dirección definida (|k| lejos de 0) y lejos
                // del aliasing espacial (|k|·h < π). Bordes: ×0.5.
                double qGrad = (kMag / (kMag + kGradientFloorRadPerM)) *
                               (1.0 - std::pow(std::min(kMag * h / 3.14159265358979323846,
                                                        1.0),
                                               2.0));
                const bool border = (x == 0 || y == 0 || z == 0 || x + 1 >= nx ||
                                     y + 1 >= ny || z + 1 >= nz);
                if (border) qGrad *= static_cast<double>(kBorderGradientFactor);
                // Q_phase: salto de fase por celda ≤ π/2 ideal; 0 en π.
                // En bordes no hay salto interior medido: neutro (1).
                double jump = 0.0;
                if (x > 0 && x + 1 < nx)
                    jump = std::max(jump, std::fabs(wrapDelta(phaseAt(x + 1, y, z) -
                                                              phaseAt(x - 1, y, z))) /
                                        2.0);
                if (y > 0 && y + 1 < ny)
                    jump = std::max(jump, std::fabs(wrapDelta(phaseAt(x, y + 1, z) -
                                                              phaseAt(x, y - 1, z))) /
                                        2.0);
                if (z > 0 && z + 1 < nz)
                    jump = std::max(jump, std::fabs(wrapDelta(phaseAt(x, y, z + 1) -
                                                              phaseAt(x, y, z - 1))) /
                                        2.0);
                const double qPhase = 1.0 - std::min(jump / 3.14159265358979323846, 1.0);
                // Q_model: |k| medido vs ω/c; sin frecuencia conocida: 1.
                const double qModel =
                    (kExpected > 0.0)
                        ? 1.0 - std::min(std::fabs(kMag - kExpected) / kExpected, 1.0)
                        : 1.0;
                const double q = clamp01(qSnr * qGrad * qPhase * qModel);

                CurvaturePoint p{};
                p.kappa = static_cast<float>(kappa);
                p.confidence = static_cast<float>(q);
                p.weight = effectiveWeight(static_cast<float>(q), params.curvatureWeight,
                                           params.confidenceThreshold);
                p.kMag = static_cast<float>(kMag);
                p.nx = static_cast<float>(nX);
                p.ny = static_cast<float>(nY);
                p.nz = static_cast<float>(nZ);
                out[o] = p;
            }
        }
    }
    return true;
}

}  // namespace portal::hcr
