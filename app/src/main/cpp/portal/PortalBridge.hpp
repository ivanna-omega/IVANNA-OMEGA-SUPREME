// PortalBridge.hpp — Puente JNI/cadena para el portal PHA-6 (Fase 1).
// La cadena (FusedChain, Ruta A) REGISTRA el renderer una vez al iniciar;
// JNI (DSPBridge) lo alcanza por aquí sin conocer la cadena. Todo acceso
// es off-RT salvo renderer->process(), que el hilo de audio llama directo.
// Si no hay renderer registrado, los setters guardan el snapshot pendiente
// y lo aplican al registrarse. Nunca bloquea el hilo de audio.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>

#include "PortalControls.hpp"
#include "PortalRenderer.hpp"
#include "PortalTypes.hpp"

namespace portal {

class PortalBridge {
public:
    // Llamado una vez por la cadena al crear el renderer (off-RT).
    static void registerRenderer(PortalRenderer* renderer) noexcept;
    static void unregisterRenderer() noexcept;
    [[nodiscard]] static PortalRenderer* renderer() noexcept;

    // Setters JNI (off-RT). Devuelven false si no hay renderer todavía
    // (el valor queda pendiente y se aplica al registrarse).
    static bool setControls(const PortalControlSnapshot& controls) noexcept;
    static bool setEnabled(bool enabled) noexcept;
    static bool setMode(PortalMode mode) noexcept;
    // Telemetría (ceros si no hay renderer).
    [[nodiscard]] static PortalTelemetry telemetry() noexcept;

private:
    static std::atomic<PortalRenderer*> renderer_;
    static std::mutex pendingMutex_;
    static PortalControlSnapshot pendingControls_;
    static bool hasPending_;
};

// ── Implementación inline (header-only; sin .cpp para no crear otra unidad
//    que enlazar en ivanna_omega, omega_effect y tests host) ───────────────
inline std::atomic<PortalRenderer*> PortalBridge::renderer_{nullptr};
inline std::mutex PortalBridge::pendingMutex_;
inline PortalControlSnapshot PortalBridge::pendingControls_{};
inline bool PortalBridge::hasPending_ = false;

inline void PortalBridge::registerRenderer(PortalRenderer* renderer) noexcept {
    renderer_.store(renderer, std::memory_order_release);
    if (renderer == nullptr) return;
    PortalControlSnapshot pending{};
    bool has = false;
    {
        const std::lock_guard<std::mutex> lock(pendingMutex_);
        has = hasPending_;
        pending = pendingControls_;
        hasPending_ = false;
    }
    if (has) renderer->setControls(pending);
}

inline void PortalBridge::unregisterRenderer() noexcept {
    renderer_.store(nullptr, std::memory_order_release);
}

inline PortalRenderer* PortalBridge::renderer() noexcept {
    return renderer_.load(std::memory_order_acquire);
}

inline bool PortalBridge::setControls(const PortalControlSnapshot& controls) noexcept {
    PortalRenderer* r = renderer_.load(std::memory_order_acquire);
    if (r != nullptr) {
        r->setControls(controls);
        return true;
    }
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    pendingControls_ = controls;
    hasPending_ = true;
    return false;
}

inline bool PortalBridge::setEnabled(bool enabled) noexcept {
    PortalRenderer* r = renderer_.load(std::memory_order_acquire);
    if (r != nullptr) {
        // Fail-safe inmediato + snapshot coherente: el bypass corta el
        // audio del portal en el acto; el flag queda en el snapshot.
        r->setBypass(!enabled);
        r->setEnabled(enabled);
        return true;
    }
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    if (!hasPending_) pendingControls_ = PortalControlSnapshot::defaults();
    pendingControls_.enabled = enabled ? 1 : 0;
    hasPending_ = true;
    return false;
}

inline bool PortalBridge::setMode(PortalMode mode) noexcept {
    PortalRenderer* r = renderer_.load(std::memory_order_acquire);
    if (r != nullptr) {
        r->setMode(mode);
        return true;
    }
    const std::lock_guard<std::mutex> lock(pendingMutex_);
    if (!hasPending_) pendingControls_ = PortalControlSnapshot::defaults();
    pendingControls_.mode = static_cast<uint8_t>(mode);
    hasPending_ = true;
    return false;
}

inline PortalTelemetry PortalBridge::telemetry() noexcept {
    PortalRenderer* r = renderer_.load(std::memory_order_acquire);
    if (r == nullptr) return PortalTelemetry{};
    return r->telemetry();
}

}  // namespace portal
