// PortalTypes.hpp — PHA-6 Portal Holográfico Auditivo (spec §1, §9.1, §9.2).
// Fase 0: contratos POD del portal. Sin I/O, sin alocación, sin excepciones.
// Todo tipo que cruce proceso/hilo es de ancho fijo, versionado y con
// static_assert de tamaño/alineación/offset. La ruta legacy no depende de
// este header: portal OFF == identidad bit-exacta (T01).
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace portal {

// ── Límites duros (Fase 1: 2.0; los máximos anticipan 7.1.4/Array) ──────────
inline constexpr uint32_t kMaxSpeakers = 12;       // 7.1.4 = 11 + LFE
inline constexpr uint32_t kMaxControlPoints = 8;   // puntos de escucha
inline constexpr uint32_t kMaxFirTaps = 128;       // FIR causal 2×2, Fase 1
inline constexpr uint32_t kPortalSchemaVersion = 1;  // PortalControlSnapshot
inline constexpr float kPortalEpsilon = 1e-12f;

// ── Layout de salida (§8: portal_layout) ────────────────────────────────────
enum class PortalLayoutKind : uint8_t {
    kAuto = 0,
    kStereo2_0 = 1,
    kStereo2_1 = 2,
    kSurround5_1 = 3,
    kSurround7_1 = 4,
    kImmersive7_1_4 = 5,
    kArrayN = 6,
};

// ── Modo de campo (§8: portal_mode) ─────────────────────────────────────────
enum class PortalMode : uint8_t {
    kReference = 0,  // corrección mínima, máxima fidelidad
    kFocus = 1,      // optimiza asiento principal, centro y localización
    kHalo = 2,       // envolvencia desde componente ambiental permitida
    kCinema = 3,     // respeta canales/objetos del layout real
    kLiveArray = 4,  // cobertura de array; exige perfil N3/N4 (Fase 6)
};

// ── Nivel de confianza de calibración (§7.3: N0–N4) ────────────────────────
enum class PortalConfidence : uint8_t {
    kN0 = 0,  // sin calibración: bypass/identidad, controles conservadores
    kN1 = 1,  // layout conocido, medición parcial
    kN2 = 2,  // respuesta medida en un punto: Focus disponible
    kN3 = 3,  // varios puntos + mic fiable: Wide/Focus, control modal
    kN4 = 4,  // transductor medido por nivel/THD/excursión
};

// ── Gestión de subwoofer / contorno por volumen (§8) ────────────────────────
enum class PortalBassManagement : uint8_t { kAuto = 0, kOff = 1, kManual = 2 };
enum class PortalLoudnessContour : uint8_t { kOff = 0, kConservative = 1, kCalibrated = 2 };

// ── Posición de altavoz: geometría manual 2.0 (§4.1, §7.1) ────────────────
// Marco: origen en el punto de escucha; x lateral (+ derecha), y distancia
// frontal (m), z altura sobre el nivel del oído (m). Default Genezi 2.0:
// L(-1.30, 3.00, 0.00), R(+1.30, 3.00, 0.00) — sala 4.0 × 7.0 m, escucha 3 m.
struct SpeakerPosition {
    float x_m = 0.0f;
    float y_m = 0.0f;
    float z_m = 0.0f;
    float distance_m = 0.0f;  // redundante, validada contra (x, y, z)
};

struct PortalLayout {
    PortalLayoutKind kind = PortalLayoutKind::kAuto;
    uint32_t inputChannels = 2;
    uint32_t outputChannels = 2;
    uint32_t speakerCount = 2;
    std::array<SpeakerPosition, kMaxSpeakers> speakers{};
};

// ── Plan compilado MIMO (RT-safe, §6.2, §9.7) ──────────────────────────────
// El planificador escribe en un slot inactivo preasignado y publica solo un
// índice/generación atómica. El hilo de audio nunca asigna ni lee JSON/SVD.
// Fase 1: matriz FIR 2×2 causal; taps>2×2 quedan para Fase 4 (N×C).
// taps = número de coeficientes válidos por ruta (<= kMaxFirTaps).
struct PortalPlan {
    uint32_t generation = 0;   // crece en cada publicación válida
    uint32_t valid = 0;        // 0 = slot vacío; 1 = plan usable
    uint32_t taps = 1;         // 1 = identidad (delta en tap 0)
    uint32_t outputChannels = 2;
    uint32_t inputChannels = 2;
    float fir[2][2][kMaxFirTaps] = {};  // [out][in][tap], causal, tap 0 = directo

    // Identidad bit-exacta: diagonal delta, resto cero (T01).
    void setIdentity() noexcept {
        for (uint32_t o = 0; o < 2; ++o)
            for (uint32_t i = 0; i < 2; ++i)
                for (uint32_t t = 0; t < kMaxFirTaps; ++t)
                    fir[o][i][t] = (o == i && t == 0) ? 1.0f : 0.0f;
        taps = 1;
        valid = 1;
    }
    [[nodiscard]] bool isFinite() const noexcept {
        for (uint32_t o = 0; o < 2; ++o)
            for (uint32_t i = 0; i < 2; ++i)
                for (uint32_t t = 0; t < taps; ++t)
                    if (!std::isfinite(fir[o][i][t])) return false;
        return true;
    }
};

// ── Telemetría del portal (§3.5, §9.2) ─────────────────────────────────────
struct PortalTelemetry {
    float reachabilityMean = 0.0f;   // χ promedio (0..1); 0 sin plan
    float reachabilityMin = 0.0f;    // χ mínimo por banda
    float pressureResidualDb = 0.0f; // ε_p: residuo de presión no alcanzable
    float modalDebt = 0.0f;          // ε_m (Fase 3; 0 en Fase 1)
    float coherenceError = 0.0f;     // ε_c (Fase 3; 0 en Fase 1)
    float headroomMinDb = 0.0f;      // H_n mínima estimada por altavoz
    float distortionEstimate = 0.0f; // D_n prevista/medida
    float latencyMs = 0.0f;          // latencia añadida por el portal
    float cpuLoad = 0.0f;            // carga CPU del renderer (0..1)
    uint32_t activeOutputs = 0;      // salidas reales con plan activo
    uint32_t confidenceLevel = 0;    // N0..N4 (PortalConfidence)
    uint32_t thermalTier = 0;        // Tier 0..4 (§10)
    uint64_t xruns = 0;              // underruns atribuibles al portal
};

// ── Utilidades de validación (fail-closed, sin excepciones) ────────────────
[[nodiscard]] inline bool isFiniteFloat(float v) noexcept {
    return std::isfinite(v);
}
[[nodiscard]] inline float clampFloat(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

}  // namespace portal

// ── Invariantes de ABI (spec §9.2, §9.6) ────────────────────────────────────
static_assert(std::is_trivially_copyable<portal::SpeakerPosition>::value,
              "SpeakerPosition debe ser trivially copyable");
static_assert(std::is_trivially_copyable<portal::PortalLayout>::value,
              "PortalLayout debe ser trivially copyable");
static_assert(std::is_trivially_copyable<portal::PortalPlan>::value,
              "PortalPlan debe ser trivially copyable");
static_assert(std::is_trivially_copyable<portal::PortalTelemetry>::value,
              "PortalTelemetry debe ser trivially copyable");
static_assert(sizeof(portal::SpeakerPosition) == 16, "SpeakerPosition: 4 floats");
static_assert(alignof(portal::PortalPlan) == 4, "PortalPlan: alineación 4");
