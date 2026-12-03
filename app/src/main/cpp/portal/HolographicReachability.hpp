// HolographicReachability.hpp — PHA-6 Ley I (LAH), spec §1, §2, §3.5.
// Alcanzabilidad holográfica χ sobre H sintética 2×2 (Fase 1: sin medición).
// Cálculo en doble precisión, fuera del hilo RT. La matemática vive en el
// .cpp; este header fija el contrato que usan Compiler, tests y telemetría.
#pragma once

#include <cstdint>

#include "PortalTypes.hpp"

namespace portal {

// Resultado del análisis de alcanzabilidad para un layout + frecuencias.
struct ReachabilityResult {
    float chiMean = 0.0f;         // χ promedio sobre bins de control (0..1)
    float chiMin = 0.0f;          // χ mínimo por banda
    float effectiveRank = 0.0f;   // r_eff: rango efectivo controlable
    float conditionNumber = 1.0f; // κ_H del subespacio útil
    float holographicDebt = 1.0f; // δ_H = 1 - χ
    bool valid = false;           // false si H degenerada o sin layout
};

class HolographicReachability {
public:
    // Construye H sintética 2×2 por bin desde la geometría manual del
    // layout (campo libre: retardo + 1/r por altavoz y punto de control;
    // sin sombra de cabeza: 2.0 no es HRTF) y calcula χ para un campo
    // deseado = fuente puntual al azimut dado (0° = centro).
    // freqsHz: bins de control (p. ej. 63..8000 Hz); numFreqs >= 1.
    // Devuelve false (out.valid = false) si el layout no es 2.0, no hay
    // frecuencias, o H es degenerada (rango 0). Nunca asigna ni tira.
    static bool analyze(const PortalLayout& layout, const float* freqsHz,
                        uint32_t numFreqs, float targetAzimuthDeg,
                        ReachabilityResult& out) noexcept;

    // Umbral de condición: subespacio singular con σ_max/σ > 1e3 se
    // considera no controlable (ruido/condición). Lo usa analyze().
    static constexpr double kConditionLimit = 1e3;
    // Piso numérico del denominador de χ (§1: ε).
    static constexpr double kChiEpsilon = 1e-12;
};

}  // namespace portal
