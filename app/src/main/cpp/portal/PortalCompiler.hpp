// PortalCompiler.hpp — PHA-6 §3, §6.2, §13: compilador del campo.
// Compone el plan MIMO 2×2 causal desde layout + controles + reachability.
// Fuera del hilo RT (SVD/optimización/FIR aquí, nunca en process()).
// Fase 1: sin room inverse. REFERENCE/N0 => plan identidad (sin boost,
// ganancias <= 1). FOCUS => pesos de punto principal en el ajuste FIR.
// Devuelve false si no se puede compilar => el llamador usa identidad.
#pragma once

#include "PortalControls.hpp"
#include "PortalTypes.hpp"
#include "HolographicReachability.hpp"

namespace portal {

class PortalCompiler {
public:
    static bool compile(const PortalLayout& layout,
                        const PortalControlSnapshot& controls,
                        const ReachabilityResult& reach,
                        PortalPlan& outPlan) noexcept;

    // Ajuste FIR por mínimos cuadrados sobre bins de control (offline).
    // taps <= kMaxFirTaps, causal (tap 0 = directo). Expuesto para tests
    // (T06 causalidad, T07 suavidad espectral).
    static constexpr uint32_t kFitBins = 16;
    static constexpr uint32_t kFitTaps = 32;
};

}  // namespace portal
