// experience_adapter.cpp — P8.4 (ver header).
//
// Implementación fiel al diseño P8.4-DISENO.md §6, con las dos
// desviaciones/huecos documentados en el header (HUECO-1: la referencia
// de distancia es el punto EFECTIVAMENTE aplicado, como dicen §3.3,
// §4.5 y T8 — no candidato.nearestPoint del §6 paso 9; HUECO-2: T16
// no converge en 3 pistas por el propio umbral 0.20).
#include "experience_adapter.hpp"

#include <cmath>
#include <limits>

namespace ivanna::fused::experience_compiler {

namespace {

// Región utilizable: min/max finitos, en [0,1], min <= max por
// componente. Una región malformada es modo seguro (fail-closed),
// nunca una excusa para compilar a ciegas.
bool regionFinite(const ReachableRegion& region) noexcept {
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (!std::isfinite(region.min[i]) || !std::isfinite(region.max[i])) {
            return false;
        }
        if (region.min[i] < 0.0 || region.max[i] > 1.0 ||
            region.min[i] > region.max[i]) {
            return false;
        }
    }
    return true;
}

// Mayor |Δ| entre dos vectores de amounts.
double maxAbsAmountDelta(const std::array<double, kNumOperators>& a,
                         const std::array<double, kNumOperators>& b) noexcept {
    double m = 0.0;
    for (std::size_t i = 0; i < kNumOperators; ++i) {
        const double d = std::fabs(a[i] - b[i]);
        if (d > m) m = d;
    }
    return m;
}

double clamp01(double x) noexcept {
    if (!std::isfinite(x)) return 0.0;
    if (x < 0.0) return 0.0;
    if (x > 1.0) return 1.0;
    return x;
}

}  // namespace

double meanUncertainty(const ExperienceVector& e) noexcept {
    double sum = 0.0;
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (!std::isfinite(e.uncertainty[i])) {
            return std::numeric_limits<double>::infinity();
        }
        sum += e.uncertainty[i];
    }
    return sum / static_cast<double>(kNumComponents);
}

AdapterDecision evaluate(const ExperienceVector& newTargetE,
                         const ReachableRegion& region,
                         std::uint64_t /*trackId*/, bool trackChanged,
                         const AdapterState& state,
                         const AdapterConfig& cfg) noexcept {
    // Paso 1 (§6): cambio de pista autoriza (resetea el flag de
    // re-aplicación para esta evaluación). El estado no se muta aquí:
    // evaluate() es pura; el llamador persiste el cambio con
    // noteTrackChange()/recordApplied().
    const bool reapplied = trackChanged ? false : state.reappliedInCurrentTrack;

    // Paso 2 (§4.4): modo seguro. Objetivo inválido, con NaN,
    // incertidumbre media > 0.80, o región malformada → kKeep sin
    // compilar nada. La incertidumbre por defecto es 1.0, así que una
    // intención declarada sin incertidumbres explícitas cae aquí:
    // correcto y fail-closed.
    if (!newTargetE.isValid() || !regionFinite(region) ||
        meanUncertainty(newTargetE) > cfg.maxMeanUncertainty) {
        return AdapterDecision::kKeep;
    }

    // Paso 3: primera aplicación: no hay nada que conservar; el
    // rate-limit no aplica porque no hay referencia.
    if (!state.hasApplied) {
        return AdapterDecision::kRecompileAndApply;
    }

    // Paso 4 (§4.1): distancia en E contra el último punto APLICADO
    // (HUECO-1: ver header). Umbral estricto: 0.20 exacto NO dispara.
    const double d = distance(newTargetE, state.lastTargetE);
    if (!(d > cfg.distanceThreshold)) {
        return AdapterDecision::kKeep;
    }

    // Paso 5: compilar el objetivo (puro, P8.3). Un objetivo fuera de
    // la región devuelve su punto más cercano; nunca se fuerza.
    const CompileResult candidate = compile(newTargetE, region);
    if (!candidate.ok) {
        return AdapterDecision::kKeep;
    }

    // Paso 6 (§4.3): si el candidato apenas mueve los amounts,
    // mantener aunque la distancia en E haya superado 0.20. Con el
    // mapa diagonal vigente esta puerta es redundante (§4.3); cobra
    // sentido con una región medida que clave el punto más cercano
    // (ver test T13).
    if (maxAbsAmountDelta(candidate.amounts, state.lastApplied.amounts) <
        cfg.minMeaningfulAmountDelta) {
        return AdapterDecision::kKeep;
    }

    // Paso 7 (§4.5): máximo una re-aplicación por pista. Lo justificado
    // fuera de un cambio de pista se difiere y se re-evalúa en la
    // próxima pista; nunca se aplica a ciegas lo diferido.
    if (reapplied) {
        return AdapterDecision::kDeferToNextTrack;
    }

    // Paso 8: aplicar, con amounts recortados y trim recomputado sobre
    // lo efectivamente aplicado (lo construye rateLimitedResult()).
    return AdapterDecision::kRecompileAndApply;
}

std::array<double, kNumOperators> rateLimitAmounts(
    const std::array<double, kNumOperators>& candidate,
    const std::array<double, kNumOperators>& applied,
    double maxDelta) noexcept {
    std::array<double, kNumOperators> out{};
    for (std::size_t i = 0; i < kNumOperators; ++i) {
        double v = candidate[i];
        if (v > applied[i] + maxDelta) v = applied[i] + maxDelta;
        if (v < applied[i] - maxDelta) v = applied[i] - maxDelta;
        out[i] = clamp01(v);
    }
    return out;
}

double trimForAppliedAmounts(
    const std::array<double, kNumOperators>& applied) noexcept {
    double gain = 0.0;
    for (std::size_t o = 0; o < kNumOperators; ++o) {
        gain += nominalGainDbPerUnit(o) * applied[o];
    }
    return -gain;
}

CompileResult rateLimitedResult(
    const CompileResult& candidate,
    const std::array<double, kNumOperators>& appliedAmounts,
    double maxDelta) noexcept {
    if (!candidate.ok) return candidate;
    CompileResult out = candidate;
    out.amounts = rateLimitAmounts(candidate.amounts, appliedAmounts, maxDelta);
    out.trimDb = trimForAppliedAmounts(out.amounts);
    double gain = 0.0;
    for (std::size_t o = 0; o < kNumOperators; ++o) {
        gain += nominalGainDbPerUnit(o) * out.amounts[o];
    }
    out.netGainDb = gain + out.trimDb;  // 0.0 por construcción
    return out;
}

AdapterState recordApplied(const AdapterState& state,
                           const CompileResult& applied,
                           std::uint64_t trackId,
                           std::uint64_t nowMs) noexcept {
    AdapterState next = state;
    next.lastApplied = applied;
    // HUECO-1: la referencia de distancia es el punto EFECTIVAMENTE
    // aplicado (amounts recortados → E por el mapa diagonal vigente),
    // no candidate.nearestPoint. La incertidumbre se hereda del
    // objetivo declarado (distance() la ignora; solo documenta).
    ExperienceVector appliedE;
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        appliedE.v[i] = clamp01(applied.amounts[i]);
        appliedE.uncertainty[i] = applied.nearestPoint.uncertainty[i];
    }
    next.lastTargetE = appliedE;
    next.lastTrackId = trackId;
    next.hasTrackId = true;
    next.reappliedInCurrentTrack = true;
    next.lastDecisionTimeMs = nowMs;
    next.hasApplied = true;
    return next;
}

AdapterState noteTrackChange(const AdapterState& state,
                             std::uint64_t trackId) noexcept {
    AdapterState next = state;
    next.lastTrackId = trackId;
    next.hasTrackId = true;
    next.reappliedInCurrentTrack = false;
    return next;
}

}  // namespace ivanna::fused::experience_compiler
