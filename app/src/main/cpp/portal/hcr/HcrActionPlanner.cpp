// HcrActionPlanner.cpp — PHA-6 V2 HCR, PASO 3 (§17).
//
// Ver HcrActionPlanner.hpp para el contrato. Off-RT: puede alocar y usar
// doble precisión. Sin I/O, sin JNI, sin excepciones.

#include "HcrActionPlanner.hpp"

namespace portal::hcr {

HcrPlan HcrActionPlanner::plan(const HcrControlsV2& controls,
                               const RoomModalStateSpace& model,
                               uint32_t profileLevel,
                               float trajectoryConfidence,
                               float sampleRate) {
    // Sin topología explícita rige la instalada: Genezi N1 (kStereo2_1).
    return plan(controls, model, profileLevel, trajectoryConfidence,
                sampleRate,
                static_cast<uint32_t>(geneziN1Layout().kind));
}

HcrPlan HcrActionPlanner::plan(const HcrControlsV2& controls,
                               const RoomModalStateSpace& model,
                               uint32_t profileLevel,
                               float trajectoryConfidence,
                               float sampleRate, uint32_t layoutKind) {
    // Sanitizar al nivel de perfil y confianza dados: el planificador es
    // el único que conoce el nivel, así que es quien aplica el bloqueo
    // de apertura en N0, el gate de ORBIT y el apagado de términos sin
    // medición. El compilador recibe los controles ya sanitizados.
    HcrControlsV2 sanitized = controls;
    sanitized.sanitize(profileLevel, trajectoryConfidence);

    // 2.5.531 (control 24): resolver la gestión de graves con la
    // topología ANTES de compilar y estamparla en el plan que se
    // entregue (cualquier camino: bypass, N0 o genérico). El plan es el
    // único estado que el renderer porta, así que la resolución vive
    // ahí; el renderer la expone por bassResolution().
    const HcrBassResolution bass =
        resolveBassManagement(sanitized.bassManagement, layoutKind,
                              sanitized.crossoverHz);
    const auto stampBass = [&bass](HcrPlan& p) {
        p.bassSubPresent = bass.subPresent;
        p.bassCrossoverHz = bass.crossoverHz;
        p.bassCrossoverOwner = bass.crossoverOwner;
        p.seal();
    };

    if (sanitized.enabled == 0) {
        // Bypass pedido: identidad, mezcla 0, ξ 0. compile() lo construye
        // con generación asignada; si la entrada es inválida, compile()
        // ya devuelve identidad en `out` y false.
        HcrPlan out{};
        compile(sanitized, model, sampleRate, out);
        stampBass(out);
        return out;
    }
    if (profileLevel == 0) {
        // Plan activo N0 (M2): prior sintético §10, mezcla 0.35. El
        // modelo que llega se ignora a propósito: en N0 el prior es el
        // sintético, no un modelo sin verificar.
        HcrPlan out = compileN0Plan(sampleRate);
        stampBass(out);
        if (!validatePlan(out, sampleRate)) {
            HcrPlan fallback = makeIdentityPlan(0.0f, 0.0f, profileLevel);
            stampBass(fallback);
            return fallback;
        }
        return out;
    }
    HcrPlan out{};
    if (!compile(sanitized, model, sampleRate, out)) {
        // compile() ya dejó identidad en `out`; se entrega tal cual.
        stampBass(out);
        return out;
    }
    // Estampar el nivel de perfil (el compilador no lo recibe en su API
    // exacta) y re-sellar: el checksum cubre el nivel, así que el plan
    // sigue verificando. La validación no depende del nivel.
    out.profileLevel = profileLevel;
    stampBass(out);
    if (!validatePlan(out, sampleRate)) {
        // No debería ocurrir (el nivel no entra en la validación); si
        // ocurre, fail-closed a identidad con el nivel estampado.
        HcrPlan fallback = makeIdentityPlan(0.0f, 0.0f, profileLevel);
        stampBass(fallback);
        return fallback;
    }
    return out;
}

HcrPlan HcrActionPlanner::plan(const HcrControlsV2& controls,
                               const RoomModalStateSpace& model,
                               float sampleRate) {
    return plan(controls, model, 0, 0.0f, sampleRate);
}

}  // namespace portal::hcr
