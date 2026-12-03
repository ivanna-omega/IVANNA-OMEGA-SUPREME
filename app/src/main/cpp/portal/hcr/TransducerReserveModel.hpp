// TransducerReserveModel.hpp — PHA-6 V2 Reserva Física del Transductor
// (LBPRF §2 + §8, PASO 6 §17) + tests de aceptación T021/T022 (§12).
//
// Estado físico por altavoz n (spec §2, verbatim):
//     z_n = { T_n, x_n, P_n, D_n, H_n, Q_conf,n }
//     |u_n| ≤ U_max,n(ω,T_n)   P_n ≤ P_max,n
//     x_n ≤ X_max,n(ω)         D_n(ω,L,T_n) ≤ D_max,n
//     T_n[k+1] = T_n[k] + Δt/τ_th · (T_ss(P_n[k]) − T_n[k])
//     Sin kernel medido: K_n = identidad.
//     El controlador NO compensa un límite físico aumentando la excursión.
//     El SafetyLimiter independiente queda al final (no es de este frente;
//     este modelo lo alimenta, no lo sustituye).
//
// Límites del perfil: portal::hcr::SpeakerLimit (PortalHcrTypes.hpp).
//   U_max,0 = 10^(maxPeakDbfs/20)          (pico lineal, 0 dBFS = 1.0)
//   P_max,0 = 10^(maxRmsDbfs/10)           (potencia lineal, 0 dBFS = 1.0)
//   X_max   = excursionProxyMax            (proxy normalizado, default 1.0)
//   D_max   = thdMax                       (THD lineal, default 0.01 = 1 %)
//
// Derating térmico (conservador, sin constantes nuevas inventadas):
//   T_ss(P) = T_amb + (T_max − T_amb) · (P / P_max,0)
//   factor(T) = clamp((T_max − T) / (T_max − T_amb), 0, 1)
//   U_max(T) = U_max,0 · sqrt(factor(T))   P_max(T) = P_max,0 · factor(T)
// En T = T_amb el factor es 1 (sin derating); en T = T_max es 0 (ganancia
// permitida 0: fail-closed). P por encima de P_max,0 empuja T_ss por encima
// de T_max y el modelo cierra la ganancia en vez de compensar con excursión.
//
// Dependencia en frecuencia: SIN perfil medido los límites son PLANOS en ω
// (el límite del perfil aplica a toda frecuencia). La API recibe freqHz para
// que un perfil N4 medido pueda enchufar límites por frecuencia sin cambiar
// los call sites. Ningún valor Genezi (§14) se codifica como límite
// operativo certificado: 68.5 Hz es candidato de modelo (no medición HCR),
// ±2 mm es referencia no certificada (el proxy de excursión sigue
// normalizado a excursionProxyMax = 1.0) y H2/H3 quedan sin kernel medido:
// la corrección no lineal es identidad bit-exacta (T022).
//
// Confianza Q_conf,n: 0.5 con límites genéricos/default (modelo sin medir);
// 1.0 solo con perfil N4 + kernel medido del transductor concreto, que NO
// existe en la 520. La distorsión D_n es un PROXY conservador
// (D_n = D_max · r², r = excursión normalizada), no una medición: sin kernel
// medido D no se puede predecir de forma independiente, así que el límite
// que manda en la práctica es el de excursión; D ≤ D_max queda garantizado
// para toda salida permitida (r ≤ 1 ⇒ D_n ≤ D_max).
//
// Reserva (control 30, portal_reserve_margin, default 70):
//   reserveDb = headroomDb · (1 − margin/100)   (headroom > 0; si no, = headroom)
// Es el headroom GASTABLE en dB: el presupuesto que un eventual boost
// (fuera de este modelo, gated por N2 + headroom medido) podría gastar.
//   allowGain = min(1, 10^(reserveDb/20)): atenuación de seguridad. Vale 1
//   siempre que el punto de operación esté dentro de los límites (la
//   ganancia 1 ya preserva el 100 % del headroom, así que el margen no
//   atenúa en operación normal) y < 1 solo para devolver la señal al
//   límite duro cuando se excede. NUNCA > 1: este modelo no entrega boost.
//   Sin headroom medido no hay boost (M8); el boost del control 22 vive
//   fuera de este modelo y pasa por allowGain()/clampGain().
//
// RT: update() se llama UNA vez por bloque (no por muestra) con el pico y el
// RMS del bloque; todas las consultas son const noexcept, sin alloc/lock/IO.
// La construcción / setLimits() / setReserveMargin() es fuera de RT.
//
// Genezi §14: geneziConservativeLimit() devuelve los defaults conservadores
// de SpeakerLimit. NINGÚN valor Genezi es un límite operativo certificado
// sin confirmación del transductor concreto (ver nota al pie del archivo).

#pragma once

#include <cmath>
#include <cstdint>

#include "PortalHcrTypes.hpp"  // portal::hcr::SpeakerLimit

namespace portal::hcr {

// ── Constantes ───────────────────────────────────────────────────────────────
inline constexpr float kHcrReserveAmbientC = 25.0f;    // T_amb default (°C)
inline constexpr float kHcrReserveDefaultTauThS = 10.0f;  // τ_th default (s)
// Sin medir: τ_th de bobina típico en segundos; es un default conservador
// de modelo, NO una medición del Genezi. Ajustable con setThermalTau().
inline constexpr float kHcrReserveDefaultConfidence = 0.5f;  // Q_conf sin medir
inline constexpr float kHcrReserveMeasuredConfidence = 1.0f;  // Q_conf con N4
// 68.5 Hz (§14): CANDIDATO de modelo del bass-reflex Genezi, no medición HCR
// ni límite operativo. Se expone solo como referencia documental.
inline constexpr float kGeneziPortTuningHzCandidate = 68.5f;

// ── Estado observable por altavoz (POD, para telemetría) ────────────────────
struct HcrReserveState {
    float temperatureC = kHcrReserveAmbientC;  // T_n
    float excursionProxy = 0.0f;              // x_n (normalizado a X_max)
    float powerLinear = 0.0f;                 // P_n (lineal, 0 dBFS = 1.0)
    float distortion = 0.0f;                  // D_n (proxy THD lineal)
    float headroomDb = 0.0f;                  // H_n: dB al límite más duro
    float reserveDb = 0.0f;                   // H_n tras reservar el margen
    float confidence = kHcrReserveDefaultConfidence;  // Q_conf,n
    uint32_t thermalTier = 0;  // 0 frío, 1 templado, 2 caliente (ver .cpp)
    uint32_t overLimit = 0;    // 1 si algún límite está excedido ahora mismo
};

// ── TransducerReserveModel ───────────────────────────────────────────────────
class TransducerReserveModel {
public:
    // limits: perfil del altavoz (SpeakerLimit). ambientC: T_amb. tauThS: τ_th.
    // Valores no finitos o τ_th ≤ 0 se sustituyen por los defaults (fail-closed).
    explicit TransducerReserveModel(const SpeakerLimit& limits,
                                    float ambientC = kHcrReserveAmbientC,
                                    float tauThS = kHcrReserveDefaultTauThS) noexcept;

    // --- Reconfiguración (fuera de RT) --------------------------------------
    void setLimits(const SpeakerLimit& limits) noexcept;
    void setThermalTau(float tauThS) noexcept;      // τ_th > 0, si no default
    void setAmbientC(float ambientC) noexcept;      // T_amb finita, si no 25 °C
    // Margen de reserva 0..100 (control 30, portal_reserve_margin, default 70).
    // Fuera de rango o NaN ⇒ se recorta a [0, 100].
    void setReserveMargin(float marginPercent) noexcept;
    void reset() noexcept;  // T_n = T_amb, resto a cero, sin tocar los límites

    // --- Actualización de estado (una vez por bloque, no por muestra) -------
    // peakLinear: pico lineal del bloque (|u| máx, 0 dBFS = 1.0).
    // rmsLinear: RMS lineal del bloque. dtS: duración del bloque (s).
    // NaN/Inf/negativos se tratan como silencio (0). dtS ≤ 0 no avanza T_n.
    // La potencia P_n es el promedio suavizado de rms² (constante de tiempo
    // τ_th, la misma integración térmica); la excursión x_n es el pico del
    // bloque normalizado. El headroom de potencia usa max(P_n, RMS² del
    // bloque): el límite RMS es de corto plazo, no solo térmico — con solo
    // la potencia suavizada, un bloque a 0.9 con P_max = 0.25 pasaría sin
    // morder el límite. update() SOLO estima: nunca amplifica ni recorta
    // la señal; el recorte vive en allowGain()/clampGain()/clampSample().
    void update(float peakLinear, float rmsLinear, float dtS) noexcept;

    // --- Límites permitidos AHORA (RT, const noexcept, sin alloc) -----------
    // U_max(ω,T_n): plano en ω sin perfil medido; deratado por temperatura.
    [[nodiscard]] float allowedPeak(float freqHz = 1000.0f) const noexcept;
    // P_max(T_n): deratado por temperatura; nunca por encima de P_max,0.
    [[nodiscard]] float allowedPower() const noexcept;
    // X_max(ω): plano en ω sin perfil medido (= excursionProxyMax).
    [[nodiscard]] float allowedExcursion(float freqHz = 1000.0f) const noexcept;
    // D_max: thdMax del perfil.
    [[nodiscard]] float allowedThd() const noexcept;

    // --- Headroom / reserva / ganancia (RT) ---------------------------------
    // headroomDb: dB desde el punto de operación actual hasta el límite más
    // duro (mínimo sobre U/P/X/D). ≤ 0 ⇒ en o por encima de un límite.
    [[nodiscard]] float headroomDb() const noexcept;
    // reserveDb: headroom gastable tras reservar el margen (control 30):
    // headroom·(1 − margen/100) si headroom > 0; headroom si no.
    [[nodiscard]] float reserveDb() const noexcept;
    // allowGain: ganancia lineal permitida, en [0, 1]. NUNCA > 1. Vale 1
    // dentro de los límites; < 1 solo para devolver la señal al límite duro.
    [[nodiscard]] float allowGain() const noexcept;
    // clampGain: min(requested, allowGain), recortado a [0, 1]; NaN ⇒ 0.
    // Un boost pedido (> 1) sale como allowGain ≤ 1: sin headroom no hay boost.
    [[nodiscard]] float clampGain(float requestedLinearGain) const noexcept;
    // clampSample: recorta |muestra| a U_max(ω,T_n). freqHz plano sin medir.
    [[nodiscard]] float clampSample(float sample, float freqHz = 1000.0f) const noexcept;

    // --- Corrección no lineal (T022) -----------------------------------------
    // K_n = identidad bit-exacta en la 520: NO existe kernel medido del
    // transductor concreto ni de su rango de nivel/temperatura (§2, §14).
    // hasMeasuredKernel() es false por construcción; no hay API para
    // instalar un kernel inventado: un kernel real exige identificación
    // medida (PASO 6) y llegará con su propio tipo + validación.
    [[nodiscard]] bool hasMeasuredKernel() const noexcept { return false; }
    [[nodiscard]] float applyNonlinearCorrection(float sample) const noexcept {
        return sample;  // K_n = identidad (bit-exacta)
    }

    // --- Estado (RT) ---------------------------------------------------------
    [[nodiscard]] float temperatureC() const noexcept { return state_.temperatureC; }
    [[nodiscard]] float excursionProxy() const noexcept { return state_.excursionProxy; }
    [[nodiscard]] float powerLinear() const noexcept { return state_.powerLinear; }
    [[nodiscard]] float distortionEstimate() const noexcept { return state_.distortion; }
    [[nodiscard]] float confidence() const noexcept { return state_.confidence; }
    [[nodiscard]] uint32_t thermalTier() const noexcept { return state_.thermalTier; }
    [[nodiscard]] bool overLimit() const noexcept { return state_.overLimit != 0; }
    [[nodiscard]] const SpeakerLimit& limits() const noexcept { return limits_; }
    [[nodiscard]] float reserveMarginPercent() const noexcept { return reserveMargin_; }
    [[nodiscard]] HcrReserveState state() const noexcept { return state_; }

private:
    [[nodiscard]] float thermalFactor() const noexcept;  // ∈ [0, 1]
    [[nodiscard]] float steadyStateTempC(float powerLinear) const noexcept;
    void refreshDerived() noexcept;  // recomputa headroom/reserva/tiers

    SpeakerLimit limits_{};
    HcrReserveState state_{};
    float ambientC_ = kHcrReserveAmbientC;
    float tauThS_ = kHcrReserveDefaultTauThS;
    float reserveMargin_ = 70.0f;  // control 30, default 70
    float peakUmax0_ = 1.0f;       // 10^(maxPeakDbfs/20)
    float powerMax0_ = 1.0f;       // 10^(maxRmsDbfs/10)
    float blockPowerLinear_ = 0.0f;  // RMS² del último bloque (límite corto plazo)
};

// ── Perfil Genezi conservador (§14) ─────────────────────────────────────────
// Defaults conservadores de SpeakerLimit, SIN codificar ningún valor Genezi
// como límite certificado: 68.5 Hz es candidato de modelo, ±2 mm es
// referencia no certificada (el proxy queda normalizado a 1.0) y H2/H3 no
// tienen kernel medido. Ningún perfil Genezi se aplica a otra marca/modelo.
[[nodiscard]] inline SpeakerLimit geneziConservativeLimit() noexcept {
    return SpeakerLimit{};  // maxPeak 0 dBFS, maxRms −6 dBFS, X 1.0, 85 °C, THD 1 %
}

}  // namespace portal::hcr
