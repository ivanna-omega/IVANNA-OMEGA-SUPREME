// PortalControls.hpp — PHA-6 Portal Holográfico Auditivo (spec §8, §9.2, §9.6).
// Snapshot de controles del portal: tipos de ancho fijo, versionado, con
// defaults seguros (OFF). JNI/Kotlin solo escriben este snapshot; el renderer
// nunca lee memoria de Java directamente. Fail-closed: snapshot inválido o
// generación vieja => portal OFF, ruta legacy intacta.
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "PortalTypes.hpp"

namespace portal {

// Versión del snapshot de controles PHA-6. Se incrementa solo con cambio
// de layout; productor y consumidor deben coincidir (handshake §9.6).
inline constexpr uint32_t kPortalControlsSchemaVersion = 1;

// Versión ABI de OmegaDspSnapshot cuando el snapshot lleva portal válido.
// OmegaDspSnapshot v1 (HEAD) no lleva portal; v2 lo añade al final antes
// del CRC. isValid() acepta 1 y 2; los campos portal solo se confían con v2.
inline constexpr uint32_t kOmegaSnapshotVersionWithPortal = 2;

// Snapshot de controles (§9.2, orden y tipos exactos del spec).
struct PortalControlSnapshot {
    uint32_t schemaVersion = kPortalControlsSchemaVersion;
    uint8_t enabled = 0;        // portal_enabled, default false (OFF)
    uint8_t mode = 0;           // PortalMode (0 = REFERENCE)
    float focus = 50.0f;        // portal_focus 0..100, default 50
    float zoneWidth = 50.0f;    // portal_zone_width 0..100, default 50
    float depth = 35.0f;        // portal_depth 0..100, default 35
    float halo = 0.0f;          // portal_halo 0..100, default 0 (Fase 1)
    float centerLock = 80.0f;   // portal_center_lock 0..100, default 80
    float phaseLock = 85.0f;    // portal_phase_lock 0..100, default 85
    float impact = 65.0f;       // portal_impact 0..100, default 65
    float bassArticulation = 55.0f;  // portal_bass_articulation 0..100, def 55
    float roomCorrection = 0.0f;     // 0 sin calibración; 35 con N2/N3 (Fase 2)
    float maxBoostDb = 0.0f;         // 0 sin perfil; máx 3 dB N3 (Fase 2)
    float maxCutDb = 6.0f;           // portal_max_cut_db 0..12, default 6
    float crossoverHz = 80.0f;       // provisional 2.1 (Fase 4); no usado en 2.0
    float outputCeilingDbtp = -1.0f; // techo digital; -1 = sin cambio
    uint8_t bassManagement = 0;      // PortalBassManagement (0 = AUTO)
    uint8_t loudnessContour = 0;     // PortalLoudnessContour (0 = OFF)
    uint8_t preferenceLearning = 0;  // default false (Fase 3)
    uint8_t transducerGuard = 1;     // default true; NO desactivable en modo normal
    uint32_t profileGeneration = 0;  // generación del perfil N0..N4 (0 = N0)

    // Defaults seguros de fábrica: portal OFF, REFERENCE, Halo 0.
    static PortalControlSnapshot defaults() noexcept {
        return PortalControlSnapshot{};
    }

    // Clamp + validación fail-closed. Devuelve false si el snapshot no es
    // utilizable (schema desconocido o transducerGuard manipulado a 0 en
    // modo normal se fuerza a 1; nunca se rechaza audio por ello).
    // El llamador debe verificar el retorno: false => portal OFF.
    [[nodiscard]] bool sanitize() noexcept {
        if (schemaVersion != kPortalControlsSchemaVersion) return false;
        if (enabled > 1) return false;
        if (mode > static_cast<uint8_t>(PortalMode::kLiveArray)) return false;
        if (bassManagement > static_cast<uint8_t>(PortalBassManagement::kManual))
            return false;
        if (loudnessContour > static_cast<uint8_t>(PortalLoudnessContour::kCalibrated))
            return false;
        if (preferenceLearning > 1) return false;
        // Guardia física no negociable (§8.18, §10): siempre activa.
        transducerGuard = 1;
        focus = clampFloat(focus, 0.0f, 100.0f);
        zoneWidth = clampFloat(zoneWidth, 0.0f, 100.0f);
        depth = clampFloat(depth, 0.0f, 100.0f);
        halo = clampFloat(halo, 0.0f, 100.0f);
        centerLock = clampFloat(centerLock, 0.0f, 100.0f);
        phaseLock = clampFloat(phaseLock, 0.0f, 100.0f);
        impact = clampFloat(impact, 0.0f, 100.0f);
        bassArticulation = clampFloat(bassArticulation, 0.0f, 100.0f);
        roomCorrection = clampFloat(roomCorrection, 0.0f, 100.0f);
        // Sin perfil N2+ no hay refuerzo permitido (Fase 1: N0 => 0 dB).
        const float maxBoostAllowed =
            (profileGeneration == 0) ? 0.0f : 3.0f;
        maxBoostDb = clampFloat(maxBoostDb, 0.0f, maxBoostAllowed);
        maxCutDb = clampFloat(maxCutDb, 0.0f, 12.0f);
        crossoverHz = clampFloat(crossoverHz, 40.0f, 200.0f);
        // -1 dBTP = "sin cambio" (default); NaN => default, no -12.
        if (!isFiniteFloat(outputCeilingDbtp)) {
            outputCeilingDbtp = -1.0f;
        } else {
            outputCeilingDbtp = clampFloat(outputCeilingDbtp, -12.0f, 0.0f);
        }
        return true;
    }

    [[nodiscard]] bool isEnabled() const noexcept { return enabled != 0; }
    [[nodiscard]] PortalMode portalMode() const noexcept {
        return static_cast<PortalMode>(mode);
    }
    // Nivel de confianza derivado de la generación del perfil (Fase 1: N0).
    [[nodiscard]] PortalConfidence confidence() const noexcept {
        return profileGeneration == 0 ? PortalConfidence::kN0
                                      : PortalConfidence::kN1;
    }
};

}  // namespace portal

// ── Invariantes de ABI (spec §9.2, §9.6) ────────────────────────────────────
static_assert(std::is_trivially_copyable<portal::PortalControlSnapshot>::value,
              "PortalControlSnapshot debe ser trivially copyable");
static_assert(std::is_standard_layout<portal::PortalControlSnapshot>::value,
              "PortalControlSnapshot debe ser standard-layout");
static_assert(sizeof(portal::PortalControlSnapshot) == 68,
              "PortalControlSnapshot: 68 bytes (sin bool, sin punteros)");
static_assert(alignof(portal::PortalControlSnapshot) == 4,
              "PortalControlSnapshot: alineación 4");
static_assert(offsetof(portal::PortalControlSnapshot, schemaVersion) == 0,
              "schemaVersion en offset 0");
static_assert(offsetof(portal::PortalControlSnapshot, enabled) == 4,
              "enabled en offset 4");
static_assert(offsetof(portal::PortalControlSnapshot, profileGeneration) == 64,
              "profileGeneration en offset 64");
