// TransducerReserveModel.cpp — PHA-6 V2 LBPRF (§2) + §8, PASO 6 (§17).
// Ver TransducerReserveModel.hpp para el contrato, las fórmulas y las
// advertencias Genezi. Matemática verbatim del spec; sin alloc, sin lock,
// sin IO. El SafetyLimiter independiente queda al final y no vive aquí.
//
// Nota sobre SpeakerLimit::reserveDb: es la reserva que el autor del perfil
// ya dejó dentro de maxPeakDbfs/maxRmsDbfs al escribir el perfil; este
// modelo NO la vuelve a restar (doble contabilidad). El margen que sí se
// aplica aquí es el del control 30 (portal_reserve_margin, default 70 %).

#include "TransducerReserveModel.hpp"

#include <algorithm>

namespace portal::hcr {

namespace {

[[nodiscard]] float clampF(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

[[nodiscard]] float sanitizeLevel(float v) noexcept {
    if (!std::isfinite(v) || v < 0.0f) return 0.0f;
    return v;
}

// Cap de headroom en silencio: evita +inf en los logaritmos y mantiene los
// números de telemetría acotados. 120 dB está muy por encima de cualquier
// headroom operativo real.
inline constexpr float kHeadroomCapDb = 120.0f;

[[nodiscard]] float headroomFromRatio(float allowed, float current,
                                    float dbFactor) noexcept {
    if (current <= 0.0f) return kHeadroomCapDb;
    if (allowed <= 0.0f) return -kHeadroomCapDb;
    const float db = dbFactor * std::log10(allowed / current);
    return clampF(db, -kHeadroomCapDb, kHeadroomCapDb);
}

}  // namespace

TransducerReserveModel::TransducerReserveModel(const SpeakerLimit& limits,
                                               float ambientC,
                                               float tauThS) noexcept
    : ambientC_(kHcrReserveAmbientC), tauThS_(kHcrReserveDefaultTauThS) {
    setAmbientC(ambientC);
    setThermalTau(tauThS);
    setLimits(limits);
    reset();
}

void TransducerReserveModel::setLimits(const SpeakerLimit& limits) noexcept {
    limits_ = limits;
    // Fail-closed: un perfil nunca puede pedir más de 0 dBFS de pico, ni un
    // RMS por encima del pico, ni excursión/THD/temperatura imposibles.
    limits_.maxPeakDbfs = clampF(limits_.maxPeakDbfs, -60.0f, 0.0f);
    limits_.maxRmsDbfs =
        clampF(limits_.maxRmsDbfs, -60.0f, limits_.maxPeakDbfs);
    if (!std::isfinite(limits_.excursionProxyMax) ||
        limits_.excursionProxyMax <= 0.0f) {
        limits_.excursionProxyMax = 1.0f;
    } else {
        limits_.excursionProxyMax =
            clampF(limits_.excursionProxyMax, 1.0e-3f, 10.0f);
    }
    if (!std::isfinite(limits_.thermalMaxC)) {
        limits_.thermalMaxC = 85.0f;
    } else {
        limits_.thermalMaxC = clampF(limits_.thermalMaxC, 40.0f, 150.0f);
    }
    if (!std::isfinite(limits_.thdMax) || limits_.thdMax < 0.0f) {
        limits_.thdMax = 0.01f;
    } else {
        limits_.thdMax = clampF(limits_.thdMax, 0.0f, 1.0f);
    }
    peakUmax0_ = std::pow(10.0f, limits_.maxPeakDbfs / 20.0f);
    powerMax0_ = std::pow(10.0f, limits_.maxRmsDbfs / 10.0f);
    refreshDerived();
}

void TransducerReserveModel::setThermalTau(float tauThS) noexcept {
    tauThS_ = (!std::isfinite(tauThS) || tauThS <= 0.0f)
                  ? kHcrReserveDefaultTauThS
                  : clampF(tauThS, 0.1f, 3600.0f);
}

void TransducerReserveModel::setAmbientC(float ambientC) noexcept {
    ambientC_ = std::isfinite(ambientC) ? clampF(ambientC, -20.0f, 60.0f)
                                        : kHcrReserveAmbientC;
    refreshDerived();
}

void TransducerReserveModel::setReserveMargin(float marginPercent) noexcept {
    reserveMargin_ = clampF(marginPercent, 0.0f, 100.0f);
    refreshDerived();
}

void TransducerReserveModel::reset() noexcept {
    state_ = HcrReserveState{};
    blockPowerLinear_ = 0.0f;
    state_.temperatureC = ambientC_;
    state_.confidence = kHcrReserveDefaultConfidence;
    refreshDerived();
}

float TransducerReserveModel::thermalFactor() const noexcept {
    const float span = limits_.thermalMaxC - ambientC_;
    if (span <= 0.0f) return state_.temperatureC < limits_.thermalMaxC ? 1.0f : 0.0f;
    return clampF((limits_.thermalMaxC - state_.temperatureC) / span, 0.0f, 1.0f);
}

float TransducerReserveModel::steadyStateTempC(float powerLinear) const noexcept {
    if (powerMax0_ <= 0.0f) return ambientC_;
    return ambientC_ + (limits_.thermalMaxC - ambientC_) * (powerLinear / powerMax0_);
}

void TransducerReserveModel::update(float peakLinear, float rmsLinear,
                                    float dtS) noexcept {
    const float peak = sanitizeLevel(peakLinear);
    const float rms = sanitizeLevel(rmsLinear);
    blockPowerLinear_ = rms * rms;  // potencia RMS del bloque (corto plazo)

    // Excursión y distorsión: instantáneas del bloque (el pico manda).
    // x_n = pico / U_max,0; el límite que se le aplica es excursionProxyMax.
    state_.excursionProxy = peakUmax0_ > 0.0f ? peak / peakUmax0_ : 0.0f;
    const float r = limits_.excursionProxyMax > 0.0f
                        ? state_.excursionProxy / limits_.excursionProxyMax
                        : 0.0f;
    state_.distortion = limits_.thdMax * r * r;

    // Potencia y temperatura: integración de primer orden (spec §2).
    // α = Δt/τ_th recortado a [0, 1] para que un dt grande no diverja.
    // T_ss usa la potencia del BLOQUE P[k] (fórmula verbatim del spec);
    // P_n del estado es el promedio suavizado (telemetría). Alimentar T_ss
    // con la potencia ya suavizada filtraría dos veces y subestimaría el
    // calentamiento.
    if (std::isfinite(dtS) && dtS > 0.0f) {
        const float alpha = clampF(dtS / tauThS_, 0.0f, 1.0f);
        const float pTarget = rms * rms;
        state_.powerLinear += alpha * (pTarget - state_.powerLinear);
        if (state_.powerLinear < 0.0f) state_.powerLinear = 0.0f;
        const float tSs = steadyStateTempC(blockPowerLinear_);
        state_.temperatureC += alpha * (tSs - state_.temperatureC);
    }
    refreshDerived();
}

float TransducerReserveModel::allowedPeak(float freqHz) const noexcept {
    (void)freqHz;  // Plano en ω sin perfil medido (ver header).
    return peakUmax0_ * std::sqrt(thermalFactor());
}

float TransducerReserveModel::allowedPower() const noexcept {
    return powerMax0_ * thermalFactor();
}

float TransducerReserveModel::allowedExcursion(float freqHz) const noexcept {
    (void)freqHz;  // Plano en ω sin perfil medido (ver header).
    return limits_.excursionProxyMax;
}

float TransducerReserveModel::allowedThd() const noexcept {
    return limits_.thdMax;
}

float TransducerReserveModel::headroomDb() const noexcept {
    return state_.headroomDb;
}

float TransducerReserveModel::reserveDb() const noexcept {
    return state_.reserveDb;
}

float TransducerReserveModel::allowGain() const noexcept {
    const float g = std::pow(10.0f, state_.reserveDb / 20.0f);
    return clampF(g, 0.0f, 1.0f);
}

float TransducerReserveModel::clampGain(float requestedLinearGain) const noexcept {
    if (std::isnan(requestedLinearGain) || requestedLinearGain <= 0.0f) {
        return 0.0f;
    }
    // +inf ⇒ allowGain (min() natural); un boost finito pedido ⇒ allowGain.
    return std::min(requestedLinearGain, allowGain());
}

float TransducerReserveModel::clampSample(float sample, float freqHz) const noexcept {
    if (!std::isfinite(sample)) return 0.0f;
    const float limit = allowedPeak(freqHz);
    return clampF(sample, -limit, limit);
}

void TransducerReserveModel::refreshDerived() noexcept {
    // Headroom por restricción, en dB, desde el punto de operación actual.
    const float peakNow = state_.excursionProxy * peakUmax0_;
    const float headU = headroomFromRatio(allowedPeak(), peakNow, 20.0f);
    // Potencia: manda el máximo entre la suavizada térmica y el bloque.
    const float powerNow = std::max(state_.powerLinear, blockPowerLinear_);
    const float headP = headroomFromRatio(allowedPower(), powerNow, 10.0f);
    const float headX = headroomFromRatio(limits_.excursionProxyMax,
                                          state_.excursionProxy, 20.0f);
    // D_n = D_max · r² ⇒ headroom de distorsión = 20·log10(D_max / D_n).
    // Con r = 0 (silencio) D_n = 0 ⇒ cap de +120 dB.
    const float headD = headroomFromRatio(limits_.thdMax, state_.distortion, 20.0f);
    state_.headroomDb = std::min(std::min(headU, headP), std::min(headX, headD));

    // Reserva: solo se puede usar (100 − margen)% del headroom en dB.
    // Con headroom ≤ 0 no hay nada que reservar: reserveDb = headroomDb.
    state_.reserveDb = state_.headroomDb > 0.0f
                           ? state_.headroomDb * (1.0f - reserveMargin_ / 100.0f)
                           : state_.headroomDb;

    state_.overLimit = state_.headroomDb < 0.0f ? 1u : 0u;

    // Tier térmico por fracción del salto ambiente→máximo: < 0.7 frío,
    // < 0.9 templado, resto caliente.
    const float span = limits_.thermalMaxC - ambientC_;
    const float frac = span > 0.0f
                           ? (state_.temperatureC - ambientC_) / span
                           : (state_.temperatureC >= limits_.thermalMaxC ? 1.0f : 0.0f);
    state_.thermalTier = frac < 0.7f ? 0u : (frac < 0.9f ? 1u : 2u);
}

}  // namespace portal::hcr
