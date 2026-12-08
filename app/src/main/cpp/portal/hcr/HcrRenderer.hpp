// HcrRenderer.hpp — PHA-6 V2 Holografía Causal Resonante, §9.3 / §6.2 / §6.4.
// Frente 9 (§17 PASO 3): renderer RT + máquina de degradación por tiers.
//
// API EXACTA del spec §9.3 (adaptada al contrato compartido: publishPlan
// recibe const HcrPlan& en vez de HcrPlanHandle; el cableado depende de
// esta firma, NO cambiarla):
//   bool prepare(const portal::PortalLayout&, float, uint32_t) noexcept;
//   bool publishPlan(const HcrPlan&) noexcept;
//   void process(const float* const*, float* const*, uint32_t, uint32_t,
//                uint32_t) noexcept;
//   void setBypass(bool) noexcept;
//   void reset() noexcept;
//   HcrTelemetryV2 telemetry() const noexcept;
//   bool planActive() const noexcept;
//
// RT-SAFE (reuso de la mecánica de PortalRenderer v1.0, §9.8): process()
// ejecuta SOLO FIR causal 2×2 preasignado (el banco modal reducido vive
// precompilado dentro del FIR por el compilador off-RT), interpolación de
// pesos con slew limitado (5 ms) y crossfade de 20 ms entre planes con
// fase continua (la historia en anillo NO se resetea al cambiar de plan).
// Sin malloc/free, mutex, I/O, logs, JNI, JSON ni optimización en process().
// Doble slot + generación atómica: el planificador escribe SOLO en el slot
// inactivo; los slots son miembros fijos y NUNCA se liberan, así que el
// slot previo sigue vivo mientras el hilo RT lo referencia.
//
// Sin plan publicado ⇒ bypass (identidad bit-exacta). La reserva de
// transductor y el SafetyLimiter quedan FUERA del renderer: el compilador
// valida headroom (minReserveDb en telemetría) y el SafetyLimiter
// independiente sigue aguas abajo en la cadena (punto de inserción:
// después de HcrRenderer, antes de la salida; ver §9.4 Ruta A/B).
// Sin plan / NaN / Inf a la entrada ⇒ 0.0f (fail-closed, sin propagar NaN).
//
// Tiers §6.4 (la máquina vive aquí; el cableado dispara los tiers):
//   0 Full            todo activo (16 modos, curvatura/flujo, frontera).
//   1 ObserverSlow    baja cadencia del observador; el FIR no cambia.
//   2 FewerModes      modos activos 16 → 8; mezcla HCR × 0.5.
//   3 NoCurvatureFlux curvatura y flujo OFF; mezcla HCR × 0.25.
//   4 NoBoundary      memoria de frontera OFF; mezcla HCR × 0.1.
//   5 Off             crossfade/slew a la cadena original y PHA OFF.
// El tier NUNCA bloquea la salida: el SafetyLimiter se preserva siempre
// (está aguas abajo) y la salida nunca queda en silencio por degradar.
#pragma once

#include <atomic>
#include <cstdint>

#include "PerceptualBifurcation.hpp"  // 2.5.537: controles 26/27
#include "PortalHcrTypes.hpp"  // portal::hcr::{HcrPlan, HcrTelemetryV2}, portal::PortalLayout
#include "TransducerReserveModel.hpp"  // 2.5.537: control 30

namespace portal::hcr {

// Tier de degradación §6.4. 0 = rendimiento completo; 5 = PHA OFF.
enum class HcrTier : uint32_t {
    kFull = 0,
    kObserverSlow = 1,
    kFewerModes = 2,
    kNoCurvatureFlux = 3,
    kNoBoundary = 4,
    kOff = 5,
};

inline constexpr uint32_t kHcrTierCount = 6;         // tiers 0..5
inline constexpr float kHcrCrossfadeMs = 20.0f;     // §9.8: 15–30 ms, usa 20
inline constexpr float kHcrMixSlewMs = 5.0f;        // slew de pesos (anti-zipper)
inline constexpr uint32_t kHcrTimingRingSize = 128; // muestras de tiempo/bloque
inline constexpr uint32_t kHcrModesFull = 16;       // §6.3: 6–16 modos
inline constexpr uint32_t kHcrModesReduced = 8;     // tier 2+

class HcrRenderer {
public:
    HcrRenderer() noexcept;

    // Prepara estado (único lugar donde se toca estado grande). Acepta
    // 2.0 y 2.1 con 2 entradas / 2 salidas (el layout Genezi N1 es 2.1
    // topológico con 2 salidas DSP). sampleRate en [8000, 192000].
    // Devuelve false con layout o sampleRate inválidos o maxFrames == 0.
    // Tras prepare(): bypass ON (seguro por defecto), tier Full, sin plan.
    bool prepare(const portal::PortalLayout& layout, float sampleRate,
                 uint32_t maxFrames) noexcept;

    // Publica un plan compilado: valida (checksum, taps, mix/xi finitos
    // en [0,1], FIR finito, generación > 0 y mayor que la activa), copia
    // al slot inactivo y conmuta por generación atómica. Devuelve false
    // si el plan es inválido (se conserva el anterior). Off-RT.
    bool publishPlan(const HcrPlan& plan) noexcept;

    // Render RT. Planar [canal][frame]. Si no es 2×2, no hay plan, o la
    // mezcla efectiva es 0 y no hay crossfade ⇒ copia legacy saneada.
    void process(const float* const* input, float* const* output,
                 uint32_t inputChannels, uint32_t outputChannels,
                 uint32_t frames) noexcept;

    void setBypass(bool bypass) noexcept;
    void reset() noexcept;  // historia, crossfade y mezcla a cero; conserva plan/tier

    [[nodiscard]] HcrTelemetryV2 telemetry() const noexcept;
    // True si prepare() ok y al menos un plan válido fue publicado.
    [[nodiscard]] bool planActive() const noexcept;

    // 2.5.531 (control 24): gestión de graves RESUELTA del plan activo
    // (sub presente / dueño del cruce / cruce en Hz). El planificador la
    // estampa al compilar; el renderer la porta como estado resuelto.
    // Sin plan publicado: sin sub, sin dueño, 80 Hz (defaults del plan).
    // Seam para telemetría/JNI: quien publique la telemetría HCR lee
    // aquí el estado resuelto (el struct HcrTelemetryV2 de 23 floats no
    // tiene campo de graves: no se secuestra ningún float existente).
    [[nodiscard]] HcrBassResolution bassResolution() const noexcept;

    // ── Máquina de degradación §6.4 (off-RT; el cableado dispara) ───────
    void setTier(HcrTier tier) noexcept;
    [[nodiscard]] HcrTier tier() const noexcept;
    // Avanza un tier hacia Off (5); false si ya está en Off.
    bool degradeOneStep() noexcept;
    // Retrocede un tier hacia Full (0); false si ya está en Full.
    bool recoverOneStep() noexcept;
    // Modos modales activos según el tier (16 / 16 / 8 / 8 / 8 / 0).
    [[nodiscard]] uint32_t activeModes() const noexcept;
    [[nodiscard]] bool curvatureActive() const noexcept;
    [[nodiscard]] bool fluxActive() const noexcept;
    [[nodiscard]] bool boundaryActive() const noexcept;

private:
    portal::PortalLayout layout_{};
    float sampleRate_ = 48000.0f;
    uint32_t maxFrames_ = 0;
    bool prepared_ = false;

    // Doble slot de planes + publicación atómica por generación (§9.8).
    // Los slots son miembros fijos: jamás se liberan ni se reasignan.
    HcrPlan plans_[2]{};
    std::atomic<uint32_t> activeSlot_{0};
    std::atomic<uint32_t> activeGeneration_{0};

    std::atomic<uint32_t> bypass_{1};  // 1 = bypass (default seguro)
    std::atomic<uint32_t> tier_{static_cast<uint32_t>(HcrTier::kFull)};
    std::atomic<uint64_t> xruns_{0};
    std::atomic<uint64_t> framesProcessed_{0};

    // Historia de entrada en anillo preasignado: [in][tap], tap 0 =
    // muestra actual. NO se resetea al cambiar de plan (fase continua).
    float history_[2][kHcrMaxFirTaps]{};
    uint32_t historyPos_ = 0;

    // Crossfade entre planes: 0 = inactivo; >0 = muestras restantes.
    uint32_t crossfadeRemaining_ = 0;
    uint32_t crossfadeTotal_ = 0;
    HcrPlan previousPlan_{};  // FIR viejo durante el crossfade

    // Mezcla HCR efectiva con slew (escritura RT, lectura en telemetry()).
    std::atomic<float> mixCurrent_{0.0f};

    // 2.5.537 — consumo de los controles 26/27/30 (antes muertos: las
    // clases existían pero nadie las instanciaba en producción).
    // Bifurcación Focus↔Halo: máquina de estados RT-segura; sus
    // parámetros (transición/histéresis) los trae el plan activo y se
    // actualizan por bloque (setParams no toca m_/régimen).
    // Reserva del transductor: modelo de límites + térmica. Vive aquí
    // (y no "fuera del renderer" como decía la cabecera) porque ningún
    // punto de inserción exterior lo instancia en producción y este es
    // el único punto que comparten la Ruta A y la Ruta B. El
    // SafetyLimiter independiente sigue aguas abajo.
    PerceptualBifurcation bifurcation_{};
    TransducerReserveModel reserve_{geneziConservativeLimit()};
    float reserveGainCurrent_ = 1.0f;  // ganancia aplicada, con slew (5 ms)

    // Tiempos de bloque (escritura RT, lectura off-RT en telemetry()).
    // Anillo de atómicos: sin locks en ningún lado.
    std::atomic<float> blockMsRing_[kHcrTimingRingSize]{};
    std::atomic<uint32_t> blockMsIndex_{0};
    std::atomic<uint32_t> blockCount_{0};
};

}  // namespace portal::hcr
