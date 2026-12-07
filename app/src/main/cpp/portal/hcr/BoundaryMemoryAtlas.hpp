// BoundaryMemoryAtlas.hpp — PHA-6 V2 Ley de Memoria Resonante de Frontera
// (LMRF, spec §2) + test de aceptación T011 (spec §12).
//
//   h(r,n,t) = h_direct(r,n,t) + h_early(r,n,t) + h_modal(r,n,t)
//   τ_m      = 1 / (ζ_m · ω_m)                    por modo (ω_m = 2π·f_m)
//   r_q      = exp(−σ_τ,q²/τ_ref²) · exp(−σ_φ,q²/φ_ref²) · c_q
//   β_R      = Σ_q E_q·r_q / (Σ_q E_q + ε)
//
// β_R mide la fracción ponderada de energía reflejada que se considera
// ESTABLE para el perfil medido. No mide "cuánto surround" existe.
//
// Regla dura N0/N1 (V2.1 M2/M4): sin trayectorias MEDIDAS no se inventa
// ninguna cola. Un atlas vacío — o sin energía — da β_R = 0 exactamente.
// En N0 (sin perfil) y N1 (solo topología Genezi, sin H medida) el atlas
// está vacío por construcción y boundaryMemory queda en 0. La memoria de
// frontera solo existe a partir de N2 (transferencia medida).
//
// Construcción fuera de RT: addPath()/addMode()/clear() mutan el atlas y
// se llaman al cargar un perfil medido, nunca en process(). La consulta
// boundaryReliability() es O(n ≤ 64), sin alloc, sin lock, sin IO, noexcept.
// El renderer suma las componentes h_direct + h_early + h_modal; el atlas
// aporta el peso de la parte temprana/modal usable (β_R) y el decaimiento
// por modo, no la convolución en sí.
//
// Referencias τ_ref / φ_ref: el spec no fija valores numéricos. Defaults:
//   τ_ref = 1 ms  — variación de retardo entre posiciones de la zona; una
//                   trayectoria que varía ~1 ms dentro de la zona ya pierde
//                   ~63% de fiabilidad (exp(−1)).
//   φ_ref = 0.5 rad — variación de fase entre posiciones de la zona.
// Son parámetros de calibración del perfil (setReferences), no constantes
// físicas; un perfil N2+ puede ajustarlos con sus mediciones.

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "PortalHcrTypes.hpp"  // portal::hcr, kHcrMaxModes

namespace portal::hcr {

// ── Constantes ───────────────────────────────────────────────────────────────
inline constexpr uint32_t kHcrMaxEarlyPaths = 64;  // trayectorias tempranas
inline constexpr float kHcrDefaultTauRefS = 1.0e-3f;      // τ_ref = 1 ms
inline constexpr float kHcrDefaultPhaseRefRad = 0.5f;     // φ_ref = 0.5 rad
inline constexpr float kHcrBoundaryEpsilon = 1.0e-12f;    // ε del denominador
inline constexpr double kHcrTwoPi = 6.283185307179586476925286766559;

// ── Trayectoria temprana medida ─────────────────────────────────────────────
struct HcrEarlyPath {
    float energy = 0.0f;        // E_q ≥ 0 (energía lineal, no dB)
    float delaySpreadS = 0.0f;  // σ_τ,q ≥ 0 (variación de retardo en la zona)
    float phaseSpreadRad = 0.0f;  // σ_φ,q ≥ 0 (variación de fase en la zona)
    float confidence = 0.0f;    // c_q ∈ [0, 1] (detección y SNR)
};

// ── Modo modal medido ────────────────────────────────────────────────────────
struct HcrModalMode {
    float freqHz = 0.0f;  // f_m > 0
    float zeta = 0.0f;    // ζ_m > 0 (amortiguamiento)
};

// ── BoundaryMemoryAtlas ──────────────────────────────────────────────────────
class BoundaryMemoryAtlas {
public:
    BoundaryMemoryAtlas() = default;

    // --- Construcción (fuera de RT) -----------------------------------------
    // Añade una trayectoria medida. Rechaza (false, sin efecto) energía
    // negativa, spreads negativos o cualquier valor no finito. La confianza
    // se recorta a [0, 1]. Capacidad fija: el camino 65+ se rechaza.
    bool addPath(const HcrEarlyPath& path) noexcept;
    bool addPath(float energy, float delaySpreadS, float phaseSpreadRad,
                 float confidence) noexcept {
        return addPath(HcrEarlyPath{energy, delaySpreadS, phaseSpreadRad, confidence});
    }

    // Elimina la trayectoria i (pérdida de ruta: T011). false si i inválido.
    bool removePath(uint32_t index) noexcept;

    // Añade un modo modal medido (f > 0, ζ > 0, finitos). Capacidad kHcrMaxModes.
    bool addMode(const HcrModalMode& mode) noexcept;
    bool addMode(float freqHz, float zeta) noexcept {
        return addMode(HcrModalMode{freqHz, zeta});
    }

    void clear() noexcept;

    // Referencias de fiabilidad (calibración del perfil N2+). Rechaza
    // valores no finitos o ≤ 0 y conserva los anteriores.
    bool setReferences(float tauRefS, float phaseRefRad) noexcept;

    // --- Consulta (apta para RT: sin alloc, noexcept) -----------------------
    // Fiabilidad de una trayectoria: r_q ∈ [0, 1].
    [[nodiscard]] float pathReliability(const HcrEarlyPath& path) const noexcept;
    [[nodiscard]] float pathReliability(uint32_t index) const noexcept;

    // β_R ∈ [0, 1]. 0 exacto sin trayectorias o sin energía total.
    [[nodiscard]] float boundaryReliability() const noexcept;

    // Confianza media de trayectoria: media de c_q ponderada por
    // energía (Σ E_q·c_q / Σ E_q). 0 exacto sin trayectorias o sin
    // energía total. Diagnóstico: la confianza que el gate de ORBIT
    // (M7) usa NO es esta, sino boundaryReliability() — que además
    // pesa cada trayectoria por su fiabilidad de retardo/fase (r_q) —
    // combinada con la confianza de flujo (ver
    // aggregateTrajectoryConfidence en AcousticEnergyFlux.hpp).
    // Una trayectoria detectada con SNR alta pero que varía 2 ms en la
    // zona tiene c_q alta y r_q baja: el gate debe ver la segunda.
    [[nodiscard]] float meanPathConfidence() const noexcept;

    // Energía total Σ E_q y energía usable Σ E_q·r_q (lineales).
    [[nodiscard]] float totalEnergy() const noexcept;
    [[nodiscard]] float usableEnergy() const noexcept;

    // Mezcla de memoria efectivamente aplicable dado el control de UI
    // boundaryMemory ∈ [0, 1] (0..100 % en UI): β_R · control. En N0/N1
    // β_R = 0, así que el resultado es 0 por mucho que suba el control.
    [[nodiscard]] float appliedMemory(float boundaryMemory01) const noexcept;

    // --- Decaimiento por modo ------------------------------------------------
    // τ_m = 1/(ζ_m·ω_m) en segundos; 0.0 si el modo es inválido.
    [[nodiscard]] static double modalTauS(float freqHz, float zeta) noexcept;
    [[nodiscard]] double modalTauS(uint32_t modeIndex) const noexcept;
    // Factor de amplitud modal a tiempo t: exp(−t/τ_m) = exp(−ζ·ω·t) ∈ [0, 1].
    // 0.0 si el modo es inválido; 1.0 en t ≤ 0.
    [[nodiscard]] static double modalAmplitudeFactor(float freqHz, float zeta,
                                                     double timeS) noexcept;
    [[nodiscard]] double modalAmplitudeFactor(uint32_t modeIndex, double timeS) const noexcept;

    // --- Estado ---------------------------------------------------------------
    [[nodiscard]] uint32_t pathCount() const noexcept { return pathCount_; }
    [[nodiscard]] uint32_t modeCount() const noexcept { return modeCount_; }
    [[nodiscard]] float tauRefS() const noexcept { return tauRefS_; }
    [[nodiscard]] float phaseRefRad() const noexcept { return phaseRefRad_; }
    [[nodiscard]] bool empty() const noexcept { return pathCount_ == 0; }

private:
    std::array<HcrEarlyPath, kHcrMaxEarlyPaths> paths_{};
    uint32_t pathCount_ = 0;
    std::array<HcrModalMode, kHcrMaxModes> modes_{};
    uint32_t modeCount_ = 0;
    float tauRefS_ = kHcrDefaultTauRefS;
    float phaseRefRad_ = kHcrDefaultPhaseRefRad;
};

}  // namespace portal::hcr
