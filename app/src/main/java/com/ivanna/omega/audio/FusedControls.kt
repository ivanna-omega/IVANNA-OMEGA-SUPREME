package com.ivanna.omega.audio

import android.content.Context
import android.util.Log
import com.ivanna.omega.core.IVANNAApplication
import com.ivanna.omega.core.NativeLibraryLoader
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.magisk.OmegaEngineBridge
import com.ivanna.omega.magisk.PerceptualStateDedup
import com.ivanna.omega.magisk.PerceptualStatePayload

/**
 * FusedControls.kt — ESPEJO KOTLIN DE app/src/main/cpp/fused/fused_controls.hpp
 * (FUSIÓN MAGISTRAL, 2026-11-18, directiva de Esse).
 *
 * Los ~45 efectos del producto se fusionan en 7 operadores únicos. Este
 * archivo es el espejo exacto en Kotlin de `ivanna::fused::FusedControls`:
 * mismos operadores, mismos controles, mismos rangos y mismos defaults.
 * Si el header C++ cambia, este archivo cambia con él — la UI nunca inventa
 * un control ni un rango.
 *
 * Reglas duras (del header):
 *  - Matched-LUFS: ganancia neta 0.0 dB siempre. Cada operador es ganancia
 *    1.0 exacta en neutro.
 *  - Neutro = bit-transparente: con isNeutral() == true el DSP no toca el
 *    buffer.
 *  - Todos los controles se clampan (fail-closed); ningún valor fuera de
 *    rango llega al DSP. `clamp()` replica `clampf()` del C++ (NaN → lo).
 *
 * Las pantallas viejas por efecto quedan como LEGACY y no se tocan; la
 * única superficie de control nueva es esta.
 */

/** clampf del C++: no-finito → lo, si no coerceIn(lo, hi). */
private fun clampf(v: Float, lo: Float, hi: Float): Float =
    if (!v.isFinite()) lo else v.coerceIn(lo, hi)

// ── Enums con su valor JNI ──────────────────────────────────────────────────
// El Int que viaja por JNI es el valor `jni` de cada enum. El C++ lo traduce
// a su propio enum; el Kotlin nunca pasa el valor crudo del enum C++.

/**
 * Modo de salida (Operador Espacial).
 *
 * CONTRATO JNI: 0 = HEADPHONES, 1 = SPEAKERS, 2 = GENEZI ("Fusión ·
 * Genezi", botón FUSIÓN: holograma ORBE+HOLOS + XTC/AuxField en una
 * sola pasada). El enum C++ `OmegaOutputMode` (omega_control_bus.h)
 * es OTRO: UNKNOWN = 0, HEADPHONES = 1, SPEAKERS = 2, GENEZI = 3.
 * El nativo que implementa [FusedControlsBridge.nativeSetFusedControls]
 * DEBE traducir: 0 → OmegaOutputMode::HEADPHONES,
 * 1 → OmegaOutputMode::SPEAKERS, 2 → OmegaOutputMode::GENEZI.
 * Pasar el Int JNI tal cual al campo C++ pondría UNKNOWN = 0, que es
 * fail-closed y deja el audio en silencio. Un valor desconocido cae a
 * HEADPHONES (fromJni), nunca a GENEZI.
 */
enum class FusedSpatialMode(val jni: Int, val label: String) {
    HEADPHONES(0, "Audífonos"),
    SPEAKERS(1, "Bocinas · Genezi"),
    GENEZI(2, "Fusión · Genezi");

    companion object {
        fun fromJni(v: Int): FusedSpatialMode = when (v) {
            1 -> SPEAKERS
            2 -> GENEZI
            else -> HEADPHONES
        }
    }
}

/** Curva tonal (ARMONÍA): 0 = plana, 1 = Harman 2018, 2 = élite (insignia). */
enum class FusedTonalCurve(val jni: Int, val label: String) {
    FLAT(0, "Plana"),
    HARMAN(1, "Harman 2018"),
    ELITE(2, "Élite");

    companion object {
        fun fromJni(v: Int): FusedTonalCurve = when (v) {
            1 -> HARMAN
            2 -> ELITE
            else -> FLAT
        }
    }
}

/** Perfil auditivo (SALA VIVA): 0 = plano, 1 = Harman, 2 = personalizado. */
enum class FusedHearingProfile(val jni: Int, val label: String) {
    FLAT(0, "Plano"),
    HARMAN(1, "Harman"),
    CUSTOM(2, "Personalizado");

    companion object {
        fun fromJni(v: Int): FusedHearingProfile = when (v) {
            1 -> HARMAN
            2 -> CUSTOM
            else -> FLAT
        }
    }
}

/** Preset Phi (HOLOS·Ω): 0 = teléfono, 1 = sala, 2 = auto. */
enum class FusedPhiPreset(val jni: Int, val label: String) {
    PHONE(0, "Teléfono"),
    ROOM(1, "Sala"),
    CAR(2, "Auto");

    companion object {
        fun fromJni(v: Int): FusedPhiPreset = when (v) {
            1 -> ROOM
            2 -> CAR
            else -> PHONE
        }
    }
}

/** Modo del cerebro (NEURO·Ω): 0 = AUTO (adapta), 1 = MANUAL (observa, no actúa). */
enum class FusedBrainMode(val jni: Int, val label: String) {
    AUTO(0, "AUTO"),
    MANUAL(1, "MANUAL");

    companion object {
        fun fromJni(v: Int): FusedBrainMode = if (v == 1) MANUAL else AUTO
    }
}

// ── 1. ORBE·Ω — OPERADOR ESPACIAL ÚNICO ─────────────────────────────────────
// Fusiona: ORBE + WFS + HOA + HRTF (SOFA) + Crosstalk Canceller + Head
// Tracker SO(3) + Scene Geometry Renderer + Stereo Object Decomposer +
// AuxFieldCoherence + AuxGeneziRoute + DopPacketizer.
data class SpatialControls(
    val amount: Float = 1.0f,            // ORBE amount 0..1 (0 = bypass). Default 1.0 (directiva 2026-11-08).
    val azimuthDeg: Float = 0.0f,        // azimut -180..180 deg.
    val distanceM: Float = 1.0f,         // distancia 0.15..2.0 m.
    val width: Float = 1.0f,             // ancho 0..2 (1 = neutro).
    val mode: FusedSpatialMode = FusedSpatialMode.HEADPHONES, // audífonos / bocinas (Genezi).
    val wfsSpread: Float = 0.0f,         // apertura WFS 0..1 (0 = WFS apagado).
    val hrtfWet: Float = 1.0f,           // wet HRTF 0..1.
    val headTracking: Boolean = true,    // seguimiento de cabeza (yaw). v2.5.471: la pose la alimenta IvannaHeadTracker; default true desde v2.5.513 (fix ORBE, espejo de SpatialControls en C++).
    val xtcEnabled: Boolean = false,     // cancelación de diafonía (altavoces).
    val upmixEnabled: Boolean = false,   // upmixer HOA (off por defecto).
    val upmixImmersivity: Float = 1.25f, // inmersividad del upmixer 0..2.
    val parallaxAmount: Float = 1.0f,    // escala del parallax por head-tracking 0..1 (1 = actual; 0 = el tracker no mueve el sonido). v2.5.472.
    // v2.5.473 (§2.2 #13): radio de cabeza medido por foto (HeadMeasureScreen).
    // No es estado de audio: setNeutral() lo conserva; es un dato medido, no un knob.
    val headRadiusM: Float = 0.0875f, // radio de cabeza 0.05..0.12 m (default KEMAR, PROFILE_BASE).
) {
    fun clamp(): SpatialControls = copy(
        amount = clampf(amount, 0.0f, 1.0f),
        azimuthDeg = clampf(azimuthDeg, -180.0f, 180.0f),
        distanceM = clampf(distanceM, 0.15f, 2.0f),
        width = clampf(width, 0.0f, 2.0f),
        wfsSpread = clampf(wfsSpread, 0.0f, 1.0f),
        hrtfWet = clampf(hrtfWet, 0.0f, 1.0f),
        upmixImmersivity = clampf(upmixImmersivity, 0.0f, 2.0f),
        parallaxAmount = clampf(parallaxAmount, 0.0f, 1.0f),
        headRadiusM = clampf(headRadiusM, 0.05f, 0.12f),
    )

    /** Neutro = nada de espacialización: la señal sale idéntica. */
    fun isNeutral(): Boolean =
        amount <= 0.0f && wfsSpread <= 0.0f && width == 1.0f &&
            hrtfWet <= 0.0f && !xtcEnabled && !upmixEnabled
}

// ── 2. HOLOS·Ω — OPERADOR DE CAMPO UNIFICADO ────────────────────────────────
// Fusiona: HOLOS + Phi (Φ) + Gamma (Ley 1, campo Γ) + SpectralCore +
// NEU·Ω (compilador espectral holográfico) + IvannaFusionCore (etapa de
// campo del engine) + OmniField (IVANNA).
data class FieldControls(
    val amount: Float = 1.0f,     // HOLOS amount 0..1. Default 1.0 (preset ATREVIDA 502, directiva Esse 2026-11-24).
    val phiAmount: Float = 0.5f,  // Phi amount 0..1. Default 0.5 (directiva 2026-11-08).
    val phiPreset: FusedPhiPreset = FusedPhiPreset.PHONE, // Phi: 0 teléfono, 1 sala, 2 auto.
    val pumping: Float = 0.0f,    // bombeo 0..1. TARGET 0.0 (bombeo cero, magistral).
    val coherence: Float = 0.8f,  // coherencia 0..1.
    val harmonics: Float = 0.002f,  // armónicos HOLOS 0..0.002 (kHolosHarmonicsMaxValidated; ATREVIDA 502).
    val gamma: Float = 1.0f,      // campo Γ (Ley 1) 0..2.
    val warmth: Float = 0.0f,     // calidez 0..1.
    val dynamics: Float = 1.0f,   // dinámica 0..1 (1 = sin compresión extra).
    val roomRt60: Float = 0.34f,  // RT60 de la sala del campo 0.05..1.5 s.
    // Unificación espacial 2.5.509 (paso 5): OmniField y la cola difusa
    // tienen DUEÑO ÚNICO — estos dos campos. Antes OmniField tomaba el
    // amount de HOLOS y diffuse era un 0.85f fijo en fused_field.cpp.
    // Defaults = valores vivos (omniAmount 1.0 BOOT COMPLETO 473;
    // diffuse 0.85 ATREVIDA 502). Espejo exacto del C++
    // (fused/fused_controls.hpp). NOTA DE COMPORTAMIENTO: al bajar HOLOS
    // por debajo de 1.0, OmniField ya NO baja con él (antes sí, porque
    // lo seguía); pendiente de escucha en vivo.
    val omniAmount: Float = 1.0f, // OmniField amount 0..1 (1 = campo pleno).
    val diffuse: Float = 0.85f,   // cola difusa HOLOS 0..1 (0.85 ATREVIDA 502).
) {
    fun clamp(): FieldControls = copy(
        amount = clampf(amount, 0.0f, 1.0f),
        phiAmount = clampf(phiAmount, 0.0f, 1.0f),
        pumping = clampf(pumping, 0.0f, 1.0f),
        coherence = clampf(coherence, 0.0f, 1.0f),
        harmonics = clampf(harmonics, 0.0f, 0.002f),
        gamma = clampf(gamma, 0.0f, 2.0f),
        warmth = clampf(warmth, 0.0f, 1.0f),
        dynamics = clampf(dynamics, 0.0f, 1.0f),
        roomRt60 = clampf(roomRt60, 0.05f, 1.5f),
        omniAmount = clampf(omniAmount, 0.0f, 1.0f),
        diffuse = clampf(diffuse, 0.0f, 1.0f),
    )

    fun isNeutral(): Boolean = amount <= 0.0f && phiAmount <= 0.0f && omniAmount <= 0.0f
}

// ── 3. SALA VIVA — MODELO OYENTE+SALA ───────────────────────────────────────
// Fusiona: RIR (room_model / RirConvolver) + SAF (modelo espacial / PCA /
// HRTF) + Hearing Adaptation + BioControl 5D + corrección de sala (cut-only).
data class ListenerRoomControls(
    val rt60Sec: Float = 0.34f,    // RT60 0.05..1.5 s.
    val roomSizeM: Float = 5.0f,   // tamaño de sala 2..12 m.
    val roomWet: Float = 0.22f,    // wet RIR 0..1. Default 0.22 (valor vivo).
    val hearingProfile: FusedHearingProfile = FusedHearingProfile.FLAT, // 0 plano, 1 Harman, 2 personalizado.
    // v2.5.472 Fase 2 (Sala Viva): sala firma del catálogo SOFA medido
    // (SignatureRooms.kt). 0 = ninguna, 1..3 = salas. Espejo exacto del
    // C++ (ListenerRoomControls::signatureRoom); la sala pertenece al
    // operador oyente+sala. Con 0 la sala firma no actúa.
    val signatureRoom: Int = 0,
    // Corrección de sala, cut-only (-12..0 dB), 10 bandas.
    // S3/510: nativeSetFusedControls SÍ tiene slot (roomCorrDb0..9) y el
    // push fusionado las empuja a la Ruta A. OJO — el espejo NO es dueño
    // de la medida: la corrección MEDIDA vive en ParameterStore
    // (KEY_ROOM_GAINS) y solo llega al nativo por nativeSetRoomCorrection;
    // ningún escritor la pone en fused_room_corr_db_*. Por eso el puente
    // fusiona en el borde (effectiveRoomCorrDb): si el espejo trae algún
    // valor manda él; si es todo ceros, manda la medida guardada si está
    // habilitada. Sin esa fusión, cada push fusionado borraría la medida.
    // Esta pantalla no muestra controles para ellas.
    val roomCorrDb: List<Float> = List(10) { 0.0f },
    // D8 (v2.5.522): prominencia MEDIDA del pico modal 171.5 Hz, en dB
    // (0.0 = sin medir → notch modal OFF, fail-closed; espejo exacto del
    // C++ ListenerRoomControls::modalPeakProminenceDb/modalPeakTempC).
    // Viaja a Ruta A por nativeSetFusedControls[63..64]; a Ruta B sigue
    // PENDIENTE un campo en el snapshot (ABI v20): el daemon no tiene
    // dónde llevarla y el efecto no tiene de dónde leerla. La pone la
    // medición M-1 (barrido ESS); ningún slider la inventa: 0 = OFF.
    val modalPeakProminenceDb: Float = 0.0f, // [0..12] dB, 0 = sin medir (OFF).
    val modalPeakTempC: Float = 20.0f,       // temperatura ambiente [-10..45] °C.
) {
    fun clamp(): ListenerRoomControls = copy(
        rt60Sec = clampf(rt60Sec, 0.05f, 1.5f),
        roomSizeM = clampf(roomSizeM, 2.0f, 12.0f),
        roomWet = clampf(roomWet, 0.0f, 1.0f),
        signatureRoom = signatureRoom.coerceIn(0, 3),
        roomCorrDb = roomCorrDb.take(10).map { clampf(it, -12.0f, 0.0f) }
            .let { if (it.size < 10) it + List(10 - it.size) { 0.0f } else it },
        modalPeakProminenceDb = clampf(modalPeakProminenceDb, 0.0f, 12.0f),
        modalPeakTempC = clampf(modalPeakTempC, -10.0f, 45.0f),
    )

    fun isNeutral(): Boolean {
        if (roomWet > 0.0f || hearingProfile != FusedHearingProfile.FLAT) return false
        if (signatureRoom != 0) return false
        if (modalPeakProminenceDb != 0.0f) return false
        return roomCorrDb.all { it == 0.0f }
    }
}

// ── 4. VOLTERRA·Ω — CORRECTOR DE TRANSDUCTOR ────────────────────────────────
// Fusiona: Volterra (H2) + EmfEstimator (Back-EMF) + Transducer Operator +
// Temporal Spatial Dynamics + Transient Detector.
data class TransducerControls(
    val correction: Float = 1.0f,    // cantidad de corrección 0..1. Default 1.0 (Volterra activo).
    val temporalAmount: Float = 0.0f, // dinámica espacial temporal 0..1.
    val emfEnabled: Boolean = true,   // sensado Back-EMF.
) {
    fun clamp(): TransducerControls = copy(
        correction = clampf(correction, 0.0f, 1.0f),
        temporalAmount = clampf(temporalAmount, 0.0f, 1.0f),
    )

    fun isNeutral(): Boolean = correction <= 0.0f && temporalAmount <= 0.0f
}

// ── 5. ARMONÍA — BALANCE TONAL ÚNICO ────────────────────────────────────────
// Fusiona: EvolutionaryEQ (512 bandas) + Psychoacoustics (ISO 226) +
// Perceptual Loudness (LUFS/trim) + EliteTargetCurves (Harman + insignia) +
// auto_eq_filter + EQ de usuario (10 bandas).
data class TonalControls(
    val curve: FusedTonalCurve = FusedTonalCurve.HARMAN, // 0 plana, 1 Harman 2018, 2 élite (insignia).
    val trimDb: Float = 0.0f,     // trim -6..+6 dB (neto 0.0 dB por Matched-LUFS).
    val lowDb: Float = 0.0f,      // graves ±18 dB (canónico, CanonicalRanges.eqBandDb).
    val midDb: Float = 0.0f,      // medios ±18 dB (canónico, CanonicalRanges.eqBandDb).
    val highDb: Float = 0.0f,     // agudos ±18 dB (canónico, CanonicalRanges.eqBandDb).
    // v2.5.473 (§2.2 #38): presencia 8–12 kHz. Antes no existía como campo
    // fusionado (solo vivía en DSPState.presence); ahora viaja al daemon
    // vía buildFusedPerceptualFields ("holosEqPresence") y se persiste.
    val presenceDb: Float = 0.0f,  // presencia -12..+12 dB.
    val loudnessComp: Boolean = true, // compensación de loudness (ISO 226).
) {
    fun clamp(): TonalControls = copy(
        trimDb = clampf(trimDb, -6.0f, 6.0f),
        lowDb = clampf(lowDb, -18.0f, 18.0f),
        midDb = clampf(midDb, -18.0f, 18.0f),
        highDb = clampf(highDb, -18.0f, 18.0f),
        presenceDb = clampf(presenceDb, -12.0f, 12.0f),
    )

    fun isNeutral(): Boolean =
        curve == FusedTonalCurve.FLAT && trimDb == 0.0f && lowDb == 0.0f &&
            midDb == 0.0f && highDb == 0.0f && presenceDb == 0.0f
}

// ── 6. PULSO — DINÁMICA MAESTRA ─────────────────────────────────────────────
// Fusiona: compresor multibanda LR4 + exciter + widener M/S + safety
// limiter + voice (prosodia) + upmix (ensanchamiento estéreo / inmersión).
// El upmixer HOA vive en el Operador Espacial; aquí "upmix" es el
// ensanchamiento estéreo final y el control de inmersión que gobierna al
// upmixer espacial.
data class DynamicsControls(
    val punch: Float = 0.0f,           // pegada 0..1.
    val width: Float = 1.0f,           // ancho M/S 0..2 (1 = neutro).
    val safety: Float = 1.0f,          // seguridad / limitador 0..1 (1 = activo).
    val compThresholdDb: Float = -12.0f, // umbral del compresor -60..0 dB.
    val compRatio: Float = 1.0f,       // ratio 1..20 (1 = sin compresión).
    val exciter: Float = 0.0f,         // exciter 0..1.
    val voice: Float = 0.0f,           // voz / prosodia 0..1.
    // REORG 524 (DUP-06, LEGACY): el slider "Inmersividad upmix
    // (dinámica)" de PULSO se retiró de la superficie — era el segundo
    // escritor de upmixing_immersivity y en Ruta B no llegaba (el mapa
    // fusionado solo envía spatial.upmixImmersivity, el dueño único:
    // ORBE → "Inmersividad upmix"). El campo se conserva en el modelo
    // para no romper perfiles guardados; no tiene UI.
    val upmixImmersivity: Float = 0.0f, // inmersión del upmixer espacial 0..2 (0 = off).
    // v2.5.522 (FORMATO .ivanna, ítem 12 de la auditoría 521): attack/
    // release del compresor multibanda. ANTES eran fijos 5/100 ms en
    // FusedDynamics::prepare() y el .ivanna.json los declaraba sin slot
    // (IvannaOmegaFile.kt:50). Defaults 5.0/100.0 ms = el sonido de la
    // 521 bit a bit. Espejo exacto de DynamicsControls en C++.
    val compAttackMs: Float = 5.0f,   // ataque del compresor 0.1..500 ms.
    val compReleaseMs: Float = 100.0f, // release del compresor 10..5000 ms.
) {
    fun clamp(): DynamicsControls = copy(
        punch = clampf(punch, 0.0f, 1.0f),
        width = clampf(width, 0.0f, 2.0f),
        safety = clampf(safety, 0.0f, 1.0f),
        compThresholdDb = clampf(compThresholdDb, -60.0f, 0.0f),
        compRatio = clampf(compRatio, 1.0f, 20.0f),
        exciter = clampf(exciter, 0.0f, 1.0f),
        voice = clampf(voice, 0.0f, 1.0f),
        upmixImmersivity = clampf(upmixImmersivity, 0.0f, 2.0f),
        compAttackMs = clampf(compAttackMs, 0.1f, 500.0f),
        compReleaseMs = clampf(compReleaseMs, 10.0f, 5000.0f),
    )

    fun isNeutral(): Boolean =
        punch <= 0.0f && width == 1.0f && compRatio <= 1.0f &&
            exciter <= 0.0f && voice <= 0.0f && safety <= 0.0f &&
            upmixImmersivity <= 0.0f
}

// ── 6b. SPLIT ESTRUCTURAL HPSS (v2.5.522, FORMATO .ivanna) ────────────────
// Separación armónico/percusiva por STFT (median filtering, Fitzgerald
// 2010) — el operador Split estructural del formato .ivanna.json, MUERTO
// en la 521 (auditoría §3.12 / ítem 11). NO es un 8º operador canónico:
// es una ETAPA DE ACONDICIONAMIENTO a la entrada de la cadena (antes de
// NEURO·Ω). Espejo exacto de SplitControls en C++ (fused_controls.hpp).
// Semántica: salida = transientAmount · T + tonalAmount · H, con
// T + H = entrada. (0.0, 1.0) = BYPASS bit-exacto (default, apagado).
data class SplitControls(
    val transientAmount: Float = 0.0f, // ganancia de la vía transitoria 0..1.
    val tonalAmount: Float = 1.0f,     // ganancia de la vía tonal 0..1.
) {
    fun clamp(): SplitControls = copy(
        transientAmount = clampf(transientAmount, 0.0f, 1.0f),
        tonalAmount = clampf(tonalAmount, 0.0f, 1.0f),
    )

    /** Neutro = bypass: la etapa no toca el buffer (bit-exacto, sin STFT). */
    fun isNeutral(): Boolean = transientAmount <= 0.0f && tonalAmount >= 1.0f
}

// ── 7. NEURO·Ω — CEREBRO NEURAL ─────────────────────────────────────────────
// Fusiona: NPE (clasificador de género) + AudioBandEnergyClassifier +
// Predictive Audio Engine + Phase Oracle (Kalman) + Self-Healing Engine +
// IvannaTinyML / TinyMLKernel + Content Profile Engine + CinematicEngineHost.
// Sin controles de audio: el cerebro observa y gobierna, no procesa la
// señal directamente (salvo el NPE y el bucle cerrado, que en MANUAL quedan
// en bypass).
data class BrainControls(
    val mode: FusedBrainMode = FusedBrainMode.AUTO, // 0 AUTO (adapta), 1 MANUAL (observa, no actúa).
    val adaptation: Float = 1.0f, // cantidad de adaptación 0..1 (en MANUAL se fuerza a 0).
) {
    fun clamp(): BrainControls {
        val a = clampf(adaptation, 0.0f, 1.0f)
        return copy(adaptation = if (mode == FusedBrainMode.MANUAL) 0.0f else a)
    }

    /** Neutro (audio) = el cerebro no actúa sobre la señal. */
    fun isNeutral(): Boolean = mode == FusedBrainMode.MANUAL || adaptation <= 0.0f
}

// ── 8. CONSERVACIÓN PERCEPTUAL — ÁRBITRO DE CAMPO ───────────────────────────
// NO es un operador más: es el árbitro físico-perceptual común del secreto
// de luna. Estado de campo único por banda que los 7 operadores respetan;
// el solucionador central combina sus propuestas bajo energía-fase-
// causalidad. Réplica exacta de `ConservationControls` del C++
// (fused/fused_controls.hpp). APAGADO por defecto (amount 0 = bypass
// bit-exacto, fail-closed).
data class ConservationControls(
    val amount: Float = 0.0f,          // 0..1: cuánto aplica la conservación (0 = apagado)
    val energyCap: Float = 1.0f,       // 0..1: techo de energía por banda (1 = sin techo)
    val phaseCoherence: Float = 0.5f,  // 0..1: suavidad del cambio de ganancia (coherencia de fase)
    val inertia: Float = 0.82f,        // 0..0.99: continuidad temporal del estado de campo
) {
    fun clamp(): ConservationControls = copy(
        amount = clampf(amount, 0.0f, 1.0f),
        energyCap = clampf(energyCap, 0.0f, 1.0f),
        phaseCoherence = clampf(phaseCoherence, 0.0f, 1.0f),
        inertia = clampf(inertia, 0.0f, 0.99f),
    )

    /** Neutro (audio) = la capa no toca la señal. */
    fun isNeutral(): Boolean = amount <= 0.0f
}

// ── AGREGADO: LA ÚNICA SUPERFICIE DE CONTROL DE LA CADENA ──────────────────
data class FusedControls(
    val spatial: SpatialControls = SpatialControls(),
    val field: FieldControls = FieldControls(),
    val listenerRoom: ListenerRoomControls = ListenerRoomControls(),
    val transducer: TransducerControls = TransducerControls(),
    val tonal: TonalControls = TonalControls(),
    val dynamics: DynamicsControls = DynamicsControls(),
    val brain: BrainControls = BrainControls(),
    val conservation: ConservationControls = ConservationControls(), // 8. Árbitro de campo (apagado por defecto).
    // 6b. Split estructural HPSS (v2.5.522): etapa de acondicionamiento
    // a la entrada de la cadena, NO un operador más. Default = bypass.
    val split: SplitControls = SplitControls(),
    // v2.5.523 (slot TΩ, orden de Esse 2026-12-04): interruptor de la
    // matriz XTC 2×2 para renders de archivo. Default true = sonido 522
    // (TΩ siempre ON en GENEZI); false = cadena casi transparente
    // (floor medido Fase A: aire +1.08, dCorr -0.006). Solo en
    // SPEAKERS/GENEZI; en HEADPHONES es no-op. No es un operador:
    // clamp()/isNeutral()/setNeutral() NO lo tocan — el neutro ya apaga
    // TΩ vía !isNeutral() y al re-enganchar vuelve el valor del usuario.
    val tOmegaEnabled: Boolean = true,
) {
    fun clamp(): FusedControls = copy(
        spatial = spatial.clamp(),
        field = field.clamp(),
        listenerRoom = listenerRoom.clamp(),
        transducer = transducer.clamp(),
        tonal = tonal.clamp(),
        dynamics = dynamics.clamp(),
        brain = brain.clamp(),
        conservation = conservation.clamp(),
        split = split.clamp(),
    )

    /** Toda la cadena neutra = bit-transparente. */
    fun isNeutral(): Boolean =
        spatial.isNeutral() && field.isNeutral() &&
            listenerRoom.isNeutral() && transducer.isNeutral() &&
            tonal.isNeutral() && dynamics.isNeutral() &&
            brain.isNeutral() && conservation.isNeutral() &&
            split.isNeutral()

    /**
     * Pone toda la cadena en neutro (bypass total, ganancia 1.0 exacta).
     * Réplica exacta de `FusedControls::setNeutral()` del C++: solo toca
     * los campos que el C++ toca — azimut, distancia, modo, head-tracking,
     * inmersividad espacial, preset Phi, bombeo/coherencia/gamma/calidez/
     * dinámica/RT60 del campo, RT60/tamaño de sala, loudness, umbral del
     * compresor y EMF conservan su valor (no afectan al neutro).
     */
    fun setNeutral(): FusedControls = copy(
        spatial = spatial.copy(
            amount = 0.0f, wfsSpread = 0.0f, width = 1.0f,
            hrtfWet = 0.0f, xtcEnabled = false, upmixEnabled = false,
            upmixImmersivity = 0.0f,
        ),
        field = field.copy(amount = 0.0f, phiAmount = 0.0f, omniAmount = 0.0f),
        listenerRoom = listenerRoom.copy(
            roomWet = 0.0f, hearingProfile = FusedHearingProfile.FLAT,
            signatureRoom = 0, // v2.5.472: sin sala firma en neutro.
            roomCorrDb = List(10) { 0.0f },
            modalPeakProminenceDb = 0.0f, // D8: notch modal OFF en neutro.
            modalPeakTempC = 20.0f,
        ),
        transducer = transducer.copy(correction = 0.0f, temporalAmount = 0.0f),
        tonal = tonal.copy(
            curve = FusedTonalCurve.FLAT, trimDb = 0.0f,
            lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f, presenceDb = 0.0f,
        ),
        dynamics = dynamics.copy(
            punch = 0.0f, width = 1.0f, compRatio = 1.0f,
            exciter = 0.0f, voice = 0.0f, safety = 0.0f, upmixImmersivity = 0.0f,
        ),
        brain = brain.copy(mode = FusedBrainMode.MANUAL, adaptation = 0.0f),
        conservation = conservation.copy(
            amount = 0.0f, energyCap = 1.0f,
            phaseCoherence = 0.5f, inertia = 0.82f,
        ),
        // 6b. Split estructural: neutro = bypass (0.0, 1.0).
        split = split.copy(transientAmount = 0.0f, tonalAmount = 1.0f),
    )
}

/**
 * Telemetría de solo lectura del guardián AntiDolby, publicada por NEURO·Ω.
 * NaN = sin lectura (nativo sin implementar o sin señal). Nunca se inventa
 * un valor: la UI muestra "—" cuando no hay lectura.
 */
data class AntiDolbyTelemetry(
    val widener: Float = Float.NaN,
    val eqBoostDb: Float = Float.NaN,
    val spread: Float = Float.NaN,
    val intensity: Float = Float.NaN,
) {
    val isAvailable: Boolean =
        widener.isFinite() || eqBoostDb.isFinite() ||
            spread.isFinite() || intensity.isFinite()
}

// ── F3c (v2.5.512) — POLÍTICA DE RAMPA DE CONTROLES ───────────────────────
// Traduce el "auto" del nativo a una duración EFECTIVA 40–80 ms.
//
// Hechos medidos en código (no hipótesis):
//  - Un hop del motor son 128 muestras (FusedChain::kParamRampHopSamples)
//    y la Ruta A corre a 48 kHz fijos (HAL 48 kHz; g_params.sampleRate):
//    1 hop = 128 / 48000 s = 2.6667 ms.
//    → 40 ms = 15 hops; 64 ms = 24 hops; 80 ms = 30 hops.
//  - El auto nativo (rampHops = -1 → FusedChain::rampHopsFor) NO cumple
//    la ventana: un cambio solo de amount pide kParamRampDefaultHops = 7
//    (~18.7 ms, por debajo del piso) y un cambio pequeño en dB pide
//    ceil(Δ/0.5) hops (p. ej. 1 dB → 2 hops ≈ 5.3 ms). El consejo (Rol 2)
//    exige NO dejar -1 como "auto" sin traducir: Kotlin fija los hops.
//  - El tope nativo es kParamRampMaxHops = 32 (~85.3 ms); la ventana del
//    consejo (≤30 hops) queda dentro de él.
//
// Regla (espejo de FusedChain::rampHopsFor, fused_chain.cpp:203-270,
// con la ventana 40–80 ms aplicada encima):
//  - Δ en dB (trim, EQ low/mid/high/presence, umbral del compresor,
//    corrección de sala 10 bandas): hops = ceil(máx|Δ| / 0.5 dB),
//    acotado a [15, 30]. Hasta 15 dB de salto el tope 0.5 dB/hop se
//    respeta dentro de la ventana (15 dB / 30 hops = 0.5); un salto
//    extremo (p. ej. umbral -12 → -60 dB = 48 dB) se acota a 30 hops
//    (80 ms, 1.6 dB/hop): manda la duración, no el tope por hop —
//    1.6 dB por hop de 2.67 ms sigue siendo un deslizamiento suave,
//    sin escalón audible; es el compromiso documentado entre ambas
//    reglas. El nativo vuelve a acotar a 32 hops si algo llegara mayor.
//  - Sin cambio en dB pero con cambio continuo (amounts, anchos, RT60,
//    conservación…): 24 hops (64 ms, centro de la ventana).
//  - Sin cambio continuo (o solo discretos: modo, curva, presets,
//    bools — el nativo los aplica con el snap final / fundido de modo,
//    no se interpolan): 0 hops = inmediato, sin rampa que hacer.
//  - Sin `from` (primer push): `from` = defaults de FusedControls(),
//    que ES el estado inicial de la cadena (g_fusedChainRouteA nace
//    con defaults); el primer push rampea desde ahí, 64 ms si cambia
//    algo continuo. Un arranque con restore es un fundido de entrada
//    suave, no un pop.
//
// La política es PURA (sin Android, sin JNI): el `from` es el último
// snapshot que ESTE bridge empujó (lo guarda [FusedControlsBridge]);
// la interpolación y el re-base los hace el nativo desde su estado
// vivo (paramRampFrom_ = userControls_ vigente), así que si el `from`
// de Kotlin quedara desfasado (p. ej. un neutro por otra vía), solo
// el NÚMERO de hops se desvía — acotado a [0, 30] — nunca los
// extremos de la rampa. NaN/Inf no llegan aquí: el bridge clampa
// antes de llamar y la política vuelve a clampar por defensa; el
// C++ (clampf: no-finito → lo) es la tercera guarda.
object FusedRampPolicy {
    /** Muestras por hop del motor (FusedChain::kParamRampHopSamples). */
    const val HOP_SAMPLES: Int = 128

    /** Tasa de la Ruta A (HAL 48 kHz fijo; g_params.sampleRate). */
    const val SAMPLE_RATE_HZ: Int = 48000

    /** Piso de la ventana del consejo: 15 hops = 40.0 ms @ 48 kHz. */
    const val MIN_HOPS: Int = 15

    /** Techo de la ventana del consejo: 30 hops = 80.0 ms @ 48 kHz. */
    const val MAX_HOPS: Int = 30

    /** Centro de la ventana: 24 hops = 64.0 ms @ 48 kHz. */
    const val DEFAULT_HOPS: Int = 24

    /** Tope conservador §S12: 0.5 dB por hop (FusedChain::kParamRampMaxDbPerHop). */
    const val MAX_DB_PER_HOP: Float = 0.5f

    /** Duración en ms de una rampa de [hops] hops a la tasa de Ruta A. */
    fun durationMs(hops: Int): Double =
        hops * HOP_SAMPLES * 1000.0 / SAMPLE_RATE_HZ

    /**
     * Hops de rampa para ir de [from] a [to] (ambos ya clampados por el
     * llamador; aquí se vuelven a clampar por defensa: NaN/Inf → lo del
     * rango, nunca se propagan). [from] == null = primer push (defaults).
     * Devuelve 0 solo cuando no hay nada continuo que interpolar.
     */
    fun rampHopsFor(from: FusedControls?, to: FusedControls): Int {
        val f = (from ?: FusedControls()).clamp()
        val t = to.clamp()
        // Δ en dB (mismos campos que el nativo: trim/EQ por banda/umbral
        // del compresor/corrección de sala).
        var maxDbDelta = 0.0f
        fun trackDb(a: Float, b: Float) {
            val d = kotlin.math.abs(b - a)
            if (d > maxDbDelta) maxDbDelta = d
        }
        trackDb(f.tonal.trimDb, t.tonal.trimDb)
        trackDb(f.tonal.lowDb, t.tonal.lowDb)
        trackDb(f.tonal.midDb, t.tonal.midDb)
        trackDb(f.tonal.highDb, t.tonal.highDb)
        trackDb(f.tonal.presenceDb, t.tonal.presenceDb)
        trackDb(f.dynamics.compThresholdDb, t.dynamics.compThresholdDb)
        // D8 (v2.5.522): espejo exacto de FusedChain::rampHopsFor — la
        // prominencia del notch modal es un Δ en dB y se rampea igual.
        trackDb(f.listenerRoom.modalPeakProminenceDb, t.listenerRoom.modalPeakProminenceDb)
        for (i in 0 until 10) trackDb(f.listenerRoom.roomCorrDb[i], t.listenerRoom.roomCorrDb[i])
        if (maxDbDelta > 0.0f) {
            val hops = kotlin.math.ceil(maxDbDelta / MAX_DB_PER_HOP).toInt()
            return hops.coerceIn(MIN_HOPS, MAX_HOPS)
        }
        // Sin cambio en dB: si algo CONTINUO cambió, centro de la ventana;
        // si nada cambió (o solo discretos), inmediato. Espejo exacto del
        // probe de FusedChain::rampHopsFor (mismo orden, mismos campos):
        // los discretos (modo, curva, presets, bools, headRadiusM — el
        // nativo NO lo interpola — signatureRoom) no cuentan. Kotlin no
        // tiene tonal.amount (el C++ lo interpola pero no viaja por JNI:
        // ningún push Kotlin puede cambiarlo, así que no se compara).
        val anyChange =
            f.spatial.amount != t.spatial.amount ||
                f.spatial.azimuthDeg != t.spatial.azimuthDeg ||
                f.spatial.distanceM != t.spatial.distanceM ||
                f.spatial.width != t.spatial.width ||
                f.spatial.wfsSpread != t.spatial.wfsSpread ||
                f.spatial.hrtfWet != t.spatial.hrtfWet ||
                f.spatial.upmixImmersivity != t.spatial.upmixImmersivity ||
                f.spatial.parallaxAmount != t.spatial.parallaxAmount ||
                f.field.amount != t.field.amount ||
                f.field.phiAmount != t.field.phiAmount ||
                f.field.pumping != t.field.pumping ||
                f.field.coherence != t.field.coherence ||
                f.field.harmonics != t.field.harmonics ||
                f.field.gamma != t.field.gamma ||
                f.field.warmth != t.field.warmth ||
                f.field.dynamics != t.field.dynamics ||
                f.field.roomRt60 != t.field.roomRt60 ||
                f.field.omniAmount != t.field.omniAmount ||
                f.field.diffuse != t.field.diffuse ||
                f.listenerRoom.rt60Sec != t.listenerRoom.rt60Sec ||
                f.listenerRoom.roomSizeM != t.listenerRoom.roomSizeM ||
                f.listenerRoom.roomWet != t.listenerRoom.roomWet ||
                f.transducer.correction != t.transducer.correction ||
                f.transducer.temporalAmount != t.transducer.temporalAmount ||
                f.dynamics.punch != t.dynamics.punch ||
                f.dynamics.width != t.dynamics.width ||
                f.dynamics.safety != t.dynamics.safety ||
                f.dynamics.compRatio != t.dynamics.compRatio ||
                f.dynamics.compAttackMs != t.dynamics.compAttackMs ||
                f.dynamics.compReleaseMs != t.dynamics.compReleaseMs ||
                f.dynamics.exciter != t.dynamics.exciter ||
                f.dynamics.voice != t.dynamics.voice ||
                f.dynamics.upmixImmersivity != t.dynamics.upmixImmersivity ||
                f.split.transientAmount != t.split.transientAmount ||
                f.split.tonalAmount != t.split.tonalAmount ||
                f.brain.adaptation != t.brain.adaptation ||
                f.conservation.amount != t.conservation.amount ||
                f.conservation.energyCap != t.conservation.energyCap ||
                f.conservation.phaseCoherence != t.conservation.phaseCoherence ||
                f.conservation.inertia != t.conservation.inertia
        return if (anyChange) DEFAULT_HOPS else 0
    }
}

// ── BRIDGE JNI ───────────────────────────────────────────────────────────────
/**
 * FusedControlsBridge — puente JNI de la cadena fusionada.
 *
 * Patrón del repo (NativeBridge / IvannaNativeLib): objeto único, carga por
 * [NativeLibraryLoader.ensureLoaded] (punto único de System.loadLibrary, no
 * un loadLibrary propio), `external fun` con @JvmStatic y envoltorios
 * `safe*` fail-closed (sin lib cargada o sin símbolo, log y no-op; los
 * getters devuelven NaN / null, nunca un valor inventado).
 *
 * SÍMBOLOS JNI QUE EL C++ DEBE IMPLEMENTAR (integración pendiente):
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeSetFusedControls
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeSetFusedNeutral
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeGetFusedThdDb
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeGetAntiDolbyWidener
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeGetAntiDolbyEqBoostDb
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeGetAntiDolbySpread
 *   Java_com_ivanna_omega_audio_FusedControlsBridge_nativeGetAntiDolbyIntensity
 *
 * Hasta que el C++ los implemente, cada llamada lanza UnsatisfiedLinkError
 * y los envoltorios safe* la absorben (log + no-op / NaN). La UI sigue
 * funcionando y mostrando "—" en la telemetría.
 */
/**
 * v2.5.531 (§3.2.3) — Generación de perfil.
 *
 * Sube SOLO cuando el usuario APLICA un perfil (ProfileManager,
 * SonicProfileApplier, archivo .ivanna: llaman a
 * FusedControlsBridge.noteProfileApplied()). RESTAURAR NO ES APLICAR:
 * PersistedStateRestorer, el re-encendido tras EffectsOffTransition y
 * el re-push de arranque NO suben la generación. Sin vencimiento por
 * tiempo: un valor por socket sobrevive hasta que el usuario mueva ESE
 * slider, aplique otro perfil o mande un borrado explícito
 * (CLEAR_SOCKET_OVERRIDES, lado daemon). La generación viaja en cada
 * SET_PERCEPTUAL_STATE para que el daemon sepa qué perfil manda.
 */
object ProfileGeneration {
    private val generation = java.util.concurrent.atomic.AtomicLong(0L)

    /** Generación vigente (0 = ningún perfil aplicado en esta sesión). */
    fun current(): Long = generation.get()

    /** Solo la llama quien APLICA un perfil. Devuelve la nueva generación. */
    fun bumpOnProfileApply(): Long = generation.incrementAndGet()

    /** Solo tests: vuelve a 0. */
    internal fun resetForTest() = generation.set(0L)
}

object FusedControlsBridge {
    private const val TAG = "FusedControlsBridge"

    /** Solo la llama quien APLICA un perfil (no restaurar, no re-encender). */
    fun noteProfileApplied(): Long = ProfileGeneration.bumpOnProfileApply()

    /**
     * F3b (v2.5.512) — Keys del mapa del panel que SOLAPAN con campos del
     * cerebro: dynamics.width → "spatialWidth", dynamics.compThresholdDb
     * → "compressor", dynamics.exciter → "harmonicGain". Son 3 de los 7
     * campos propios del cerebro (PerceptualDecisionEngine.BRAIN_FIELD_KEYS).
     * En AUTO buildFusedPerceptualFields las quita del mapa; en MANUAL
     * las incluye (el panel es el único escritor). Los otros 4 campos del
     * cerebro (exciterRed, highCut, loudnessTarget, antiDolby) no tienen
     * slider en el panel y nunca viajan en este mapa.
     */
    val PANEL_BRAIN_OVERLAP_KEYS: Set<String> = setOf(
        "spatialWidth", "compressor", "harmonicGain"
    )

    val isLoaded: Boolean = NativeLibraryLoader.ensureLoaded()

    // ── Escritura: cadena completa ──────────────────────────────────────
    /**
     * Empuja los 7 operadores al nativo de una sola vez.
     *
     * Mapeo de enteros (contrato JNI, NO los valores crudos del C++):
     *  - spatialMode: 0 = HEADPHONES, 1 = SPEAKERS, 2 = GENEZI (botón
     *    FUSIÓN). El nativo traduce a OmegaOutputMode (HEADPHONES = 1u,
     *    SPEAKERS = 2u, GENEZI = 3u); jamás pasar el Int tal cual al campo
     *    C++ (0 crudo = UNKNOWN = silencio fail-closed).
     *  - fieldPhiPreset: 0 = teléfono, 1 = sala, 2 = auto.
     *  - roomHearingProfile: 0 = plano, 1 = Harman, 2 = personalizado.
     *  - tonalCurve: 0 = plana, 1 = Harman 2018, 2 = élite.
     *  - brainMode: 0 = AUTO, 1 = MANUAL.
     *
     * La corrección de sala de 10 bandas (cut-only, ListenerRoomControls)
     * SÍ viaja en esta llamada (S3/510: roomCorrDb0..9 al final de la
     * firma), con la fusión en el borde de [effectiveRoomCorrDb] (ver
     * caveat en [ListenerRoomControls.roomCorrDb]).
     */
    @JvmStatic external fun nativeSetFusedControls(
        spatialAmount: Float,
        spatialAzimuthDeg: Float,
        spatialDistanceM: Float,
        spatialWidth: Float,
        spatialMode: Int,
        spatialWfsSpread: Float,
        spatialHrtfWet: Float,
        spatialHeadTracking: Boolean,
        spatialXtc: Boolean,
        spatialUpmix: Boolean,
        spatialImmersivity: Float,
        fieldAmount: Float,
        fieldPhiAmount: Float,
        fieldPhiPreset: Int,
        fieldPumping: Float,
        fieldCoherence: Float,
        fieldHarmonics: Float,
        fieldGamma: Float,
        fieldWarmth: Float,
        fieldDynamics: Float,
        fieldRt60: Float,
        roomRt60: Float,
        roomSizeM: Float,
        roomWet: Float,
        roomHearingProfile: Int,
        transCorrection: Float,
        transTemporal: Float,
        transEmf: Boolean,
        tonalCurve: Int,
        tonalTrimDb: Float,
        tonalLowDb: Float,
        tonalMidDb: Float,
        tonalHighDb: Float,
        tonalLoudness: Boolean,
        dynPunch: Float,
        dynWidth: Float,
        dynSafety: Float,
        dynThrDb: Float,
        dynRatio: Float,
        dynExciter: Float,
        dynVoice: Float,
        dynUpmix: Float,
        brainMode: Int,
        brainAdaptation: Float,
        consvAmount: Float,
        consvEnergyCap: Float,
        consvPhaseCoherence: Float,
        consvInertia: Float,
        // Unificación 2.5.509 (paso 5): OmniField y diffuse tienen slot
        // propio (antes OmniField seguía el amount de HOLOS y diffuse
        // era fijo 0.85 en el C++).
        fieldOmniAmount: Float,
        fieldDiffuse: Float,
        // S3/510: presencia 4-8 kHz + corrección de sala cut-only
        // (69 parámetros en total; al final para no mover los 62
        // existentes — el orden debe ser idéntico al del C++).
        tonalPresenceDb: Float,
        roomCorrDb0: Float,
        roomCorrDb1: Float,
        roomCorrDb2: Float,
        roomCorrDb3: Float,
        roomCorrDb4: Float,
        roomCorrDb5: Float,
        roomCorrDb6: Float,
        roomCorrDb7: Float,
        roomCorrDb8: Float,
        roomCorrDb9: Float,
        // Slot 61 — sala firma (ListenerRoomControls::signatureRoom,
        // 0 = ninguna, 1..3 = catálogo SOFA). Al final, como S3/510.
        roomSignatureRoom: Int,
        // v2.5.522 (FORMATO .ivanna, ítems 11-12): attack/release del
        // compresor + split estructural HPSS (slots 62-65, al final —
        // el orden debe ser idéntico al del C++).
        dynCompAttackMs: Float,
        dynCompReleaseMs: Float,
        splitTransientAmount: Float,
        splitTonalAmount: Float,
        // D8 (v2.5.522) — slots 66/67: notch modal 171.5 Hz
        // (ListenerRoomControls::modalPeakProminenceDb/modalPeakTempC).
        // Al final, tras attack/release + split; el orden debe ser
        // idéntico al del C++. Default 0 = OFF (sin medir).
        modalPeakProminenceDb: Float,
        modalPeakTempC: Float,
        // v2.5.523 — slot 68: interruptor TΩ (matriz XTC 2×2) para
        // renders de archivo. Al final, tras el notch modal; el orden
        // debe ser idéntico al del C++. Default true = sonido 522.
        tOmegaEnabled: Boolean,
    )

    /**
     * Entrada con fundido por hop (S12/510): mismos 69 parámetros que
     * [nativeSetFusedControls] en el mismo orden + [rampHops].
     *
     * F3c (v2.5.512) — CABLEADA: [safeSetFusedControls] ya no llama a
     * la variante inmediata; pasa por [applyToNative], que calcula los
     * hops con [FusedRampPolicy] (40–80 ms efectivos, nunca -1 sin
     * traducir) y despacha por [routeANativeSink] a esta entrada. La
     * variante inmediata queda solo como fallback (hops == 0: sin
     * cambio que interpolar) y como rollback (revert de F3c).
     * El C++ (ivanna_omega_jni.cpp:3521) la define desde Fase 3; el
     * comentario de "sin llamador" quedó obsoleto con este lote.
     *
     * Semántica nativa (fused_chain.cpp): hops <= 0 = inmediato;
     * hops > 0 = lerp lineal monótono desde el valor interpolado
     * VIGENTE (re-base: un push nuevo durante una rampa en curso
     * re-basa desde donde el motor está de verdad, nunca desde un
     * valor stale) con snap final EXACTO al objetivo; cambio de modo
     * o de enganche de TΩ NO se rampea (lo cubre el fundido de modo);
     * el sync por bloque de Ruta A no re-empuja mientras la rampa
     * está activa (ivanna_omega_jni.cpp, guarda en
     * syncFusedControlsRouteA). Ver [FusedRampPolicy] para el cálculo
     * de hops del lado Kotlin.
     */
    @JvmStatic external fun nativeSetFusedControlsRamped(
        spatialAmount: Float,
        spatialAzimuthDeg: Float,
        spatialDistanceM: Float,
        spatialWidth: Float,
        spatialMode: Int,
        spatialWfsSpread: Float,
        spatialHrtfWet: Float,
        spatialHeadTracking: Boolean,
        spatialXtc: Boolean,
        spatialUpmix: Boolean,
        spatialImmersivity: Float,
        fieldAmount: Float,
        fieldPhiAmount: Float,
        fieldPhiPreset: Int,
        fieldPumping: Float,
        fieldCoherence: Float,
        fieldHarmonics: Float,
        fieldGamma: Float,
        fieldWarmth: Float,
        fieldDynamics: Float,
        fieldRt60: Float,
        roomRt60: Float,
        roomSizeM: Float,
        roomWet: Float,
        roomHearingProfile: Int,
        transCorrection: Float,
        transTemporal: Float,
        transEmf: Boolean,
        tonalCurve: Int,
        tonalTrimDb: Float,
        tonalLowDb: Float,
        tonalMidDb: Float,
        tonalHighDb: Float,
        tonalLoudness: Boolean,
        dynPunch: Float,
        dynWidth: Float,
        dynSafety: Float,
        dynThrDb: Float,
        dynRatio: Float,
        dynExciter: Float,
        dynVoice: Float,
        dynUpmix: Float,
        brainMode: Int,
        brainAdaptation: Float,
        consvAmount: Float,
        consvEnergyCap: Float,
        consvPhaseCoherence: Float,
        consvInertia: Float,
        fieldOmniAmount: Float,
        fieldDiffuse: Float,
        tonalPresenceDb: Float,
        roomCorrDb0: Float,
        roomCorrDb1: Float,
        roomCorrDb2: Float,
        roomCorrDb3: Float,
        roomCorrDb4: Float,
        roomCorrDb5: Float,
        roomCorrDb6: Float,
        roomCorrDb7: Float,
        roomCorrDb8: Float,
        roomCorrDb9: Float,
        // Slot 61 — sala firma (igual que la variante inmediata).
        roomSignatureRoom: Int,
        // v2.5.522 (FORMATO .ivanna): attack/release + split (slots
        // 62-65, mismo orden que la variante inmediata; rampHops sigue
        // al final, como antes).
        dynCompAttackMs: Float,
        dynCompReleaseMs: Float,
        splitTransientAmount: Float,
        splitTonalAmount: Float,
        // D8 (v2.5.522) — slots 66/67: notch modal (igual que la inmediata).
        modalPeakProminenceDb: Float,
        modalPeakTempC: Float,
        // v2.5.523 — slot 68: interruptor TΩ (igual que la inmediata).
        tOmegaEnabled: Boolean,
        rampHops: Int,
    )

    /** Bypass total de la cadena (equivale a FusedControls::setNeutral()). */
    @JvmStatic external fun nativeSetFusedNeutral()

    /** THD+N medido de la cadena fusionada, en dB (telemetría). */
    @JvmStatic external fun nativeGetFusedThdDb(): Float

    /**
     * Estado de la conservación perceptual en la Ruta A (JSON).
     * {"active":0|1,"appliedGain":0..1,"amount":0..1,"energyCap":0..1,
     *  "phaseCoherence":0..1,"inertia":0..0.99}. appliedGain es la ganancia
     * que la capa está aplicando AHORA (1 = no recorta nada).
     */
    @JvmStatic external fun nativeGetConservationStatusJson(): String

    // ── Telemetría del guardián AntiDolby (solo lectura, la publica NEURO·Ω) ──
    /** Widener actual que el guardián AntiDolby está limitando. */
    @JvmStatic external fun nativeGetAntiDolbyWidener(): Float

    /** Boost de EQ actual que el guardián AntiDolby está limitando, en dB. */
    @JvmStatic external fun nativeGetAntiDolbyEqBoostDb(): Float

    /** Spread actual que el guardián AntiDolby está limitando. */
    @JvmStatic external fun nativeGetAntiDolbySpread(): Float

    /** Intensidad actual del guardián AntiDolby (0..1). */
    @JvmStatic external fun nativeGetAntiDolbyIntensity(): Float

    // ── Envoltorios seguros (fail-closed, patrón NativeBridge.safe*) ──────

    /**
     * Contexto de la app si existe (null en tests unitarios / antes de
     * onCreate). Unificación 2.5.509 (paso 4): EqStack necesita prefs
     * para el tope; sin contexto no hay cap (pasa como hoy).
     */
    private fun appContextOrNull(): Context? =
        runCatching { IVANNAApplication.instance.applicationContext }.getOrNull()

    /**
     * Corrección de sala EFECTIVA para el push fusionado (S3/510).
     *
     * El espejo fused_room_corr_db_* NO es dueño de la medida: la
     * corrección MEDIDA vive en ParameterStore (KEY_ROOM_GAINS) y solo
     * llega al nativo por IvannaNativeLib.nativeSetRoomCorrection
     * (RoomMeasureLauncher tras medir; PersistedStateRestorer al
     * arrancar). Ningún escritor pone la medida en el espejo, así que
     * el espejo es casi siempre todo ceros. Empujar el espejo tal cual
     * borraría la corrección medida en el primer push fusionado
     * (aplicar perfil, mover un slider). Regla de fusión en el borde:
     * si el espejo trae algún valor distinto de cero, manda el espejo;
     * si es todo ceros, manda la medida guardada si está habilitada;
     * si no, ceros. Sin contexto (tests unitarios) no hay medida que
     * leer: manda el espejo. El arreglo correcto a futuro es
     * sincronizar la medida al espejo al medir (ParameterStore /
     * RoomMeasureLauncher); hasta entonces, esta fusión es la guarda.
     */
    private fun effectiveRoomCorrDb(c: FusedControls): List<Float> {
        val mirror = c.listenerRoom.roomCorrDb
        if (mirror.any { it != 0.0f }) return mirror
        val ctx = appContextOrNull() ?: return mirror
        return runCatching {
            val store = ParameterStore(ctx)
            if (!store.isRoomCorrectionEnabled()) return@runCatching mirror
            val gains = store.getRoomCorrectionGains() ?: return@runCatching mirror
            gains.map { clampf(it, -12.0f, 0.0f) }
        }.getOrDefault(mirror)
    }

    /** Empuja [controls] (previamente clampados) al nativo. No-op si la lib no cargó. */
    fun safeSetFusedControls(controls: FusedControls) =
        safeSetFusedControls(controls, profileApplied = false)

    /**
     * v2.5.531 — Punto único de salida del panel (P1: un estado, dos
     * sumideros). [profileApplied] = true SOLO cuando el usuario APLICA
     * un perfil (sube la generación; restaurar NO es aplicar).
     *
     * La puerta de bocinas (RouteBDeviceGate.gateFusedControls, LA
     * decisión única) se aplica AQUÍ, al MISMO valor, ANTES de los dos
     * sumideros: Ruta A (JNI, con rampa) y Ruta B (daemon). En GENEZI
     * el holograma pasa en ambas; en bocina plana se neutraliza en
     * ambas. El tope EqStack.cap se aplica antes de la puerta, igual en
     * ambos lados. La salida efectiva manda sobre el modo guardado: se
     * lee del estado publicado (AudioRouteManager); sin datos, el modo
     * guardado (fail-closed a SPEAKERS si no hay nada).
     */
    fun safeSetFusedControls(controls: FusedControls, profileApplied: Boolean) {
        if (profileApplied) ProfileGeneration.bumpOnProfileApply()
        if (!isLoaded) {
            Log.w(TAG, "Native library not loaded; ignoring setFusedControls")
            return
        }
        val c0 = controls.clamp()
        // Unificación 2.5.509 (paso 4): el tope EqStack se aplica en el
        // borde JNI (Ruta A). Sin contexto (tests) no hay cap.
        val c1 = c0.copy(tonal = EqStack.cap(c0.tonal, EqStack.inputs(appContextOrNull())))
        // v2.5.531 (§3.2.6): la MISMA puerta en los DOS sumideros.
        val c = RouteBDeviceGate.gateFusedControls(c1, resolveGateOutput(c1))
        // S3/510: corrección de sala efectiva (ver effectiveRoomCorrDb).
        val roomCorr = effectiveRoomCorrDb(c)
        // F3c (v2.5.512) — ÚNICO camino de escritura a Ruta A: con
        // rampa (ver applyToNative). El desempaquetado inmediato de
        // 69 parámetros que vivía aquí se movió SIN CAMBIOS a
        // routeANativeSink (rama hops <= 0, fallback); la variante
        // rampada de 69 parámetros vive en el mismo sink.
        applyToNative(c, roomCorr)
        // Ruta B (v2.5.469): el JNI solo escribe la Ruta A; sin este empuje
        // el efecto en audioserver nunca se entera. Independiente del JNI
        // (si el nativo falla, la Ruta B igual recibe los valores).
        pushFusedToDaemon(c)
    }

    /**
     * v2.5.531 — Salida efectiva para la puerta: el estado PUBLICADO
     * (AudioRouteManager, evaluado por cambio de dispositivo) manda;
     * sin datos publicados, el modo espacial guardado. Nunca se lee el
     * AudioManager aquí (sendCommand ya lo prohibía: sin AudioManager
     * dentro del camino de envío).
     */
    private fun resolveGateOutput(c: FusedControls): RouteBOutput {
        return runCatching {
            val published = AudioRouteManager.routeBStateFlow.value
            if (published.hasData) published.output
            else RouteBDeviceGate.outputForMode(c.spatial.mode)
        }.getOrDefault(RouteBDeviceGate.outputForMode(c.spatial.mode))
    }

    // ── F3c (v2.5.512) — RAMPA ÚNICA DE APLICACIÓN (Ruta A) ───────────────
    // Estado del último snapshot empujado por ESTE bridge: es el `from`
    // de FusedRampPolicy. Solo lo escribe applyToNative (bajo lock) y
    // safeSetFusedNeutral (el neutro es un push inmediato por otra vía).
    // Si un escritor fuera del bridge cambiara la cadena (legacy, daemon
    // por atomics), el `from` quedaría desfasado: el daño se acota al
    // NÚMERO de hops ([0, 30]) porque la interpolación la re-basa el
    // nativo desde su estado vivo (paramRampFrom_ = userControls_).
    private val rampLock = Any()
    private var lastPushedControls: FusedControls? = null

    /**
     * Sink del empuje a Ruta A. Producción: JNI real — hops <= 0 llama a
     * la variante inmediata (fallback preservado, byte a byte la llamada
     * que vivía en safeSetFusedControls) y hops > 0 a la variante
     * rampada (mismos 69 parámetros + rampHops). El desempaquetado se
     * duplica deliberadamente entre ambas ramas (precedente C++ en
     * ivanna_omega_jni.cpp: la entrada inmediata queda intacta y la
     * rampada solo existe cuando Kotlin la declara).
     *
     * Tests JVM: se sustituye por un fake que registra (snapshot, hops)
     * — es el stub JNI que pide el consejo (Rol 4). Sin .so cargada no
     * hay otra forma de observar la rama elegida: safeSetFusedControls
     * retorna antes por isLoaded y el `external fun` no se puede
     * mockear. El sink NUNCA se sustituye en producción.
     */
    internal var routeANativeSink: (FusedControls, List<Float>, Int) -> Unit =
        { c, roomCorr, hops ->
            if (hops <= 0) {
                nativeSetFusedControls(
                    spatialAmount = c.spatial.amount,
                    spatialAzimuthDeg = c.spatial.azimuthDeg,
                    spatialDistanceM = c.spatial.distanceM,
                    spatialWidth = c.spatial.width,
                    spatialMode = c.spatial.mode.jni,
                    spatialWfsSpread = c.spatial.wfsSpread,
                    spatialHrtfWet = c.spatial.hrtfWet,
                    spatialHeadTracking = c.spatial.headTracking,
                    spatialXtc = c.spatial.xtcEnabled,
                    spatialUpmix = c.spatial.upmixEnabled,
                    spatialImmersivity = c.spatial.upmixImmersivity,
                    fieldAmount = c.field.amount,
                    fieldPhiAmount = c.field.phiAmount,
                    fieldPhiPreset = c.field.phiPreset.jni,
                    fieldPumping = c.field.pumping,
                    fieldCoherence = c.field.coherence,
                    fieldHarmonics = c.field.harmonics,
                    fieldGamma = c.field.gamma,
                    fieldWarmth = c.field.warmth,
                    fieldDynamics = c.field.dynamics,
                    fieldRt60 = c.field.roomRt60,
                    roomRt60 = c.listenerRoom.rt60Sec,
                    roomSizeM = c.listenerRoom.roomSizeM,
                    roomWet = c.listenerRoom.roomWet,
                    roomHearingProfile = c.listenerRoom.hearingProfile.jni,
                    transCorrection = c.transducer.correction,
                    transTemporal = c.transducer.temporalAmount,
                    transEmf = c.transducer.emfEnabled,
                    tonalCurve = c.tonal.curve.jni,
                    tonalTrimDb = c.tonal.trimDb,
                    tonalLowDb = c.tonal.lowDb,
                    tonalMidDb = c.tonal.midDb,
                    tonalHighDb = c.tonal.highDb,
                    tonalLoudness = c.tonal.loudnessComp,
                    dynPunch = c.dynamics.punch,
                    dynWidth = c.dynamics.width,
                    dynSafety = c.dynamics.safety,
                    dynThrDb = c.dynamics.compThresholdDb,
                    dynRatio = c.dynamics.compRatio,
                    dynExciter = c.dynamics.exciter,
                    dynVoice = c.dynamics.voice,
                    dynUpmix = c.dynamics.upmixImmersivity,
                    brainMode = c.brain.mode.jni,
                    brainAdaptation = c.brain.adaptation,
                    // 8. Conservación perceptual (árbitro de campo, 2026-11-21).
                    consvAmount = c.conservation.amount,
                    consvEnergyCap = c.conservation.energyCap,
                    consvPhaseCoherence = c.conservation.phaseCoherence,
                    consvInertia = c.conservation.inertia,
                    // 5. OmniField/diffuse (unificación 2.5.509, paso 5).
                    fieldOmniAmount = c.field.omniAmount,
                    fieldDiffuse = c.field.diffuse,
                    // S3/510: presencia + corrección de sala (con la fusión
                    // en el borde: no borrar la medida guardada).
                    tonalPresenceDb = c.tonal.presenceDb,
                    roomCorrDb0 = roomCorr[0],
                    roomCorrDb1 = roomCorr[1],
                    roomCorrDb2 = roomCorr[2],
                    roomCorrDb3 = roomCorr[3],
                    roomCorrDb4 = roomCorr[4],
                    roomCorrDb5 = roomCorr[5],
                    roomCorrDb6 = roomCorr[6],
                    roomCorrDb7 = roomCorr[7],
                    roomCorrDb8 = roomCorr[8],
                    roomCorrDb9 = roomCorr[9],
                    // Slot 61 — sala firma.
                    roomSignatureRoom = c.listenerRoom.signatureRoom,
                    // v2.5.522: attack/release del compresor + split HPSS.
                    dynCompAttackMs = c.dynamics.compAttackMs,
                    dynCompReleaseMs = c.dynamics.compReleaseMs,
                    splitTransientAmount = c.split.transientAmount,
                    splitTonalAmount = c.split.tonalAmount,
                    // D8 (v2.5.522) — slots 66/67: notch modal 171.5 Hz.
                    modalPeakProminenceDb = c.listenerRoom.modalPeakProminenceDb,
                    modalPeakTempC = c.listenerRoom.modalPeakTempC,
                    // v2.5.523 — slot 68: interruptor TΩ.
                    tOmegaEnabled = c.tOmegaEnabled,
                )
            } else {
                nativeSetFusedControlsRamped(
                    spatialAmount = c.spatial.amount,
                    spatialAzimuthDeg = c.spatial.azimuthDeg,
                    spatialDistanceM = c.spatial.distanceM,
                    spatialWidth = c.spatial.width,
                    spatialMode = c.spatial.mode.jni,
                    spatialWfsSpread = c.spatial.wfsSpread,
                    spatialHrtfWet = c.spatial.hrtfWet,
                    spatialHeadTracking = c.spatial.headTracking,
                    spatialXtc = c.spatial.xtcEnabled,
                    spatialUpmix = c.spatial.upmixEnabled,
                    spatialImmersivity = c.spatial.upmixImmersivity,
                    fieldAmount = c.field.amount,
                    fieldPhiAmount = c.field.phiAmount,
                    fieldPhiPreset = c.field.phiPreset.jni,
                    fieldPumping = c.field.pumping,
                    fieldCoherence = c.field.coherence,
                    fieldHarmonics = c.field.harmonics,
                    fieldGamma = c.field.gamma,
                    fieldWarmth = c.field.warmth,
                    fieldDynamics = c.field.dynamics,
                    fieldRt60 = c.field.roomRt60,
                    roomRt60 = c.listenerRoom.rt60Sec,
                    roomSizeM = c.listenerRoom.roomSizeM,
                    roomWet = c.listenerRoom.roomWet,
                    roomHearingProfile = c.listenerRoom.hearingProfile.jni,
                    transCorrection = c.transducer.correction,
                    transTemporal = c.transducer.temporalAmount,
                    transEmf = c.transducer.emfEnabled,
                    tonalCurve = c.tonal.curve.jni,
                    tonalTrimDb = c.tonal.trimDb,
                    tonalLowDb = c.tonal.lowDb,
                    tonalMidDb = c.tonal.midDb,
                    tonalHighDb = c.tonal.highDb,
                    tonalLoudness = c.tonal.loudnessComp,
                    dynPunch = c.dynamics.punch,
                    dynWidth = c.dynamics.width,
                    dynSafety = c.dynamics.safety,
                    dynThrDb = c.dynamics.compThresholdDb,
                    dynRatio = c.dynamics.compRatio,
                    dynExciter = c.dynamics.exciter,
                    dynVoice = c.dynamics.voice,
                    dynUpmix = c.dynamics.upmixImmersivity,
                    brainMode = c.brain.mode.jni,
                    brainAdaptation = c.brain.adaptation,
                    // 8. Conservación perceptual (árbitro de campo, 2026-11-21).
                    consvAmount = c.conservation.amount,
                    consvEnergyCap = c.conservation.energyCap,
                    consvPhaseCoherence = c.conservation.phaseCoherence,
                    consvInertia = c.conservation.inertia,
                    // 5. OmniField/diffuse (unificación 2.5.509, paso 5).
                    fieldOmniAmount = c.field.omniAmount,
                    fieldDiffuse = c.field.diffuse,
                    // S3/510: presencia + corrección de sala (con la fusión
                    // en el borde: no borrar la medida guardada).
                    tonalPresenceDb = c.tonal.presenceDb,
                    roomCorrDb0 = roomCorr[0],
                    roomCorrDb1 = roomCorr[1],
                    roomCorrDb2 = roomCorr[2],
                    roomCorrDb3 = roomCorr[3],
                    roomCorrDb4 = roomCorr[4],
                    roomCorrDb5 = roomCorr[5],
                    roomCorrDb6 = roomCorr[6],
                    roomCorrDb7 = roomCorr[7],
                    roomCorrDb8 = roomCorr[8],
                    roomCorrDb9 = roomCorr[9],
                    // Slot 61 — sala firma.
                    roomSignatureRoom = c.listenerRoom.signatureRoom,
                    // v2.5.522: attack/release del compresor + split HPSS.
                    dynCompAttackMs = c.dynamics.compAttackMs,
                    dynCompReleaseMs = c.dynamics.compReleaseMs,
                    splitTransientAmount = c.split.transientAmount,
                    splitTonalAmount = c.split.tonalAmount,
                    // D8 (v2.5.522) — slots 66/67: notch modal 171.5 Hz.
                    modalPeakProminenceDb = c.listenerRoom.modalPeakProminenceDb,
                    modalPeakTempC = c.listenerRoom.modalPeakTempC,
                    // v2.5.523 — slot 68: interruptor TΩ.
                    tOmegaEnabled = c.tOmegaEnabled,
                    // F3c: hops EFECTIVOS 15–30 (40–80 ms), nunca -1.
                    rampHops = hops,
                )
            }
        }

    /**
     * Empuja [c] (ya clampado, con EqStack y roomCorr efectiva
     * aplicados por el llamador) a Ruta A con rampa. ÚNICO punto de
     * escritura JNI de controles: TODOS los caminos (sliders del panel
     * con debounce 120 ms, cambio de modo sin debounce, perfiles,
     * restore, voz, ABX, conservación) llegan aquí vía
     * [safeSetFusedControls]; ningún setter llama al nativo por su
     * cuenta. Por eso hay UNA sola capa de smoothing en Ruta A: esta
     * rampa. La Ruta B no se toca aquí (pushFusedToDaemon sigue
     * inmediato; su suavizado es el fade de snapshot ~50 ms + rampa
     * de frescura 100 ms del efecto en audioserver — otra ruta, otro
     * motor: nunca se apilan sobre la misma señal).
     *
     * Concurrencia: el `from` se lee y actualiza bajo lock; si dos
     * hilos empujan a la vez, el segundo calcula sus hops desde el
     * snapshot del primero (el último intento gana, como antes). El
     * nativo re-basa además desde el valor interpolado vigente, así
     * que un push durante una rampa en curso nunca parte de stale.
     * No se suprime ningún push: hops == 0 solo significa "sin nada
     * que interpolar" y el inmediato aplica los mismos valores (el
     * re-push de restore/force-sync de F6 no se rompe aquí).
     */
    internal fun applyToNative(c: FusedControls, roomCorr: List<Float>) {
        val hops = synchronized(rampLock) {
            FusedRampPolicy.rampHopsFor(lastPushedControls, c)
                .also { lastPushedControls = c }
        }
        try {
            routeANativeSink(c, roomCorr, hops)
        } catch (t: Throwable) {
            Log.e(TAG, "Failed to call nativeSetFusedControls(Ramped)", t)
        }
    }

    /** Solo tests: resetea el `from` de la rampa (primer push = defaults). */
    internal fun resetRampForTest() {
        synchronized(rampLock) { lastPushedControls = null }
    }

    // ── Ruta B: empuje fusionado al daemon (v2.5.469) ─────────────────────
    /**
     * Mapeo fusionado → SET_PERCEPTUAL_STATE (canal legacy app → daemon →
     * snapshot SHM → efecto). Sin este empuje, los sliders de FUSIÓN solo
     * escribían g_fusedChainRouteA (Ruta A, app) y la Ruta B (efecto en
     * audioserver, la vía de escucha de Qobuz/Tidal) nunca se enteraba:
     * mover sliders no cambiaba el sonido (defecto 2026-11-18).
     *
     * Solo se envían los campos que SET_PERCEPTUAL_STATE acepta (los que
     * el responder del daemon parsea; ver daemon_command_responder.h).
     * El daemon hace merge (ausente = se conserva el vigente), así que
     * los campos legacy que la pantalla fusionada no controla (p. ej.
     * orbeProximityDb, holosDistanceM, highCutHz) NO se tocan.
     *
     * La puerta de bocinas (RouteBDeviceGate, en OmegaEngineBridge.sendCommand)
     * neutraliza en bocina plana: orbeAmount, holosAmount, spatialWidth,
     * harmonicGain, compressor, upmixing*, holosEq*. Esos sliders solo suenan
     * en audífonos por diseño (fix del bofo). En GENEZI (tercer modo,
     * v2.5.483 / evol-holos) el holograma PASA: orbeAmount, holosAmount,
     * spatialWidth, harmonicGain y antiDolby llegan con los valores del
     * usuario; solo lo general (compressor, loudnessTarget, exciterRed,
     * upmixing*, holosEq*) se neutraliza. Los NO gateados (Φ hyper*,
     * Volterra, outputMode) SÍ llegan a Ruta B en bocinas.
     *
     * Campos fusionados SIN equivalente en SET_PERCEPTUAL_STATE (no viajan
     * en este fix; necesitan su propia acción del daemon):
     *  - listenerRoom.roomCorrDb[10] (sin equivalente en
     *    SET_PERCEPTUAL_STATE: a Ruta A va por la firma JNI fusionada
     *    (S3/510) y a Ruta B por SET_ROOM_CORRECTION (F-1), no por aquí).
     *  - transducer.emfEnabled (sin campo Back-EMF en el snapshot).
     *  - dynamics.upmixImmersivity (comparte upmixingImmersivity con el
     *    espacial; se envía el valor espacial).
     *  - spatial.wfsSpread/wfsEnabled (SET_WFS), transducer.temporalAmount
     *    (SET_TEMPORAL_FIELD, F-3), dynamics.punch (SET_PUNCH, F-5),
     *    dynamics.compRatio (SET_ADAPTIVE_STATE como compAmount),
     *    brain.adaptation (SET_INTENSITY), brain.mode (SET_NPE, F-4),
     *    spatial.xtcEnabled (SET_XTC, F-2; el XTC de Φ sí viaja por
     *    hyperXtcEnabled), listenerRoom.rt60Sec/roomWet (SET_ROOM_RT60).
     *  - F-6 (ABI v18): spatial.azimuthDeg, field.pumping, field.coherence,
     *    listenerRoom.roomSizeM, hearingProfile, tonal.curve, tonal.trimDb,
     *    tonal.loudnessComp, dynamics.safety, dynamics.voice,
     *    transducer.correction (monto), spatial.hrtfWet (monto) YA viajan
     *    en este mapa como fused_* del snapshot (antes no tenían campo).
     *
     * Devuelve el mapa campo → valor (puro, sin Android) para poder
     * unit-testear el mapeo sin el socket.
     */
    fun buildFusedPerceptualFields(c: FusedControls): Map<String, Float> {
        val clamped = c.clamp()
        // ── CONTROL DEL GEMELO (orden de Esse, 2026-11-21; caza 2026-11-22) ──
        // La FusedChain (C++, sección 8 de pushEffectiveControls) ya aplica
        // estos mismos defaults cuando la calibración P3 está aplicada
        // (SPEAKERS, válida) y el usuario no fijó amount ni techo: amount
        // 0.5 / techo 0.8 (kTwinCalibratedDefaultConservation*). PERO el
        // snapshot solo guarda lo que la app EMPUJA, y la app empujaba el
        // amount crudo de la pref (0.0), así que el snapshot marcaba
        // consv=0.0 aunque el gemelo SÍ actuaba dentro de la FusedChain
        // (el 0.0 es la entrada, no el valor efectivo). Eso hacía imposible
        // verificar que el gemelo actúa. Por eso el push aplica aquí los
        // mismos defaults del gemelo: el snapshot muestra consv=0.5 y el
        // efecto recibe 0.5 (lo mismo que la FusedChain pondría sola), así
        // que el audio NO cambia — solo se vuelve VISIBLE y verificable.
        // El amount del usuario (> 0) y un techo fijado (< 1.0) mandan.
        // En audífonos no se aplica (la calibración del Genezi no aplica).
        // FUSIÓN (GENEZI) es speakers-like como SPEAKERS: la FusedChain
        // aplica la misma calibración del Genezi (escala 0.80), así que el
        // snapshot muestra los mismos defaults del gemelo.
        val twinSpeakers = clamped.spatial.mode == FusedSpatialMode.SPEAKERS ||
            clamped.spatial.mode == FusedSpatialMode.GENEZI
        val twinConsvAmount =
            if (twinSpeakers && clamped.conservation.amount <= 0f) 0.5f
            else clamped.conservation.amount
        val twinConsvEnergyCap =
            if (twinSpeakers && clamped.conservation.energyCap >= 1f) 0.8f
            else clamped.conservation.energyCap
        val fields = mapOf(
            // ORBE·Ω (espacial). orbeSpread = ancho espacial (0..2 → 0..1.5).
            "orbeAmount" to clamped.spatial.amount,
            "orbeDistanceM" to clamped.spatial.distanceM,
            "orbeSpread" to clamped.spatial.width.coerceIn(0f, 1.5f),
            "orbeHeadTracking" to if (clamped.spatial.headTracking) 1f else 0f,
            // v2.5.472: escala del parallax (0..1). El daemon la guarda como
            // deseada y la aplica a la pose de SET_HEAD_POSE (Ruta B).
            "parallaxAmount" to clamped.spatial.parallaxAmount,
            // Unificación 2.5.509 (paso 3): "outputMode" YA NO se estampa
            // aquí; lo pone PerceptualStatePayload desde el modo publicado
            // (AudioRouteManager.routeBStateFlow). El mapa es puro.
            "upmixingEnabled" to if (clamped.spatial.upmixEnabled) 1f else 0f,
            "upmixingImmersivity" to clamped.spatial.upmixImmersivity,
            // HOLOS·Ω (campo).
            "holosAmount" to clamped.field.amount,
            "holosHarmonics" to clamped.field.harmonics,
            // v2.5.522 (D5, ABI v20): amount propio de OmniField. Antes no
            // viajaba: en Ruta B quedaba fijo en 1.0 y el slider solo
            // sonaba en Ruta A (JNI fieldOmniAmount).
            "omniAmount" to clamped.field.omniAmount,
            "holosWarmth" to clamped.field.warmth,
            "holosDynamics" to clamped.field.dynamics,
            "holosGamma" to clamped.field.gamma,
            "holosRoomRt60" to clamped.field.roomRt60,
            // Φ (HyperState) + Volterra. Φ NO está gateado en bocinas.
            "hyperAmount" to clamped.field.phiAmount,
            "hyperPreset" to clamped.field.phiPreset.jni.toFloat(),
            "hyperXtcEnabled" to if (clamped.spatial.xtcEnabled) 1f else 0f,
            "volterraEnabled" to if (clamped.transducer.correction > 0f) 1f else 0f,
            // ARMONÍA (tonal): EQ de 4 bandas → holosEq* (v2.5.473 §2.2 #38:
            // presence viajaba solo por DSPState; ahora también va al daemon).
            "holosEqLow" to clamped.tonal.lowDb,
            "holosEqMid" to clamped.tonal.midDb,
            "holosEqHigh" to clamped.tonal.highDb,
            "holosEqPresence" to clamped.tonal.presenceDb,
            // v2.5.473 §2.2 #13: radio de cabeza medido (Ruta B lo recibe
            // como dato; la HRTF de Ruta B sigue KEMAR hasta ABI v15).
            "orbeHeadRadiusM" to clamped.spatial.headRadiusM,
            // PULSO (dinámica): ancho M/S + umbral del compresor + exciter.
            // F3b (v2.5.512): estas 3 keys SON 3 de los 7 campos del
            // cerebro (ver PANEL_BRAIN_OVERLAP_KEYS) — en AUTO el panel
            // NO las escribe (se quitan del mapa al final de esta función)
            // y el daemon conserva los valores del cerebro por merge.
            "spatialWidth" to clamped.dynamics.width,
            "compressor" to clamped.dynamics.compThresholdDb,
            "harmonicGain" to clamped.dynamics.exciter,
            // CONSERVACIÓN PERCEPTUAL (árbitro de campo, ABI v17, 2026-11-21).
            // El daemon los guarda y los aplica al snapshot (consv_*); el
            // efecto los empuja a la FusedChain de Ruta B vía
            // setConservationParams → atomics → syncFusedControlsFromAtomics.
            // amount 0 = apagado (bypass bit-exacto). NO gateado en bocinas:
            // es un guarda de energía, válido en ambos modos.
            // (Gemelo: amount/techo con defaults del gemelo en SPEAKERS —
            // ver arriba. La escala de confianza 0.80 la aplica la
            // FusedChain vía twinInterventionScale; el efectivo es 0.5×0.80.)
            "consvAmount" to twinConsvAmount,
            "consvEnergyCap" to twinConsvEnergyCap,
            "consvPhaseCoherence" to clamped.conservation.phaseCoherence,
            "consvInertia" to clamped.conservation.inertia,
            // CAMPOS FUSIONADOS (ABI v18, F-6, 2026-11-30): los 12 controles
            // que no tenían campo en el snapshot. El daemon los parsea en
            // SET_PERCEPTUAL_STATE y los publica como fused_*; el efecto
            // los aplica a la FusedChain de Ruta B (omega_apply_snapshot).
            // Prioridad: trimDb (ganancia neta, compensador P8) y roomSizeM
            // (sala 4.0×7.0 m de Esse).
            "azimuthDeg" to clamped.spatial.azimuthDeg,
            "fieldPumping" to clamped.field.pumping,
            "fieldCoherence" to clamped.field.coherence,
            "roomSizeM" to clamped.listenerRoom.roomSizeM,
            "hearingProfile" to clamped.listenerRoom.hearingProfile.jni.toFloat(),
            "tonalCurve" to clamped.tonal.curve.jni.toFloat(),
            "trimDb" to clamped.tonal.trimDb,
            "loudnessComp" to if (clamped.tonal.loudnessComp) 1f else 0f,
            "dynSafety" to clamped.dynamics.safety,
            "dynVoice" to clamped.dynamics.voice,
            "transducerCorrection" to clamped.transducer.correction,
            "hrtfWet" to clamped.spatial.hrtfWet,
            // v2.5.522 (FORMATO .ivanna, ítems 11-12): attack/release del
            // compresor + split estructural HPSS (ABI v20). No son campos
            // del cerebro (F3b no los quita en AUTO): el cerebro no
            // escribe attack/release ni split, así que viajan en ambos
            // modos. El daemon los publica como fused_* y el efecto los
            // aplica a la FusedChain de Ruta B (omega_apply_snapshot).
            "compAttackMs" to clamped.dynamics.compAttackMs,
            "compReleaseMs" to clamped.dynamics.compReleaseMs,
            "splitTransientAmount" to clamped.split.transientAmount,
            "splitTonalAmount" to clamped.split.tonalAmount,
            // v2.5.525 (NEURO en Ruta B, ABI v21): adaptación del cerebro
            // (BrainControls.adaptation 0..1, default 1.0). Viaja en ambos
            // modos: en AUTO es la adaptación del cerebro/perfil (1.0 por
            // defecto); en MANUAL BrainControls.clamp() la fuerza a 0.0
            // (el cerebro observa, no actúa). El daemon la publica como
            // neuro_adaptation y el efecto la aplica a c.brain.adaptation
            // en omega_apply_snapshot.
            "neuroAdaptation" to clamped.brain.adaptation,
        )
        // F3b (v2.5.512) — AUTORIDAD ÚNICA: en AUTO el cerebro es el único
        // escritor de sus 7 campos y el panel NO debe solaparlos en el
        // SET_PERCEPTUAL_STATE. Las 3 keys que el panel mapeaba a campos
        // del cerebro (dynamics.width → spatialWidth, compThresholdDb →
        // compressor, exciter → harmonicGain) se QUITAN del mapa: el
        // daemon hace merge (ausente = se conserva el vigente;
        // daemon_command_responder.h:174 + perceptual_state.h:330), así
        // que los valores del cerebro quedan intactos y el panel sigue
        // escribiendo todo lo demás (orbe/holos, EQ, conservación…).
        // En MANUAL el panel es el único escritor y las 3 keys viajan.
        // Los otros 4 campos del cerebro (exciterRed, highCut,
        // loudnessTarget, antiDolby) NUNCA los escribió el panel — en
        // MANUAL simplemente conservan su último valor aplicado.
        // OJO (riesgo residual, NO cambiado aquí): "compressor" del panel
        // es un umbral en dB (-60..0) y el del cerebro un amount 0.1..0.95
        // — misma key del daemon, unidades distintas. En AUTO ya no hay
        // pelea; en MANUAL manda el valor del panel, como antes.
        // Esta función es el punto ÚNICO de salida del panel al daemon
        // (pushFusedToDaemon, restore, perfiles, voz, ABX, conservación),
        // así que el gate aquí cubre TODOS los writers del panel a la vez.
        return if (clamped.brain.mode == FusedBrainMode.AUTO) {
            fields - PANEL_BRAIN_OVERLAP_KEYS
        } else {
            fields
        }
    }

    /**
     * F-1–F-5 (matriz root/sin-root, 2026-11-30): campos fusionados que NO
     * viajan en SET_PERCEPTUAL_STATE y tienen su propia acción del daemon
     * (el responder ya las soporta). Se envían solo cuando el valor cambió
     * respecto al último push: el push fusionado corre con debounce 120 ms
     * y el daemon no deduplica estas acciones, así que sin este filtro
     * cada tick re-enviaría los comandos. Fail-closed: si un envío falla
     * se loguea y no se rompe nada (la Ruta A ya recibió los valores por
     * JNI). Cada fix F-1–F-5 añade aquí su campo y su envío.
     */
    private data class RouteBExtraFields(
        // F-1: corrección de sala medida (efectiva: espejo o medida guardada).
        val roomCorrDb: List<Float>,
        // F-2: flag XTC (cancelación de diafonía, altavoces).
        val xtcEnabled: Boolean,
        // F-3: dinámica espacial temporal (transductor, 0..1).
        val temporalAmount: Float,
        // F-4: modo del cerebro (AUTO = NPE on, MANUAL = NPE off).
        val npeAuto: Boolean,
        // F-5: pegada (dinámica, 0..1).
        val punch: Float,
    )

    private var lastRouteBExtras: RouteBExtraFields? = null

    private fun pushRouteBExtraFields(controls: FusedControls) {
        val c = controls.clamp()
        val extras = RouteBExtraFields(
            roomCorrDb = effectiveRoomCorrDb(c),
            xtcEnabled = c.spatial.xtcEnabled,
            temporalAmount = c.transducer.temporalAmount,
            npeAuto = c.brain.mode == FusedBrainMode.AUTO,
            punch = c.dynamics.punch,
        )
        val prev = synchronized(rampLock) {
            val p = lastRouteBExtras
            lastRouteBExtras = extras
            p
        }
        // F-1: SET_ROOM_CORRECTION (corrección de sala medida → Ruta B).
        if (prev == null || prev.roomCorrDb != extras.roomCorrDb) {
            if (!OmegaEngineBridge.setRoomCorrection(extras.roomCorrDb)) {
                Log.w(TAG, "pushFusedToDaemon: SET_ROOM_CORRECTION no llegó al daemon")
            }
        }
        // F-2: SET_XTC (flag XTC → Ruta B).
        if (prev == null || prev.xtcEnabled != extras.xtcEnabled) {
            if (!OmegaEngineBridge.setXtcEnabled(extras.xtcEnabled)) {
                Log.w(TAG, "pushFusedToDaemon: SET_XTC no llegó al daemon")
            }
        }
        // F-3: SET_TEMPORAL_FIELD (temporalAmount → Ruta B).
        if (prev == null || prev.temporalAmount != extras.temporalAmount) {
            if (!OmegaEngineBridge.setTemporalField(extras.temporalAmount)) {
                Log.w(TAG, "pushFusedToDaemon: SET_TEMPORAL_FIELD no llegó al daemon")
            }
        }
        // F-4: SET_NPE (modo del cerebro AUTO/MANUAL → Ruta B).
        if (prev == null || prev.npeAuto != extras.npeAuto) {
            if (!OmegaEngineBridge.setNpeEnabled(extras.npeAuto)) {
                Log.w(TAG, "pushFusedToDaemon: SET_NPE no llegó al daemon")
            }
        }
        // F-5: SET_PUNCH (pegada → Ruta B).
        if (prev == null || prev.punch != extras.punch) {
            if (!OmegaEngineBridge.setPunch(extras.punch)) {
                Log.w(TAG, "pushFusedToDaemon: SET_PUNCH no llegó al daemon")
            }
        }
    }

    /**
     * Empuja los controles fusionados al daemon por SET_PERCEPTUAL_STATE
     * (mismo canal que los controles legacy). El daemon hace merge y
     * publica un snapshot nuevo; el efecto lo aplica vía
     * omega_apply_snapshot → setters → atomics → syncFusedControlsFromAtomics.
     * Fail-closed: si el daemon no está o el envío falla, se loguea y no se
     * rompe nada (la Ruta A ya recibió los valores por JNI).
     *
     * v2.5.531 (§3.2.4) — El empuje del panel es SOLO POR CAMBIO:
     * PerceptualStateDedup.shouldSend corta los duplicados exactos en
     * ESTE camino (antes el dedup solo vivía en sendCommand). El
     * heartbeat de OmegaEngineBridge YA NO re-envía con forceResend
     * cada 1.5 s por encima de él: remate V-1 (2.5.531), el heartbeat
     * pasa por el camino normal (sendCommand sin forceResend: dedup +
     * throttle mandan) y solo transmite de verdad tras un reset del
     * dedup (reconexión o envío fallido). Sin cambio no hay envío;
     * nada de re-empujes periódicos desde el panel. [force] = true
     * solo para el neutro de EffectsOffTransition / apagado (escritura
     * SYSTEM) y para la re-aplicación tras reconexión: un neutro no
     * se suprime por «igual al anterior». La puerta de bocinas YA se
     * aplicó al mapa antes de llegar aquí (safeSetFusedControls); el
     * gate JSON de sendCommand queda como segunda línea (idempotente).
     * Cada envío lleva remitente («panel») y generación de perfil para
     * que el daemon registre QUIÉN re-empuja y con qué generación (V-1).
     */
    fun pushFusedToDaemon(controls: FusedControls, force: Boolean = false) {
        try {
            // Unificación 2.5.509 (pasos 3+4): el payload lo arma el
            // constructor único (outputMode desde el modo publicado) y la
            // EQ va con el tope EqStack antes de salir.
            val fields = EqStack.capFields(
                buildFusedPerceptualFields(controls),
                EqStack.inputs(appContextOrNull())
            )
            // Dedup del camino del panel (pre-puerta; el post-puerta de
            // sendCommand sigue vigente y caza lo que la puerta iguala).
            val comparable: Map<String, Any?> = fields.mapValues { it.value as Any? }
            if (!force && !panelPerceptualDedup.shouldSend("SET_PERCEPTUAL_STATE", comparable)) {
                Log.d(TAG, "pushFusedToDaemon: sin cambio (dedup) — no se envía")
                return
            }
            val json = PerceptualStatePayload.buildSet(
                fields, AudioRouteManager.routeBStateFlow.value.output
            )
            json.put("profileGeneration", ProfileGeneration.current())
            json.put("sender", "panel")
            // El panel anota lo que REALMENTE empujó (ya gateado): la
            // reconciliación con el efectivo compara contra esto.
            OmegaMetrics.notePanelState(
                fields["orbeAmount"] ?: 0f,
                fields["holosAmount"] ?: 0f
            )
            val ok = OmegaEngineBridge.sendCommand(json)
            if (!ok) {
                Log.w(TAG, "pushFusedToDaemon: SET_PERCEPTUAL_STATE no llegó al daemon")
                // El envío falló: el daemon pudo perder el estado; el
                // próximo empuje debe re-enviarse aunque sea idéntico.
                panelPerceptualDedup.reset()
            }
            // F-1–F-5: campos fuera de SET_PERCEPTUAL_STATE, cada uno con
            // su acción del daemon (solo si cambió desde el último push).
            pushRouteBExtraFields(controls)
        } catch (t: Throwable) {
            Log.e(TAG, "pushFusedToDaemon falló", t)
        }
    }

    /** Dedup propio del camino del panel (ver pushFusedToDaemon). */
    private val panelPerceptualDedup = PerceptualStateDedup()

    /** Bypass total de la cadena en el nativo. No-op si la lib no cargó. */
    fun safeSetFusedNeutral() {
        if (!isLoaded) {
            Log.w(TAG, "Native library not loaded; ignoring setFusedNeutral")
            return
        }
        try {
            nativeSetFusedNeutral()
        } catch (t: Throwable) {
            Log.e(TAG, "Failed to call nativeSetFusedNeutral", t)
        }
        // F3c: el neutro es inmediato por diseño (el apagado no se
        // rampea) y CANCELA cualquier rampa en curso en el nativo
        // (setNeutral → setControls → cancelParamRamp). El `from` de
        // la rampa se pone al neutro para que el siguiente push
        // calcule sus hops desde el estado real, no desde un stale.
        synchronized(rampLock) { lastPushedControls = FusedControls().setNeutral() }
        // Ruta B (v2.5.469): el neutro también debe llegar al daemon, si no
        // la Ruta B seguiría con los valores viejos aunque la Ruta A quede neutra.
        // v2.5.531: el neutro es escritura SYSTEM (modo off/on, no cambio de
        // perfil): va FORZADO, nunca suprimido por el dedup.
        pushFusedToDaemon(FusedControls().setNeutral(), force = true)
    }

    /** THD+N de la cadena en dB, o NaN si no hay lectura. */
    fun safeGetFusedThdDb(): Float {
        if (!isLoaded) return Float.NaN
        return try {
            nativeGetFusedThdDb().takeIf { it.isFinite() } ?: Float.NaN
        } catch (t: Throwable) {
            Float.NaN
        }
    }

    /** Estado JSON de la conservación en la Ruta A, o null si no hay nativo. */
    fun safeGetConservationStatusJson(): String? {
        if (!isLoaded) return null
        return try {
            nativeGetConservationStatusJson()
        } catch (t: Throwable) {
            Log.e(TAG, "Failed to call nativeGetConservationStatusJson", t)
            null
        }
    }

    /** Telemetría del guardián AntiDolby (4 lecturas), o todo-NaN si no hay lectura. */
    fun safeGetAntiDolbyTelemetry(): AntiDolbyTelemetry {
        if (!isLoaded) return AntiDolbyTelemetry()
        return try {
            AntiDolbyTelemetry(
                widener = nativeGetAntiDolbyWidener().takeIf { it.isFinite() } ?: Float.NaN,
                eqBoostDb = nativeGetAntiDolbyEqBoostDb().takeIf { it.isFinite() } ?: Float.NaN,
                spread = nativeGetAntiDolbySpread().takeIf { it.isFinite() } ?: Float.NaN,
                intensity = nativeGetAntiDolbyIntensity().takeIf { it.isFinite() } ?: Float.NaN,
            )
        } catch (t: Throwable) {
            AntiDolbyTelemetry()
        }
    }
}
