// HcrActionPlanner.hpp — PHA-6 V2 Holografía Causal Resonante, PASO 3 (§17).
//
// Planificador de acciones HCR (off-RT, §3.5/§6.1): toma controles +
// modelo modal + perfil y devuelve un HcrPlan inmutable. En la 520 delega
// en compileN0Plan()/compile() del compilador; el SVD/QR, los Gramianos,
// ξ, la optimización, la simulación de pico/distorsión/headroom y la
// validación hold-out viven en el planificador/compilador, nunca en el
// hilo RT (§6.1). El planificador NO toca audio: solo decide qué plan
// rige y lo entrega sellado.
//
// Rutas:
//   - Controles desactivados → plan identidad, mezcla 0 (bypass).
//   - Perfil N0 + activo → compileN0Plan(): plan activo N0 (M2), mezcla
//     0.35, prior sintético §10. Es lo primero que Esse va a probar.
//   - Perfil N1+ + activo → compile(): mezcla temporalMix degradada por
//     ξ vs umbral (M2); FIR identidad en la 520 (sin H medida no hay
//     ajuste válido; lección v1.0). El planificador estampa el nivel de
//     perfil en el plan y lo re-sella (el compilador no recibe nivel en
//     su API exacta); la validación no depende del nivel, así que el
//     re-sellado no reabre el cerrojo.
//   - Cualquier fallo de compile() → el compilador ya devuelve identidad
//     en `out`; el planificador la entrega tal cual (fail-closed).
//
// El planificador es quien sanitiza los controles al nivel de perfil y
// confianza de trayectoria dados (bloqueo de apertura en N0, gate de
// ORBIT, apagado de curvatura/flujo/corrección/boost sin medición).
// Sin estado mutable: dos planificadores no comparten nada; el estado
// publicado vive en HcrPlanDoubleSlot (compilador).

#pragma once

#include <cstdint>

#include "HcrPlanCompiler.hpp"
#include "PortalHcrTypes.hpp"
#include "RoomModalStateSpace.hpp"

namespace portal::hcr {

class HcrActionPlanner {
public:
    HcrActionPlanner() = default;

    // Punto de entrada del planificador (off-RT). `profileLevel` es el
    // nivel N0–N4 del perfil cargado; `trajectoryConfidence` es la
    // confianza de trayectoria en [0,1] (gate de ORBIT, M7). Devuelve
    // siempre un plan válido y sellado; en fallo, identidad.
    // 2.5.531 (control 24): el plan lleva estampada la gestión de graves
    // RESUELTA (resolveBassManagement con la topología): 2.1 → sub
    // presente → cruce activo en el cruce medido, dueño el Genezi.
    // `layoutKind` es el tipo de la topología cargada (kStereo2_1 para
    // la Genezi N1); la sobrecarga sin él usa la topología Genezi.
    [[nodiscard]] HcrPlan plan(const HcrControlsV2& controls,
                               const RoomModalStateSpace& model,
                               uint32_t profileLevel,
                               float trajectoryConfidence,
                               float sampleRate);
    [[nodiscard]] HcrPlan plan(const HcrControlsV2& controls,
                               const RoomModalStateSpace& model,
                               uint32_t profileLevel,
                               float trajectoryConfidence,
                               float sampleRate, uint32_t layoutKind);

    // Sobrecarga N0: sin perfil (nivel 0, confianza 0). Con controles
    // activos devuelve el plan N0; desactivados, identidad mezcla 0.
    [[nodiscard]] HcrPlan plan(const HcrControlsV2& controls,
                               const RoomModalStateSpace& model,
                               float sampleRate);
};

}  // namespace portal::hcr
