// CausalPhaseTransport.hpp — PHA-6 V2 Holografía Causal Resonante, Ley V
// (LTF-OC, §2) + controles §7.14 (portal_phase_transport) y §7.15
// (portal_causal_order). FRENTE 5, PASO 3 (§17), plan N0 activo.
//
// Firma causal de cada objeto q (§2):
//   Γ_q = { τ_direct, τ_early, Δφ(ω), τ_group(ω), a_q(t), r_q(t) }
// Restricción de orden: τ_early,i ≥ τ_direct + Δ_min,i.
// Transporte de fase: la fase de salida NO se re-inicializa al cambiar el
// plan; se mantiene un acumulador de fase CONTINUO y se limita la tasa de
// cambio de los retardos: |dτ/dt| ≤ S_τ , |d²τ/dt²| ≤ A_τ.
// La fase NUNCA se interpola envuelta entre −π y π: se usa fase desenvuelta,
// retardo de grupo y crossfade compatible. Si la escena es ambigua, la
// estabilidad manda y se conserva la señal original.
//
// ALCANCE EN LA 520 (M2): en el plan N0 el transporte se realiza como FIR
// causal + crossfade compatible entre planes de IGUAL estructura, y el plan
// N0 NO modula retardos. Esta clase implementa la maquinaria completa
// (firma, orden, acumulador continuo, slew con aceleración limitada,
// crossfade, pérdidas J_phase/J_delay/J_order) y se cablea en un paso
// posterior; el renderer es quien aplica el retardo/FIR con los valores
// que esta clase publica. Nada de lo aquí escrito mueve audio por sí solo.
//
// RT-safe: arrays de tamaño fijo, sin alloc/lock/IO/JNI en ningún método.
// Todos los métodos son noexcept. Los floats no finitos se rechazan
// (fail-closed) en setTarget/requestPlan.

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "PortalHcrTypes.hpp"

namespace portal::hcr {

// ── Constantes ───────────────────────────────────────────────────────────────
inline constexpr uint32_t kHcrMaxEarlyReflections = 8;  // τ_early por objeto
inline constexpr uint32_t kHcrMaxPhaseRoutes = 9;       // 0 = directo, 1..8 = early
// Separación mínima por defecto entre directo y primera reflexión (0.5 ms).
// Δ_min,i se determina del perfil medido (§2); sin perfil (N0) manda este
// valor más el extra del control 15 (causalOrder).
inline constexpr float kHcrDefaultDeltaMinSec = 0.0005f;
// Extra máximo de margen de orden que aporta portal_causal_order = 100.
inline constexpr float kHcrOrderMarginExtraSec = 0.0005f;
// Slew base de retardo S_τ (1 ms de retardo por segundo de audio) y
// aceleración base A_τ (10 ms/s²). Con phaseTransport = 100 el slew efectivo
// es exactamente la base (lo más estricto); con 0 es el doble (lo más laxo).
inline constexpr float kHcrBaseSlewSecPerSec = 0.001f;
inline constexpr float kHcrBaseAccelSecPerSec2 = 0.010f;
// Duración base del crossfade entre planes compatibles (5 ms a 100).
inline constexpr float kHcrBaseCrossfadeSec = 0.005f;
// Retardo máximo modelable por ruta (100 ms a cualquier fs de trabajo).
inline constexpr float kHcrMaxDelaySec = 0.100f;

// ── Firma causal Γ_q (§2) ────────────────────────────────────────────────────
struct CausalSignature {
    float tauDirectSec = 0.0f;  // primera llegada física modelada (≥ 0)
    std::array<float, kHcrMaxEarlyReflections> tauEarlySec{};  // ordenadas
    uint32_t earlyCount = 0;    // 0..kHcrMaxEarlyReflections
    float deltaMinSec = kHcrDefaultDeltaMinSec;  // Δ_min (perfil o default)
    // Envolvente y trayectoria aparente del objeto (informativas en la 520;
    // el plan N0 no las modula, pero forman parte de Γ_q).
    float envelope = 1.0f;      // a_q(t), 0..1
    float trajectory = 0.0f;    // r_q(t), posición aparente normalizada
};

// ── Configuración ────────────────────────────────────────────────────────────
// sampleRateHz y los límites S_τ/A_τ los fija el dueño del callback; los
// controles 14/15 llegan desde HcrControlsV2 (defaults del spec §7:
// phaseTransport = 80, causalOrder = 90; en el plan N0 ambos ACTIVOS).
struct TransportConfig {
    float sampleRateHz = 48000.0f;
    float maxSlewSecPerSec = kHcrBaseSlewSecPerSec;      // S_τ base
    float maxAccelSecPerSec2 = kHcrBaseAccelSecPerSec2;  // A_τ base
    float phaseTransport = 80.0f;  // control 14, 0..100
    float causalOrder = 90.0f;     // control 15, 0..100
};

// ── CausalPhaseTransport ─────────────────────────────────────────────────────
class CausalPhaseTransport {
public:
    CausalPhaseTransport() noexcept = default;

    // Configura (o reconfigura) el transporte. Los controles fuera de rango
    // se recortan a [0,100]; fs ≤ 0 o límites ≤ 0 se ignoran (se conserva lo
    // anterior). NO toca el acumulador de fase: un cambio de controles no es
    // un cambio de plan y nunca reinicia la fase.
    void configure(const TransportConfig& cfg) noexcept;

    // reset(): SOLO para inicio de stream. Pone el acumulador de fase, los
    // retardos y las velocidades a la firma dada (o a cero si no se da
    // firma). NUNCA se llama al cambiar de plan: requestPlan() conserva la
    // fase acumulada (T019).
    void reset() noexcept;
    void reset(const CausalSignature& sig) noexcept;

    // Fija el objetivo de retardos. Rechaza (false) la firma ambigua o
    // inválida — no finita, τ_direct < 0, τ_early < 0, earlyCount fuera de
    // rango, Δ_min < 0, retardo > kHcrMaxDelaySec, envolvente fuera de
    // [0,1] — y en ese caso CONSERVA el objetivo anterior y marca
    // ambiguous() (estabilidad primero, se conserva la señal original).
    // Una violación de ORDEN no es ambigüedad: se corrige con enforceOrder()
    // (las early se empujan a τ_direct + margen) y la llamada es true.
    // No reinicia la fase.
    bool setTarget(const CausalSignature& sig) noexcept;

    // Cambio de plan con crossfade: solo entre planes de IGUAL estructura
    // (mismo earlyCount). Si la estructura difiere, rechaza (false) y
    // conserva el plan vigente — un crossfade incompatible es peor que no
    // cambiar. Si acepta, arranca el crossfade y conserva el acumulador de
    // fase. Equivale a setTarget() + inicio de crossfade.
    bool requestPlan(const CausalSignature& sig) noexcept;

    // Avanza el transporte `frames` muestras: los retardos se mueven hacia
    // su objetivo con |dτ/dt| ≤ S_τ efectivo y |d²τ/dt²| ≤ A_τ efectivo
    // (velocidad limitada por muestra), y el crossfade avanza hacia 1.
    // RT-safe: bucle de tamaño fijo, sin alloc.
    void advance(uint32_t frames) noexcept;

    // ── Orden de llegadas (T018) ──────────────────────────────────────────
    // checkOrder: mayor violación de τ_early,i ≥ τ_direct + margen, en
    // segundos; 0 si el orden se respeta. El margen incluye el extra del
    // control 15. No modifica nada.
    [[nodiscard]] float orderViolationSec(const CausalSignature& sig) const noexcept;
    [[nodiscard]] bool orderRespected(const CausalSignature& sig) const noexcept {
        return orderViolationSec(sig) <= 0.0f;
    }
    // enforceOrder: empuja cada τ_early por debajo del mínimo hasta
    // τ_direct + margen. Devuelve cuántas reflexiones se corrigieron.
    // Es la única corrección que el transporte aplica por su cuenta.
    static uint32_t enforceOrder(CausalSignature& sig, float causalOrder) noexcept;
    // Estructura compatible para crossfade: mismo número de reflexiones
    // tempranas (los planes N0 son todos de igual estructura).
    [[nodiscard]] static bool plansCompatible(const CausalSignature& a,
                                              const CausalSignature& b) noexcept {
        return a.earlyCount == b.earlyCount;
    }

    // ── Fase continua (T019) ───────────────────────────────────────────────
    // unwrapPhase: alimenta una fase envuelta (−π, π] de la ruta `route`
    // (0 = directo, 1..earlyCount = early) y devuelve la fase desenvuelta
    // acumulada. El acumulador vive mientras viva el objeto: cambiar de
    // plan NO lo reinicia.
    float unwrapPhase(uint32_t route, float wrappedRad) noexcept;
    [[nodiscard]] float phase(uint32_t route) const noexcept;
    // interpolateUnwrapped: interpola sobre fase DESENVUELTA. Interpolar
    // fase envuelta entre −π y π está prohibido por el spec y no existe
    // ninguna API para ello en esta clase.
    [[nodiscard]] static float interpolateUnwrapped(float phiA, float phiB,
                                                    float t) noexcept {
        if (!(t >= 0.0f)) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        return phiA + (phiB - phiA) * t;
    }
    // Retardo de grupo a partir de fase desenvuelta: τ_group = −∂φ/∂ω.
    [[nodiscard]] static float groupDelayFromUnwrapped(float phiA, float phiB,
                                                       float omegaA, float omegaB) noexcept;
    // Salto de fase envuelta entre dos medidas consecutivas, en (−π, π].
    [[nodiscard]] static float wrappedDelta(float phiB, float phiA) noexcept;

    // ── Pérdidas de transporte (§2) ─────────────────────────────────────────
    // J_phase: |Δ_t φ_a − Δ_t φ_d| ponderado; J_delay: |τ_group,a − τ_group,d|;
    // J_order: Σ softplus((τ_direct − τ_early + margen) en ms). softplus(x) =
    // log(1+exp(x)) con corte numérico; penaliza la violación de orden sin
    // discontinuidad en el optimizador. El argumento va en milisegundos
    // porque en segundos saturaría el codo del softplus.
    [[nodiscard]] static float orderLoss(const CausalSignature& sig,
                                         float causalOrder) noexcept;
    [[nodiscard]] static float phaseLoss(float dPhaseActual, float dPhaseDesired,
                                         float weight) noexcept;
    [[nodiscard]] static float delayLoss(float groupDelayActual,
                                         float groupDelayDesired, float weight) noexcept;

    // ── Estado publicado al renderer ───────────────────────────────────────
    [[nodiscard]] float currentTauDirectSec() const noexcept { return currentDirect_; }
    [[nodiscard]] float currentTauEarlySec(uint32_t i) const noexcept;
    [[nodiscard]] float targetTauDirectSec() const noexcept { return target_.tauDirectSec; }
    [[nodiscard]] float targetTauEarlySec(uint32_t i) const noexcept;
    [[nodiscard]] uint32_t earlyCount() const noexcept { return target_.earlyCount; }
    // Retardo vigente en muestras (para construir el FIR causal: el tap del
    // directo es el primero distinto de cero; ninguna early lo precede).
    [[nodiscard]] float currentDelaySamplesDirect() const noexcept {
        return currentDirect_ * config_.sampleRateHz;
    }
    [[nodiscard]] float currentDelaySamplesEarly(uint32_t i) const noexcept;
    // Slew efectivo vigente (control 14 aplicado) y margen de orden
    // efectivo (control 15 aplicado).
    [[nodiscard]] float effectiveSlewSecPerSec() const noexcept;
    [[nodiscard]] float effectiveOrderMarginSec(float deltaMinSec) const noexcept;
    // Crossfade entre planes compatibles: 0 al arrancar el cambio, 1 al
    // completarlo; 1 cuando no hay cambio en curso.
    [[nodiscard]] float crossfade() const noexcept { return crossfade_; }
    [[nodiscard]] bool planChangeInProgress() const noexcept { return crossfade_ < 1.0f; }
    [[nodiscard]] uint32_t crossfadeSamplesTotal() const noexcept;
    // ambiguous(): la última firma fue ambigua y se está conservando la
    // señal original (estabilidad primero). Se limpia al aceptar una firma
    // válida. Mientras sea true, el renderer debe mantener el plan vigente.
    [[nodiscard]] bool ambiguous() const noexcept { return ambiguous_; }
    [[nodiscard]] const CausalSignature& target() const noexcept { return target_; }
    [[nodiscard]] const TransportConfig& config() const noexcept { return config_; }
    // Velocidad instantánea de retardo del directo (|dτ/dt| vigente).
    [[nodiscard]] float directDelayVelocity() const noexcept { return velocityDirect_; }

private:
    static float clamp01(float v) noexcept {
        if (!std::isfinite(v)) return 0.0f;
        return v < 0.0f ? 0.0f : (v > 100.0f ? 100.0f : v);
    }
    // Un paso de retardo con slew y aceleración limitados (dt = 1/fs).
    // Estado interno en DOBLE precisión: con float el paso de frenado
    // (~3e-10 s/muestra) cae por debajo del ULP de float a ~18 ms y el
    // retardo se congela con velocidad residual (T019). La I/O sigue float.
    [[nodiscard]] double slewStep(double current, double target, double& velocity,
                                  double dt) const noexcept;

    TransportConfig config_{};
    CausalSignature target_{};
    double currentDirect_ = 0.0;
    std::array<double, kHcrMaxEarlyReflections> currentEarly_{};
    double velocityDirect_ = 0.0;
    std::array<double, kHcrMaxEarlyReflections> velocityEarly_{};
    std::array<double, kHcrMaxPhaseRoutes> phaseAcc_{};
    std::array<float, kHcrMaxPhaseRoutes> phasePrevWrapped_{};
    std::array<uint32_t, kHcrMaxPhaseRoutes> phaseSeen_{};
    float crossfade_ = 1.0f;
    uint32_t crossfadeDone_ = 0;
    bool ambiguous_ = false;
};

}  // namespace portal::hcr
