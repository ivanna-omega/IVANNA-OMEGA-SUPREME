// PortalRenderer.hpp — PHA-6 §6.3, §9.2, §9.7: render RT.
// Entrada/salida multicanal planar, FIR causal 2×2, crossfade de planes,
// protección y telemetría. RT-SAFE: process() no asigna, no bloquea, no
// hace I/O, no loguea, no llama JNI. El plan vive en 2 slots preasignados;
// el planificador publica solo una generación atómica en límite de bloque.
// Sin plan válido, sin controles, o con bypass => copia bit-exacta (T01).
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>

#include "PortalControls.hpp"
#include "PortalTypes.hpp"

namespace portal {

class PortalRenderer {
public:
    PortalRenderer() noexcept;
    // Prepara buffers (único lugar donde se permite tocar estado grande).
    // maxFrames = máximo bloque esperado. Devuelve false con layout
    // inválido o sampleRate fuera de [8000, 192000].
    bool prepare(const PortalLayout& layout, float sampleRate,
                 uint32_t maxFrames) noexcept;
    // Render RT. input/output planares [canal][frame]. Si inputChannels != 2
    // u outputChannels != 2 en Fase 1 => copia legacy (sin portal).
    void process(const float* const* input, float* const* output,
                 uint32_t inputChannels, uint32_t outputChannels,
                 uint32_t frames) noexcept;
    // Publica un plan compilado: copia al slot inactivo, valida (finito,
    // taps, generación mayor) y conmuta con crossfade 20 ms.
    // Devuelve false si el plan es inválido (se conserva el anterior).
    bool publishPlan(const PortalPlan& plan) noexcept;
    // Publica controles (sanitize fail-closed; inválido => OFF).
    // Off-RT: toma controlsMutex_ (el hilo RT nunca lo toca).
    void setControls(const PortalControlSnapshot& controls) noexcept;
    // Atajos off-RT (read-modify-write sobre el snapshot pendiente).
    void setEnabled(bool enabled) noexcept;
    void setMode(PortalMode mode) noexcept;
    // Copia del snapshot pendiente (off-RT, bajo mutex).
    [[nodiscard]] PortalControlSnapshot controls() const noexcept;
    void setBypass(bool bypass) noexcept;
    void reset() noexcept;
    [[nodiscard]] PortalTelemetry telemetry() const noexcept;
    [[nodiscard]] bool isEnabled() const noexcept;

private:
    PortalLayout layout_{};
    float sampleRate_ = 48000.0f;
    uint32_t maxFrames_ = 0;
    bool prepared_ = false;

    // Doble slot de planes + publicación atómica por generación.
    PortalPlan plans_[2]{};
    std::atomic<uint32_t> activeSlot_{0};
    std::atomic<uint32_t> activeGeneration_{0};

    // Controles: el escritor off-RT publica en controlsPending_ bajo
    // mutex y sube controlsGeneration_; el hilo RT, en límite de bloque,
    // copia a controlsActive_ si la generación cambió (sin locks).
    mutable std::mutex controlsMutex_;
    PortalControlSnapshot controlsPending_{};
    PortalControlSnapshot controlsActive_{};
    std::atomic<uint32_t> controlsGeneration_{0};
    std::atomic<uint32_t> appliedControlsGeneration_{0};

    std::atomic<uint32_t> bypass_{1};  // 1 = bypass (default seguro)
    std::atomic<uint64_t> xruns_{0};
    std::atomic<uint32_t> framesProcessed_{0};

    // Estado FIR por canal (preasignado en prepare()): historia de entrada.
    // [out][in][tap-1] muestras previas; como miembro fijo, sin alloc RT.
    float history_[2][2][kMaxFirTaps]{};
    uint32_t historyPos_ = 0;

    // Crossfade entre planes: 0 = inactivo; >0 = muestras restantes.
    uint32_t crossfadeRemaining_ = 0;
    uint32_t crossfadeTotal_ = 0;
    PortalPlan previousPlan_{};  // plan anterior durante crossfade

    // Telemetría de último bloque (escritura RT, lectura off-RT).
    std::atomic<float> lastReachability_{0.0f};
};

}  // namespace portal
