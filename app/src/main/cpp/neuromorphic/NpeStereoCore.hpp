// NpeStereoCore.hpp
// ============================================================================
// IVANNA — Motor NPE neuromórfico para la RUTA B (módulo Magisk / audioserver)
// ============================================================================
// El NPE (NHO + pool LIF + banco de envolventes coclear + inhibición lateral + compresión OHC + AGC) vivía SOLO en
// la app (jni/ivanna_npe_jni.cpp, Ruta A). Con el módulo instalado y la app procesando por omega_effect, el NPE no
// existía en la cadena: sus controles no tenían efecto. Esta clase es la misma cadena por muestra, sin lo que no es
// seguro en audioserver (mutex de métricas, std::clock, AutonomousBrain, scope, manifold): RT-safe, sin
// asignaciones. Reutiliza NHOEngine, LIFPool32 y BiquadEnvelopeBank tal cual.
//
// Flujo por muestra (idéntico al de Ruta A):
//   x → envolventes (cues L,T,S,R) → LIF(spikes) ; NHO(x) → inhibición lateral (spikes/32, cue S)
//     → compresión OHC (cue L) → ensanche M/S por cue S → AGC lento (10 ms/300 ms, paso acotado)
//     → master gain → rodilla suave 0.8→1.0
//   Mezcla con el original por `fade` (20 ms): encender/apagar sin clic; apagado y fade 0 = BIT-EXACTO.
// ============================================================================
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "nho_engine.hpp"
#include "lif_neuron_pool.hpp"
#include "biquad_envelope_bank.hpp"

namespace ivanna::neuromorphic {

// F2/486 (labor grande, motor double): plantilla con default float +
// alias. NpeStereoCore = float histórico bit-idéntico;
// NpeStereoCoreD = núcleo double (lo usa FusedBrain). La SEÑAL (NHO,
// OHC, M/S, AGC, rodilla, fade) es Scalar. El plano NEURAL/CONTROL
// queda float por diseño: BiquadEnvelopeBank extrae los cues en float
// (sus salidas son valores de control) y LIFPool32 simula las neuronas
// en float (su salida es un conteo de espigas, no audio).
template <typename Scalar = float>
class NpeStereoCoreT {
public:
    void prepare(float sampleRate) noexcept {
        sr_ = (std::isfinite(sampleRate) && sampleRate > 8000.0f) ? sampleRate : 48000.0f;
        envBank_.init(static_cast<uint32_t>(sr_));
        ivannanpe::LIFParams lp;
        lp.sample_rate = static_cast<float>(sr_);
        lifPool_.reset(lp);
        aAtt_  = Scalar(1) - std::exp(Scalar(-1) / (Scalar(0.010) * sr_));
        aRel_  = Scalar(1) - std::exp(Scalar(-1) / (Scalar(0.300) * sr_));
        aInhib_ = Scalar(1) - std::exp(Scalar(-1) / (Scalar(0.003) * sr_));
        aOhc_ = Scalar(1) - std::exp(Scalar(-1) / (Scalar(0.010) * sr_));
        fadeStep_ = Scalar(1) / (Scalar(0.020) * sr_);
        reset();
        nho_.set_harmonic_gain(harmonic_);
    }

    void reset() noexcept {
        nho_.reset();
        envBank_.reset();
        agcGain_ = Scalar(1); rms_ = Scalar(0); fade_ = Scalar(0); desired_ = Scalar(1); agcTick_ = 0;
        inhibSm_ = Scalar(1);
        ohcSm_ = Scalar(1);
    }

    /// Hilo de audio, al inicio del bloque. Rangos = los de Ruta A.
    void setParams(bool enabled, float harmonicGain, float lateralInhib, float ohcCompression, float masterGainDb) noexcept {
        enabled_ = enabled;
        if (std::isfinite(harmonicGain)) { harmonic_ = std::clamp(static_cast<Scalar>(harmonicGain), Scalar(0), Scalar(2)); nho_.set_harmonic_gain(harmonic_); }
        if (std::isfinite(lateralInhib))  lateral_ = std::clamp(static_cast<Scalar>(lateralInhib), Scalar(0), Scalar(1));
        if (std::isfinite(ohcCompression)) ohc_ = std::clamp(static_cast<Scalar>(ohcCompression), Scalar(0), Scalar(1));
        if (std::isfinite(masterGainDb))   masterLin_ = std::pow(Scalar(10), std::clamp(static_cast<Scalar>(masterGainDb), Scalar(-24), Scalar(12)) * Scalar(0.05));
    }

    bool   isActive() const noexcept { return enabled_ || fade_ > Scalar(0); }
    Scalar fade()     const noexcept { return fade_; }
    Scalar agcGain()  const noexcept { return agcGain_; }
    /// 518-V1 (F1): compensación del AGC (makeup). El AGC normaliza la
    /// salida a kAgcTargetDb (−18 dB RMS): un tono a −3 dBFS pierde
    /// −12.03 dB medido (ley AGC confirmada a 0.06 dB) y un tono a −40 dBFS
    /// se BOOSTEA +11.37 dB (tope ×4). Esa normalización obliga al trim P8
    /// de +14.652 dB, que recorta el 29.7% de las muestras (medido). El AGC
    /// es control interno (punto de operación coclear), no nivel de salida:
    /// con el makeup, la salida conserva el nivel y solo quedan OHC/NHO/
    /// lateral/M-S (la coloración). El AGC sigue corriendo (su estado y su
    /// telemetría no cambian); el makeup es su inverso exacto por muestra
    /// (1/agcGain_, aplicado DESPUÉS de la rodilla para que la rodilla vea
    /// la señal atenuada, como antes). Default OFF (legado/tests intactos);
    /// la cadena fusionada lo enciende (FusedBrain::prepare).
    void setAgcMakeup(bool on) noexcept { agcMakeup_ = on; }
    /// 518-V1-B2: suavizado del control de inhibición lateral. La
    /// inhibición es el ÚNICO control del NPE que se aplica crudo por
    /// muestra: inhib = 1 − lateral·(spikes/32), con `spikes` un conteo
    /// entero 0..32 que salta de muestra a muestra (las LIF disparan
    /// discretas) → el audio se multiplica por un dither de ganancia de
    /// ±0.6% por espiga → ruido de banda ancha THD+N −57.43 dB medido
    /// (LAT_ONLY: armónicos ≤ −124 dB, todo el residuo es banda ancha).
    /// El AGC (taus 10/300 ms, paso acotado), el fade (20 ms) y los
    /// parámetros del NHO (slew 0.002/muestra) ya suavizan sus controles;
    /// la inhibición era la excepción. El suavizado (un polo, tau 3 ms)
    /// promedia ~144 muestras de dither y conserva la inhibición MEDIA
    /// (el efecto pretendido: reducción de ganancia con la actividad
    /// neural, que vive en escala de envolvente, ≥10 ms). Default OFF
    /// (legado/tests intactos); la cadena fusionada lo enciende
    /// (FusedBrain::prepare), como el makeup F1.
    void setSmoothInhib(bool on) noexcept { smoothInhib_ = on; }
    /// 518-V1-B2: suavizado de la ganancia OHC. La ganancia OHC usa el
    /// cue L crudo (suma de envolventes con ataque 0.001/muestra y
    /// release 0.010/muestra): para un tono estacionario el cue L sigue
    /// teniendo rizado a 2f (|seno| rectificado) → la ganancia OHC se
    /// modula a 2f → bandas laterales en 3f (H3) y 5f (H5). Medido:
    /// OHC_ONLY @1 kHz H3 −79.20 dB; @100 Hz el rizado a 200 Hz domina
    /// (DEFAULT H5 −56.11 dB). El sonsonoridad de un tono estacionario
    /// NO pulsa a 2f: el rizado es artefacto del detector, no señal.
    /// Polo de 10 ms (= ataque del AGC): a 120 Hz (rizado del tono de
    /// 60 Hz del bitono SMPTE) atenúa −17.6 dB; la IMD del NPE es
    /// OHC-dominante (OHC_ONLY −46.49 dB; NHO −85.68 dB; lateral
    /// suavizado −106.44 dB) y con 3 ms solo llegaba a −54.32 dB, así
    /// que el polo OHC es más lento que el de inhibición (3 ms). La
    /// ganancia DC es 1: conserva la compresión media. Default OFF;
    /// la cadena fusionada lo enciende.
    void setSmoothOhc(bool on) noexcept { smoothOhc_ = on; }
    /// Espigas LIF del último bloque (telemetría / pruebas): prueba de que la red neuronal realmente corre.
    int   lastSpikes() const noexcept { return lastSpikes_; }

    void process(Scalar* L, Scalar* R, int n) noexcept {
        if (L == nullptr || R == nullptr || n <= 0) return;
        if (!enabled_ && fade_ <= Scalar(0)) { return; }                 // bypass bit-exacto
        int spikesBlock = 0;
        for (int i = 0; i < n; ++i) {
            fade_ = enabled_ ? std::min(Scalar(1), fade_ + fadeStep_) : std::max(Scalar(0), fade_ - fadeStep_);
            const Scalar xL = L[i], xR = R[i];
            // Cues en float (plano de control): el banco de envolventes
            // recibe la muestra casteada y devuelve cues float.
            const ivanna::PerceptualCues cues = envBank_.extract(static_cast<float>(xL), static_cast<float>(xR));

            std::array<float, 32> currents{};
            for (int b = 0; b < ivanna::BEB_BANDS; ++b) {
                const float iL = envBank_.envL[b] * 0.05f;
                const float iR = envBank_.envR[b] * 0.05f;
                currents[b * 4 + 0] = iL;
                currents[b * 4 + 1] = iR;
                currents[b * 4 + 2] = static_cast<float>(iL * harmonic_ * Scalar(0.5));
                currents[b * 4 + 3] = static_cast<float>(iR * harmonic_ * Scalar(0.5));
            }
            const int spikes = lifPool_.tick(currents);
            spikesBlock += spikes;

            Scalar yL, yR;
            nho_.process_sample(xL, xR, yL, yR);

            const Scalar inhibRaw = std::clamp(Scalar(1) - lateral_ * (static_cast<Scalar>(spikes) / Scalar(32)), Scalar(0.2), Scalar(1));
            // 518-V1-B2: suavizado del control (ver setSmoothInhib).
            Scalar inhib = inhibRaw;
            if (smoothInhib_) {
                inhibSm_ += aInhib_ * (inhibRaw - inhibSm_);
                inhib = inhibSm_;
            }
            yL *= inhib; yR *= inhib;

            if (ohc_ > Scalar(0)) {
                Scalar g = Scalar(1) / (Scalar(1) + ohc_ * static_cast<Scalar>(cues.L) * Scalar(4));
                // 518-V1-B2: suavizado de la ganancia OHC (ver setSmoothOhc).
                if (smoothOhc_) {
                    ohcSm_ += aOhc_ * (g - ohcSm_);
                    g = ohcSm_;
                }
                yL *= g; yR *= g;
            }
            {   // ensanche M/S dirigido por el cue espacial
                const Scalar mid = Scalar(0.5) * (yL + yR), side = Scalar(0.5) * (yL - yR);
                const Scalar w = Scalar(1) + Scalar(0.3) * static_cast<Scalar>(cues.S);
                yL = mid + side * w; yR = mid - side * w;
            }
            // AGC: envolvente del programa (no de la onda) y paso por muestra acotado
            const Scalar inst = Scalar(0.5) * (std::fabs(yL) + std::fabs(yR));
            rms_ += (inst > rms_ ? aAtt_ : aRel_) * (inst - rms_);
            // log10/pow solo cada 16 muestras (la envolvente tiene tau >= 10 ms): ~16x menos CPU en audioserver.
            if ((agcTick_++ & 15u) == 0u) {
                const Scalar rmsDb = Scalar(20) * std::log10(std::max(rms_, Scalar(1.0e-6)));
                desired_ = std::pow(Scalar(10), (kAgcTargetDb - rmsDb) * Scalar(0.05));
            }
            agcGain_ = std::clamp(agcGain_ + std::clamp(kAgcRate * Scalar(0.0004) * (desired_ - agcGain_), Scalar(-0.0005), Scalar(0.0005)), Scalar(0.25), Scalar(4));
            yL *= agcGain_ * masterLin_; yR *= agcGain_ * masterLin_;

            auto knee = [](Scalar x) {
                const Scalar a = std::fabs(x);
                // Padé [5/4] tanh (ivanna::nho_tanh, |err|<2e-5) en vez de std::tanh:
                // la rodilla se evalúa 2 veces por muestra y std::tanh es trascendental
                // costoso; la aproximación es inaudible y quita presión al DSP.
                return a <= Scalar(0.8) ? x : std::copysign(Scalar(0.8) + Scalar(0.2) * ivanna::nho_tanh((a - Scalar(0.8)) * Scalar(5)), x);
            };
            yL = knee(yL); yR = knee(yR);
            if (!std::isfinite(yL)) yL = xL;
            if (!std::isfinite(yR)) yR = xR;
            // 518-V1 (F1): makeup del AGC (ver setAgcMakeup): cancela
            // exactamente la normalización a −18 dB RMS sin tocar la
            // rodilla (que ya vio la señal atenuada) ni OHC/NHO.
            if (agcMakeup_) {
                const Scalar makeup = Scalar(1) / std::max(agcGain_, Scalar(1.0e-6));
                yL *= makeup; yR *= makeup;
            }
            L[i] = xL + fade_ * (yL - xL);
            R[i] = xR + fade_ * (yR - xR);
        }
        lastSpikes_ = spikesBlock;
    }

private:
    static constexpr Scalar kAgcTargetDb = Scalar(-18.0);
    static constexpr Scalar kAgcRate     = Scalar(0.3);
    ivanna::NHOEngineT<Scalar> nho_;
    ivannanpe::LIFPool32       lifPool_;
    ivanna::BiquadEnvelopeBank envBank_;
    Scalar sr_ = Scalar(48000), aAtt_ = Scalar(0), aRel_ = Scalar(0), fadeStep_ = Scalar(0);
    Scalar aInhib_ = Scalar(0);  // 518-V1-B2: polo del suavizado de inhibición (tau 3 ms)
    Scalar aOhc_ = Scalar(0);  // 518-V1-B2: polo del suavizado de ganancia OHC (tau 10 ms)
    bool   enabled_ = false;
    bool   agcMakeup_ = false;  // 518-V1 (F1): compensar el AGC (solo cadena fusionada)
    bool   smoothInhib_ = false;  // 518-V1-B2: suavizar la inhibición lateral (solo cadena fusionada)
    bool   smoothOhc_ = false;  // 518-V1-B2: suavizar la ganancia OHC (solo cadena fusionada)
    Scalar inhibSm_ = Scalar(1);  // 518-V1-B2: estado del suavizado de inhibición
    Scalar ohcSm_ = Scalar(1);  // 518-V1-B2: estado del suavizado de ganancia OHC
    Scalar harmonic_ = Scalar(0.2), lateral_ = Scalar(0.2), ohc_ = Scalar(0.3), masterLin_ = Scalar(1);
    Scalar agcGain_ = Scalar(1), rms_ = Scalar(0), fade_ = Scalar(0), desired_ = Scalar(1);
    uint32_t agcTick_ = 0;
    int   lastSpikes_ = 0;
};

using NpeStereoCore = NpeStereoCoreT<float>;
using NpeStereoCoreD = NpeStereoCoreT<double>;

}  // namespace ivanna::neuromorphic
