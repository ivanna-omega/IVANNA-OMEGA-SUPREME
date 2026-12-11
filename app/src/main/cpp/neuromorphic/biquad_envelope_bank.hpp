// © 2026 Luis Uriel Pimentel Pérez — GORE TNS. All rights reserved.
#pragma once

/*
 * BiquadEnvelopeBank — 8 bandas IIR O(1) para extracción de cues perceptuales
 * Reemplaza NeuroCochlear Manifold + Volterra H2 O(K²)
 *
 * NOTA: usa BandBiquad (float, Direct Form II Transposed) distinto del
 * ivanna::Biquad de dsp_types.h (double, Direct Form I) para evitar colisión.
 *
 * INTEGRACIÓN PhaseOracle:
 *   phase_oracle_velocity() (state[1] del KalmanCúbico) es un detector de
 *   transitorios O(1) por sample. Se mezcla con el transient IIR:
 *     T_refined = lerp(T_iir, T_kalman, KALMAN_BLEND)
 *   donde KALMAN_BLEND=0.35 — el Kalman refina sin dominar.
 */

#include <cmath>
#include <algorithm>
#include <cstdint>

// C linkage to phase_oracle.cpp — zero overhead, same TU visibility as JNI
extern "C" float phase_oracle_velocity();
extern "C" float phase_oracle_tick(float measurement);

namespace ivanna {

static constexpr float KALMAN_BLEND = 0.35f;  // PhaseOracle weight in T_refined

static constexpr int BEB_BANDS = 8;
static constexpr float BEB_FREQS[BEB_BANDS] = {
    80.f, 200.f, 500.f, 1000.f, 2000.f, 4000.f, 8000.f, 16000.f
};

// ── BandBiquad: Direct Form II Transposed, templado ──────────────────────────
// F2/486: BandBiquadT<float> es el histórico (NPE / BiquadEnvelopeBank,
// plano de control) y BandBiquadT<double> el del banco Γ de Φ (señal).
// El alias BandBiquad sigue siendo float: los llamadores legacy no cambian.
template <typename Scalar = float>
struct BandBiquadT {
    Scalar b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    Scalar s1 = 0, s2 = 0;

    void set_bandpass(Scalar fc, Scalar fs, Scalar Q = Scalar(1.5)) noexcept {
        const Scalar w0    = Scalar(2) * Scalar(3.141592653589793) * fc / fs;
        const Scalar sinw  = std::sin(w0);
        const Scalar cosw  = std::cos(w0);
        const Scalar alpha = sinw / (Scalar(2) * Q);
        const Scalar inv   = Scalar(1) / (Scalar(1) + alpha);
        b0 =  (sinw * Scalar(0.5)) * inv;
        b1 =  Scalar(0);
        b2 = -b0;
        a1 = -Scalar(2) * cosw * inv;
        a2 = (Scalar(1) - alpha) * inv;
    }

    inline Scalar tick(Scalar x) noexcept {
        const Scalar y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }

    void reset() noexcept { s1 = s2 = Scalar(0); }
};

using BandBiquad = BandBiquadT<float>;
using BandBiquadD = BandBiquadT<double>;

// ── Cues perceptuales ─────────────────────────────────────────────────────────
struct PerceptualCues {
    float L = 0.f;   // loudness
    float T = 0.f;   // transients
    float S = 0.f;   // spatial (L-R diff)
    float R = 0.f;   // residual texture (high bands)
};

// ── BiquadEnvelopeBank ────────────────────────────────────────────────────────
class BiquadEnvelopeBank {
public:
    BandBiquad filtersL[BEB_BANDS];
    BandBiquad filtersR[BEB_BANDS];

    float envL[BEB_BANDS]     = {};
    float envR[BEB_BANDS]     = {};
    float prevEnvL[BEB_BANDS] = {};

    float env_attack  = 0.001f;
    float env_release = 0.010f;
    // Constantes de tiempo de la envolvente en ms (AUDITORÍA 3MUSES
    // PARTE 3, 2026-12-10): env_attack/env_release son coeficientes POR
    // MUESTRA. Fijos a 0.001/0.010, a 48k son τ ≈ 20.8 ms / 2.08 ms,
    // pero a 192k corrían 4× más rápido en tiempo real (5.2 / 0.52 ms).
    // init() los deriva de fs con estas τ en ms, así el comportamiento
    // en ms es invariante con la tasa; a 48k los valores son los
    // históricos (1−exp(−1/(τ·fs)): 0.0009995 / 0.0099502).
    static constexpr float kEnvAttackTauMs  = 20.8333f;  // ≈1000 muestras @48k
    static constexpr float kEnvReleaseTauMs = 2.08333f;  // ≈100 muestras @48k

    void init(uint32_t sr) noexcept {
        const float fs = (sr >= 8000u) ? static_cast<float>(sr) : 48000.0f;
        // Coeficientes por muestra desde τ en ms (invariantes en ms).
        env_attack  = 1.0f - std::exp(-1.0f / (kEnvAttackTauMs  * 0.001f * fs));
        env_release = 1.0f - std::exp(-1.0f / (kEnvReleaseTauMs * 0.001f * fs));
        for (int b = 0; b < BEB_BANDS; ++b) {
            filtersL[b].set_bandpass(BEB_FREQS[b], fs);
            filtersR[b].set_bandpass(BEB_FREQS[b], fs);
        }
        reset();
    }

    void reset() noexcept {
        for (int b = 0; b < BEB_BANDS; ++b) {
            filtersL[b].reset(); filtersR[b].reset();
            envL[b] = envR[b] = prevEnvL[b] = 0.f;
        }
    }

    PerceptualCues extract(float xL, float xR) noexcept {
        float loudness = 0.f, transient = 0.f, residual = 0.f, lr_diff = 0.f;

        for (int b = 0; b < BEB_BANDS; ++b) {
            const float bL = filtersL[b].tick(xL);
            const float bR = filtersR[b].tick(xR);
            const float eL = std::fabs(bL);
            const float eR = std::fabs(bR);

            prevEnvL[b] = envL[b];
            envL[b] += ((eL > envL[b]) ? env_attack : env_release) * (eL - envL[b]);
            envR[b] += ((eR > envR[b]) ? env_attack : env_release) * (eR - envR[b]);

            loudness  += envL[b] + envR[b];
            transient += std::max(0.f, envL[b] - prevEnvL[b]);
            if (b >= 5) residual += envL[b] + envR[b];
            lr_diff   += std::fabs(envL[b] - envR[b]);
        }

        constexpr float INV = 1.f / (2.f * BEB_BANDS);

        // PhaseOracle refinement of transient cue:
        // state[1] (velocity = audio derivative) is a faster, O(1) transient
        // detector that bypasses envelope attack lag. Blend at KALMAN_BLEND.
        const float vel = phase_oracle_tick((xL + xR) * 0.5f);
        const float abs_vel = vel < 0.f ? -vel : vel;
        // Soft-normalize con la escala CALIBRADA del puente
        // (phase_oracle_bridge.hpp: |vel| pico ≈ 39 en un ataque 0→0.8,
        // cue ≈ 0.97; medida host PhaseKalman3 @96 kHz). La escala vieja
        // 1/5000 era del filtro anterior (DT=1/384000, state[1]=1000
        // fantasma) y MATABA el cue (ataque real daba 0.008 — ver
        // phase_oracle.cpp: "antes 1/5000 mataba el cue"): el refinado
        // Kalman aportaba ~0.3% en vez del 35% diseñado. Con 1/40 el
        // ataque 0→0.8 da t_kalman ≈ 0.97 como calibra el puente.
        // NOTA DE TASA: state[1] es velocidad en unidades/s (el núcleo
        // usa dt real), pero el Kalman global se inicializa con dt fijo
        // 1/96000 (phase_oracle.cpp kalmanInit) aunque el stream sea
        // 48k/192k: la escala 1/40 es la calibrada a ese dt. Cablear la
        // fs real al Kalman global es trabajo pendiente (el global lo
        // comparten NPE, HyperState y pd_engine: hay que decidir un
        // único dueño de su dt).
        const float x = abs_vel * (1.0f / 40.0f);
        const float x2 = x * x;
        const float t_kalman = x * (27.f + x2) / (27.f + 9.f * x2);  // fast tanh
        const float t_iir = transient * INV * 4.f;
        const float t_refined = t_iir * (1.f - KALMAN_BLEND) + t_kalman * KALMAN_BLEND;

        return { loudness*INV, t_refined, lr_diff*INV, residual/6.f };
    }

    PerceptualCues process_block(const float* inL, const float* inR, int n) noexcept {
        PerceptualCues acc{};
        for (int i = 0; i < n; ++i) {
            const PerceptualCues c = extract(inL[i], inR[i]);
            acc.L += c.L; acc.T += c.T; acc.S += c.S; acc.R += c.R;
        }
        const float inv = (n > 0) ? 1.f/n : 0.f;
        return { acc.L*inv, acc.T*inv, acc.S*inv, acc.R*inv };
    }
};

} // namespace ivanna
