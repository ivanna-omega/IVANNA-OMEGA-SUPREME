// CausalPhaseTransport.cpp — PHA-6 V2, Ley V (LTF-OC, §2). FRENTE 5.
// Implementación de la maquinaria de transporte de fase y orden causal.
// Sin alloc/lock/IO/JNI. Ver el .hpp para el contrato y el alcance en la 520
// (plan N0: FIR causal + crossfade entre planes de igual estructura; el plan
// N0 no modula retardos — esta clase publica los retardos con slew limitado
// y el renderer los aplica).

#include "CausalPhaseTransport.hpp"

namespace portal::hcr {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

float clampFinite(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

// softplus(x) = log(1 + exp(x)), con corte para no desbordar exp().
float softplus(float x) noexcept {
    if (x > 20.0f) return x;         // log(1+e^x) ≈ x
    if (x < -20.0f) return 0.0f;    // ≈ 0
    return std::log1p(std::exp(x));
}

bool signatureSane(const CausalSignature& sig) noexcept {
    if (!std::isfinite(sig.tauDirectSec) || sig.tauDirectSec < 0.0f ||
        sig.tauDirectSec > kHcrMaxDelaySec)
        return false;
    if (!std::isfinite(sig.deltaMinSec) || sig.deltaMinSec < 0.0f ||
        sig.deltaMinSec > kHcrMaxDelaySec)
        return false;
    if (sig.earlyCount > kHcrMaxEarlyReflections) return false;
    if (!std::isfinite(sig.envelope) || sig.envelope < 0.0f || sig.envelope > 1.0f)
        return false;
    if (!std::isfinite(sig.trajectory)) return false;
    for (uint32_t i = 0; i < sig.earlyCount; ++i) {
        if (!std::isfinite(sig.tauEarlySec[i]) || sig.tauEarlySec[i] < 0.0f ||
            sig.tauEarlySec[i] > kHcrMaxDelaySec)
            return false;
    }
    return true;
}
}  // namespace

void CausalPhaseTransport::configure(const TransportConfig& cfg) noexcept {
    if (std::isfinite(cfg.sampleRateHz) && cfg.sampleRateHz > 0.0f)
        config_.sampleRateHz = cfg.sampleRateHz;
    if (std::isfinite(cfg.maxSlewSecPerSec) && cfg.maxSlewSecPerSec > 0.0f)
        config_.maxSlewSecPerSec = cfg.maxSlewSecPerSec;
    if (std::isfinite(cfg.maxAccelSecPerSec2) && cfg.maxAccelSecPerSec2 > 0.0f)
        config_.maxAccelSecPerSec2 = cfg.maxAccelSecPerSec2;
    config_.phaseTransport = clamp01(cfg.phaseTransport);
    config_.causalOrder = clamp01(cfg.causalOrder);
}

void CausalPhaseTransport::reset() noexcept {
    currentDirect_ = 0.0f;
    currentEarly_.fill(0.0f);
    velocityDirect_ = 0.0f;
    velocityEarly_.fill(0.0f);
    phaseAcc_.fill(0.0f);
    phasePrevWrapped_.fill(0.0f);
    phaseSeen_.fill(0);
    crossfade_ = 1.0f;
    crossfadeDone_ = 0;
    ambiguous_ = false;
    target_ = CausalSignature{};
}

void CausalPhaseTransport::reset(const CausalSignature& sig) noexcept {
    reset();
    if (!signatureSane(sig)) {
        ambiguous_ = true;
        return;
    }
    CausalSignature sane = sig;
    enforceOrder(sane, config_.causalOrder);
    target_ = sane;
    currentDirect_ = sane.tauDirectSec;
    for (uint32_t i = 0; i < sane.earlyCount; ++i) currentEarly_[i] = sane.tauEarlySec[i];
}

bool CausalPhaseTransport::setTarget(const CausalSignature& sig) noexcept {
    if (!signatureSane(sig)) {
        // Escena ambigua: estabilidad primero, se conserva la señal
        // original (objetivo anterior intacto, fase intacta).
        ambiguous_ = true;
        return false;
    }
    CausalSignature sane = sig;
    enforceOrder(sane, config_.causalOrder);
    target_ = sane;
    ambiguous_ = false;
    return true;
}

bool CausalPhaseTransport::requestPlan(const CausalSignature& sig) noexcept {
    if (!signatureSane(sig)) {
        ambiguous_ = true;
        return false;
    }
    if (!plansCompatible(target_, sig)) {
        // Estructuras distintas: el crossfade no es compatible; no se
        // cambia el plan. La fase y el objetivo vigente quedan intactos.
        return false;
    }
    CausalSignature sane = sig;
    enforceOrder(sane, config_.causalOrder);
    target_ = sane;
    ambiguous_ = false;
    crossfade_ = 0.0f;
    crossfadeDone_ = 0;
    return true;
}

double CausalPhaseTransport::slewStep(double current, double target, double& velocity,
                                      double dt) const noexcept {
    const double slew = static_cast<double>(effectiveSlewSecPerSec());
    const double accel = static_cast<double>(config_.maxAccelSecPerSec2);
    const double remaining = target - current;
    const double dist = std::fabs(remaining);
    if (dist == 0.0 && velocity == 0.0) return current;
    const double dir = remaining > 0.0 ? 1.0 : (remaining < 0.0 ? -1.0 : 0.0);
    // Frenado trapezoidal en TIEMPO DISCRETO: la velocidad que aún permite
    // parar exactamente en el objetivo es la raíz de v² + 2·A·dt·v − 2·A·d
    // = 0, es decir v* = √(2·A·d + (A·dt)²) − A·dt. La curva continua
    // √(2·A·d) acumula (A·dt)² de exceso en v² por muestra (~1.6e-5 al
    // final de un frenado largo) y la llegada pone la velocidad a cero de
    // golpe — un salto de aceleración = zipper. El tope dist/dt impide
    // sobrepasar el objetivo.
    const double adt = accel * dt;
    const double vAllow = std::sqrt(2.0 * accel * dist + adt * adt) - adt;
    double desired = dir * std::min(slew, vAllow);
    const double vNoOvershoot = dist / dt;
    if (std::fabs(desired) > vNoOvershoot) desired = dir * vNoOvershoot;
    // Aceleración limitada: |d²τ/dt²| ≤ A_τ.
    const double dvMax = accel * dt;
    double dv = desired - velocity;
    dv = dv < -dvMax ? -dvMax : (dv > dvMax ? dvMax : dv);
    velocity += dv;
    double next = current + velocity * dt;
    // Guarda: por redondeo discreto el paso podría cruzar el objetivo con
    // velocidad residual < 2·A·dt; en ese caso quedarse en el objetivo.
    if ((dir > 0.0 && next > target) || (dir < 0.0 && next < target)) {
        next = target;
        velocity = 0.0;
    }
    return next;
}

void CausalPhaseTransport::advance(uint32_t frames) noexcept {
    if (frames == 0) return;
    const double dt = 1.0 / static_cast<double>(config_.sampleRateHz);
    const uint32_t total = crossfadeSamplesTotal();
    for (uint32_t n = 0; n < frames; ++n) {
        currentDirect_ = slewStep(currentDirect_, target_.tauDirectSec, velocityDirect_, dt);
        for (uint32_t i = 0; i < target_.earlyCount; ++i)
            currentEarly_[i] =
                slewStep(currentEarly_[i], target_.tauEarlySec[i], velocityEarly_[i], dt);
        if (crossfade_ < 1.0f) {
            ++crossfadeDone_;
            crossfade_ = total == 0 ? 1.0f
                                    : clampFinite(static_cast<float>(crossfadeDone_) /
                                                      static_cast<float>(total),
                                                  0.0f, 1.0f);
        }
    }
}

float CausalPhaseTransport::effectiveSlewSecPerSec() const noexcept {
    // Control 14: 100 → slew base (máxima continuidad); 0 → doble de base.
    return config_.maxSlewSecPerSec * (2.0f - config_.phaseTransport / 100.0f);
}

float CausalPhaseTransport::effectiveOrderMarginSec(float deltaMinSec) const noexcept {
    // Control 15: margen = Δ_min + extra (hasta +0.5 ms a causalOrder 100).
    if (!std::isfinite(deltaMinSec) || deltaMinSec < 0.0f) deltaMinSec = 0.0f;
    return deltaMinSec + kHcrOrderMarginExtraSec * (config_.causalOrder / 100.0f);
}

float CausalPhaseTransport::orderViolationSec(const CausalSignature& sig) const noexcept {
    float worst = 0.0f;
    const float margin = effectiveOrderMarginSec(sig.deltaMinSec);
    for (uint32_t i = 0; i < sig.earlyCount && i < kHcrMaxEarlyReflections; ++i) {
        const float need = sig.tauDirectSec + margin;
        const float v = need - sig.tauEarlySec[i];
        if (v > worst) worst = v;
    }
    return worst;
}

uint32_t CausalPhaseTransport::enforceOrder(CausalSignature& sig, float causalOrder) noexcept {
    uint32_t fixed = 0;
    const float extra = kHcrOrderMarginExtraSec * clamp01(causalOrder) / 100.0f;
    const float margin = (std::isfinite(sig.deltaMinSec) && sig.deltaMinSec >= 0.0f
                              ? sig.deltaMinSec
                              : 0.0f) +
                         extra;
    const float need = sig.tauDirectSec + margin;
    for (uint32_t i = 0; i < sig.earlyCount && i < kHcrMaxEarlyReflections; ++i) {
        if (sig.tauEarlySec[i] < need) {
            sig.tauEarlySec[i] = need;
            ++fixed;
        }
    }
    return fixed;
}

float CausalPhaseTransport::currentTauEarlySec(uint32_t i) const noexcept {
    if (i >= kHcrMaxEarlyReflections) return 0.0f;
    return currentEarly_[i];
}

float CausalPhaseTransport::targetTauEarlySec(uint32_t i) const noexcept {
    if (i >= kHcrMaxEarlyReflections) return 0.0f;
    return target_.tauEarlySec[i];
}

float CausalPhaseTransport::currentDelaySamplesEarly(uint32_t i) const noexcept {
    return currentTauEarlySec(i) * config_.sampleRateHz;
}

uint32_t CausalPhaseTransport::crossfadeSamplesTotal() const noexcept {
    // Duración del crossfade: base 5 ms escalada por el control 14
    // (80 → 4 ms; 0 → 0, cambio inmediato pero sin salto de fase porque el
    // acumulador es continuo; 100 → 5 ms).
    const float sec = kHcrBaseCrossfadeSec * (config_.phaseTransport / 100.0f);
    const float samples = sec * config_.sampleRateHz;
    if (!std::isfinite(samples) || samples <= 0.0f) return 0;
    return static_cast<uint32_t>(samples + 0.5f);
}

float CausalPhaseTransport::unwrapPhase(uint32_t route, float wrappedRad) noexcept {
    if (route >= kHcrMaxPhaseRoutes) return 0.0f;
    if (!std::isfinite(wrappedRad)) return phaseAcc_[route];
    if (phaseSeen_[route] == 0) {
        // Primera muestra: el acumulador parte de la fase medida, sin salto.
        phaseAcc_[route] = wrappedRad;
        phasePrevWrapped_[route] = wrappedRad;
        phaseSeen_[route] = 1;
        return phaseAcc_[route];
    }
    // Delta envuelta a (−π, π]: nunca se interpola fase envuelta, solo se
    // acumula su delta desenvuelta.
    float d = wrappedRad - phasePrevWrapped_[route];
    while (d > kPi) d -= kTwoPi;
    while (d <= -kPi) d += kTwoPi;
    phaseAcc_[route] += d;
    phasePrevWrapped_[route] = wrappedRad;
    return phaseAcc_[route];
}

float CausalPhaseTransport::phase(uint32_t route) const noexcept {
    if (route >= kHcrMaxPhaseRoutes) return 0.0f;
    return phaseAcc_[route];
}

float CausalPhaseTransport::groupDelayFromUnwrapped(float phiA, float phiB, float omegaA,
                                                    float omegaB) noexcept {
    if (!std::isfinite(phiA) || !std::isfinite(phiB) || !std::isfinite(omegaA) ||
        !std::isfinite(omegaB))
        return 0.0f;
    const float dOmega = omegaB - omegaA;
    if (dOmega == 0.0f) return 0.0f;
    return -(phiB - phiA) / dOmega;  // τ_group = −∂φ/∂ω
}

float CausalPhaseTransport::wrappedDelta(float phiB, float phiA) noexcept {
    if (!std::isfinite(phiA) || !std::isfinite(phiB)) return 0.0f;
    float d = phiB - phiA;
    while (d > kPi) d -= kTwoPi;
    while (d <= -kPi) d += kTwoPi;
    return d;
}

float CausalPhaseTransport::orderLoss(const CausalSignature& sig, float causalOrder) noexcept {
    float loss = 0.0f;
    const float extra = kHcrOrderMarginExtraSec * clamp01(causalOrder) / 100.0f;
    const float margin = (std::isfinite(sig.deltaMinSec) && sig.deltaMinSec >= 0.0f
                              ? sig.deltaMinSec
                              : 0.0f) +
                         extra;
    for (uint32_t i = 0; i < sig.earlyCount && i < kHcrMaxEarlyReflections; ++i) {
        // softplus(τ_direct − τ_early + margen): 0 si el orden se respeta
        // con holgura, crece suave si se viola; sin discontinuidad.
        // El argumento va en MILISEGUNDOS: en segundos saturaría el codo
        // del softplus (~0.69 por reflexión aun con el orden perfecto).
        loss += softplus((sig.tauDirectSec - sig.tauEarlySec[i] + margin) * 1000.0f);
    }
    return loss;
}

float CausalPhaseTransport::phaseLoss(float dPhaseActual, float dPhaseDesired,
                                      float weight) noexcept {
    if (!std::isfinite(dPhaseActual) || !std::isfinite(dPhaseDesired) ||
        !std::isfinite(weight))
        return 0.0f;
    return weight * std::fabs(dPhaseActual - dPhaseDesired);
}

float CausalPhaseTransport::delayLoss(float groupDelayActual, float groupDelayDesired,
                                      float weight) noexcept {
    if (!std::isfinite(groupDelayActual) || !std::isfinite(groupDelayDesired) ||
        !std::isfinite(weight))
        return 0.0f;
    return weight * std::fabs(groupDelayActual - groupDelayDesired);
}

}  // namespace portal::hcr
