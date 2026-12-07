#pragma once
// fused_controls.hpp — FUSIÓN MAGISTRAL (2026-11-18, directiva de Esse).
//
// Los ~45 efectos del producto se fusionan en 7 operadores únicos. Este
// header es LA ÚNICA superficie de control de la cadena fusionada: cada
// operador expone SOLO su struct de aquí. Los cascarones y controles de los
// efectos fusionados quedan como LEGACY (sus bridges *_controls_bridge.cpp y
// *_globals_effect.cpp siguen existiendo — nunca se borra código — pero la
// UI y la cadena caliente ya no los usan; la fuente de verdad es
// FusedControls).
//
// Reglas duras:
//  - Matched-LUFS: ganancia neta 0.0 dB SOLO EN NEUTRO (bit-transparente)
//    y como objetivo NOMINAL de P8 (el compilador compensa la pérdida
//    MEDIDA con el trim; ver experience_compiler.cpp). NO es una
//    propiedad de la cadena enganchada: la P0 enganchada sin trim mide
//    −6.065/−6.274 dB en banda ancha (p0_reference_values.hpp) y ALL7
//    a 1.0 mide −14.18 dB (test_p1p4_ablation.cpp, sonda #1432). La
//    afirmación vieja ("0.0 dB siempre") quedó RETIRADA el 2026-11-26
//    (P1+P4, ver tests/p1p4_golden_rule.md): fuera de neutro, la única
//    ganancia es la que dictan los controles Y la que mide la cadena.
//  - Neutro = bit-transparente: process() no toca el buffer cuando
//    isNeutral() es true (así la cadena en doble precisión mide el piso
//    aritmético, no el redondeo float32).
//  - Todos los controles se clampan (fail-closed); ningún valor fuera de
//    rango llega al DSP.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../include/omega_control_bus.h"

namespace ivanna::fused {

// Máximo de frames por llamada a process() sin re-allocar: cada operador
// pre-reserva su scratch en prepare() para este tamaño y procesa en
// trozos si le llega un bloque mayor. Sin malloc en el camino caliente.
constexpr int kFusedMaxBlockFrames = 8192;

inline float clampf(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    return std::clamp(v, lo, hi);
}

// ── 1. OPERADOR ESPACIAL ÚNICO ──────────────────────────────────────────────
// Fusiona: ORBE + WFS + HOA + HRTF (SOFA) + Crosstalk Canceller + Head
// Tracker SO(3) + Scene Geometry Renderer + Stereo Object Decomposer +
// AuxFieldCoherence + AuxGeneziRoute + DopPacketizer.
// Controles (solo estos): azimut, distancia, ancho, modo.
// El upmixer HOA vive aquí (crea el campo que el decoder HOA consume —
// unidad indivisible); el control de inmersión se expone en Dinámica.
struct SpatialControls {
    float amount = 1.0f;            // ORBE amount 0..1 (0 = bypass). Default 1.0 (directiva 2026-11-08).
    float azimuthDeg = 0.0f;        // azimut -180..180 deg.
    float distanceM = 1.0f;         // distancia 0.15..2.0 m.
    float width = 1.0f;             // ancho 0..2 (1 = neutro).
    // v2.5.522 (D1, auditoría 521 §3.1): spread/proximidad/difuso de ORBE.
    // Antes no existían aquí y FusedSpatial::applyControls() fijaba valores
    // duros (spread = width, proximidad 3.0 dB, difuso 0.5), así que los
    // sliders del snapshot (orbe_spread/proximity_db/diffuse) no sonaban
    // en la cadena fusionada. Defaults = los valores duros viejos y los
    // defaults del snapshot/atomics/OrbeParams (1.0 / 3.0 / 0.5): a sliders
    // en default el sonido NO cambia. El spread del usuario multiplica al
    // width en applyControls (el width lleva la modulación del guardián
    // AntiDolby y en Ruta A es el propio slider Ancho; ver ahí).
    float spread = 1.0f;            // escala del azimut estimado 0..1.5.
    float proximityDb = 3.0f;       // techo del realce de proximidad 0..6 dB.
    float diffuse = 0.5f;           // cuánto side pasa al render directo 0..1.
    OmegaOutputMode mode = OmegaOutputMode::HEADPHONES;  // audífonos / bocinas (Genezi).
    float wfsSpread = 0.0f;         // apertura WFS 0..1 (0 = WFS apagado).
    float hrtfWet = 1.0f;           // wet HRTF 0..1.
    bool headTracking = true;       // seguimiento de cabeza (yaw). v2.5.471: la pose la alimenta IvannaHeadTracker (sensor → feedRotationVector en Ruta A, SET_HEAD_POSE en Ruta B). Default true desde v2.5.513 (fix ORBE): el head-tracking es función anunciada y en false no suena en instalación limpia. Nota: el comentario anterior lo justificaba por THD+N (ver test ThdAtEngaged), pero ese test no ejercita el flag — no hay medición del delta THD+N del flag en el repo; si se mide un coste, que se cite el test que lo mide.
    bool xtcEnabled = false;        // cancelación de diafonía (altavoces).
    bool upmixEnabled = false;      // upmixer HOA (off por defecto).
    float upmixImmersivity = 1.25f; // inmersividad del upmixer 0..2.
    // PARCHE v2.6 (Fallo 4 / Fallo 3): coherencia AUX en SPEAKERS (preset
    // GeneziRoom). Solo cuando auxEnabled==true el AuxField corre en
    // SPEAKERS-neutro; por defecto false, así un SPEAKERS-neutro fresco
    // sigue siendo bit-exacto y el test SpeakersModeGate pasa. Quien
    // quiera la coherencia de sala en altavoces pone auxEnabled=true.
    bool auxEnabled = false;
    // v2.5.472 (Fase 2, ítem E): escala del parallax por head-tracking
    // 0..1 (1 = comportamiento actual). Con 0 el tracker no mueve el
    // sonido (el azimut del control sigue mandando); con 1 el yaw/pitch/
    // roll del tracker se suman íntegros. Vive en SpatialControls (junto
    // a headTracking), NO en PhysicsControls (eliminado por el paquete
    // Física Nueva Consolidada). Lo cablea FusedSpatial::applyPose() y lo
    // escala el daemon en Ruta B (SET_HEAD_POSE / SET_PERCEPTUAL_STATE).
    float parallaxAmount = 1.0f;

    void clamp() noexcept {
        amount = clampf(amount, 0.0f, 1.0f);
        azimuthDeg = clampf(azimuthDeg, -180.0f, 180.0f);
        distanceM = clampf(distanceM, 0.15f, 2.0f);
        width = clampf(width, 0.0f, 2.0f);
        spread = clampf(spread, 0.0f, 1.5f);
        proximityDb = clampf(proximityDb, 0.0f, 6.0f);
        diffuse = clampf(diffuse, 0.0f, 1.0f);
        wfsSpread = clampf(wfsSpread, 0.0f, 1.0f);
        hrtfWet = clampf(hrtfWet, 0.0f, 1.0f);
        upmixImmersivity = clampf(upmixImmersivity, 0.0f, 2.0f);
        parallaxAmount = clampf(parallaxAmount, 0.0f, 1.0f);
        // GENEZI (evol-holos, 2026-11-26) es modo válido: NO se reescribe
        // a HEADPHONES (antes cualquier modo distinto de HEADPHONES/
        // SPEAKERS caía a HEADPHONES y el Genezi perdía su distinción).
        if (mode != OmegaOutputMode::HEADPHONES && mode != OmegaOutputMode::SPEAKERS &&
            mode != OmegaOutputMode::GENEZI)
            mode = OmegaOutputMode::HEADPHONES;
        // Puerta HRTF (phone-loop): sin ORBE no hay escena binaural que
        // renderizar. Si amount es 0, la HRTF también es 0: la cadena hace
        // bypass limpio en vez de sustituir por la HRTF sintética de reserva
        // (notch audible). El clamp corre en FusedChain::setControls, así que
        // cubre el slider, el JNI y el snapshot.
        // Excepción: con headTracking el HRTF SÍ es la escena — la pose
        // del tracker se renderiza por la etapa HRTF, que solo es
        // alcanzable con amount = 0 (con amount > 0 la etapa es ORBE y
        // el pitch no se oye por ella). Sin esta excepción la puerta
        // mataba el pitch audible por tracking (test PitchAudibleViaHrtfStage).
        if (amount <= 0.0f && !headTracking) hrtfWet = 0.0f;
    }
    // Neutro = nada de espacialización: la señal sale idéntica.
    // PARCHE v2.6 (Fallo 4, reemplaza el "nunca neutro en SPEAKERS" del
    // Fallo 4): en SPEAKERS el operador es neutro salvo que auxEnabled
    // esté activo (entonces el AuxField GeneziRoom corre por diseño y la
    // salida NO es bit-exacta). Con auxEnabled==false (default), un
    // SPEAKERS-neutro fresco es bit-exacto (el test SpeakersModeGate lo
    // exige); las colas de fundido las cubre FusedSpatial::process() con
    // hasActiveTail(), no isNeutral().
    bool isNeutral() const noexcept {
        // En GENEZI el AuxField también corre (como en SPEAKERS): con
        // auxEnabled la salida NO es bit-exacta.
        const bool auxActive = ivanna::omega_output_is_speakers_like(mode) && auxEnabled;
        return !auxActive && amount <= 0.0f && wfsSpread <= 0.0f && width == 1.0f &&
               hrtfWet <= 0.0f && !xtcEnabled && !upmixEnabled;
    }
};

// ── 2. OPERADOR DE CAMPO UNIFICADO ──────────────────────────────────────────
// Fusiona: HOLOS + Phi (Φ) + Gamma (Ley 1, campo Γ) + SpectralCore +
// NEU·Ω (compilador espectral holográfico) + IvannaFusionCore (etapa de
// campo del engine) + OmniField (IVANNA).
// Controles (solo estos): cantidad, bombeo cero, coherencia.
// La Fase B −102.79 dB (ancla linkBandGainsDb) se preserva: el operador
// envuelve HolosOperator sin tocarlo.
struct FieldControls {
    float amount = 1.0f;     // HOLOS amount 0..1. Default 1.0 (preset ATREVIDA 502, directiva Esse 2026-11-24).
    float phiAmount = 0.5f;  // Phi amount 0..1. Default 0.5 (directiva 2026-11-08).
    int phiPreset = 0;       // Phi: 0 teléfono, 1 sala, 2 auto.
    float pumping = 0.0f;    // bombeo 0..1. TARGET 0.0 (bombeo cero, magistral).
    float coherence = 0.8f;  // coherencia 0..1.
    float harmonics = 0.002f;  // armónicos HOLOS 0..0.002 (kHolosHarmonicsMaxValidated; ATREVIDA 502).
    float gamma = 1.0f;      // campo Γ (Ley 1) 0..2.
    float warmth = 0.0f;     // calidez 0..1.
    float dynamics = 1.0f;   // dinámica 0..1 (1 = sin compresión extra).
    float roomRt60 = 0.34f;  // RT60 de la sala del campo 0.05..1.5 s.
    // PARCHE v2.6 (Fallo 3a, Puerta Genezi en HOLOS·Ω): modo de salida.
    // FusedChain lo copia desde spatial.mode (pushEffectiveControls);
    // en SPEAKERS, FusedField apaga el render binaural GreenKernel y
    // la cola rir_ (diffuse=0). Default HEADPHONES (fail-closed).
    OmegaOutputMode mode = OmegaOutputMode::HEADPHONES;
    // Unificación espacial 2.5.509 (paso 5): OmniField y la cola difusa
    // tienen DUEÑO ÚNICO — estos dos campos de FieldControls. Antes
    // OmniField tomaba el amount de HOLOS (op.amount = controls_.amount)
    // y diffuse era un 0.85f fijo en fused_field.cpp; dos fuentes para lo
    // mismo. Defaults = valores vivos: omniAmount 1.0 (BOOT COMPLETO 473
    // + cadena fusionada) y diffuse 0.85 (ATREVIDA 502). El atómico
    // g_omni_amount conserva su default 0.0 SOLO como estado pre-push
    // fail-closed; el valor vivo es el de aquí. NOTA DE COMPORTAMIENTO:
    // al bajar HOLOS por debajo de 1.0, OmniField ya NO baja con él
    // (antes sí, porque lo seguía); pendiente de escucha en vivo.
    float omniAmount = 1.0f;  // OmniField amount 0..1 (1 = campo pleno).
    float diffuse = 0.85f;    // cola difusa HOLOS 0..1 (0.85 ATREVIDA 502).
    // 518-V1-B3: spread del estimador de azimut θ de HOLOS (0..1.5,
    // default 1.2 ATREVIDA 502). FusedField lo fuerza a 0 en bocinas
    // (SPEAKERS/GENEZI, puerta como F2/F4); en audífonos sigue vivo.
    float spread = 1.2f;
    // v2.5.522 (D4, auditoría 521 §3.2): distancia/proximidad/ancho de
    // HOLOS. Antes no existían aquí y pushParamsToEngines() dejaba los
    // defaults de HolosParams, así que los sliders del snapshot
    // (holos_distance_m/proximity_db/width) no sonaban en la cadena
    // fusionada. Defaults = los defaults de HolosParams (0.35 m / 6.0 dB
    // / 1.0, ATREVIDA 502): a sliders en default el sonido NO cambia.
    float distanceM = 0.35f;  // distancia base 0.15..2.0 m ("íntimo").
    float proximityDb = 6.0f;  // techo del realce de proximidad 0..6 dB.
    float width = 1.0f;        // escala de Γ_ancho 0..1.5.

    void clamp() noexcept {
        amount = clampf(amount, 0.0f, 1.0f);
        phiAmount = clampf(phiAmount, 0.0f, 1.0f);
        phiPreset = std::clamp(phiPreset, 0, 2);
        pumping = clampf(pumping, 0.0f, 1.0f);
        coherence = clampf(coherence, 0.0f, 1.0f);
        harmonics = clampf(harmonics, 0.0f, 0.002f);
        gamma = clampf(gamma, 0.0f, 2.0f);
        warmth = clampf(warmth, 0.0f, 1.0f);
        dynamics = clampf(dynamics, 0.0f, 1.0f);
        roomRt60 = clampf(roomRt60, 0.05f, 1.5f);
        omniAmount = clampf(omniAmount, 0.0f, 1.0f);
        diffuse = clampf(diffuse, 0.0f, 1.0f);
        spread = clampf(spread, 0.0f, 1.5f);
        distanceM = clampf(distanceM, 0.15f, 2.0f);
        proximityDb = clampf(proximityDb, 0.0f, 6.0f);
        width = clampf(width, 0.0f, 1.5f);
        // GENEZI (evol-holos, 2026-11-26) es modo válido: NO se reescribe
        // a HEADPHONES (ver SpatialControls::clamp).
        if (mode != OmegaOutputMode::HEADPHONES && mode != OmegaOutputMode::SPEAKERS &&
            mode != OmegaOutputMode::GENEZI)
            mode = OmegaOutputMode::HEADPHONES;
    }
    bool isNeutral() const noexcept { return amount <= 0.0f && phiAmount <= 0.0f && omniAmount <= 0.0f; }
};

// ── 3. MODELO OYENTE+SALA ───────────────────────────────────────────────────
// Fusiona: RIR (room_model / RirConvolver) + SAF (modelo espacial / PCA /
// HRTF) + Hearing Adaptation + BioControl 5D + corrección de sala (cut-only).
// Controles (solo estos): sala (RT60, tamaño), perfil auditivo.
struct ListenerRoomControls {
    float rt60Sec = 0.34f;    // RT60 0.05..1.5 s.
    float roomSizeM = 5.0f;   // tamaño de sala 2..12 m.
    float roomWet = 0.22f;    // wet RIR 0..1. Default 0.22 (valor vivo).
    int hearingProfile = 0;   // 0 = plano, 1 = Harman, 2 = personalizado.
    // v2.5.472 Fase 2 (Sala Viva): sala firma del catálogo SOFA medido
    // (SignatureRooms.kt). 0 = ninguna, 1..3 = salas. La sala pertenece
    // al operador oyente+sala (no a un struct Physics: eliminado por el
    // paquete Física Nueva Consolidada). Con 0 la sala firma no actúa.
    int signatureRoom = 0;
    float roomCorrDb[10] = {};  // corrección de sala, cut-only (-12..0 dB).
    // P1 (Frente B 517): prominencia MEDIDA del pico modal 171.5 Hz, en
    // dB (0.0 = sin medir → notch modal OFF, fail-closed). La profundidad
    // del corte es esta prominencia (clamp [0, 12]); la frecuencia y Q
    // las calcula living_room::modalNotchSpec (171.5 Hz a 20 °C, Q≈26.4).
    // Sin JNI todavía: la medición M-1 (barrido ESS) y su ABX la ponen
    // aquí; el cableado Kotlin/UI pertenece a otro frente.
    float modalPeakProminenceDb = 0.0f;  // [0..12] dB, 0 = sin medir (OFF).
    float modalPeakTempC = 20.0f;        // temperatura ambiente [−10..45] °C.

    void clamp() noexcept {
        rt60Sec = clampf(rt60Sec, 0.05f, 1.5f);
        roomSizeM = clampf(roomSizeM, 2.0f, 12.0f);
        roomWet = clampf(roomWet, 0.0f, 1.0f);
        hearingProfile = std::clamp(hearingProfile, 0, 2);
        signatureRoom = std::clamp(signatureRoom, 0, 3);
        for (int i = 0; i < 10; ++i)
            roomCorrDb[i] = clampf(roomCorrDb[i], -12.0f, 0.0f);
        modalPeakProminenceDb = clampf(modalPeakProminenceDb, 0.0f, 12.0f);
        modalPeakTempC = clampf(modalPeakTempC, -10.0f, 45.0f);
    }
    bool isNeutral() const noexcept {
        if (roomWet > 0.0f || hearingProfile != 0 || signatureRoom != 0) return false;
        if (modalPeakProminenceDb != 0.0f) return false;
        for (int i = 0; i < 10; ++i)
            if (roomCorrDb[i] != 0.0f) return false;
        return true;
    }
};

// ── 4. CORRECTOR DE TRANSDUCTOR ─────────────────────────────────────────────
// Fusiona: Volterra (H2) + EmfEstimator (Back-EMF) + Transducer Operator +
// Temporal Spatial Dynamics + Transient Detector.
// Controles (solo este): cantidad de corrección.
struct TransducerControls {
    float correction = 1.0f;    // cantidad de corrección 0..1. Default 1.0 (Volterra activo).
    float temporalAmount = 0.0f;  // dinámica espacial temporal 0..1.
    bool emfEnabled = true;       // sensado Back-EMF.

    void clamp() noexcept {
        correction = clampf(correction, 0.0f, 1.0f);
        temporalAmount = clampf(temporalAmount, 0.0f, 1.0f);
    }
    bool isNeutral() const noexcept { return correction <= 0.0f && temporalAmount <= 0.0f; }
};

// ── 5. BALANCE TONAL ÚNICO ──────────────────────────────────────────────────
// Fusiona: EvolutionaryEQ (512 bandas) + Psychoacoustics (ISO 226) +
// Perceptual Loudness (LUFS/trim) + EliteTargetCurves (Harman + insignia) +
// auto_eq_filter + EQ de usuario (10 bandas).
// Controles (solo estos): curva, trim.
struct TonalControls {
    int curve = 1;           // 0 = plana, 1 = Harman 2018, 2 = élite (insignia).
    float trimDb = 0.0f;     // trim -24..+24 dB (compensador maestro P8:
                             // lleva la ganancia neta NOMINAL a 0.0 dB
                             // compensando la pérdida MEDIDA de la cadena;
                             // la cadena sin trim NO es 0.0 dB, ver
                             // tests/p1p4_golden_rule.md).
    // El rango es ±24 dB (antes ±6 dB) porque el trim es el compensador
    // maestro de P8: la cadena real pierde ~14.2 dB con los 7 operadores
    // a 1.0 (NEURO solo −15.57 dB/unidad, medido, fix #1432 2026-11-25)
    // y el trim debe poder compensarla (+14.18 dB). El techo
    // (0.9885531f, −0.1 dBFS) sigue siendo la protección dura contra
    // clipping; el clamp solo acota el rango del control.
    float lowDb = 0.0f;      // graves -12..+12 dB.
    float midDb = 0.0f;      // medios -12..+12 dB.
    float highDb = 0.0f;     // agudos -12..+12 dB.
    // S3/510 — presencia 4-8 kHz -12..+12 dB. La v1.1 pone
    // presence_4k_8k = +2.0 y el motor no tenía dónde recibirlo
    // (sin campo en TonalControls ni slot JNI). Default 0.0 =
    // idéntico a antes: se suma ENCIMA de highDb en las bandas
    // 7-8 (4 kHz y 8 kHz) de FusedTonal::applyControls.
    float presenceDb = 0.0f;  // presencia 4-8 kHz -12..+12 dB.
    bool loudnessComp = true;  // compensación de loudness (ISO 226).
    // P8 — CORONA D10 (2026-11-25): escalar tonal CONTINUO 0..1.
    // Default 1.0 = comportamiento actual, sin cambio. Escala las 10
    // ganancias de banda (applyControls) y el EvoEQ por mezcla wet/dry
    // (processBlock128); el trimDb (trim maestro / compensador P8) NO se
    // escala. amount == 0 → neutro total (isNeutral true).
    float amount = 1.0f;     // escalar tonal 0..1 (1 = actual, 0 = neutro).

    void clamp() noexcept {
        curve = std::clamp(curve, 0, 2);
        trimDb = clampf(trimDb, -24.0f, 24.0f);
        lowDb = clampf(lowDb, -12.0f, 12.0f);
        midDb = clampf(midDb, -12.0f, 12.0f);
        highDb = clampf(highDb, -12.0f, 12.0f);
        presenceDb = clampf(presenceDb, -12.0f, 12.0f);  // S3/510.
        amount = clampf(amount, 0.0f, 1.0f);
    }
    bool isNeutral() const noexcept {
        if (amount <= 0.0f) return true;  // P8: escalar 0 = neutro total.
        return curve == 0 && trimDb == 0.0f && lowDb == 0.0f &&
               midDb == 0.0f && highDb == 0.0f && presenceDb == 0.0f;
    }
};

// ── 6. DINÁMICA MAESTRA ─────────────────────────────────────────────────────
// Fusiona: compresor multibanda LR4 + exciter + widener M/S + safety
// limiter + voice (prosodia) + upmix (ensanchamiento estéreo / inmersión).
// El upmixer HOA vive en el Operador Espacial (unidad indivisible con el
// decoder HOA); aquí "upmix" es el ensanchamiento estéreo final y el
// control de inmersión que gobierna al upmixer espacial.
// Controles (solo estos): pegada, ancho, seguridad.
struct DynamicsControls {
    float punch = 0.0f;           // pegada 0..1.
    float width = 1.0f;           // ancho M/S 0..2 (1 = neutro).
    float safety = 1.0f;          // seguridad / limitador 0..1 (1 = activo).
    float compThresholdDb = -12.0f;  // umbral del compresor -60..0 dB.
    float compRatio = 1.0f;       // ratio 1..20 (1 = sin compresión).
    float exciter = 0.0f;         // exciter 0..1.
    float voice = 0.0f;           // voz / prosodia 0..1.
    float upmixImmersivity = 0.0f;  // inmersión del upmixer espacial 0..2 (0 = off).
    // v2.5.522 (FORMATO .ivanna, ítem 12 de la auditoría 521): attack/
    // release del compresor multibanda. ANTES eran fijos 5/100 ms en
    // FusedDynamics::prepare() y el .ivanna.json los declaraba sin slot
    // (IvannaOmegaFile.kt:50). Defaults 5.0/100.0 ms = el sonido de la
    // 521 bit a bit: un perfil sin estos campos (o con los defaults)
    // suena idéntico a antes. Rangos: attack 0.1..500 ms, release
    // 10..5000 ms (los del validador ProfileApplier: (0,1000]/(0,5000],
    // acotados aquí al rango musical útil del motor).
    float compAttackMs = 5.0f;    // ataque del compresor 0.1..500 ms.
    float compReleaseMs = 100.0f;  // release del compresor 10..5000 ms.

    void clamp() noexcept {
        punch = clampf(punch, 0.0f, 1.0f);
        width = clampf(width, 0.0f, 2.0f);
        safety = clampf(safety, 0.0f, 1.0f);
        compThresholdDb = clampf(compThresholdDb, -60.0f, 0.0f);
        compRatio = clampf(compRatio, 1.0f, 20.0f);
        exciter = clampf(exciter, 0.0f, 1.0f);
        voice = clampf(voice, 0.0f, 1.0f);
        upmixImmersivity = clampf(upmixImmersivity, 0.0f, 2.0f);
        compAttackMs = clampf(compAttackMs, 0.1f, 500.0f);
        compReleaseMs = clampf(compReleaseMs, 10.0f, 5000.0f);
    }
    bool isNeutral() const noexcept {
        return punch <= 0.0f && width == 1.0f && compRatio <= 1.0f &&
               exciter <= 0.0f && voice <= 0.0f && safety <= 0.0f &&
               upmixImmersivity <= 0.0f;
    }
};

// ── 7. CUERPO RESONANTE (2.5.532) ────────────────────────────────────────
// Síntesis física de percusión sin muestras (ModalResonator, spatial/):
// los transientes de la música golpean un banco modal afinado. Operador
// canónico #7 (tras PULSO; NEURO corre primero, índice 0; orden de
// ejecución: NEURO → ORBE → HOLOS → SALA → VOLTERRA → ARMONÍA → PULSO →
// CUERPO). Nace en bypass (amount 0 = bit-exacto): nada audible sin ABX
// explícito de Esse.
struct ResonatorControls {
    float amount = 0.0f;      // 0..1: cantidad (0 = bypass bit-exacto).
    int material = 1;         // 0 madera, 1 membrana, 2 metal, 3 campana, 4 híbrido.
    float resonance = 0.5f;   // 0..1: escala del decaimiento (T60).
    float brightness = 0.5f;  // 0..1: peso de los modos altos en el excitador.
    float bodyHz = 120.0f;    // 60..400 Hz: fundamental del cuerpo (tamaño).
    float mix = 0.5f;         // 0..1: mezcla del cuerpo sobre la señal seca.

    void clamp() noexcept {
        amount = clampf(amount, 0.0f, 1.0f);
        material = std::clamp(material, 0, 4);
        resonance = clampf(resonance, 0.0f, 1.0f);
        brightness = clampf(brightness, 0.0f, 1.0f);
        bodyHz = clampf(bodyHz, 60.0f, 400.0f);
        mix = clampf(mix, 0.0f, 1.0f);
    }
    bool isNeutral() const noexcept { return amount <= 0.0f; }
};

// ── 6b. SPLIT ESTRUCTURAL HPSS (v2.5.522, FORMATO .ivanna) ───────────────
// Separación armónico/percusiva por STFT (median filtering, Fitzgerald
// 2010) — el operador Split estructural del formato .ivanna.json, MUERTO
// en la 521 (auditoría §3.12 / ítem 11: los campos se validaban y se
// guardaban pero nunca se aplicaban a ningún buffer).
// NO es un 8º operador canónico: es una ETAPA DE ACONDICIONAMIENTO de
// señal a la entrada de la cadena (antes de NEURO·Ω), sin reordenar los
// 7 operadores (NEURO → ORBE → HOLOS → SALA → VOLTERRA → ARMONÍA →
// PULSO). El diseño vive en analysis-ivanna/STRUCTURAL_SPLIT_DISENO_
// 2026-11-19.md; el módulo en fused/fused_split.hpp.
// Semántica (la que los perfiles .ivanna ya declaran):
//   salida = transientAmount · T + tonalAmount · H, con T + H = entrada
//   (máscaras de Wiener que suman 1: reconstrucción perfecta con
//   ganancias (1, 1)). transientAmount = cuánto del ataque queda;
//   tonalAmount = cuánto del cuerpo queda.
//   (0.0, 1.0) = BYPASS bit-exacto (el split no corre: así lo declara
//   xanadu.ivanna.json, "0.0 = sin split, la señal pasa íntegra").
//   (0.46, 1.0) = transitorios al 46% (−6.7 dB), cuerpo intacto
//   (voodoo_child.ivanna.json). Los ratios *_energy_ratio del archivo
//   son HUELLA medida, no controles: no se aplican.
// Default (0.0, 1.0) = apagado: los perfiles existentes suenan idéntico
// a la 521 hasta que un .ivanna.json (o la UI) lo encienda.
struct SplitControls {
    float transientAmount = 0.0f;  // ganancia de la vía transitoria 0..1.
    float tonalAmount = 1.0f;      // ganancia de la vía tonal 0..1.

    void clamp() noexcept {
        transientAmount = clampf(transientAmount, 0.0f, 1.0f);
        tonalAmount = clampf(tonalAmount, 0.0f, 1.0f);
    }
    // Neutro = bypass: la etapa no toca el buffer (bit-exacto, sin STFT).
    bool isNeutral() const noexcept {
        return transientAmount <= 0.0f && tonalAmount >= 1.0f;
    }
};

// ── 7. CEREBRO NEURAL ───────────────────────────────────────────────────────
// Fusiona: NPE (clasificador de género) + AudioBandEnergyClassifier +
// Predictive Audio Engine + Phase Oracle (Kalman) + Self-Healing Engine +
// IvannaTinyML / TinyMLKernel + Content Profile Engine + CinematicEngineHost
// (estos dos últimos viven en la capa de app/Kotlin y se gobiernan por el
// modo del cerebro; el núcleo nativo los cubre NPE + clasificador +
// predictivo + oráculo + self-healing + TinyML + bucle cerrado).
// Controles (solo este): modo auto/manual. Sin controles de audio: el
// cerebro observa y gobierna, no procesa la señal directamente (salvo el
// NPE y el bucle cerrado, que en MANUAL quedan en bypass).
struct BrainControls {
    int mode = 0;            // 0 = AUTO (adapta), 1 = MANUAL (observa, no actúa).
    float adaptation = 1.0f;  // cantidad de adaptación 0..1 (en MANUAL se fuerza a 0).

    void clamp() noexcept {
        mode = std::clamp(mode, 0, 1);
        adaptation = clampf(adaptation, 0.0f, 1.0f);
        if (mode == 1) adaptation = 0.0f;
    }
    // Neutro (audio) = el cerebro no actúa sobre la señal.
    bool isNeutral() const noexcept { return mode == 1 || adaptation <= 0.0f; }
};

// ── 8. CONSERVACIÓN PERCEPTUAL (árbitro de campo, 2026-11-21) ────────────
// NO es un operador más: es el árbitro físico-perceptual común del secreto
// de luna. Estado de campo único por banda (presión, velocidad de partícula
// 3D, energía, tiempo perceptual, curvatura) que los 7 operadores respetan;
// el solucionador central combina sus propuestas bajo energía-fase-
// causalidad. Vive en fused/perceptual_conservation.hpp/.cpp y se enchufa
// en FusedChain tras los 7 operadores + APEX, antes de la matriz TΩ.
// APAGADO por defecto (amount 0 = bypass bit-exacto, fail-closed).
struct ConservationControls {
    float amount = 0.0f;          // 0..1: cuánto aplica la conservación (0 = apagado)
    float energyCap = 1.0f;       // 0..1: techo de energía por banda (1 = sin techo)
    float phaseCoherence = 0.5f;  // 0..1: suavidad del cambio de ganancia (coherencia de fase)
    float inertia = 0.82f;        // 0..0.99: continuidad temporal del estado de campo

    void clamp() noexcept {
        amount = clampf(amount, 0.0f, 1.0f);
        energyCap = clampf(energyCap, 0.0f, 1.0f);
        phaseCoherence = clampf(phaseCoherence, 0.0f, 1.0f);
        inertia = clampf(inertia, 0.0f, 0.99f);
    }
    // Neutro (audio) = la capa no toca la señal.
    bool isNeutral() const noexcept { return amount <= 0.0f; }
};

// ── AGREGADO: LA ÚNICA SUPERFICIE DE CONTROL DE LA CADENA ──────────────────
struct FusedControls {
    SpatialControls spatial;
    FieldControls field;
    ListenerRoomControls listenerRoom;
    TransducerControls transducer;
    TonalControls tonal;
    DynamicsControls dynamics;
    ResonatorControls resonator;  // 7. CUERPO RESONANTE (2.5.532; bypass por defecto).
    BrainControls brain;
    ConservationControls conservation;  // 8. Árbitro de campo (apagado por defecto).
    SplitControls split;  // 6b. Split estructural HPSS (v2.5.522; bypass por defecto).
    // v2.5.523 (slot TΩ, orden de Esse 2026-12-04): interruptor de la
    // matriz XTC 2×2 (APEX volumétrica) para renders de archivo.
    // Default true = sonido 522 bit a bit (TΩ siempre ON en GENEZI).
    // false = la cadena es casi transparente (floor medido Fase A:
    // aire +1.08, dCorr -0.006). Solo tiene efecto en SPEAKERS/GENEZI
    // (tOmegaActive() exige modo altavoz); en HEADPHONES es no-op.
    // No es un operador: su apagado NO vuelve neutra la cadena
    // (isNeutral() no lo toca) y setNeutral() lo PRESERVA (como el
    // modo/azimut): el neutro ya apaga TΩ vía !isNeutral(), y al
    // re-enganchar debe volver el valor del usuario.
    bool tOmegaEnabled = true;

    void clamp() noexcept {
        spatial.clamp();
        field.clamp();
        listenerRoom.clamp();
        transducer.clamp();
        tonal.clamp();
        dynamics.clamp();
        resonator.clamp();
        brain.clamp();
        conservation.clamp();
        split.clamp();
    }
    // Toda la cadena neutra = bit-transparente (la medida de THD+N en
    // neutro es el piso aritmético de la cadena en doble precisión).
    bool isNeutral() const noexcept {
        return spatial.isNeutral() && field.isNeutral() &&
               listenerRoom.isNeutral() && transducer.isNeutral() &&
               tonal.isNeutral() && dynamics.isNeutral() &&
               resonator.isNeutral() &&
               brain.isNeutral() && conservation.isNeutral() &&
               split.isNeutral();
    }
    // Pone toda la cadena en neutro (bypass total, ganancia 1.0 exacta).
    void setNeutral() noexcept {
        spatial.amount = 0.0f;
        spatial.wfsSpread = 0.0f;
        spatial.width = 1.0f;
        spatial.hrtfWet = 0.0f;
        spatial.xtcEnabled = false;
        spatial.upmixEnabled = false;
        spatial.upmixImmersivity = 0.0f;
        spatial.auxEnabled = false;  // PARCHE v2.6: sin coherencia AUX en neutro.
        field.amount = 0.0f;
        field.phiAmount = 0.0f;
        field.omniAmount = 0.0f;  // Unificación 2.5.509 (paso 5): neutro apaga también OmniField.
        listenerRoom.roomWet = 0.0f;
        listenerRoom.hearingProfile = 0;
        listenerRoom.signatureRoom = 0;  // v2.5.472: sin sala firma en neutro.
        listenerRoom.modalPeakProminenceDb = 0.0f;  // P1: notch modal OFF.
        listenerRoom.modalPeakTempC = 20.0f;
        for (int i = 0; i < 10; ++i) listenerRoom.roomCorrDb[i] = 0.0f;
        transducer.correction = 0.0f;
        transducer.temporalAmount = 0.0f;
        tonal.curve = 0;
        tonal.trimDb = 0.0f;
        tonal.lowDb = 0.0f;
        tonal.midDb = 0.0f;
        tonal.highDb = 0.0f;
        tonal.presenceDb = 0.0f;  // S3/510: sin esto el neutro dejaba la presencia vieja.
        dynamics.punch = 0.0f;
        dynamics.width = 1.0f;
        dynamics.compRatio = 1.0f;
        dynamics.exciter = 0.0f;
        dynamics.voice = 0.0f;
        dynamics.safety = 0.0f;
        dynamics.upmixImmersivity = 0.0f;
        resonator.amount = 0.0f;  // 7. CUERPO RESONANTE en bypass.
        brain.mode = 1;
        brain.adaptation = 0.0f;
        conservation.amount = 0.0f;
        conservation.energyCap = 1.0f;
        conservation.phaseCoherence = 0.5f;
        conservation.inertia = 0.82f;
        split.transientAmount = 0.0f;  // 6b. Split en bypass (bit-exacto).
        split.tonalAmount = 1.0f;
    }
};

}  // namespace ivanna::fused
