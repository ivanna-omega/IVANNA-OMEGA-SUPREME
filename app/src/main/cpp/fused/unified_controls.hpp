#pragma once
// unified_controls.hpp — FUSIÓN HOMOGÉNEA 518, Vía 3 (2026-12-01).
//
// El resolutor ÚNICO de controles de la cadena fusionada: un solo sitio
// donde cada efecto duplicado se resuelve a un solo dueño, con una sola
// regla, probada por matriz (tests/test_fusion_unified_518.cpp).
//
// ANTES (base 517): la resolución vivía desperdigada — el enrutado del
// upmix (`max` de dos paneles), el arbitraje del guardián AntiDolby
// (Fallo 3b) y el presupuesto tonal Harman (Fallo 3c) corrían inline en
// FusedChain::pushEffectiveControls por bloque; el RT60 vivía en dos
// campos que en Ruta B divergían por construcción (el snapshot y los
// atomics solo llevan el de HOLOS; el de SALA quedaba fijo en 0.34);
// y el XTC corría DOS veces en 2.0+ (serial en FusedSpatial + matriz
// TΩ/D10 al final de la cadena).
//
// DESPUÉS: todo eso es UNA función pura por bloque
// (resolveUnifiedEffectiveControls) + UNA regla estática en la ingesta
// (resolveStaticControls). Pura = sin estado, sin I/O, sin malloc:
// los mismos inputs dan los mismos outputs, en cualquier ruta, en
// cualquier hilo. Idempotente: aplicarla dos veces es aplicarla una.
//
// ALCANCE (orden de Esse): 2.0 en adelante. Las reglas son idénticas en
// los tres modos SALVO la del XTC (solo speakers-like) y el RT60 (mismo
// valor en los tres modos). HEADPHONES debe salir BIT-IDÉNTICO: el
// head-tracking, la HRTF y el render binaural no se tocan.
//
// REGLAS (verbatim de la base 517, concentradas, no reinventadas):
//   U1 Upmix: efectivo = max(spatial, dynamics); enabled = OR.
//      Dueño único: SpatialControls (el upmixer HOA vive ahí; a Ruta B
//      solo viaja el valor espacial — FusedControls.kt).
//   U2 RT60: dueño único del VALOR = FieldControls.roomRt60 (es el que
//      viaja en snapshot + atomics g_holos_room_rt60 a ambas rutas; la
//      BRIR de SALA VIVA ya se sintetizaba con él — FALLO 5).
//      ListenerRoomControls.rt60Sec pasa a espejo resuelto.
//      Default 0.34 = 0.34: sin cambio en default.
//   U3 Harman: prioridad ARMONÍA (curve != 0) > Φ (phiAmount > 0) >
//      SALA VIVA (hearingProfile == 1); con ARMONÍA, Φ se atenúa a la
//      mitad de su wet (phiScale 0.5, su corrección Harman no se puede
//      separar de su campo). hearingProfile == 2 (CUSTOM) nunca se
//      suprime. El dueño queda registrado (HarmanOwner) en telemetría.
//   U4 XTC (2.0+): si TΩ va a correr (volumetricEnabled && !neutral &&
//      speakers-like), TΩ posee el XTC y el serial se apaga
//      (eff.spatial.xtcEnabled = false). Con TΩ apagada, el serial
//      conserva el valor del usuario (fallback). En HEADPHONES no hay
//      TΩ: el serial conserva su valor como siempre.
//   U5 Guardián AntiDolby (verbatim): spatial.width × spread;
//      tonal.highDb + boost; dynamics.width × widenFactorEff, con
//      widenFactorEff = 1.0 en SPEAKERS o con render binaural 3D
//      (Fallo 3b: el M/S no se inyecta sobre ITD/ILD ya codificados).
//
// NO-RESUELTO AQUÍ (Fase 2, ver DISENO-FUSION-7.md §6): ancho (tres
// dueños que pueden ser tres efectos distintos), reverb en GENEZI (dos
// convoluciones con la misma IR), armónicos (tres generadores), STFT
// única. Esos solo se fusionan con medición aislada por control.
//
// NO TOCAR: el techo final (dos pasadas NO equivalentes — la mezcla wet
// entre ambas cambia el resultado), ningún control de audífonos, ningún
// motor DSP, el snapshot (sin campos nuevos en este incremento; v19 es
// del coordinador de telemetría).
#include <algorithm>

#include "../include/omega_control_bus.h"
#include "fused/fused_controls.hpp"

namespace ivanna::fused {

// Dueño único de la curva Harman tras la resolución (telemetría).
enum class HarmanOwner : int {
    kNone = 0,         // nadie empuja hacia Harman
    kTonal = 1,        // ARMONÍA (tonal.curve != 0) posee la curva
    kPhi = 2,          // Φ (field.phiAmount > 0) posee la curva
    kListenerRoom = 3  // SALA VIVA (hearingProfile == 1) es la única fuente
};

// Lo que la resolución decidió en este bloque (solo lectura, telemetría).
struct UnifiedResolution {
    float phiScale = 1.0f;                  // 1.0 o 0.5 (U3)
    HarmanOwner harmanOwner = HarmanOwner::kNone;
    bool hearingSuppressed = false;         // SALA perdió su Harman (U3)
    float upmixImmersivity = 0.0f;          // max(spatial, dynamics) (U1)
    bool upmixEnabled = false;              // OR (U1)
    bool xtcOwnedByTOmega = false;          // TΩ posee el XTC (U4)
    float roomRt60 = 0.34f;                 // valor canónico (U2)
};

// ── Parte estática: solo depende de los controles del usuario. ──────────
// Se aplica en la INGESTA (FusedChain::distributeControls, que cubre
// setControls, avance de rampa y fundido de modo), así userControls_ ya
// guarda el valor canónico y la rampa interpola valores resueltos.
//   · RT60 (U2): el espejo de sala sigue al valor del campo.
inline void resolveStaticControls(FusedControls& c) noexcept {
    c.listenerRoom.rt60Sec = c.field.roomRt60;
}

// ── Parte dinámica: controles efectivos de UN bloque. ───────────────────
// `user` son los controles del usuario (ya resueltos en lo estático);
// gW/gE/gS/gI son los valores del guardián AntiDolby para este bloque
// (los lee el llamador de brain_, que corre primero); tOmegaWillRun es
// si la etapa TΩ va a correr en este bloque (puerta: volumetricEnabled
// && !neutral && speakers-like). Devuelve los controles efectivos y, si
// `out` no es nulo, lo que la resolución decidió. No toca `user`.
inline FusedControls resolveUnifiedEffectiveControls(
    const FusedControls& user,
    float guardianWidener, float guardianEqBoostDb,
    float guardianSpreadMul, float guardianIntensity,
    bool tOmegaWillRun, UnifiedResolution* out) noexcept {
    FusedControls eff = user;
    UnifiedResolution res;

    // U2 (idempotente): el espejo de sala sigue al valor del campo.
    eff.listenerRoom.rt60Sec = eff.field.roomRt60;
    res.roomRt60 = eff.field.roomRt60;

    // U5 (verbatim): modulación del guardián, ponderada por intensidad.
    // Con intensidad 0 (MANUAL) no hay modulación (factores 1.0).
    const float spreadFactor = 1.0f + (guardianSpreadMul - 1.0f) * guardianIntensity;
    const float widenFactor = 1.0f + (guardianWidener - 1.0f) * guardianIntensity;
    // ORBE·Ω: ancho efectivo = ancho del usuario × spread del guardián.
    eff.spatial.width = clampf(eff.spatial.width * spreadFactor, 0.0f, 2.0f);
    // ARMONÍA: agudos efectivos = agudos del usuario + boost del guardián.
    eff.tonal.highDb = clampf(eff.tonal.highDb + guardianEqBoostDb * guardianIntensity,
                              -12.0f, 12.0f);

    // U1 (verbatim): enrutado del upmix — la inmersión la gobierna PULSO
    // pero el upmixer HOA vive en ORBE·Ω. Efectivo = el mayor de los dos
    // paneles. El upmixer se enciende si el usuario lo activó en el panel
    // espacial O si la inmersión de PULSO es > 0. NO se deriva de la
    // inmersividad espacial cruda: su default es 1.25 y setNeutral() la
    // pone a 0, pero un valor residual no debe encender el upmixer solo.
    eff.spatial.upmixImmersivity =
        std::max(eff.spatial.upmixImmersivity, eff.dynamics.upmixImmersivity);
    eff.spatial.upmixEnabled =
        eff.spatial.upmixEnabled || eff.dynamics.upmixImmersivity > 0.0f;
    res.upmixImmersivity = eff.spatial.upmixImmersivity;
    res.upmixEnabled = eff.spatial.upmixEnabled;

    // U5 / Fallo 3b (verbatim): el guardián NO inyecta StereoWidener
    // (M/S) sobre un render binaural 3D ni en SPEAKERS — el widener M/S
    // remezcla mid/side y destruye el ITD/ILD que ORBE·Ω, HOLOS·Ω, el
    // HRTF o el upmix HOA acaban de codificar. Solo se suprime el FACTOR
    // del guardián: el ancho que el usuario puso a mano en PULSO se
    // respeta. Sin render binaural activo y en audífonos, el guardián
    // modula como siempre (MUSIC widener 1.35).
    const bool speakers = eff.spatial.mode == OmegaOutputMode::SPEAKERS;
    const bool binaural3d =
        !speakers &&
        (eff.spatial.amount > 0.0f || eff.spatial.hrtfWet > 0.0f ||
         eff.spatial.upmixEnabled || eff.spatial.wfsSpread > 0.0f ||
         eff.field.amount > 0.0f);
    const float widenFactorEff = (speakers || binaural3d) ? 1.0f : widenFactor;
    // PULSO: ancho efectivo = ancho del usuario × widener del guardián
    // (×1.0 cuando el arbitraje lo suprime).
    eff.dynamics.width = clampf(eff.dynamics.width * widenFactorEff, 0.0f, 2.0f);

    // U3 / Fallo 3c (verbatim): presupuesto tonal único. Tres fuentes
    // empujaban hacia Harman a la vez: ARMONÍA (EvoEQ Harman 2018 ×0.5,
    // o élite-lean), Φ dentro de HOLOS·Ω (target Harman AE/OE 2018 por
    // defecto, corrección cut-only) y SALA VIVA (hearingProfile==1,
    // aproximación +2.9 dB graves / +1.0 dB agudos). Dueño único por
    // prioridad: 1. ARMONÍA posee la curva: SALA pierde su Harman y Φ
    // se atenúa a la mitad de su wet. 2. Sin ARMONÍA, Φ posee la curva:
    // SALA pierde su Harman. 3. Sin ARMONÍA ni Φ, SALA puede ser la
    // única fuente Harman. hearingProfile==2 (CUSTOM) nunca se suprime.
    res.phiScale = 1.0f;
    res.hearingSuppressed = false;
    res.harmanOwner = HarmanOwner::kNone;
    if (eff.tonal.curve != 0) {
        if (eff.listenerRoom.hearingProfile == 1) {
            eff.listenerRoom.hearingProfile = 0;
            res.hearingSuppressed = true;
        }
        res.phiScale = 0.5f;
        res.harmanOwner = HarmanOwner::kTonal;
    } else if (eff.field.phiAmount > 0.0f) {
        if (eff.listenerRoom.hearingProfile == 1) {
            eff.listenerRoom.hearingProfile = 0;
            res.hearingSuppressed = true;
        }
        res.harmanOwner = HarmanOwner::kPhi;
    } else if (eff.listenerRoom.hearingProfile == 1) {
        res.harmanOwner = HarmanOwner::kListenerRoom;
    }
    eff.field.phiAmount = clampf(eff.field.phiAmount * res.phiScale, 0.0f, 1.0f);

    // U4: XTC único en 2.0+. Si TΩ va a correr, TΩ posee la cancelación
    // de diafonía (matriz Kirkeby 2×2 64-bit o kernel LTI D10) y el XTC
    // serial de FusedSpatial se apaga: dos XTC en serie sobre-cancelan
    // (colorean). Con TΩ apagada, el serial conserva el valor del
    // usuario (fallback). En HEADPHONES no hay TΩ: sin cambio.
    const bool speakersLike = ivanna::omega_output_is_speakers_like(eff.spatial.mode);
    res.xtcOwnedByTOmega = tOmegaWillRun && speakersLike;
    if (res.xtcOwnedByTOmega) eff.spatial.xtcEnabled = false;

    eff.clamp();

    // Puerta Genezi (Fallo 3a, verbatim): el modo efectivo de HOLOS·Ω
    // sigue a spatial.mode en cada bloque.
    eff.field.mode = eff.spatial.mode;

    if (out != nullptr) *out = res;
    return eff;
}

}  // namespace ivanna::fused
