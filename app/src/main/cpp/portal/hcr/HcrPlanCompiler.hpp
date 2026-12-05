// HcrPlanCompiler.hpp — PHA-6 V2 Holografía Causal Resonante, PASO 3 (§17).
//
// Compilador del plan HCR: construye el HcrPlan inmutable (FIR 2×2 causal +
// mezcla + ξ + checksum) y lo publica por doble slot con índice/generación
// atómica (§9.8). Todo el trabajo pesado (Gramianos, ξ, validación) ocurre
// FUERA del hilo RT (§6.1): el hilo de audio solo toma el índice una vez
// por bloque y ejecuta el FIR preasignado. Sin alloc/lock/IO/JNI en RT.
//
// API EXACTA (el cableado depende de ella):
//   HcrPlan compileN0Plan(float sampleRate);
//   bool    compile(const HcrControlsV2& controls,
//                   const RoomModalStateSpace& model, float sampleRate,
//                   HcrPlan& out);
//   bool    validatePlan(const HcrPlan& plan, float sampleRate);
//
// Plan N0 (M2, orden de Esse): modelo modal sintético §10 como prior, FIR
// 2×2 causal + transporte de fase, mezcla HCR 0.35, modo FOCUS, curvatura /
// flujo / boundaryMemory / roomCorrection / maxBoost en 0. Es lo primero
// que Esse va a probar en la 520.
//
// Lección medida reutilizada (v1.0, PortalCompiler.cpp, Fase 1): el intento
// de ajuste FIR sin H medida FALLA la validación de centro/suavidad y cae a
// identidad (taps=1) — documentado con sonda numérica. Por eso el candidato
// FIR de la 520 es la identidad: sin H medida no se finge corrección. El
// cerrojo validatePlan es el mismo espíritu que el Paso 4 de v1.0
// (causalidad, coeficientes finitos, techo de ganancia, centro, suavidad),
// endurecido al headroom que exige la tarea: Σ|fir| por salida ≤ 1.0.
// Si la validación falla, el plan cae a identidad; NUNCA se publica un
// plan ajustado inválido.
//
// ξ del plan: ratio de condición λ_min/λ_max del Gramiano de
// controlabilidad Wc en el horizonte de la apertura temporal
// (computeControllabilityGramian + gramianConditionRatio del frente 1,
// firmas exactas del encargo). Es el número §10: a 60 ms cae entre los
// ratios de 50 ms (0.06569729) y 120 ms (0.04845157). El ξ LATD completo
// (χ_c·χ_o·Q_conf con Wo y Emin, evaluateAperture del frente 1) exige un
// mapa de medición C que en N0 no existe; no se inventa observabilidad.
// El plan publica su ξ para que el renderer aplique la degradación M2
// (ξ < umbral → mezcla hacia referencia) en planes dinámicos.
//
// Degradación M2 en compile(): si ξ < reachabilityThreshold, la mezcla se
// escala por ξ/umbral. compileN0Plan NO aplica esa degradación: el plan N0
// es el plan activo especificado (mezcla 0.35) y su ξ (~0.06 < 0.65) queda
// publicado en el plan para que el renderer lo degrade si el coordinador
// lo decide. La tensión es deliberada y queda registrada aquí, no oculta.
//
// Precondición de compile(): los controles llegan YA sanitizados por
// HcrActionPlanner al nivel de perfil correcto (sanitize() aplica el
// bloqueo de apertura en N0, el gate de ORBIT y el apagado de
// curvatura/flujo/corrección/boost sin medición). compile() valida rangos
// y guardas duras, pero no reescribe los controles.
// El nivel de perfil del plan lo estampa el planificador (el compilador
// no recibe nivel en su API exacta); lo hace re-sellando el plan, con
// checksum válido, antes de entregarlo.

#pragma once

#include <atomic>
#include <cstdint>

#include "FiniteHorizonGramian.hpp"
#include "PortalHcrTypes.hpp"
#include "RoomModalStateSpace.hpp"

namespace portal::hcr {

// ── Estimación APROX del campo (2.5.528 ítem 1) ───────────────────────────
// El perfil APROX trae curvature_map/flux_map en 0 y SIN unidades
// definidas (§1.5 del mapa 528: el mapa no alimenta a ningún consumidor
// y su formato/unidades no existen en el perfil) — no se pueden consumir
// como mapas. Lo que SÍ trae el APROX es el modelo image-source del que
// el perfil mismo se construyó (APROX-REPORTE §2: 7 trayectorias,
// directo 3.03 m + 6 reflexiones con retardos y niveles). La estimación
// que consume compile() es la MEDIA de ese modelo, en dos escalares
// normalizados 0..1 (el plan es escalar: una mezcla, un ξ — un mapa por
// banda solo entraría como su media, así que no se hace plumbing por
// banda; el seam para un futuro perfil medido con mapas es
// compileWithEstimates() + HcrAproxEstimates explícitos):
//   · curvatureMean = κ̂ = κ_ponderada / κ_directa. κ_directa = 2/3.03
//     = 0.6601 m⁻¹; κ_ponderada por energía de las 7 trayectorias
//     (r = 3.03/3.30/3.61/4.16/4.26/5.77/10.88 m, pesos 10^(dB/10) con
//     dB = 0/-0.8/-1.6/-2.7/-3.0/-5.6/-11.1) = 0.5494 m⁻¹. κ̂ = 0.8323.
//   · fluxMean = φ = fracción de energía image-source procedente del
//     hemisferio frontal (directo + pared frontal: (1+0.832)/3.9149)
//     = 0.4679. Proxy de coherencia del flujo, NO una medición P-U
//     (fluxConfidence del APROX es 0: sin sensor no hay flujo medido).
// aproxEstimated = true significa "estos números son ESTIMADOS, nunca
// medidos": compile() estampa plan.aproxEstimated=1 cuando los aplica.
// Un futuro N3 medido pasa sus medias con aproxEstimated=false y el
// plan queda marcado como medido (0).
struct HcrAproxEstimates {
    float curvatureMean = 0.8323f;  // κ̂ media del modelo image-source APROX
    float fluxMean = 0.4679f;       // φ frontal del modelo image-source APROX
    bool aproxEstimated = true;     // true = ESTIMADO APROX, nunca medido
};

// Constantes de la modulación curvatura/flujo → plan (2.5.528 ítem 1).
// Acotadas para que el efecto sea sutil y medible, nunca dominante:
// con los topes APROX (curvatura/flujo ≤ 50) y peso 20, la mezcla sube
// ≤ ~4%, el tap retardado es ≤ 0.0083 y el crossfeed ≤ 0.047 (0.070 en
// un lado con dirección extrema 0/100); con peso 100 el tap llega a
// 0.042 y la mezcla a +21% (N3 medido, sin tope APROX).
inline constexpr double kAproxCurvatureMixGain = 0.5;   // ganancia de mezcla
inline constexpr double kAproxCurvatureTapAmp = 0.10;   // amplitud tap retardado
inline constexpr double kAproxCurvatureTapDelayMs = 1.0;  // retardo del tap
inline constexpr double kAproxFlowCrossfeedGain = 0.20;  // crossfeed L<->R

// ── API EXACTA ─────────────────────────────────────────────────────────────

// Plan activo N0 (M2). Devuelve el plan por valor; si algo interno falla,
// devuelve identidad con mezcla 0 (válida y sellada), nunca un plan roto.
[[nodiscard]] HcrPlan compileN0Plan(float sampleRate);

// Compila un plan desde controles (ya sanitizados por el planificador) +
// modelo modal. Devuelve true con el plan en `out`, o false con `out` =
// identidad (mezcla 0) si la entrada o la validación fallan. La mezcla es
// temporalMix/100 degradada por ξ vs reachabilityThreshold (M2); el modo
// REFERENCE y los controles desactivados fuerzan mezcla 0. El candidato FIR
// de la 520 es identidad (sin H medida no hay ajuste válido; lección v1.0).
//
// 2.5.528 ítem 1 — CONSUMO de curvatura/flujo (antes no existía: el plan
// era identidad y mix/ξ no leían los controles 10–13, así que mover los
// sliders no sonaba). Con controles 10–13 > 0 y plan activo:
//   · energyFlow escala ξ: ξ' = ξ + e·φ·(1−ξ), e = energyFlow/100,
//     φ = fluxMean. El flujo es energía que llega: sube la apertura
//     útil y con ella la mezcla (la degradación M2 usa ξ').
//   · wavefrontCurvature escala la mezcla: mix' = mix·(1+0.5·c·w·κ̂),
//     c = wavefrontCurvature/100, w = curvatureWeight/100, κ̂ =
//     curvatureMean. Un frente curvo exige más mezcla temporal.
//   · FIR (lo que hace audible el cambio: con FIR identidad la mezcla
//     es inaudible — out = in·(1−mix)+fir·mix con fir = in): la
//     curvatura añade un tap retardado (dispersión temporal del frente
//     curvo: a = 0.10·c·w·κ̂ en el tap de 1.0 ms, retardo de la 1ª
//     reflexión del modelo APROX; el peso 11 modula TODO el efecto de
//     curvatura — con peso 0 la curvatura no suena) y el flujo añade
//     crossfeed (transferencia de energía L<->R: b = 0.20·e·φ,
//     asimétrico según flowDirection, 50 = simétrico). En 0, todo es
//     0 y el plan es BIT-IDÉNTICO al de antes (identidad, taps=1). Monótono y acotado:
//     Σ|fir| por fila = 1.0, mono DC = 1.0, side DC ≥ 0.5, tap directo
//     ≥ 0.5 — el cerrojo validatePlan lo verifica.
// Sin estimaciones explícitas, compile() usa las del modelo APROX
// (HcrAproxEstimates por defecto): hoy cualquier curvatura/flujo que
// llega a compile() es APROX por construcción (el gate solo la deja
// pasar con APROX autorizado o con N3, y no existe perfil N3).
bool compile(const HcrControlsV2& controls, const RoomModalStateSpace& model,
             float sampleRate, HcrPlan& out);

// Como compile(), con estimaciones explícitas (media de los mapas de un
// perfil medido, o del modelo APROX). El seam para Vía B (N3 medido):
// cuando el perfil traiga curvature_map/flux_map con unidades definidas,
// el llamador pasa sus medias aquí con aproxEstimated=false.
bool compileWithEstimates(const HcrControlsV2& controls,
                          const RoomModalStateSpace& model, float sampleRate,
                          const HcrAproxEstimates& estimates, HcrPlan& out);

// CERROJO. true solo si el plan es publicable: checksum válido, taps en
// rango, mezcla/ξ en [0,1], coeficientes finitos (toda la matriz, no solo
// t<taps), headroom Σ|fir| por salida ≤ 1.0, camino directo en tap 0
// (≥ 0.5 por diagonal, tap 0 = directo, sin pre-ringing), centro preservado
// (ganancia mono DC en [0.7, 1.0], positiva; ganancia side DC ≥ 0.5) y
// suavidad espectral (saltos de magnitud ≤ 0.35 entre bins logarítmicos
// 63 Hz–8 kHz, adaptado del Paso 4 de PortalCompiler v1.0).
// sampleRate debe ser finito y estar en [8000, 192000] Hz.
[[nodiscard]] bool validatePlan(const HcrPlan& plan, float sampleRate);

// ── Ayudas (aditivas; no forman parte de la API exacta) ───────────────────

// Plan identidad sellado, con generación asignada del contador global del
// compilador. Es el fallback honesto de todos los caminos.
[[nodiscard]] HcrPlan makeIdentityPlan(float mix, float xi,
                                       uint32_t profileLevel);

// ξ del plan para un modelo y un horizonte: λ_min/λ_max de Wc(horizonte)
// (frente 1). 0.0 si el modelo es inválido o el horizonte no es válido. El
// horizonte se cuantiza al múltiplo entero más cercano de kS10DtS (0.25 ms,
// rejilla ZOH del §10).
[[nodiscard]] double computePlanXi(const RoomModalStateSpace& model,
                                   double horizonS) noexcept;

// ── Doble slot, publicación sin bloqueo (§9.8) ─────────────────────────────
// Un solo escritor (el planificador). El lector RT toma el índice una vez
// por bloque; la copia del slot activo es coherente porque el escritor
// solo escribe el slot inactivo y voltea el índice con release/acquire.
// load() verifica checksum/isValid y devuelve false si el slot está vacío
// o fue publicado mientras se copiaba (el lector conserva su plan viejo).
// La generación la asigna el compilador al construir el plan; el slot no
// la reescribe.
class HcrPlanDoubleSlot {
public:
    HcrPlanDoubleSlot() = default;
    HcrPlanDoubleSlot(const HcrPlanDoubleSlot&) = delete;
    HcrPlanDoubleSlot& operator=(const HcrPlanDoubleSlot&) = delete;

    // Publica una copia del plan (ya sellado y validado por el llamador).
    // El plan debe pasar validatePlan(); si no lo pasa, no se publica nada
    // y se devuelve false (el slot activo anterior sigue vigente).
    bool publish(const HcrPlan& plan, float sampleRate) noexcept;

    // Copia el plan activo. false si no hay plan publicado aún o si la
    // copia no verifica (el llamador conserva su plan anterior).
    [[nodiscard]] bool load(HcrPlan& out) const noexcept;

    // Generación del plan activo (0 = sin plan publicado aún).
    [[nodiscard]] uint64_t generation() const noexcept;

private:
    HcrPlan slots_[2]{};
    std::atomic<uint32_t> active_{0};
};

}  // namespace portal::hcr
