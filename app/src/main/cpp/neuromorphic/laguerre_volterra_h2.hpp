// ─────────────────────────────────────────────────────────────────────────────
// laguerre_volterra_h2.hpp — Física 4: Volterra Laguerre H2 (P=6, α=0.9983).
// Resuelve la sintonía a 68.5 Hz (14.6 ms) del Genezi en tiempo real con solo
// 6 filtros IIR de Laguerre (α = 0.9983 → τ = 12.5 ms) y una matriz simétrica de 6×6 (21 coeficientes activos, ~35 MAC/muestra). Paquete
// FISICA_NUEVA_CONSOLIDADA (Esse, 2026-11-18). Header-only, RT-safe.
//
// §18-2 (v2.5.517) — ESTA CLASE NO ES RUTA DE PRODUCCIÓN. La ruta de
// producción es NewPhysicsEngine::processKlippelBlock (ley canónica
// klippelSplScale). El único uso de esta clase fuera del header es el test
// LaguerreVolterra68Hz (test_new_physics_consolidated.cpp:99): aquí vive
// como referencia/test, no como camino de audio.
// DOBLE LEY DOCUMENTADA: levelScale = clamp((SPL−72)/28, 0.25, 1.35)
// diverge de la ley canónica del engine (10^((SPL−85)/20), H2 ∝ s,
// H3 ∝ s²): a 100 dB el engine aplica 5.62× más H2 y 31.62× más H3 que
// esta clase; a 85 dB, 2.15×. PUNTO DE CALIBRACIÓN que decide: a 85 dB SPL
// (nivel de referencia del ajuste Klippel) la ley del engine da 1.0 exacto
// —el kernel tal como se ajustó— mientras esta ley da 0.464 (infra-aplica
// el kernel en su propio nivel de ajuste). Por eso el engine es canónico.
// PROTOCOLO PARA DECIDIR LA LEY FÍSICA ξ(L) (pendiente de medición, sin
// él NO se unifica por la fuerza): señal = tono 68.5 Hz a amplitud
// conocida; SPL = 72/85/100 dB medidos en el punto de escucha (3 m,
// Genezi); criterio = H2 medido (2º armónico re fundamental) en dB re
// fondo de escala frente a la predicción de cada ley; gana la ley con
// error < 1 dB en los tres niveles. Sin esa medición, ambas leyes quedan
// como están y la divergencia queda fijada por LevelLawCalibrationPoint517.
//
// NOTA DE CONSISTENCIA: la recurrencia del banco (u[m] = α·(u[m]−u[m−1]) +
// u[m−1] previo) es LA MISMA que usa tools/genezi_calibrate.py al ajustar
// los 21 coeficientes — el fit y el runtime comparten la base exacta; no
// cambiar una sin la otra.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace ivanna::newphys {

// Kernel Volterra H2 ortogonalizado en base de Laguerre de orden P=6.
// A 48 kHz con polo alpha=0.9983 (τ = 12.5 ms por polo), el banco de 6
// secciones cubre un horizonte de ~140 ms (la sección de orden 5 concentra
// el 95 % de su energía en 140 ms; el periodo del bass-reflex 68.5 Hz es
// 14.6 ms, así que cubre ~9.6 ciclos) con ~35 MAC/muestra. El valor viejo
// (α=0.92 → "~25 ms") era falso bajo su propia fórmula: 0.92 da τ=0.25 ms
// (§18-3, v2.5.517).
class LaguerreVolterraH2 {
public:
    static constexpr int kOrder = 6;
    static constexpr int kTriCount = (kOrder * (kOrder + 1)) / 2; // 21

    void prepare(float sampleRate) noexcept {
        sampleRate_ = (sampleRate >= 8000.0f && sampleRate <= 384000.0f) ? sampleRate : 48000.0f;
        // Escalar polo para mantener constante temporal física (~12.5 ms por polo) invariante a SR
        const double tau = 0.0125;
        alpha_ = static_cast<float>(std::exp(-1.0 / (tau * sampleRate_)));
        sqrtOneMinusA2_ = std::sqrt(std::max(1e-6f, 1.0f - alpha_ * alpha_));

        // Pasa-bajos complementario a 1.5 kHz para aislar la banda donde vive H2 (60-450 Hz)
        const double w0 = 2.0 * M_PI * 1500.0 / sampleRate_;
        lpCoef_ = static_cast<float>(1.0 - std::exp(-w0));
        reset();
    }

    void reset() noexcept {
        for (int ch = 0; ch < 2; ++ch) {
            u_[ch].fill(0.0f);
            lpState_[ch] = 0.0f;
        }
    }

    // Carga los 21 coeficientes triangulares medidos del Genezi (o identidad si nulos)
    bool loadCoefficients(const float* tri21L, const float* tri21R, float maxAllowedAbs = 1.5f) noexcept {
        if (!tri21L || !tri21R) return false;
        float normL = 0.0f, normR = 0.0f;
        for (int i = 0; i < kTriCount; ++i) {
            if (!std::isfinite(tri21L[i]) || !std::isfinite(tri21R[i])) return false;
            if (std::abs(tri21L[i]) > maxAllowedAbs || std::abs(tri21R[i]) > maxAllowedAbs) return false;
            normL += std::abs(tri21L[i]);
            normR += std::abs(tri21R[i]);
        }
        // Limite análogo a puerta IVK1: A^2 * sum|h2| <= 0.35
        if (normL > 0.35f || normR > 0.35f) return false;

        std::memcpy(k2_[0].data(), tri21L, kTriCount * sizeof(float));
        std::memcpy(k2_[1].data(), tri21R, kTriCount * sizeof(float));
        hasKernel_ = (normL > 1e-7f || normR > 1e-7f);
        return true;
    }

    void clearKernel() noexcept {
        k2_[0].fill(0.0f);
        k2_[1].fill(0.0f);
        hasKernel_ = false;
    }

    bool hasKernel() const noexcept { return hasKernel_; }

    // Ley de nivel legacy de esta clase (NO canónica, §18-2): factor de
    // excursión ξ(L) aproximado (M1 de Σ). La ley canónica de producción
    // es NewPhysicsEngine::klippelSplScale. Ver cabecera del archivo.
    static float levelScale(float splDb) noexcept {
        return std::clamp((splDb - 72.0f) / 28.0f, 0.25f, 1.35f);
    }

    // Procesa in-place un bloque estéreo. Con mix<=0 o sin kernel es no-op bit-exacto.
    float processBlock(float* L, float* R, int n, float mix, float splDb) noexcept {
        if (!hasKernel_ || mix <= 1e-6f || n <= 0) return 0.0f;
        mix = std::clamp(mix, 0.0f, 1.0f);

        // Escalamiento físico con nivel (M1 de Σ): la excursión ξ(L) crece sobre ~78 dB SPL
        const float effMix = mix * levelScale(splDb);

        float peakCorr = 0.0f;
        float* chans[2] = {L, R};

        for (int c = 0; c < 2; ++c) {
            float* xbuf = chans[c];
            auto& u = u_[c];
            const auto& k = k2_[c];
            float lp = lpState_[c];

            for (int nIdx = 0; nIdx < n; ++nIdx) {
                const float x = xbuf[nIdx];
                // Aislar banda de excursión del cono (< 1.5 kHz)
                lp += lpCoef_ * (x - lp);

                // Banco recursivo de Laguerre (6 modos ortogonales)
                float prevU = u[0];
                u[0] = sqrtOneMinusA2_ * lp + alpha_ * u[0];
                for (int m = 1; m < kOrder; ++m) {
                    const float curPrev = u[m];
                    u[m] = alpha_ * (u[m] - u[m - 1]) + prevU;
                    prevU = curPrev;
                }

                // Forma cuadrática simétrica: y2 = Σ_{i<=j} mult * k[idx] * u[i] * u[j]
                float y2 = 0.0f;
                int idx = 0;
                for (int i = 0; i < kOrder; ++i) {
                    const float ui = u[i];
                    y2 += k[idx++] * ui * ui;
                    for (int j = i + 1; j < kOrder; ++j) {
                        y2 += 2.0f * k[idx++] * ui * u[j];
                    }
                }

                // Tope suave para garantizar Ω0 (nunca clipar ni degradar)
                const float corr = std::clamp(y2 * effMix, -0.25f, 0.25f);
                peakCorr = std::max(peakCorr, std::abs(corr));
                const float out = x + corr;
                xbuf[nIdx] = softCeil(out);
            }
            lpState_[c] = lp;
        }
        return peakCorr;
    }

private:
    static float softCeil(float x) noexcept {
        constexpr float kCeiling = 0.98855f;
        constexpr float kKnee = 0.97f * kCeiling;
        const float ax = std::abs(x);
        if (ax <= kKnee) return x;
        const float over = (ax - kKnee) / (kCeiling - kKnee);
        const float y = kKnee + (kCeiling - kKnee) * (over / (1.0f + over));
        return (x >= 0.0f) ? y : -y;
    }

    float sampleRate_ = 48000.0f;
    // Defaults coherentes con prepare() a 48 kHz (τ = 12.5 ms): las mismas
    // expresiones que prepare(), así un objeto sin prepare() arranca con el
    // polo real bit-idéntico (no una aproximación). El 0.92 viejo (τ = 0.25 ms)
    // era un default muerto y engañoso (§18-3): prepare() siempre lo
    // sobrescribía, pero un objeto sin prepare() corría con otro banco.
    float alpha_ = static_cast<float>(std::exp(-1.0 / (0.0125 * 48000.0)));
    float sqrtOneMinusA2_ = std::sqrt(std::max(1e-6f, 1.0f - alpha_ * alpha_));
    float lpCoef_ = 0.18f;
    bool hasKernel_ = false;

    std::array<std::array<float, kOrder>, 2> u_{};
    std::array<float, 2> lpState_{};
    std::array<std::array<float, kTriCount>, 2> k2_{};
};

} // namespace ivanna::newphys
