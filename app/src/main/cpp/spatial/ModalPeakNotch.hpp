// ModalPeakNotch.hpp
// ============================================================================
// IVANNA — Notch modal estrecho para el pico de sala P1 (171.5 Hz).
// ============================================================================
// Compensa la resonancia modal más fuerte de la sala de Esse (triple
// coincidencia axial (4,0,0)+(0,7,0)+(0,0,3) en 171.5 Hz a 20 °C, M1
// VERIFICADO — FISICA-NUEVA-MATEMATICA.md §1/§15; espec. en
// living_room::modalNotchSpec). Un solo biquad peaking RBJ por canal
// (L/R con los mismos coeficientes, estados separados), Q ≈ 26.4
// (171.5 Hz / ancho modal 6.5 Hz).
//
// Por qué un biquad dedicado y no la RoomCorrectionEq: la corrección de
// sala existente es de 10 bandas de octava (Q ≈ 1.41) y su propio
// RoomProbe.hpp declara que corrige balance tonal amplio, "no modos de
// sala estrechos ni la fase". Un pico de 6.5 Hz de ancho en 171.5 Hz
// (entre las bandas de 125 y 250 Hz) no cabe en esas bandas: un corte
// en 125/250 Hz recortaría 90–350 Hz de ancho. El notch estrecho es la
// única forma de cubrir el 171.5 Hz sin tocar los vecinos 147/196 Hz.
//
//   · CUT-ONLY: la ganancia se acota a [−12, 0] dB; un realce se clampa
//     a 0 (nunca realza un modo). Ganancia 0 = bypass BIT-EXACTO: no se
//     toca una muestra ni se ejecuta un biquad.
//   · La ganancia objetivo se desliza a 0.25 dB por bloque (como
//     RoomCorrectionEq): aplicar o quitar el corte no hace clic.
//   · Un peaking con ganancia negativa tiene |H| ≤ 1 en toda frecuencia:
//     el notch solo puede atenuar, nunca realzar ni saturar.
//   · FAIL-CLOSED: frecuencia o Q inválidas → inactivo; sin prominencia
//     medida (ganancia 0) el notch no existe. La profundidad es la
//     prominencia MEDIDA (M-1, barrido ESS); nada audible sin ABX de Esse.
// RT-safe: sin asignaciones ni locks (los objetivos se leen como valores
// en applyControls; el camino por bloque solo toca estado local).
// ============================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace ivanna::dsp {

class ModalPeakNotch {
public:
    static constexpr double kSlewDbPerBlock = 0.25;
    static constexpr double kMinGainDb = -12.0;
    static constexpr double kMaxGainDb = 0.0;

    void prepare(double sampleRate) noexcept {
        sr_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 &&
               sampleRate <= 384000.0)
                  ? sampleRate
                  : 48000.0;
        reset();
    }

    void reset() noexcept {
        curGainDb_ = 0.0;
        tgtGainDb_ = 0.0;
        x1L_ = x2L_ = y1L_ = y2L_ = 0.0;
        x1R_ = x2R_ = y1R_ = y2R_ = 0.0;
        active_ = false;
        coeffsValid_ = false;
    }

    /// Objetivo del notch: frecuencia (Hz), Q y ganancia (dB, cut-only).
    /// Ganancia > 0 se clampa a 0; frecuencia fuera de [20, 20000] Hz o
    /// Q fuera de [0.5, 50] → inactivo (fail-closed). Hilo de control.
    void setTarget(double freqHz, double q, double gainDb) noexcept {
        if (!std::isfinite(freqHz) || !std::isfinite(q) ||
            !std::isfinite(gainDb) || freqHz < 20.0 || freqHz > 20000.0 ||
            q < 0.5 || q > 50.0) {
            tgtGainDb_ = 0.0;
            coeffsValid_ = false;
            return;
        }
        freqHz_ = freqHz;
        q_ = q;
        tgtGainDb_ = std::clamp(gainDb, kMinGainDb, kMaxGainDb);
        computeCoeffs(curGainDb_);
        coeffsValid_ = true;
    }

    bool isActive() const noexcept { return active_; }
    double currentGainDb() const noexcept { return curGainDb_; }
    double targetGainDb() const noexcept { return tgtGainDb_; }
    double freqHz() const noexcept { return freqHz_; }

    void process(double* L, double* R, int n) noexcept {
        if (L == nullptr || R == nullptr || n <= 0) return;
        // Slew de la ganancia hacia el objetivo (0.25 dB por bloque).
        if (std::fabs(tgtGainDb_ - curGainDb_) > 1.0e-4) {
            curGainDb_ += std::clamp(tgtGainDb_ - curGainDb_,
                                     -kSlewDbPerBlock, kSlewDbPerBlock);
            if (coeffsValid_) computeCoeffs(curGainDb_);
        }
        const bool any = coeffsValid_ && std::fabs(curGainDb_) > 1.0e-3;
        if (!any) {
            if (active_) {
                active_ = false;
                x1L_ = x2L_ = y1L_ = y2L_ = 0.0;
                x1R_ = x2R_ = y1R_ = y2R_ = 0.0;
            }
            return;  // bypass bit-exacto
        }
        active_ = true;
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(L[i])) L[i] = 0.0;
            if (!std::isfinite(R[i])) R[i] = 0.0;
            const double xl = L[i], xr = R[i];
            const double yl = b0_ * xl + b1_ * x1L_ + b2_ * x2L_ -
                              a1_ * y1L_ - a2_ * y2L_;
            const double yr = b0_ * xr + b1_ * x1R_ + b2_ * x2R_ -
                              a1_ * y1R_ - a2_ * y2R_;
            x2L_ = x1L_; x1L_ = xl; y2L_ = y1L_; y1L_ = yl;
            x2R_ = x1R_; x1R_ = xr; y2R_ = y1R_; y1R_ = yr;
            L[i] = std::isfinite(yl) ? yl : 0.0;
            R[i] = std::isfinite(yr) ? yr : 0.0;
        }
    }

    void process(float* L, float* R, int n) noexcept {
        if (L == nullptr || R == nullptr || n <= 0) return;
        if (static_cast<int>(wrapL_.size()) < n) {
            wrapL_.resize(static_cast<size_t>(n));
            wrapR_.resize(static_cast<size_t>(n));
        }
        for (int i = 0; i < n; ++i) {
            wrapL_[static_cast<size_t>(i)] = static_cast<double>(L[i]);
            wrapR_[static_cast<size_t>(i)] = static_cast<double>(R[i]);
        }
        const bool wasActive = active_;
        process(wrapL_.data(), wrapR_.data(), n);
        if (!wasActive && !active_) return;  // bypass bit-exacto
        for (int i = 0; i < n; ++i) {
            L[i] = static_cast<float>(wrapL_[static_cast<size_t>(i)]);
            R[i] = static_cast<float>(wrapR_[static_cast<size_t>(i)]);
        }
    }

private:
    // Coeficientes peaking RBJ (Audio EQ Cookbook) para la ganancia dada.
    void computeCoeffs(double gainDb) noexcept {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * freqHz_ / sr_;
        const double alpha = std::sin(w0) / (2.0 * q_);
        const double a0 = 1.0 + alpha / A;
        b0_ = (1.0 + alpha * A) / a0;
        b1_ = (-2.0 * std::cos(w0)) / a0;
        b2_ = (1.0 - alpha * A) / a0;
        a1_ = (-2.0 * std::cos(w0)) / a0;
        a2_ = (1.0 - alpha / A) / a0;
    }

    static constexpr double kPi = 3.14159265358979323846;
    double sr_ = 48000.0;
    double freqHz_ = 171.5;
    double q_ = 26.4;
    double curGainDb_ = 0.0;
    double tgtGainDb_ = 0.0;
    double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0, a1_ = 0.0, a2_ = 0.0;
    double x1L_ = 0.0, x2L_ = 0.0, y1L_ = 0.0, y2L_ = 0.0;
    double x1R_ = 0.0, x2R_ = 0.0, y1R_ = 0.0, y2R_ = 0.0;
    bool active_ = false;
    bool coeffsValid_ = false;
    std::vector<double> wrapL_, wrapR_;
};

}  // namespace ivanna::dsp
