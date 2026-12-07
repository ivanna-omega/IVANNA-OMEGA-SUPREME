/*
 * © 2026 Luis Uriel Pimentel Pérez — IVANNA N-P-E
 * IvannaGlobalEffectManager.kt
 *
 * Sistema de intercepción de audio global (sin root).
 * Mecanismo idéntico al que usa Wavelet EQ y Poweramp Equalizer:
 *
 *   1. Android emite el broadcast OPEN_AUDIO_EFFECT_CONTROL_SESSION
 *      cada vez que CUALQUIER app (Spotify, YouTube, Apple Music, etc.)
 *      abre una sesión de audio.
 *   2. Nuestro AudioSessionReceiver captura el sessionId.
 *   3. IvannaGlobalEffectManager crea instancias de AudioEffect nativas
 *      (Equalizer, BassBoost, Virtualizer, LoudnessEnhancer, DynamicsProcessing)
 *      en esa sesión con prioridad máxima (Int.MAX_VALUE), descartando cualquier
 *      otro efecto del sistema.
 *   4. Los parámetros los expone el IVANNA engine (alpha/beta/neuro params)
 *      mapeados a las bandas del Equalizer y los controles de efecto.
 *   5. Cuando la sesión se cierra (CLOSE_AUDIO_EFFECT_CONTROL_SESSION),
 *      los efectos se liberan sin memory leak.
 *
 * LIMITACIÓN TÉCNICA HONESTA:
 *   El DSP de convolución profunda (PI-LSTM + Cochlear Manifold) NO puede
 *   inyectarse en el proceso de audio de otra app sin privilegios de sistema.
 *   Lo que sí se aplica globalmente son: EQ paramétrico 10 bandas, BassBoost,
 *   Virtualizer estéreo, LoudnessEnhancer, DynamicsProcessing (compresor) y
 *   EnvironmentalReverb (sala/RIR aproximada — no convolución con IR medida,
 *   pero mismos parámetros conceptuales: nivel de sala, decay RT60-equivalente,
 *   primeras reflexiones). Para IvannaBridgePlayer (reproductor propio), el
 *   pipeline IVANNA completo sigue activo en toda su profundidad.
 */
package com.ivanna.omega.audio

import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

import android.media.audiofx.BassBoost
import android.media.audiofx.DynamicsProcessing
import android.media.audiofx.Equalizer
import android.media.audiofx.EnvironmentalReverb
import android.media.audiofx.LoudnessEnhancer
import android.media.audiofx.Virtualizer
import android.media.AudioManager
import android.media.AudioPlaybackConfiguration
import android.os.Build
import android.os.SystemClock
import android.util.Log
import java.util.UUID
import com.ivanna.omega.safmus.SafmusUniversalKernel
import com.ivanna.omega.core.IvannaNativeLib
import java.util.concurrent.ConcurrentHashMap

@kotlinx.serialization.Serializable
data class IvannaEffectProfile(
    // EQ: 10 bandas @ 31/63/125/250/500/1k/2k/4k/8k/16kHz, milliBels (-1500..+1500)
    // TUNED v3.3: default es la curva "IVANNA signature" — enhancement balanceado
    val eqBands: IntArray = intArrayOf(80, 60, 30, 0, -20, 0, 60, 100, 120, 100),
    // BassBoost: 0–1000
    val bassStrength: Short = 420,
    // Virtualizer: 0–1000
    val virtualizerStrength: Short = 380,
    // LoudnessEnhancer: ganancia en mB (0–1000)
    val loudnessGainMb: Int = 80,
    // Compresor (DynamicsProcessing): threshold dBFS, ratio
    val compThresholdDb: Float = -15f,
    val compRatio: Float = 3.0f,
    // FIX (RIR sin root): EnvironmentalReverb — sala/reverb sin necesidad de
    // root, análogo a los presets de sala del daemon (SET_ROOM_RT60) pero
    // con el efecto estándar de Android en vez de convolución RIR medida.
    // roomLevel: mB, nivel general de la sala (-9000 silencio..0 máximo)
    // decayTimeMs: ms, tiempo de decaimiento RT60-equivalente (100..20000)
    // reflectionsLevel: mB, nivel de primeras reflexiones (-9000..1000)
    val reverbRoomLevelMb: Int = -9000,      // por defecto: sin reverb (seco)
    val reverbDecayTimeMs: Int = 1000,
    val reverbReflectionsLevelMb: Int = -9000
) {
    companion object {
        // ── FLAT — referencia limpia ────────────────────────────────────────────
        val FLAT = IvannaEffectProfile(
            eqBands = intArrayOf(0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
            bassStrength = 0, virtualizerStrength = 0, loudnessGainMb = 0,
            compThresholdDb = -24f, compRatio = 1.5f,
            reverbRoomLevelMb = -9000, reverbDecayTimeMs = 500, reverbReflectionsLevelMb = -9000
        )

        // ── WARM — calidez analógica, vocales en primer plano ──────────────────
        // TUNED v3.3: eliminado el dip en 1kHz que huecaba las vocales.
        // Curva Baxandall cálida con presence sutil y air controlado.
        val WARM = IvannaEffectProfile(
            eqBands = intArrayOf(180, 160, 120, 80, 40, 0, 0, 30, 70, 90),
            bassStrength = 420, virtualizerStrength = 280, loudnessGainMb = 160,
            compThresholdDb = -16f, compRatio = 2.8f,
            reverbRoomLevelMb = -2600, reverbDecayTimeMs = 900, reverbReflectionsLevelMb = -3200
        )

        // ── ROCK 70s — cuerpo, punch, presencia de guitarra ───────────────────
        // TUNED v3.3: mids más presentes, 4kHz destacado (ataque de guitarra),
        // treble controlado (no sibilante). Zeppelin, Floyd, Sabbath.
        val ROCK_70S = IvannaEffectProfile(
            eqBands = intArrayOf(160, 200, 160, 100, 40, 60, 180, 240, 170, 100),
            bassStrength = 560, virtualizerStrength = 460, loudnessGainMb = 200,
            compThresholdDb = -14f, compRatio = 3.2f,
            reverbRoomLevelMb = -2000, reverbDecayTimeMs = 1300, reverbReflectionsLevelMb = -2600
        )

        // ── SPATIAL — escenario headphone, imagen stereo magistral ─────────────
        // TUNED v3.3: presencia 2-4kHz boosteada (posicionamiento 3D),
        // sub controlado, virtualizer al máximo musical sin fatiga.
        val SPATIAL = IvannaEffectProfile(
            eqBands = intArrayOf(80, 60, 40, 0, -40, 20, 120, 200, 230, 190),
            bassStrength = 280, virtualizerStrength = 720, loudnessGainMb = 0,
            compThresholdDb = -16f, compRatio = 2.5f,
            reverbRoomLevelMb = -1600, reverbDecayTimeMs = 1800, reverbReflectionsLevelMb = -2000
        )

        // ── PUNCH — EDM / Hip-hop / Trap / Reggaetón ──────────────────────────
        // TUNED v3.3: sub-bass autoridad, mids limpios, presencia controlada.
        // Compresión más agresiva para ese golpe de bajo de EDM.
        val PUNCH = IvannaEffectProfile(
            eqBands = intArrayOf(280, 240, 160, 60, 0, 0, 60, 120, 150, 110),
            bassStrength = 680, virtualizerStrength = 200, loudnessGainMb = 300,
            compThresholdDb = -12f, compRatio = 4.0f,
            reverbRoomLevelMb = -9000, reverbDecayTimeMs = 400, reverbReflectionsLevelMb = -9000
        )

        // ── IVANNA OMEGA — preset firma prodigio magistral ─────────────────────
        // El sonido definitivo de IVANNA: autoridad de bajo, mids cristalinos,
        // presencia que corta, aire que respira. Pop/R&B/Soul/Electrónica/Modern.
        val IVANNA_OMEGA = IvannaEffectProfile(
            eqBands = intArrayOf(200, 160, 100, 40, 0, 0, 80, 160, 200, 160),
            bassStrength = 540, virtualizerStrength = 460, loudnessGainMb = 120,
            compThresholdDb = -14f, compRatio = 3.2f,
            reverbRoomLevelMb = -2200, reverbDecayTimeMs = 1200, reverbReflectionsLevelMb = -2800
        )

        // ── Presets musicales avanzados (IvannaMusicalIntentEngine) ───────────

        /** Épico: grandes dinámicas, graves con autoridad, imagen dramática. */
        val EPIC = IvannaEffectProfile(
            eqBands = intArrayOf(260, 220, 140, 60, -20, 20, 100, 200, 240, 200),
            bassStrength = 620, virtualizerStrength = 680, loudnessGainMb = 180,
            compThresholdDb = -13f, compRatio = 3.6f,
            reverbRoomLevelMb = -1400, reverbDecayTimeMs = 2200, reverbReflectionsLevelMb = -1800
        )

        /** Abbey Road: calidez analógica de estudio vintage, años 60. */
        val ABBEY_ROAD = IvannaEffectProfile(
            eqBands = intArrayOf(200, 240, 180, 120, 60, 20, 40, 80, 60, 20),
            bassStrength = 360, virtualizerStrength = 220, loudnessGainMb = 140,
            compThresholdDb = -18f, compRatio = 2.4f,
            reverbRoomLevelMb = -2400, reverbDecayTimeMs = 1600, reverbReflectionsLevelMb = -2200
        )

        /** Vinilo Premium: roll-off natural en altas, calidez armónica. */
        val VINYL_PREMIUM = IvannaEffectProfile(
            eqBands = intArrayOf(240, 200, 160, 120, 80, 40, 0, -40, -100, -180),
            bassStrength = 400, virtualizerStrength = 180, loudnessGainMb = 100,
            compThresholdDb = -20f, compRatio = 2.0f,
            reverbRoomLevelMb = -9000, reverbDecayTimeMs = 700, reverbReflectionsLevelMb = -9000
        )

        /** Concierto Masivo: escena de estadio, impacto físico. */
        val CONCERT_MASSIVE = IvannaEffectProfile(
            eqBands = intArrayOf(300, 260, 180, 80, -20, 0, 60, 140, 180, 160),
            bassStrength = 700, virtualizerStrength = 900, loudnessGainMb = 240,
            compThresholdDb = -10f, compRatio = 4.5f,
            reverbRoomLevelMb = -1000, reverbDecayTimeMs = 2800, reverbReflectionsLevelMb = -1400
        )

        /** Cinematográfico: voces potentes, graves para impacto de sala. */
        val CINEMATIC = IvannaEffectProfile(
            eqBands = intArrayOf(280, 220, 140, 40, 0, 40, 100, 160, 180, 140),
            bassStrength = 500, virtualizerStrength = 760, loudnessGainMb = 200,
            compThresholdDb = -14f, compRatio = 3.8f,
            reverbRoomLevelMb = -1200, reverbDecayTimeMs = 2400, reverbReflectionsLevelMb = -1600
        )

        /** Analógico: calor de válvulas, armónicos pares, sin frialdad digital. */
        val ANALOG_WARM = IvannaEffectProfile(
            eqBands = intArrayOf(180, 200, 160, 100, 60, 20, 0, -20, -60, -120),
            bassStrength = 380, virtualizerStrength = 160, loudnessGainMb = 120,
            compThresholdDb = -22f, compRatio = 1.8f,
            reverbRoomLevelMb = -9000, reverbDecayTimeMs = 600, reverbReflectionsLevelMb = -9000
        )

        /** Estudio Profesional: referencia casi plana para ingenieros. */
        val STUDIO_PRO = IvannaEffectProfile(
            eqBands = intArrayOf(20, 10, 0, 0, 0, 0, 20, 30, 20, 10),
            bassStrength = 60, virtualizerStrength = 80, loudnessGainMb = 0,
            compThresholdDb = -24f, compRatio = 1.4f,
            reverbRoomLevelMb = -9000, reverbDecayTimeMs = 300, reverbReflectionsLevelMb = -9000
        )

        /** Microdetalle: transitorios preservados, separación máxima. */
        val MICRO_DETAIL = IvannaEffectProfile(
            eqBands = intArrayOf(0, 0, 20, 40, 20, 40, 100, 180, 220, 200),
            bassStrength = 100, virtualizerStrength = 400, loudnessGainMb = 60,
            compThresholdDb = -28f, compRatio = 1.2f,
            reverbRoomLevelMb = -4200, reverbDecayTimeMs = 500, reverbReflectionsLevelMb = -4800
        )

        /**
         * IVANNA X SURROUND — realce de la mezcla estéreo ya renderizada.
         *
         * Pensado para DAC USB-C → AUX → procesador externo con Surround activado.
         * Aporta cuerpo, presencia y expansión estéreo moderada ANTES del Genezy;
         * la reverberación añadida se mantiene apagada para no emborronar transitorios
         * ni apilar una sala artificial encima del procesador externo. DynamicsProcessing
         * mantiene el limitador de seguridad cuando Android lo soporta.
         *
         * Es procesamiento de la señal estéreo disponible: no decodifica los objetos
         * ni recupera canales/metadatos Atmos que ya no estén presentes en esa señal.
         */
        val ATMOS_SURROUND_COMPANION = IvannaEffectProfile(
            eqBands = intArrayOf(120, 100, 60, 20, -10, 20, 80, 130, 110, 70),
            bassStrength = 460,
            virtualizerStrength = 420,
            loudnessGainMb = 40,
            compThresholdDb = -18f,
            compRatio = 2.2f,
            reverbRoomLevelMb = -9000,
            reverbDecayTimeMs = 600,
            reverbReflectionsLevelMb = -9000
        )

        // mapa nombre → perfil para la UI (LazyRow de FilterChip + comandos de voz)
        val byName: Map<String, IvannaEffectProfile> = linkedMapOf(
            "Flat"              to FLAT,
            "Warm"              to WARM,
            "Rock 70s"          to ROCK_70S,
            "Spatial"           to SPATIAL,
            "Punch"             to PUNCH,
            "IVANNA OMEGA"      to IVANNA_OMEGA,
            // Presets musicales avanzados
            "ÉPICO"             to EPIC,
            "ABBEY ROAD"        to ABBEY_ROAD,
            "VINILO PREMIUM"    to VINYL_PREMIUM,
            "CONCIERTO MASIVO"  to CONCERT_MASSIVE,
            "CINEMATOGRÁFICO"   to CINEMATIC,
            "ANALÓGICO"         to ANALOG_WARM,
            "ESTUDIO PRO"       to STUDIO_PRO,
            "MICRODETALLE"      to MICRO_DETAIL,
            "ATMOS / GENEZY"     to ATMOS_SURROUND_COMPANION
        )
    }
}

/**
 * Backoff para reintentar la creación del efecto Omega en una sesión que
 * quedó sin él (Ruta B). Puro y determinista para poder probarlo en host.
 *
 * La creación del efecto falla cuando el módulo/HAL aún no está listo
 * (p. ej. sesión abierta antes de que el HAL lazy arrancara, o módulo
 * instalado después de abrir la app). Sin reintento, esa sesión quedaba en
 * efectos stock para siempre — el bug de la sesión 409 de YouTube Music
 * (DIAGNOSTICO_RUTA_B_2026-11-07). El backoff es exponencial con techo:
 * reintenta agresivo al principio (el HAL suele tardar segundos) y luego
 * cada 30 s de forma indefinida mientras la sesión siga viva, por si el
 * módulo/HAL se vuelve disponible más tarde. Nunca se rinde.
 */
internal object OmegaAttachBackoff {
    /** Delays en ms por número de intento fallido consecutivo (índice = intento). */
    private val DELAYS_MS = longArrayOf(2_000L, 5_000L, 10_000L, 20_000L, 30_000L)
    fun delayMs(attempt: Int): Long =
        DELAYS_MS[attempt.coerceIn(0, DELAYS_MS.lastIndex)]
}

/**
 * Desenrolla la cadena de causas de una excepción hasta la causa raíz y
 * devuelve un mensaje legible. El constructor AudioEffect por reflection
 * envuelve el error real en InvocationTargetException con mensaje null, así
 * que loguear solo `it.message` ocultaba la causa (el diagnóstico del 07
 * solo veía "null"). Puro para poder probarlo en host.
 */
internal fun omegaRootCauseMessage(t: Throwable): String {
    var cur: Throwable? = t
    var depth = 0
    while (cur?.cause != null && cur.cause !== cur && depth < 10) {
        cur = cur.cause
        depth++
    }
    val root = cur ?: t
    val name = root.javaClass.simpleName
    val msg = root.message?.takeIf { it.isNotBlank() } ?: "(sin mensaje)"
    return if (root === t) "$name: $msg" else "${t.javaClass.simpleName} -> $name: $msg"
}

/**
 * Clasificación del fallo al crear el efecto Omega (Ruta B), a partir del
 * código de error que el constructor AudioEffect propaga en el mensaje
 * ("Cannot initialize effect engine for type: ... Error: -N").
 *
 * v2.5.374 — MANEJO DEL -38 (INVALID_OPERATION / ENOSYS): AudioFlinger
 * devuelve -38 cuando EffectChain::addEffect_ll rechaza la inserción
 * (getInsertIndex = -1, típicamente por un efecto INSERT_EXCLUSIVE ya en
 * la cadena, p. ej. Dolby DAP o music_helper). PERO el JNI de AudioEffect
 * no siempre propaga ese status: en el Moto G85 la app ve "Error: -3"
 * (código genérico de initCheck) mientras AudioFlinger registra el -38
 * real en logcat ("AudioFlinger could not create effect ... status: -38").
 * Por eso -3 se clasifica como GENERIC_INIT_3 con un aviso explícito de
 * que la causa real está en el logcat de AudioFlinger, y -38 se clasifica
 * aparte cuando el framework sí lo propaga. El reintento con backoff
 * (OmegaAttachBackoff + watchdog) ya existe; la clasificación solo hace
 * el fallo visible y accionable en el log en vez de un "-3" opaco.
 * Pura para poder probarla en host.
 */
enum class OmegaFailureKind {
    /** -38 INVALID_OPERATION/ENOSYS: inserción rechazada (conflicto exclusivo). */
    INVALID_OPERATION_38,
    /** -22 BAD_VALUE: duplicado o descriptor no encontrado por AudioFlinger. */
    BAD_VALUE_22,
    /** -2 ENOENT: la librería/descriptor no está registrado en el HAL. */
    NOT_FOUND_2,
    /** -3 genérico de initCheck: la causa real está en el logcat de AudioFlinger. */
    GENERIC_INIT_3,
    /** Sin código reconocible en el mensaje. */
    UNKNOWN
}

internal fun classifyOmegaFailure(t: Throwable): OmegaFailureKind {
    val msg = omegaRootCauseMessage(t)
    val code = Regex("Error:\\s*(-?\\d+)").find(msg)
        ?.groupValues?.getOrNull(1)?.toIntOrNull()
    return when (code) {
        -38 -> OmegaFailureKind.INVALID_OPERATION_38
        -22 -> OmegaFailureKind.BAD_VALUE_22
        -2 -> OmegaFailureKind.NOT_FOUND_2
        -3 -> OmegaFailureKind.GENERIC_INIT_3
        else -> OmegaFailureKind.UNKNOWN
    }
}

/** Mensaje accionable por clase de fallo, para el log de createOmegaEffect. */
internal fun omegaFailureHint(kind: OmegaFailureKind): String = when (kind) {
    OmegaFailureKind.INVALID_OPERATION_38 ->
        "INVALID_OPERATION (-38): AudioFlinger rechazó la inserción — hay un efecto INSERT_EXCLUSIVE en la cadena o el efecto ya existe. Verificar con dumpsys media.audio_flinger y logcat 'AudioFlinger could not create'."
    OmegaFailureKind.BAD_VALUE_22 ->
        "BAD_VALUE (-22): AudioFlinger no encontró el efecto o lo rechazó como duplicado — revisar que no haya <apply> global de omega en el XML y que el UUID esté registrado."
    OmegaFailureKind.NOT_FOUND_2 ->
        "NOT_FOUND (-2): el HAL no conoce el UUID — la librería no cargó (revisar vendor_file y que el módulo esté activo)."
    OmegaFailureKind.GENERIC_INIT_3 ->
        "Error -3 genérico de initCheck: la causa real está en el logcat de AudioFlinger ('AudioFlinger could not create effect ... status: -N'); en este dispositivo lo habitual es -38 (conflicto exclusivo)."
    OmegaFailureKind.UNKNOWN ->
        "Causa sin código reconocible; ver logcat de AudioFlinger."
}

// ── v2.5.375 — Descubrimiento de sesiones por reflexión (Ruta B) ─────────────
// CAUSA RAÍZ (verificada en fuente AOSP, no en teoría):
// - AudioPlaybackConfiguration.getSessionId() es @SystemApi/@hide. El método
//   NO se llama getAudioSessionId() (no existe: por eso el código de la 374
//   con cfg.audioSessionId no compilaba en el SDK público).
// - PlaybackActivityMonitor.getActivePlaybackConfigurations(isPrivileged)
//   devuelve las configs REALES solo si el llamante tiene
//   MODIFY_AUDIO_ROUTING; sin ese permiso aplica anonymizedCopy(), que pone
//   sessionId = AudioSystem.AUDIO_SESSION_ALLOCATE (-1), clientUid = -1 y
//   el player proxy en null. Una app normal NUNCA ve el sessionId real por
//   este camino: el escáner de la 374 solo podía ser diagnóstico.
// - El broadcast ACTION_OPEN_AUDIO_EFFECT_CONTROL_SESSION tampoco llega en
//   este ROM (receiver dinámico RECEIVER_EXPORTED + manifest exported=true
//   verificados en código; ni 'Nueva sesion' ni el log de registro aparecen
//   en logcat con TIDAL/YouTube Music). Por eso la Ruta B necesita una vía
//   que NO dependa del broadcast: el sondeo por reflexión (best-effort, con
//   el nombre correcto) + el descubrimiento por daemon root (sesión real).
//   v2.5.380: el attach global a la mezcla de salida (sesión 0) como
//   fallback se ELIMINÓ — nunca procesaba frames y su creación callaba a YTM.
// - La reflexión es runtime-only (sin APIs @hide en tiempo de compilación)
//   y fail-closed: si la hidden-API blacklist bloquea getSessionId(), se
//   registra y el sondeo no abre nada (la vía es el descubrimiento por
//   daemon). Si el ROM no anonimiza o la app llega a
//   ser privilegiada (MODIFY_AUDIO_ROUTING), el sondeo devuelve IDs reales.
/** Solo sessionId > 0 es utilizable: -1 es la copia anonimizada y 0 es AUDIO_SESSION_NONE. */
internal fun isUsableSessionId(sessionId: Int): Boolean = sessionId > 0

/**
 * Decisión pura: ¿hay que (re)acoplar omega a la sesión descubierta por el daemon root?
 *
 * v2.5.379 — Ruta B: la sesión 0 es un callejón sin salida (el efecto se crea
 * pero nunca recibe frames) y el sondeo por reflexión no ve sessionIds reales.
 * El daemon (root) descubre el sessionId real por dumpsys y lo publica en el
 * snapshot (ABI v11) + GET_STATUS. La app acopla omega a ESA sesión.
 *
 *   - discoveredId <= 0: no (sin descubrimiento; fail-closed, sigue sesión 0).
 *   - ya acoplado a discoveredId con omega vivo: no (nada que hacer).
 *   - en cualquier otro caso con discoveredId válido: sí (primera vez o la
 *     sesión descubierta cambió — los IDs son dinámicos: YTM era 297 y luego
 *     14177 — así que hay que re-acoplar al cambiar).
 */
internal fun shouldAttachDiscoveredSession(
    discoveredId: Int,
    attachedDiscoveredId: Int,
    omegaAttachedToDiscovered: Boolean,
    detachedOrphanSessionId: Int = 0
): Boolean {
    if (!isUsableSessionId(discoveredId)) return false
    if (attachedDiscoveredId == discoveredId && omegaAttachedToDiscovered) return false
    // 0038-addendum: sesión desenganchada por huérfano tras agotar reintentos:
    // no re-acoplar (el efecto ocuparía la cadena sin procesar y retendría la
    // sesión). Una sesión DISTINTA sí puede acoplarse.
    if (detachedOrphanSessionId != 0 && discoveredId == detachedOrphanSessionId) return false
    return true
}

/**
 * v2.5.531 (§4.2) — Sesión de audio PROPIA de la app (la del
 * reproductor puente). La app la publica al daemon (SET_OWN_SESSION,
 * la envía IvannaBridgePlayer al crear su AudioTrack) y el efecto la
 * trata como solo-telemetría (mide y publica niveles + beacon, sin
 * DSP). Defensa en profundidad del lado app: ningún camino de attach
 * (descubierto, escáner, broadcast) acopla omega a esta sesión, aunque
 * el paquete llegue como null (el daemon ya excluye la propia, pero el
 * manager no debe depender de eso). 0 = sin sesión propia publicada.
 */
object OwnAudioSession {
    @Volatile var sessionId: Int = 0
        private set

    fun publish(id: Int) {
        sessionId = if (id > 0) id else 0
    }

    fun clear() {
        sessionId = 0
    }

    /** true si [id] es la sesión propia (y hay una publicada). */
    fun isOwn(id: Int): Boolean = id > 0 && sessionId != 0 && id == sessionId
}

/**
 * FASE A (2026-11-18) — ¿es la sesión del reproductor propio? El manager
 * global es EXCLUSIVO para apps de terceros (IvannaBridgePlayer: la sesión
 * propia YA pasó por la cadena nativa completa; AudioSessionReceiver ya la
 * excluye del broadcast). El escaneo por reflexión NO la excluía: AOSP
 * devuelve las configs PROPIAS sin anonimizar (anonymizedCopy solo aplica
 * a otros UIDs), así que el escaneo veía la sesión de MÚSICA con ID real y
 * openSession le enganchaba omega (+stock) = doble procesado (Ruta A
 * nativa + Ruta B in-place sobre el mismo audio) y activeSessionCount /
 * inPlaceSessionActive contaminados. null = origen desconocido (sesión
 * descubierta por el daemon, que ya excluye la propia en
 * selectMusicSessionId): NO se excluye (fail-open documentado en el
 * receiver: el sessionId es la pieza crítica).
 */
internal fun isExcludedOwnSession(sourcePackage: String?, ownPackage: String): Boolean =
    sourcePackage != null && sourcePackage == ownPackage

/** Extrae los sessionIds utilizables de pares (sessionId, clientUid) reflejados. */
internal fun usableSessionIds(pairs: List<Pair<Int, Int>>): List<Int> =
    pairs.map { it.first }.filter { isUsableSessionId(it) }.distinct()

// ── FASE A (2026-11-18) — cambio de app en foreground ───────────────────────
// El daemon (root) publica en GET_STATUS el package de la sesión descubierta
// y el de la app en foreground (/proc oom_score_adj == 0). La lista de
// indicios es la MISMA que packageLooksLikeMusic() del daemon
// (session_discovery.hpp): si divergen, la de Kotlin manda en la app y la
// de C++ en el daemon, pero ambas deciden lo mismo para las apps de música
// conocidas (tidal/qobuz/spotify/youtube music/...).
internal val MUSIC_PACKAGE_HINTS: List<String> = listOf(
    "music", "spotify", "tidal", "deezer", "soundcloud", "pandora",
    "applemusic", "amazon.music", "youtube", "sound", "audio", "radio",
    "tunein", "iheart", "plex", "vlc", "audible", "podcast", "player",
    "jiosaavn", "gaana", "wynk", "hungama", "napster", "qobuz"
)

/** ¿Huele a app de música? (substrings en minúsculas sobre el package). */
internal fun packageLooksLikeMusic(pkg: String): Boolean {
    val lower = pkg.lowercase()
    return MUSIC_PACKAGE_HINTS.any { lower.contains(it) }
}

/**
 * Decisión pura: ¿expira la guarda de huérfano (0038-addendum) por cambiar
 * la app en foreground? La guarda suprime el re-acople a la sesión que el
 * doctor desenganchó por huérfana; esa supresión era de la app VIEJA. Si el
 * usuario cambió a OTRA app de música, la supresión ya no aplica: la sesión
 * nueva (otro ID) debe poder acoplarse en cuanto el daemon la publique.
 * Solo un cambio a otra app de MÚSICA expira la guarda: cambiar a Chrome
 * mientras Qobuz sigue sonando en segundo plano NO la expira (la sesión de
 * Qobuz sigue siendo la que suena). "" = foreground desconocido (daemon
 * viejo o /proc ilegible): fail-closed, no expira.
 */
internal fun shouldExpireOrphanGuard(
    foregroundPackage: String,
    lastForegroundPackage: String
): Boolean =
    foregroundPackage.isNotEmpty() &&
        lastForegroundPackage.isNotEmpty() &&
        foregroundPackage != lastForegroundPackage &&
        packageLooksLikeMusic(foregroundPackage)

/**
 * Decisión pura: ¿es RANCIA la sesión descubierta? El daemon sigue
 * publicando la sesión de la app de fondo (p. ej. Qobuz 585 en pausa)
 * mientras la app en foreground (p. ej. Tidal) aún no tiene su sesión en
 * "Global session refs". Acoplarse a la rancia re-ocuparía la cadena sin
 * procesar (justo lo que la guarda impide) y cortaría el audio al cambiar
 * de app. Mientras los packages difieran, se espera: en cuanto el daemon
 * publique la sesión de la app en foreground, los packages coinciden y el
 * attach procede. Solo aplica si el foreground ES música: con Chrome en
 * foreground y Tidal sonando en segundo plano, la descubierta (Tidal) NO
 * es rancia. "" en cualquiera de los dos = desconocido: no se bloquea.
 */
internal fun isStaleDiscoveredSession(
    foregroundPackage: String,
    discoveredPackage: String
): Boolean =
    foregroundPackage.isNotEmpty() &&
        discoveredPackage.isNotEmpty() &&
        foregroundPackage != discoveredPackage &&
        packageLooksLikeMusic(foregroundPackage)

/**
 * Estado del bucle de retroalimentación por beacon (Ruta B, v2.5.386).
 * `lastFrames` = frames del beacon en el ciclo anterior (-1 = sin línea base
 * aún); `unchangedCycles` = ciclos consecutivos del watchdog (3 s c/u) con
 * el contador congelado mientras la sesión sigue sonando.
 */
internal data class OrphanBeaconState(val lastFrames: Long, val unchangedCycles: Int)

/** Resultado de la decisión de huérfano: recrear o no, y el estado siguiente. */
internal data class OrphanDecision(val recreate: Boolean, val nextState: OrphanBeaconState)

/**
 * Decisión pura: ¿el efecto acoplado a la sesión descubierta está HUÉRFANO?
 *
 * v2.5.386 — Ruta B: el efecto omega SÍ se crea y habilita, pero puede quedar
 * en "Orphan Effect Chains" (existe sin conectarse a ningún hilo de salida):
 * el objeto existe (`omegaAlive` = true) pero procesa 0 frames. El watchdog
 * anterior NUNCA consultaba el beacon, así que el huérfano quedaba para
 * siempre y Ruta B no sonaba. Esta función decide, solo con el beacon, si hay
 * que destruir el efecto y recrearlo en la misma sesión real.
 *
 *   - sin sesión acoplada, o la descubierta ya no es la acoplada: no; resetea.
 *   - la sesión NO está sonando (pausa): no; los frames congelados son lo
 *     esperado. Resetea (la pausa no es orfandad).
 *   - beacon no disponible (frames < 0): no; conserva el estado (fail-closed:
 *     sin lectura no se destruye nada).
 *   - sin línea base aún: no; la toma.
 *   - frames crecen (o el contador se reinició): no; procesando.
 *   - frames congelados: acumula ciclos; recrea al llegar a
 *     `unchangedCyclesToRecreate` (3 ciclos × 3 s = 9 s congelado sonando).
 */
internal fun decideOrphanRecreation(
    attachedSessionId: Int,
    discoveredSessionId: Int,
    sessionActivelyPlaying: Boolean,
    beaconFrames: Long,
    state: OrphanBeaconState,
    unchangedCyclesToRecreate: Int = 3
): OrphanDecision {
    val reset = OrphanBeaconState(-1, 0)
    if (!isUsableSessionId(attachedSessionId)) return OrphanDecision(false, reset)
    if (discoveredSessionId != attachedSessionId) return OrphanDecision(false, reset)
    if (!sessionActivelyPlaying) return OrphanDecision(false, reset)
    if (beaconFrames < 0) return OrphanDecision(false, state)
    if (state.lastFrames < 0) return OrphanDecision(false, OrphanBeaconState(beaconFrames, 0))
    if (beaconFrames > state.lastFrames) return OrphanDecision(false, OrphanBeaconState(beaconFrames, 0))
    if (beaconFrames < state.lastFrames) return OrphanDecision(false, OrphanBeaconState(beaconFrames, 0))
    val unchanged = state.unchangedCycles + 1
    return OrphanDecision(
        recreate = unchanged >= unchangedCyclesToRecreate,
        nextState = OrphanBeaconState(beaconFrames, unchanged)
    )
}

/**
 * Estado del heartbeat NO_EFFECT por timestamp (v2.5.525, ítem 1 —
 * diseño auditoría Gemini 523 §3a): `lastFrames` = último contador del
 * beacon visto (-1 = sin línea base); `lastAdvanceMs` = reloj
 * (currentTimeMillis) en que el contador avanzó por última vez (-1 =
 * sin línea base); `sessionId` = sesión a la que pertenece la línea
 * base (si cambia la sesión, la línea base se retoma: un efecto recién
 * creado merece su propio margen antes de declararlo huérfano).
 */
internal data class NoEffectHeartbeat(val lastFrames: Long, val lastAdvanceMs: Long, val sessionId: Int)

/** Resultado de la decisión NO_EFFECT por timestamp. */
internal data class NoEffectDecision(val recreate: Boolean, val nextState: NoEffectHeartbeat)

/**
 * Decisión pura: ¿el efecto está en NO_EFFECT (congelado >2 s con música)?
 *
 * Fast path por TIMESTAMP frente al conteo por ciclos de
 * [decideOrphanRecreation] (3 ciclos × 3 s = 9 s): con el ciclo del
 * watchdog a 3 s, la condición "congelado >2 s" se detecta en 3–6 s
 * efectivos (la granularidad es el ciclo; la CONDICIÓN es 2 s).
 *
 *   - sin música (pausa): no; resetea la línea base (en pausa los
 *     frames congelados son lo esperado).
 *   - beacon no disponible (frames < 0): no; conserva el estado
 *     (fail-closed: sin lectura no se destruye nada).
 *   - sin línea base aún, o cambió la sesión: no; la toma.
 *   - frames avanzan (o el contador se reinició): no; procesando.
 *   - frames congelados: recrea solo si llevan congelados más de
 *     `frozenThresholdMs` (default 2000 ms, diseño §3a).
 */
internal fun decideNoEffectRecreation(
    attachedSessionId: Int,
    sessionActivelyPlaying: Boolean,
    beaconFrames: Long,
    state: NoEffectHeartbeat,
    nowMs: Long,
    frozenThresholdMs: Long = 2000L
): NoEffectDecision {
    val reset = NoEffectHeartbeat(-1, -1, 0)
    if (!sessionActivelyPlaying) return NoEffectDecision(false, reset)
    if (beaconFrames < 0) return NoEffectDecision(false, state)
    if (state.lastFrames < 0 || state.lastAdvanceMs < 0 || state.sessionId != attachedSessionId) {
        return NoEffectDecision(false, NoEffectHeartbeat(beaconFrames, nowMs, attachedSessionId))
    }
    if (beaconFrames != state.lastFrames) {
        return NoEffectDecision(false, NoEffectHeartbeat(beaconFrames, nowMs, attachedSessionId))
    }
    val frozenMs = nowMs - state.lastAdvanceMs
    if (frozenMs <= frozenThresholdMs) return NoEffectDecision(false, state)
    return NoEffectDecision(true, state)
}

/**
 * 518-QOBUZ — Decisión pura: ¿qué sesión suprime la guarda de huérfano tras
 * un desalojo por beacon congelado? Devuelve la sesión desalojada (usable)
 * o 0 (sin supresión).
 *
 * CAUSA RAÍZ DEL BUCLE (verificado en código, 2026-12-03): el beacon es
 * GLOBAL (un solo archivo mmap, frames compartidos por todas las instancias
 * de omega), así que el silencio del beacon NO identifica por sí solo a la
 * sesión muerta — y el desalojo por huérfano (checkAttachedEffectOrphan)
 * usaba closeSession(), cuya gracia anti-flapping de 2 s era CANCELADA en
 * el MISMO ciclo por el doctor: diagnosticaba NOT_ATTACHED (acoplado=0,
 * descubierta=D) → RETRY_ATTACH → tryAttachDiscoveredSession →
 * openSession(D), que cancela el cierre pendiente y sale temprano porque la
 * sesión sigue en activeSessions con el MISMO omega muerto. El desalojo
 * nunca liberaba nada y la verificación pendiente del doctor (5 ciclos) se
 * reseteaba cada ~9 s al re-armarse RETRY_ATTACH, así que el camino que
 * debía suprimir el re-acople (repairFailed → detachedOrphanSessionId) era
 * INALCANZABLE. Resultado: el efecto quedaba pegado para siempre a la
 * sesión muerta (p. ej. YT Music 225) mientras Qobuz sonaba en otra sesión
 * sin DSP, en un bucle desalojar-cancelar-reacoplar de 9 s que nunca
 * soltaba el objeto ni el presupuesto del APM.
 *
 * REGLA (518-QOBUZ): desalojar por huérfano ARMA la guarda con la sesión
 * desalojada (detachedOrphanSessionId): shouldAttachDiscoveredSession ya
 * la respeta (false para ese ID), así que ni el doctor en el mismo ciclo
 * ni el watchdog en los siguientes pueden re-acoplarla hasta que la
 * sesión descubierta CAMBIE (rotación de Qobuz: acople inmediato a la
 * viva, sin backoff heredado, F5c) o pasen 60 s (ORPHAN_GUARD_TIMEOUT_MS:
 * un transitorio merece una sonda fresca). La guarda es POR SESIÓN: una
 * sesión viva distinta nunca queda bloqueada por la muerta.
 */
internal fun orphanGuardSessionAfterEviction(evictedSessionId: Int): Int =
    if (isUsableSessionId(evictedSessionId)) evictedSessionId else 0

class IvannaGlobalEffectManager(
    private val context: android.content.Context
) {


    private val TAG = "IvannaNPE.GlobalFX"

    companion object {
        // v2.5.476 — guarda de huérfano: tiempo tras el cual se permite
        // re-acoplar a la misma sesión (si sigue siendo la descubierta).
        const val ORPHAN_GUARD_TIMEOUT_MS: Long = 60_000L
        // v2.5.531 — Handover de sesión (tronido Qobuz↔YouTube Music):
        // pausa entre soltar la sesión vieja y acoplar la nueva para que
        // AudioFlinger desmonte la cadena vieja (nunca dos instancias
        // procesando a la vez). 80 ms: un fundido corto, no un corte.
        const val HANDOVER_SETTLE_MS: Long = 80L
        // Gain staging (ver EffectTuningPolicy): BassBoost stock empuja picos de bombo sobre
        // 0 dBFS; Virtualizer stock fuerte da voces huecas/robotizadas.
        private const val BASS_STRENGTH_CAP: Short = 300
        private const val VIRT_STRENGTH_CAP: Short = 220
        private const val LOUDNESS_CAP_WITH_LIMITER_MB = 150

        // AUDIT FIX (no-root omite el motor Omega): UUID real del efecto
        // compilado en omega_effect.cpp (effect_uuid_t layout AOSP:
        // timeLow=0x4956414e "IVAN", timeMid=0x4e41 "NA",
        // timeHiAndVersion=0x4f4d "OM", clockSeq=0x4547 "EG",
        // node={41,53,55,50,52,45} "ASUPRE"). NO usar el UUID citado en
        // auditorías externas (8d7d5e0a-...) — no coincide con el binario.
        private val OMEGA_EFFECT_UUID: UUID =
            UUID.fromString("4956414e-4e41-4f4d-4547-415355505245")

        // EFFECT_TYPE_NULL no existe en la API pública del SDK (es constante
        // interna de AOSP); el patrón para efectos custom es pasar el UUID
        // de tipo nulo explícito como primer argumento del constructor.
        private val EFFECT_TYPE_NULL_UUID: UUID =
            UUID.fromString("00000000-0000-0000-0000-000000000000")
    }

    private fun writeToLogFile(message: String) {
        try {
            val logFile = File(context.filesDir, "ivanna_audio_debug.txt")
            val timestamp =
                SimpleDateFormat(
                    "yyyy-MM-dd HH:mm:ss.SSS",
                    Locale.US
                ).format(Date())

            logFile.appendText("[$timestamp] $message\n")

        } catch (_: Exception) {
        }
    }

    fun clearDebugLog() {
        try {
            val logFile = File(context.filesDir, "ivanna_audio_debug.txt")
            if (logFile.exists()) {
                logFile.delete()
            }
            writeToLogFile("=== IVANNA DEBUG START ===")

        } catch (_: Exception) {
        }
    }

    fun getDebugLogPath(): String {
        return File(
            context.filesDir,
            "ivanna_audio_debug.txt"
        ).absolutePath
    }


    // Mapa sessionId → lista de efectos activos en esa sesión
    private val activeSessions = ConcurrentHashMap<Int, SessionEffects>()

    // FIX 2.5.474 — Gracia de cierre anti-flapping: Qobuz (y otros players)
    // emiten CLOSE + OPEN de la misma sesión en <1 s (verificado en logcat:
    // sesión 225: 4 CLOSE y 5 OPEN en 0.3 s). Antes, closeSession() liberaba
    // el efecto de inmediato y openSession() lo recreaba: el attach/detach
    // constante es el tronido y el salto del reproductor. Ahora el cierre
    // espera CLOSE_GRACE_MS y solo libera si la sesión no reabrió; si
    // reabre, se cancela el cierre pendiente y la sesión sigue viva.
    private val CLOSE_GRACE_MS = 2_000L
    private val pendingClose = ConcurrentHashMap<Int, java.util.concurrent.ScheduledFuture<*>>()

    // ── Reintento de attach Omega (Ruta B) ────────────────────────────────────
    // Sesiones vivas sin efecto omega: intentos fallidos consecutivos y
    // momento del último intento (ms). El watchdog reintenta crear el efecto
    // con backoff (OmegaAttachBackoff) mientras la sesión siga viva.
    // Sin esto, una sesión abierta antes de que el módulo/HAL estuviera listo
    // quedaba en efectos stock para siempre (bug sesión 409, 2026-11-07).
    private val omegaRetryAttempts = ConcurrentHashMap<Int, Int>()
    private val omegaLastAttemptMs = ConcurrentHashMap<Int, Long>()

    // v2.5.379 — Sesión real descubierta por el daemon root (dumpsys).
    // discoveredAttachedSessionId = sesión a la que acoplamos omega por
    // descubrimiento (0 = ninguna); lastDiscoveredGen = gen que actuamos.
    // Los sessionIds son dinámicos (YTM era 297 y luego 14177): al cambiar
    // la sesión descubierta hay que liberar la anterior y re-acoplar.
    @Volatile private var discoveredAttachedSessionId: Int = 0
    // F4b (v2.5.512, Lote 6) — Puerta de attach de Ruta B, gobernada por
    // el selector (RouteSelector, autoridad única de la selección).
    // false = NINGÚN camino puede acoplar omega: ni broadcast
    // (AudioSessionReceiver → openSession), ni escáner, ni
    // descubrimiento por daemon, ni reintento, ni doctor, ni
    // recuperación de sesiones muertas. Es el choke point de Ruta B:
    // todos esos caminos pasan por openSession / tryAttachOmega /
    // tryAttachDiscoveredSession, y los tres consultan esta puerta.
    // Default true = comportamiento actual (AUTO). El selector la
    // cierra ANTES del detach (para que el watchdog no re-acople
    // mientras se desmonta) y la reabre solo al armar Ruta B o AUTO.
    @Volatile private var routeBAttachEnabled: Boolean = true

    /** Lee la puerta de attach (el selector es su único escritor). */
    fun isRouteBAttachEnabled(): Boolean = routeBAttachEnabled

    fun setRouteBAttachEnabled(enabled: Boolean) {
        if (routeBAttachEnabled == enabled) return
        routeBAttachEnabled = enabled
        Log.i(TAG, "Puerta de attach Ruta B ${if (enabled) "ABIERTA" else "CERRADA"} (selector)")
    }

    /** Instancias omega acopladas (sesiones + global). 0 = Ruta B suelta. */
    val omegaAttachedCount: Int
        get() = omegaSessionCount + if (globalOmega != null) 1 else 0
    // v2.5.461 (0038-addendum, SIN REVISAR POR EL CONSEJO): sesión de la que
    // el doctor desenganchó un efecto huérfano tras agotar los reintentos
    // (BEACON_NEVER_EXISTED con beacon sano = el efecto ocupa la cadena sin
    // procesar y retiene la sesión). El watchdog NO debe re-acoplarla: sin
    // esta supresión, tryAttachDiscoveredSession la re-acoplaría en el
    // siguiente ciclo (≤3 s) y el desenganche no serviría de nada. Se limpia
    // sola cuando la sesión descubierta cambia (una sesión nueva sí puede
    // acoplarse) o cuando la música para (discoveredId=0).
    @Volatile private var detachedOrphanSessionId: Int = 0
    // v2.5.476 — expiración por tiempo de la guarda de huérfano: si la sesión
    // sigue siendo la descubierta/sonando tras 60 s, se permite re-acoplar.
    // Sin esto, una sesión marcada huérfana por un transitorio (beacon) nunca
    // re-engancha mientras la misma app siga sonando (Qobuz) — solo expiraba
    // al cambiar a otra app (Tidal). Si la sesión es huérfana de verdad, el
    // doctor la vuelve a soltar (reintento acotado, no bucle).
    @Volatile private var detachedOrphanSessionAtMs: Long = 0
    // FASE A: último package en foreground visto en GET_STATUS ("" = aún no
    // visto o daemon viejo sin el campo). Sirve para expirar la guarda de
    // huérfano al cambiar de app de música (shouldExpireOrphanGuard).
    @Volatile private var lastForegroundPackage: String = ""
    @Volatile private var lastDiscoveredGen: Long = 0
    // v2.5.386 — BUCLE DE RETROALIMENTACIÓN POR BEACON (huérfano de Ruta B).
    // lastDiscoveredSessionId = última sesión descubierta que publicó el
    // daemon (0 = ninguna; se actualiza en cada GET_STATUS aunque el attach
    // se ignore por shouldAttach=false). activePlayingSessionIds = sesiones
    // con playerState STARTED en el sondeo por reflexión (vacío cuando el ROM
    // anonimiza las configs: entonces se confía en isMusicActive()).
    // orphanBeaconState = línea base del contador de frames del beacon.
    // lastOrphanRecreateMs = última recreación por huérfano (anti-churn:
    // v2.5.525: como mucho 1 recreación cada 20 s — la auditoría §3a pide
    // anti-bucle 3/min y el escalado a DISABLED_BY_HAL_ERROR en la 3ª
    // solo es alcanzable con separación ≤ 20 s; con 30 s el contador de
    // 3-en-60-s nunca llegaba a 3. La guarda de huérfano de 60 s sigue
    // suprimiendo el re-acople a la misma sesión, así el churn real no
    // crece: el intervalo solo acota desalojos en sesiones DISTINTAS).
    @Volatile private var lastDiscoveredSessionId: Int = 0
    @Volatile private var activePlayingSessionIds: Set<Int> = emptySet()
    @Volatile private var orphanBeaconState: OrphanBeaconState = OrphanBeaconState(-1, 0)
    @Volatile private var lastOrphanRecreateMs: Long = 0L
    private val orphanRecreateMinIntervalMs: Long = 20_000L
    // v2.5.525 (ítem 1, NO_EFFECT fast path — auditoría Gemini §3a):
    // noEffectHeartbeat = línea base por timestamp del beacon (2 s);
    // noEffectRecreateTimes = instantes de los desalojos (ventana 60 s,
    // anti-bucle 3/min); noEffectHalError = motor marcado
    // DISABLED_BY_HAL_ERROR (sin más desalojos 60 s, visible para
    // UI/telemetría). El ArrayDeque solo se toca bajo @Synchronized
    // (checkAttachedEffectOrphan) o en el hilo del watchdog.
    @Volatile private var noEffectHeartbeat: NoEffectHeartbeat = NoEffectHeartbeat(-1, -1, 0)
    private val noEffectRecreateTimes = ArrayDeque<Long>()
    @Volatile private var noEffectHalErrorUntilMs: Long = 0L
    /** true mientras el motor está marcado DISABLED_BY_HAL_ERROR (visible para UI/telemetría). */
    @Volatile var noEffectHalError: Boolean = false
        private set
    // v2.5.443 — Doctor de Ruta B (RouteBDoctor): diagnostica la puerta
    // exacta que corta el procesado y decide reparaciones runtime con
    // whitelist. Lo llama el watchdog cada 3 s (runRouteBDoctorCycle).
    private val routeBDoctor = RouteBDoctor()
    // F5 (v2.5.512, Lote 7) — Guarda anti-loop del re-attach (condición 4
    // del consejo, Rol 3): 1 attach por sesión por ciclo, tope global 2
    // attaches por ciclo de 3 s, corte duro por 3 fallos consecutivos por
    // sesión con circuito abierto 60 s (ver RouteBReattachGuard.kt).
    // Un solo coordinador (este manager) la posee; cada intento real de
    // creación de efecto pasa por ella ANTES de tocar el binder.
    private val reattachGuard = RouteBAttachGuard()
    // v2.5.380 — throttle 1/30 s para los logs de diagnóstico de acople
    // (tryAttachDiscoveredSession corre cada 3 s desde el watchdog; sin
    // throttle el logcat se llenaría de la misma línea).
    private val attachLogLastMs = mutableMapOf<String, Long>()
    private fun logAttachThrottled(key: String, log: () -> Unit) {
        val now = System.currentTimeMillis()
        val last = attachLogLastMs[key] ?: 0L
        if (now - last < 30_000L) return
        attachLogLastMs[key] = now
        log()
    }

    // v2.5.374 — Última clase de fallo al crear omega (ver classifyOmegaFailure).
    // Diagnóstico visible sin logcat: la UI/telemetría puede leerlo.
    @Volatile var lastOmegaFailureKind: OmegaFailureKind = OmegaFailureKind.UNKNOWN
        private set

    // v2.5.374 — Escáner de sesiones activas (ver scanActivePlaybackSessions).
    private val audioManager: AudioManager? by lazy {
        runCatching {
            context.getSystemService(android.content.Context.AUDIO_SERVICE) as AudioManager
        }.getOrNull()
    }

    // Perfil activo (se aplica a todas las sesiones nuevas y actualiza las existentes)
    @Volatile var activeProfile: IvannaEffectProfile = validateProfileWithSafmus(
        EffectProfileStore.load(context) ?: IvannaEffectProfile.IVANNA_OMEGA)
        private set
    @Volatile private var tuning = EffectTuningPolicy.State()
        private set

    val isVideoStreamingActive: Boolean
        get() = activeSessions.values.any { it.isVideo }

    private data class SessionEffects(
        val equalizer:         Equalizer?,
        val bassBoost:         BassBoost?,
        val virtualizer:       Virtualizer?,
        val loudness:          LoudnessEnhancer?,
        val dynamics:          DynamicsProcessing?,
        // FIX (RIR sin root): EnvironmentalReverb por sesión — mismo patrón
        // que los demás efectos stock, sin root.
        val reverb:            EnvironmentalReverb? = null,
        // AUDIT FIX: instancia del efecto Omega custom (libomega_effect.so).
        // Solo no-null cuando el módulo Magisk está instalado y AudioFlinger
        // tiene la librería registrada en soundfx; en no-root el constructor
        // lanza y se queda en null (fallback silencioso a los efectos stock).
        // Se referencia con nombre completo porque com.ivanna.omega.audio.effects
        // .AudioEffect (interface propia) ensombrece a android.media.audiofx
        // .AudioEffect en el resolver de Kotlin -> error package-private.
        val omega:             android.media.audiofx.AudioEffect? = null,
        val isVideo:           Boolean = false,
        val sourcePackage:     String? = null
    )


    private fun releaseEffects(
        fx: SessionEffects
    ) {
        // v2.5.531 — Soltar LIMPIO: apagar el efecto ANTES de liberarlo
        // (setEnabled(false) desmonta la cadena en AudioFlinger; un
        // release directo con el efecto habilitado es el que tronaba al
        // cambiar de reproductor). El resto de efectos stock se liberan
        // como antes.
        runCatching { fx.omega?.setEnabled(false) }
        runCatching { fx.equalizer?.release() }
        runCatching { fx.bassBoost?.release() }
        runCatching { fx.virtualizer?.release() }
        runCatching { fx.loudness?.release() }
        runCatching { fx.dynamics?.release() }
        runCatching { fx.reverb?.release() }
        runCatching { fx.omega?.release() }
    }
    
    // ── ISO 226 Calibración ──────────────────────────────────────────────────

    /**
     * Base profile, excluding independently composed ISO and transient controls.
     */
    fun currentProfile(): IvannaEffectProfile = activeProfile

    /**
     * Aplica la curva de compensación ISO 226 al Equalizer de todas las
     * sesiones abiertas, preservando los parámetros de BassBoost/Virtualizer
     * del preset activo.
     *
     * @param gainsDb FloatArray[10] — compensación en dB por banda EQ
     *                Bandas: 31/63/125/250/500/1k/2k/4k/8k/16k Hz
     */
    @Synchronized
    fun applyIso226Compensation(gainsDb: FloatArray) {
        val next = EffectTuningPolicy.iso(gainsDb)
        if (next == tuning.isoMb) return
        tuning = tuning.copy(isoMb = next)
        reapplySessions(spatialOnly = true)
    }

    val activeSessionCount: Int get() = activeSessions.size
    /** Sesiones acopladas al efecto nativo omega: ahi los efectos stock van en bypass (ver openSession). */
    val omegaSessionCount: Int get() = activeSessions.values.count { it.omega != null }
    /** Sesiones donde un perfil (EQ/bajos/virtualizador/loudness/dinamica) SI actua via efectos stock. */
    val stockEffectSessionCount: Int
        get() = activeSessions.values.count {
            it.equalizer != null || it.bassBoost != null || it.virtualizer != null ||
                it.loudness != null || it.dynamics != null
        }

    fun isVideoStreamingPackage(pkg: String?): Boolean {
        if (pkg == null) {
            return CinematicEngineHost.activeModeOrdinal == 1 || activeProfile == IvannaEffectProfile.CINEMATIC
        }
        val p = pkg.lowercase(Locale.ROOT)
        return p.contains("amazon") || p.contains("prime") || p.contains("aiv") ||
               p.contains("avod") || p.contains("firebat") || p.contains("netflix") ||
               p.contains("disney") || p.contains("hbo") || p.contains("wbd") ||
               p.contains("max") || p.contains("youtube") || p.contains("twitch") ||
               p.contains("plex") || p.contains("vlc") || p.contains("videoplayer") ||
               p.contains("kodi") || p.contains("movie") || p.contains("video") ||
               p.contains("cinema") || p.contains("player") || p.contains("film")
    }

    // ── Abre efectos para una nueva sesión de audio ───────────────────────────
    // v2.5.374 — @Synchronized: openSession ahora también la invoca el
    // escáner de sesiones activas (hilo watchdog) además del broadcast
    // (hilo principal). Sin sincronización, dos llamadas concurrentes para
    // el mismo sessionId podían crear dos juegos de efectos y el segundo
    // put() en activeSessions perdía el primero (leak).
    @Synchronized
    fun openSession(
        audioSession: Int,
        sourcePackage: String?,
        // K1 (auditoría 379): bypassGlobalGuard=true permite acoplar una
        // sesión descubierta ANTES de liberar el global, para no dejar a la
        // app sin ningún omega si el acople falla. Solo lo usa
        // tryAttachDiscoveredSession; el resto de llamadores mantienen el
        // guard anti-doble-procesado.
        bypassGlobalGuard: Boolean = false
    ) {

        writeToLogFile(
            "openSession $audioSession source=$sourcePackage"
        )
        if (audioSession <= 0) return
        // v2.5.531 (§4.2) — Sesión propia: NUNCA se le adjunta DSP, ni
        // siquiera si el paquete llegó como null (el daemon ya excluye
        // la propia, pero este choke point no depende de eso: el ID
        // publicado por el puente es la autoridad).
        if (OwnAudioSession.isOwn(audioSession)) {
            Log.d(TAG, "openSession $audioSession omitida: sesión propia del puente (SET_OWN_SESSION, solo-telemetría en el efecto)")
            return
        }
        // F4b — Puerta de attach cerrada (selector en Ruta A): ningún
        // camino abre sesiones globales. Sin esto, el broadcast, el
        // escáner o el descubrimiento re-acoplarían omega en ≤3 s y el
        // detach del selector no serviría de nada.
        if (!routeBAttachEnabled) {
            Log.d(TAG, "openSession $audioSession omitida: puerta de attach Ruta B cerrada por el selector")
            return
        }
        // FIX 2.5.474 — La sesión reabrió dentro de la gracia de cierre:
        // cancela el cierre pendiente; la sesión sigue en activeSessions y
        // el containsKey de abajo sale temprano (sin re-attach, sin corte).
        pendingClose.remove(audioSession)?.cancel(false)
        if (activeSessions.containsKey(audioSession)) return
        // FASE A — sesión propia excluida (choke point): el reproductor
        // propio ya corre su DSP nativo (Ruta A); engancharle omega o
        // efectos stock sería doble procesado. El receiver ya filtra el
        // broadcast; el escaneo por reflexión no lo hacía (las configs
        // propias llegan sin anonimizar). tryAttach pasa null (el daemon
        // ya excluye la propia): no se ve afectado.
        if (isExcludedOwnSession(sourcePackage, context.packageName)) {
            Log.d(TAG, "openSession $audioSession omitida: sesión propia de IVANNA (Ruta A local, sin efectos globales)")
            return
        }
        // v2.5.375: si el omega global (sesión 0) ya procesa la mezcla de
        // salida, NO crear efectos por sesión (doble procesado: la sesión
        // pasaría por omega dos veces, una por sesión y otra en el mix).
        // La sesión queda cubierta por el global; si el global muere, el
        // sondeo la abre por sesión en el siguiente ciclo del watchdog.
        if (globalOmega != null && !bypassGlobalGuard) {
            Log.d(TAG, "openSession $audioSession omitida: omega global (sesión 0) ya activo")
            return
        }

        val isVideo = isVideoStreamingPackage(sourcePackage)
        ContentProfileEngine.noteSource(sourcePackage, isVideo)
        Log.i(TAG, "Abriendo sesión $audioSession (${sourcePackage ?: "desconocido"}, isVideo=$isVideo)")

        // AUDIT FIX (Omega DSP nunca se adjuntaba por sesión): se intenta
        // primero el efecto custom por UUID. Si el módulo Magisk está
        // instalado, cada sesión queda enrutada por el IvannaFusionCore real
        // (DSP por instancia, aislado entre sesiones) y el control llega vía
        // OmegaControlBus/SHM — el efecto no implementa EFFECT_CMD_SET_PARAM
        // por diseño, el canal de parámetros es el bus, no setParameter().
        // En dispositivos sin el módulo el constructor lanza
        // (IllegalArgumentException/RuntimeException) y omega queda en null:
        // comportamiento idéntico al anterior (solo efectos stock).
        val omega = createOmegaEffect(audioSession)

        // FIX CINEMA / AMAZON PRIME VIDEO: Si el motor nativo omega_effect está activo,
        // él procesa todo en C++20 con latencia 0.00 ms. NO montar efectos stock encima
        // (evita doble compresión, desfase y eco). Si estamos en no-root y es una app de
        // video/cine, se desactivan el Virtualizer (elimina desfase de diálogo) y el
        // EnvironmentalReverb (elimina eco slapback de 900 ms).
        val eq: Equalizer?
        val bb: BassBoost?
        val virt: Virtualizer?
        val loud: LoudnessEnhancer?
        val dyn: DynamicsProcessing?
        val rev: EnvironmentalReverb?

        if (omega != null) {
            Log.i(TAG, "Sesión $audioSession acoplada a libomega_effect nativo (efectos stock en bypass)")
            eq = null; bb = null; virt = null; loud = null; dyn = null; rev = null
        } else {
            // FIX (distorsion al subir volumen): Android encadena los efectos de una
            // sesion en ORDEN DE CREACION. DynamicsProcessing se creaba primero, asi
            // que el compresor/limitador corria ANTES de EQ+BassBoost+Virtualizer+
            // Loudness y todo el realce posterior pegaba directo al mixer sin red.
            // Ahora se crea al final: es la ultima etapa y su limiter protege la salida.
            eq   = createEqualizer(audioSession)
            bb   = if (isVideo) null else createBassBoost(audioSession)
            virt = if (isVideo) null else createVirtualizer(audioSession)
            loud = createLoudness(audioSession)
            rev  = if (isVideo) null else createEnvironmentalReverb(audioSession)
            dyn  = createDynamics(audioSession, isVideo)
        }

        activeSessions[audioSession] = SessionEffects(eq, bb, virt, loud, dyn, rev, omega, isVideo, sourcePackage)
        applyProfileToSession(audioSession, activeProfile)
        ensureWatchdog()

        Log.i(TAG, "Sesión $audioSession activa: Omega=${omega != null} EQ=${eq != null} BB=${bb != null} " +
                   "Virt=${virt != null} Loud=${loud != null} Dyn=${dyn != null} Rev=${rev != null} isVideo=$isVideo")
    }

    // ── Recuperación tras muerte de audioserver / HAL ────────────────────────
    // Cuando audioserver (o el HAL de audio) reinicia, TODOS los AudioEffect del proceso quedan
    // como objetos muertos pero activeSessions sigue creyendo que la sesión esta activa, y
    // openSession() sale temprano por containsKey: el audio sigue sin DSP hasta reiniciar la app.
    // Un watchdog sondea cada sesion con setEnabled(true) (devuelve el status real de binder) y,
    // si el efecto murio, lo libera y lo recrea con el mismo origen. Funciona con y sin root
    // (Ruta B si el modulo esta, efectos stock si no).
    private val watchdogStarted = java.util.concurrent.atomic.AtomicBoolean(false)
    // F5a (v2.5.512, Lote 7) — El executor del watchdog ya NO es un lazy
    // val: rearmWatchdog() (MainActivity.onResume) debe poder RECREARLO
    // si murió o quedó terminado (p. ej. tras un freeze de CEM que mató
    // el hilo sin matar el proceso), y ensureWatchdog() debe detectar
    // ese estado en vez de creer que "ya arrancó" para siempre. Un solo
    // executor a la vez: ensureWatchdog() es @Synchronized y nunca
    // programa un segundo ciclo sin haber descartado el anterior.
    @Volatile private var watchdogExecutor: java.util.concurrent.ScheduledExecutorService? = null
    private fun newWatchdogExecutor(): java.util.concurrent.ScheduledExecutorService =
        java.util.concurrent.Executors.newSingleThreadScheduledExecutor { r ->
            Thread(r, "ivanna-fx-watchdog").apply { isDaemon = true }
        }

    @Synchronized
    private fun ensureWatchdog() {
        val current = watchdogExecutor
        if (current != null && !current.isShutdown && !current.isTerminated && watchdogStarted.get()) return
        // Executor muerto o nunca creado: descartarlo y programar uno
        // nuevo (un solo ciclo; el anterior ya no corre).
        runCatching { current?.shutdownNow() }
        val fresh = newWatchdogExecutor()
        watchdogExecutor = fresh
        watchdogStarted.set(true)
        fresh.scheduleWithFixedDelay(
            { runCatching { runWatchdogCycle() }.onFailure { Log.w(TAG, "watchdog: ${it.message}") } },
            3, 3, java.util.concurrent.TimeUnit.SECONDS
        )
    }

    /**
     * F5a — Un pase del ciclo de re-attach (el coordinador ÚNICO de
     * recuperación; antes vivía inline en la lambda de ensureWatchdog).
     * Orden fijo: recuperación de sesiones muertas, reintento de attach,
     * sesión descubierta por daemon, escáner, huérfano por beacon, doctor
     * y vida del global. La guarda anti-loop se abre al empezar el pase
     * (beginCycle) y cada intento de attach la consulta; sin reserva no
     * hay attach. @Synchronized: el pase inmediato de rearmWatchdog()
     * nunca se solapa con el tick periódico (mismo executor de un hilo,
     * pero el re-arme también puede llegar desde otro hilo).
     */
    @Synchronized
    internal fun runWatchdogCycle() {
        runCatching { reattachGuard.beginCycle(System.currentTimeMillis()) }
        runCatching { recoverDeadSessions() }.onFailure { Log.w(TAG, "watchdog: ${it.message}") }
        // Reintento de attach Omega para sesiones vivas sin efecto (Ruta B):
        // una sesión abierta antes de que el módulo/HAL estuviera listo no
        // debe quedarse en efectos stock para siempre (bug sesión 409).
        runCatching { retryOmegaAttachForSessions() }.onFailure { Log.w(TAG, "watchdog omega-retry: ${it.message}") }
        // v2.5.379 — Sesión REAL descubierta por el daemon root:
        // tiene prioridad sobre el sondeo por reflexión (el
        // fallback de sesión 0 se eliminó en v2.5.380: no
        // procesaba en este G85 y callaba a YTM).
        runCatching { tryAttachDiscoveredSession() }.onFailure { Log.w(TAG, "watchdog discovered-session: ${it.message}") }
        // v2.5.374 — Sondeo de sesiones activas: abre las sesiones
        // que el broadcast no avisó (ver scanActivePlaybackSessions).
        runCatching { scanActivePlaybackSessions() }.onFailure { Log.w(TAG, "watchdog scan: ${it.message}") }
        // v2.5.386 — Bucle de retroalimentación por beacon: si el
        // efecto acoplado a la sesión real no procesa frames mientras
        // la música suena (huérfano), se destruye y el próximo ciclo
        // lo re-acopla en la misma sesión. v2.5.525: fast path NO_EFFECT
        // por timestamp (>2 s congelado, detección 3–6 s) + respaldo
        // por ciclos (~9 s, decideOrphanRecreation).
        runCatching { checkAttachedEffectOrphan() }.onFailure { Log.w(TAG, "watchdog orphan: ${it.message}") }
        // v2.5.443 — Doctor de Ruta B: diagnostica la puerta exacta
        // que corta el procesado (log IvannaOmegaEffect + beacon +
        // fusión + GET_STATUS) y aplica reparaciones runtime con
        // whitelist (ver RouteBDoctor). Fail-closed: si no puede
        // diagnosticar o reparar con seguridad, solo reporta.
        runCatching { runRouteBDoctorCycle() }.onFailure { Log.w(TAG, "watchdog doctor: ${it.message}") }
        // v2.5.375 — Vida del omega global (sesión 0): si audioserver
        // murió, el objeto queda muerto y hay que liberarlo para que
        // el sondeo reintente (por sesión o global).
        runCatching { checkGlobalOmegaLiveness() }.onFailure { Log.w(TAG, "watchdog global-liveness: ${it.message}") }
    }

    /** true si el ciclo del watchdog está programado en un executor vivo. */
    fun isWatchdogAlive(): Boolean =
        watchdogStarted.get() &&
            watchdogExecutor?.let { !it.isShutdown && !it.isTerminated } == true

    /**
     * F5a — Re-arma el ciclo de re-attach (gancho de MainActivity
     * .onResume(), junto al re-aseguro del FGS del Organismo de la 511).
     *
     * El ancla del ciclo es el FGS del Organismo (mismo proceso): con
     * el Organismo encendido, Android no congela el proceso y el ciclo
     * de 3 s sigue vivo en segundo plano. El re-arme en onResume cubre
     * el caso en que el proceso volvió a primer plano con el executor
     * muerto o sin arrancar (p. ej. el proceso nació en segundo plano
     * por BOOT_COMPLETED y onCreate no pudo arrancar el FGS): asegura
     * el executor y encola UN pase inmediato, sin esperar al próximo
     * tick de 3 s. El pase corre en el hilo del watchdog, nunca en el
     * hilo principal (GET_STATUS + binder no van en la UI).
     *
     * NO crea un segundo watchdog ni un segundo polling: si el ciclo
     * ya corre, solo encola el pase inmediato (la guarda anti-loop del
     * pase lo acota: 1 attach por sesión, tope global 2).
     */
    fun rearmWatchdog() {
        ensureWatchdog()
        val exec = watchdogExecutor
        if (exec == null || exec.isShutdown || exec.isTerminated) {
            Log.w(TAG, "rearmWatchdog: executor no disponible tras ensureWatchdog — el ciclo no se re-armó")
            return
        }
        exec.execute {
            runCatching { runWatchdogCycle() }.onFailure { Log.w(TAG, "rearmWatchdog: pase inmediato falló: ${it.message}") }
        }
        Log.i(TAG, "Watchdog de Ruta B re-armado (pase inmediato encolado + ciclo 3 s)")
    }

    /**
     * Arranca el escáner periódico de sesiones activas (idempotente).
     * Llamado desde IVANNAApplication.onCreate para que el sondeo corra
     * siempre que el proceso de la app esté vivo, aunque ninguna sesión se
     * haya abierto aún por broadcast (si no, el watchdog nunca arrancaría
     * y el escáner tampoco — el huevo y la gallina del receiver roto).
     */
    fun startSessionScanner() {
        ensureWatchdog()
        Log.i(TAG, "Session scanner arrancado (sondeo de sesiones activas cada 3 s vía watchdog)")
    }

    // ── v2.5.375 — Omega global en la mezcla de salida (sesión 0) ───────────
    // v2.5.380 — FALLBACK ELIMINADO: el omega global se creaba cuando el
    // sondeo solo veía configs anonimizadas, pero NUNCA procesa frames en
    // este G85 (beacon 0) y su creación dejaba a YTM sin audio (el
    // early-return !enabled && isSilent() de omega_process() salía sin
    // copiar input→output). Ya no se crea ningún omega en sesión 0; la vía
    // es el descubrimiento por daemon (tryAttachDiscoveredSession). Esta
    // función y sus campos quedan sin llamadores (solo releaseGlobalOmega
    // sigue usándose para liberar un global preexistente al acoplar).
    private var globalOmega: android.media.audiofx.AudioEffect? = null
    private var globalOmegaLastAttemptMs: Long = 0L
    private val globalOmegaRetryMs = 30_000L
    // La reflexión @hide puede estar bloqueada por la hidden-API blacklist;
    // si lo está, se registra UNA sola vez (no una línea por config cada 3 s).
    private val reflectionBlockLogged = java.util.concurrent.atomic.AtomicBoolean(false)

    /** true si algún omega está acoplado (por sesión o global). */
    private fun hasAnyOmegaAttached(): Boolean =
        globalOmega != null || activeSessions.values.any { it.omega != null }

    /**
     * v2.5.380 — SIN LLAMADORES (fallback eliminado): intentaba acoplar
     * omega a la mezcla de salida (sesión 0). Se conserva por si un global
     * preexistente debe liberarse (releaseGlobalOmega); NO volver a llamarla
     * para crear el global: su creación calla a YTM y nunca procesa frames.
     */
    @Synchronized
    internal fun ensureGlobalOmega(): Boolean {
        if (globalOmega != null) return true
        val now = System.currentTimeMillis()
        if (now - globalOmegaLastAttemptMs < globalOmegaRetryMs) return false
        globalOmegaLastAttemptMs = now
        val omega = createOmegaEffect(0) ?: run {
            Log.w(TAG, "Omega global (sesión 0) no disponible [${lastOmegaFailureKind}] — " +
                "Ruta B sigue sin procesar; próximo reintento en ${globalOmegaRetryMs / 1000} s")
            return false
        }
        globalOmega = omega
        Log.i(TAG, "Ruta B GLOBAL activa: omega acoplado a la mezcla de salida (sesión 0, fallback 375) — " +
            "todas las apps suenan por IVANNA sin descubrir sessionIds")
        AudioBackendSelector.notifyOmegaAttached()
        return true
    }

    /** Libera el omega global (al morir audioserver o al cerrar la app). */
    @Synchronized
    internal fun releaseGlobalOmega() {
        globalOmega?.let { runCatching { it.release() } }
        globalOmega = null
        Log.i(TAG, "Omega global (sesión 0) liberado")
    }

    /** Sondea la vida del omega global; si audioserver murió, lo libera para que el sondeo reintente. */
    @Synchronized
    internal fun checkGlobalOmegaLiveness() {
        val omega = globalOmega ?: return
        val status = runCatching { omega.setEnabled(true) }.getOrDefault(EffectLiveness.DEAD)
        if (!EffectLiveness.isAlive(status)) {
            Log.w(TAG, "Omega global (sesión 0) muerto tras reinicio de audioserver (status=$status) — liberando para reintento")
            releaseGlobalOmega()
        }
    }

    /**
     * Refleja AudioPlaybackConfiguration.getSessionId() (@SystemApi/@hide).
     * Devuelve el sessionId real si el ROM lo expone, -1 si la copia está
     * anonimizada (lo habitual sin MODIFY_AUDIO_ROUTING) o si la reflexión
     * está bloqueada por la hidden-API blacklist. Nunca lanza.
     */
    private fun reflectSessionId(config: AudioPlaybackConfiguration): Int = runCatching {
        val m = config.javaClass.getMethod("getSessionId")
        (m.invoke(config) as? Int) ?: -1
    }.onFailure {
        if (reflectionBlockLogged.compareAndSet(false, true)) {
            Log.w(TAG, "reflectSessionId bloqueado/no disponible (una sola vez): ${it.message}")
        }
    }.getOrDefault(-1)

    /** Refleja AudioPlaybackConfiguration.getClientUid() (@SystemApi/@hide). -1 si anonimizado o bloqueado. */
    private fun reflectClientUid(config: AudioPlaybackConfiguration): Int = runCatching {
        val m = config.javaClass.getMethod("getClientUid")
        (m.invoke(config) as? Int) ?: -1
    }.onFailure {
        if (reflectionBlockLogged.compareAndSet(false, true)) {
            Log.w(TAG, "reflectClientUid bloqueado/no disponible (una sola vez): ${it.message}")
        }
    }.getOrDefault(-1)

    /**
     * v2.5.386 — ¿está sonando AHORA? Refleja AudioPlaybackConfiguration.getPlayerState().
     * getPlayerState()/PLAYER_STATE_STARTED no resuelven en compilación (API oculta en
     * este SDK), así que se accede por reflexión como getSessionId/getClientUid.
     * PLAYER_STATE_STARTED = 2 (AudioPlaybackConfiguration, API 26+). false si bloqueado.
     */
    private fun reflectIsPlaying(config: AudioPlaybackConfiguration): Boolean = runCatching {
        val m = config.javaClass.getMethod("getPlayerState")
        (m.invoke(config) as? Int) == 2
    }.onFailure {
        if (reflectionBlockLogged.compareAndSet(false, true)) {
            Log.w(TAG, "reflectIsPlaying bloqueado/no disponible (una sola vez): ${it.message}")
        }
    }.getOrDefault(false)

    /** Resuelve el paquete de un UID (best-effort, null si no se puede). */
    private fun resolvePackageForUid(uid: Int): String? {
        if (uid <= 0) return null
        return runCatching {
            context.packageManager.getPackagesForUid(uid)?.firstOrNull()
        }.getOrNull()
    }

    /**
     * Sondea las configuraciones de reproducción activas. Llamado cada 3 s
     * por el watchdog. v2.5.375: ya NO es solo diagnóstico — refleja
     * getSessionId() (nombre correcto AOSP; getAudioSessionId() no existe)
     * sobre cada config y abre las sesiones con ID utilizable. Si todas
     * llegan anonimizadas (-1/0, lo habitual sin MODIFY_AUDIO_ROUTING) y
     * ningún omega está acoplado, cae al attach global a la mezcla de
     * salida (sesión 0). El log deja constancia del valor real observado
     * en el dispositivo, para verificar si este ROM anonimiza o no.
     *
     * LÍMITE HONESTO DE AOSP (PlaybackActivityMonitor, frameworks/base):
     * getActivePlaybackConfigurations() solo devuelve las configuraciones
     * REALES al llamador privilegiado (MODIFY_AUDIO_ROUTING,
     * signature|privileged). Sin él, el sistema devuelve copias
     * ANONIMIZADAS (anonymizedCopy) con el sessionId puesto a
     * AUDIO_SESSION_ALLOCATE (-1). Por eso el sondeo es best-effort y la
     * vía que no necesita el ID es el descubrimiento por daemon root
     * (v2.5.380: el fallback global de sesión 0 se eliminó — callaba a YTM
     * y nunca procesaba frames).
     *
     * @return cuántas sesiones abrió el sondeo en este pase.
     */
    // ── Sesión REAL descubierta por el daemon root (Ruta B, v2.5.379) ───────
    // La sesión 0 es un callejón sin salida en este Moto G85: el efecto se
    // crea pero NUNCA recibe frames (effect_frames=0 medido 2026-11-09). Y el
    // sondeo por reflexión no ve sessionIds reales (anonimizados -1/0 sin
    // MODIFY_AUDIO_ROUTING). El daemon (root) ejecuta `dumpsys
    // media.audio_flinger` cada ~3 s y publica el sessionId de música en el
    // snapshot (ABI v11) + GET_STATUS. Este método lee esa evidencia y acopla
    // omega a la sesión REAL en lugar de a la sesión 0. Corre en el watchdog
    // ANTES de scanActivePlaybackSessions.
    //
    // La carrera que mató el hot fix por broadcast (2026-11-09 22:14-22:16):
    // un omega global (sesión 0) preexistente bloqueaba openSession. Por eso
    // aquí se LIBERA el global ANTES de acoplar a la sesión real, en el mismo
    // ciclo del watchdog (defensivo: en v2.5.380 ya no se crea ningún global).
    //
    //   - Sin sesión descubierta (0): no hace nada; el sondeo por reflexión
    //     sigue como best-effort y no se crea ningún efecto (fail-closed).
    //   - Con sesión descubierta válida: libera el omega global (sesión 0, no
    //     procesa) y la sesión anterior si cambió, y acopla omega a la nueva.
    //   - sourcePackage=null: con omega, los efectos stock van en bypass de
    //     todos modos, así que isVideo apenas importa.
    //   - Fail-closed: si el daemon no responde o el JSON no trae la sesión,
    //     no se toca nada.
    @Synchronized
    internal fun tryAttachDiscoveredSession(): Boolean {
        // F4b — Puerta cerrada (selector en Ruta A): ni siquiera se
        // consulta GET_STATUS; el attach está desactivado por completo.
        if (!routeBAttachEnabled) return false
        val evidence = runCatching {
            com.ivanna.omega.magisk.OmegaEngineBridge.requestControlPlaneEvidence()
        }.getOrNull()
        if (evidence == null) {
            // v2.5.380 — el fallo era SILENCIOSO (return false sin log) y por
            // eso el diagnóstico de la 379 fue a ciegas. Throttle 1/30 s.
            logAttachThrottled("no-evidence") {
                Log.w(TAG, "tryAttachDiscoveredSession: GET_STATUS sin respuesta/JSON inválido")
            }
            return false
        }
        val discoveredId = evidence.discoveredSessionId
        val discoveredGen = evidence.discoveredSessionGen
        // v2.5.531 (§4.2) — Sesión propia publicada por el puente: el
        // daemon NO debería descubrirla (ya la excluye), pero si llega
        // aquí, no se acopla. El efecto la trata como solo-telemetría.
        if (OwnAudioSession.isOwn(discoveredId)) {
            logAttachThrottled("own-session") {
                Log.i(TAG, "tryAttachDiscoveredSession: sesión descubierta $discoveredId es la propia del puente — sin attach (solo-telemetría)")
            }
            return false
        }
        // F5b/F5c — Frescura ANTES de actualizar la línea base: una
        // sesión es "recién descubierta" si su ID cambió o si el ID es
        // el mismo pero la generación del daemon cambió (Qobuz reutiliza
        // el ID al reabrir el player: el epoch delata la rotación por
        // pista). La sesión fresca entra con reintento inmediato (sin
        // heredar el backoff del ID anterior); el tope de 30 s queda
        // solo para fallos repetidos de la MISMA sesión.
        val prevDiscoveredId = lastDiscoveredSessionId
        val prevDiscoveredGen = lastDiscoveredGen
        val isFreshSession = isFreshDiscoveredSession(
            discoveredId, discoveredGen, prevDiscoveredId, prevDiscoveredGen
        )
        // v2.5.386 — se guarda SIEMPRE (también cuando el attach se ignora):
        // el bucle de huérfano compara la sesión descubierta actual con la
        // acoplada, y sin este campo no sabría si la descubierta cambió.
        lastDiscoveredSessionId = discoveredId
        if (discoveredId > 0) lastDiscoveredGen = discoveredGen
        // FASE A — cambio de app en foreground: si el usuario cambió a OTRA
        // app de música, la guarda de huérfano (0038-addendum) expira: era
        // de la app vieja y no debe bloquear el acople a la sesión nueva.
        // Se resetea también la línea base del beacon (era de la sesión
        // vieja; sin reset, el huérfano se declararía con 9 s de frames
        // congelados de la sesión anterior). "" = daemon viejo: no expira.
        val foregroundPackage = evidence.foregroundPackage
        if (shouldExpireOrphanGuard(foregroundPackage, lastForegroundPackage)) {
            Log.i(TAG, "Cambio de app en foreground ($lastForegroundPackage -> $foregroundPackage): guarda de huérfano expirada (sesión $detachedOrphanSessionId liberada para re-acople)")
            detachedOrphanSessionId = 0
            detachedOrphanSessionAtMs = 0
            orphanBeaconState = OrphanBeaconState(-1, 0)
        }
        if (foregroundPackage.isNotEmpty()) lastForegroundPackage = foregroundPackage
        // FASE A — sesión rancia: el daemon aún publica la sesión de la app
        // de fondo mientras la app en foreground no tiene sesión en refs.
        // No acoplarse (se espera al próximo ciclo, ≤3 s); acoplarse aquí
        // re-ocuparía la cadena sin procesar y cortaría el audio.
        val discoveredPackage = evidence.discoveredSessionPackage
        if (isStaleDiscoveredSession(foregroundPackage, discoveredPackage)) {
            logAttachThrottled("stale") {
                Log.i(TAG, "Sesión descubierta rancia: daemon publica $discoveredId ($discoveredPackage) pero en foreground está $foregroundPackage — esperando a que el daemon publique su sesión")
            }
            return false
        }
        // F5b — Validación de sesión VIVA (paquete/sessionId/epoch
        // vigentes): ID utilizable, no rancia y generación monótona.
        // Un gen que retrocede es dato stale (daemon reiniciado): se
        // rechaza ESTE ciclo; el siguiente ya trae la generación nueva
        // como línea base y pasa (retraso máximo 3 s, nunca bloqueo).
        // La música en pausa NO invalida la sesión (acoplarse en pausa
        // es válido; el bucle de huérfano distingue pausa de orfandad).
        if (!isLiveDiscoveredSession(discoveredId, discoveredGen, prevDiscoveredGen, discoveredPackage, foregroundPackage)) {
            logAttachThrottled("not-live") {
                Log.w(TAG, "Sesión descubierta $discoveredId no válida como sesión viva (gen=$discoveredGen, prevGen=$prevDiscoveredGen, paquete=$discoveredPackage) — sin attach este ciclo")
            }
            return false
        }
        // P8.4 — llamador real (2026-11-30): sesión fresca Y viva = cambio
        // de sesión/pista confirmado por el daemon (el gen delata la
        // rotación por pista aunque el ID se reutilice). Se notifica a la
        // cadena (FusedChain) ANTES de decidir el attach: el adaptador
        // aplica lo diferido si sigue justificado y, si no, solo avanza
        // el token (noteTrackChange obligatorio aunque sea kKeep). Sin
        // objetivo E declarado la notificación es solo bookkeeping y no
        // mueve ningún control. runCatching: un fallo JNI jamás debe
        // romper el ciclo del watchdog ni el attach de Ruta B.
        if (isFreshSession) {
            runCatching {
                IvannaNativeLib.nativeNoteExperienceSessionChange(discoveredId, discoveredGen)
            }.onFailure {
                Log.w(TAG, "P8.4: nativeNoteExperienceSessionChange falló (sesión $discoveredId gen=$discoveredGen): ${it.message}")
            }
        }
        // 0038-addendum: si la sesión descubierta cambió, la supresión de
        // huérfano ya no aplica (una sesión nueva sí puede acoplarse). Si la
        // música paró (discoveredId=0), también se limpia.
        if (detachedOrphanSessionId != 0 && discoveredId != detachedOrphanSessionId) {
            detachedOrphanSessionId = 0
            detachedOrphanSessionAtMs = 0
        }
        // v2.5.476 — expiración por tiempo: si la sesión sigue siendo la
        // descubierta/sonando tras 60 s, se permite re-acoplar. Sin esto, una
        // sesión marcada huérfana por un transitorio nunca re-engancha mientras
        // la misma app siga sonando (Qobuz) — solo expiraba al cambiar a otra
        // app (Tidal). Si es huérfana de verdad, el doctor la vuelve a soltar.
        if (detachedOrphanSessionId != 0 && detachedOrphanSessionAtMs > 0 &&
            SystemClock.elapsedRealtime() - detachedOrphanSessionAtMs >= ORPHAN_GUARD_TIMEOUT_MS) {
            Log.i(TAG, "Guarda de huérfano expirada por tiempo (sesión $detachedOrphanSessionId, ${ORPHAN_GUARD_TIMEOUT_MS / 1000}s): re-acople permitido")
            detachedOrphanSessionId = 0
            detachedOrphanSessionAtMs = 0
        }
        // NOTA v2.5.380: NO hay fallback a leer el archivo snapshot
        // (/data/adb/ivanna_omega es solo-root; la app no puede leerlo).
        // La única vía es GET_STATUS.
        val omegaAlive = discoveredId > 0 && activeSessions[discoveredId]?.omega != null
        if (!shouldAttachDiscoveredSession(discoveredId, discoveredAttachedSessionId, omegaAlive, detachedOrphanSessionId)) {
            if (discoveredId > 0) {
                lastDiscoveredGen = discoveredGen
                // v2.5.380 — log visible (throttle 1/30 s): antes este caso
                // era silencioso y no se sabía si el descubrimiento llegaba
                // pero se ignoraba.
                logAttachThrottled("ignored") {
                    Log.i(TAG, "tryAttachDiscoveredSession: sesión descubierta $discoveredId (gen=$discoveredGen) pero shouldAttach=false (ya acoplado=$omegaAlive, attached=$discoveredAttachedSessionId) — nada que hacer")
                }
            } else if (discoveredAttachedSessionId != 0) {
                // K4 (auditoría 379): la música paró (discoveredId=0) pero
                // quedó un omega acoplado a una sesión muerta. Cerrarlo y
                // limpiar el estado. v2.5.380: ya no hay fallback global que
                // recrear (se eliminó porque callaba a YTM y nunca procesaba).
                Log.i(TAG, "Música parada (sin sesión descubierta): cerrando omega de la sesión descubierta anterior $discoveredAttachedSessionId")
                closeSession(discoveredAttachedSessionId)
                discoveredAttachedSessionId = 0
            }
            return false
        }
        // F5c — Sesión recién descubierta (rotación por pista): entra con
        // reintento INMEDIATO en este ciclo, sin esperar el backoff
        // heredado del session ID anterior. Se limpia el estado de
        // reintento Y de la guarda anti-loop de la sesión nueva: no
        // hereda ni backoff ni fallos ni circuito de la anterior. El
        // tope de 30 s se mantiene solo para sesiones que fallan
        // repetidamente (ver el backoff de abajo, que solo corre cuando
        // la sesión NO es fresca).
        if (isFreshSession) {
            omegaRetryAttempts.remove(discoveredId)
            omegaLastAttemptMs.remove(discoveredId)
            reattachGuard.clearSession(discoveredId)
            Log.i(TAG, "Sesión recién descubierta $discoveredId (gen=$discoveredGen) — reintento inmediato, sin backoff heredado")
        }
        // Backoff (auditoría 379): si un intento anterior falló, no reintentar
        // hasta que pase el delay. Evita churn en AudioFlinger cada 3 s.
        // Solo para la MISMA sesión que ya falló (no fresca): una sesión
        // nueva nunca llega aquí con backoff (ver F5c arriba).
        if (!isFreshSession) {
            val lastAttempt = omegaLastAttemptMs[discoveredId] ?: 0L
            if (lastAttempt > 0L) {
                val attempts = omegaRetryAttempts[discoveredId] ?: 0
                if (System.currentTimeMillis() - lastAttempt < OmegaAttachBackoff.delayMs(attempts)) {
                    // v2.5.380 — log visible (throttle 1/30 s): el backoff
                    // también era un retorno silencioso.
                    logAttachThrottled("backoff") {
                        Log.d(TAG, "tryAttachDiscoveredSession: backoff activo para $discoveredId (intento $attempts) — se reintentará después")
                    }
                    return false
                }
            }
        }
        Log.i(TAG, "Sesión real descubierta por el daemon: $discoveredId (gen=$discoveredGen) — acoplando omega a la sesión real")
        // La sesión descubierta cambió: liberar la anterior.
        // 518-QOBUZ — liberación INMEDIATA (closeSessionNow), no con gracia:
        // el acople a la sesión nueva corre EN ESTE MISMO ciclo, así que con
        // closeSession() la vieja seguiría ocupando el presupuesto del APM
        // (v2.5.486: 4 instancias max, Error -3 "memory limit exceeded") y el
        // hilo de salida (K1-rev: un solo omega por hilo, -38) justo al crear
        // el efecto nuevo. La gracia anti-flapping (2.5.474) protege el
        // CLOSE+OPEN de la MISMA sesión (<1 s, Qobuz); aquí el ID cambió, la
        // vieja está superada por definición — y la rama de rotación del
        // doctor ya liberaba inmediato (closeSessionNow) por la misma razón.
        if (discoveredAttachedSessionId != 0 && discoveredAttachedSessionId != discoveredId) {
            Log.i(TAG, "Sesión descubierta cambió: $discoveredAttachedSessionId -> $discoveredId — liberando la anterior")
            closeSessionNow(discoveredAttachedSessionId)
            discoveredAttachedSessionId = 0
            // v2.5.531 — Handover de sesión (tronido Qobuz↔YouTube
            // Music): la vieja se suelta LIMPIA antes de acoplar la
            // nueva — nunca dos instancias procesando a la vez. El
            // release apaga el efecto (setEnabled(false) en
            // releaseEffects) y esta pausa deja que AudioFlinger
            // desmonte la cadena vieja antes de crear la nueva (sin
            // ella, el attach nuevo chocaba con la vieja aún ocupando
            // el hilo: -38 / tronido). Corre en el hilo del watchdog
            // (ciclo de 3 s), nunca en audio.
            runCatching { Thread.sleep(HANDOVER_SETTLE_MS) }
            Log.i(TAG, "Handover de sesión: vieja liberada, pausa ${HANDOVER_SETTLE_MS} ms antes de acoplar $discoveredId")
        }
        // K1-rev (diagnóstico en vivo 23:01 CST): el omega global (sesión 0)
        // YA está en el hilo de salida (AudioOut_15, "1 effects for session
        // 0") y AudioFlinger rechaza crear otro omega en la sesión real con
        // -38 INVALID_OPERATION (exclusividad por salida: un solo omega por
        // hilo). Acoplar PRIMERO nunca funciona mientras el global ocupe el
        // hilo. Por eso se libera el global ANTES de acoplar. v2.5.380: si
        // el acople falla, el global NO se recrea — el fallback a sesión 0
        // se eliminó porque el global nunca procesa frames en este G85 y su
        // creación dejaba a YTM sin audio. Si el acople falla, se reintenta
        // con backoff y YTM sigue sonando sin DSP (fail-closed).
        if (globalOmega != null) {
            Log.i(TAG, "Liberando omega global (sesión 0) ANTES de acoplar a la sesión real $discoveredId (ocupa el hilo, -38)")
            releaseGlobalOmega()
        }
        // F5 — Guarda anti-loop (Rol 3): sin reserva no hay attach. La
        // reserva es UNA por sesión por ciclo y el tope global es 2 por
        // ciclo: ni el camino descubierto ni el reintento ni el doctor
        // pueden convertir el watchdog en un bucle de attach/detach.
        val nowMs = System.currentTimeMillis()
        if (!reattachGuard.tryReserveAttach(discoveredId, nowMs)) {
            logAttachThrottled("guard") {
                Log.i(TAG, "tryAttachDiscoveredSession: guarda anti-loop deniega el attach a $discoveredId este ciclo (tope por sesión/ciclo global/circuito) — se reintentará en el próximo ciclo")
            }
            return false
        }
        val wasOpen = activeSessions.containsKey(discoveredId)
        val attached = if (wasOpen) {
            tryAttachOmega(discoveredId, alreadyReserved = true)
        } else {
            openSession(discoveredId, null, bypassGlobalGuard = true)
            activeSessions[discoveredId]?.omega != null
        }
        if (attached) {
            discoveredAttachedSessionId = discoveredId
            lastDiscoveredGen = discoveredGen
            reattachGuard.noteAttachSuccess(discoveredId)
            Log.i(TAG, "Ruta B acoplada a sesión real descubierta: $discoveredId (gen=$discoveredGen)")
        } else {
            // Registrar el intento fallido (solo vía openSession; tryAttachOmega
            // ya registra el suyo) para que el próximo ciclo respete el backoff.
            if (!wasOpen) {
                val attempts = (omegaRetryAttempts[discoveredId] ?: 0) + 1
                omegaRetryAttempts[discoveredId] = attempts
                omegaLastAttemptMs[discoveredId] = System.currentTimeMillis()
                if (reattachGuard.noteAttachFailure(discoveredId, nowMs)) {
                    Log.w(TAG, "tryAttachDiscoveredSession: circuito ABIERTO para $discoveredId tras ${ROUTE_B_MAX_CONSECUTIVE_ATTACH_FAILURES} fallos consecutivos — sin reintentos 60 s (corte duro anti-loop)")
                }
            }
            Log.w(TAG, "No se pudo acoplar omega a la sesión descubierta $discoveredId (se reintentará con backoff; sin sesión descubierta no se crea efecto)")
        }
        return attached
    }

    /**
     * v2.5.386 — BUCLE DE RETROALIMENTACIÓN POR BEACON (huérfano de Ruta B).
     *
     * El efecto omega puede quedar en "Orphan Effect Chains": creado y
     * habilitado, pero sin conectarse a ningún hilo de salida (0 frames).
     * `setEnabled(true)` devuelve éxito aunque sea huérfano, así que ni
     * `recoverDeadSessions()` ni `shouldAttachDiscoveredSession()` lo
     * detectaban: el huérfano quedaba para siempre y Ruta B no sonaba.
     *
     * Este chequeo corre en cada ciclo del watchdog (3 s), DESPUÉS del
     * escáner (que actualiza `activePlayingSessionIds`). Lee el contador de
     * frames del beacon (DSPBridge.effectBeaconFrames()) y, si la sesión
     * descubierta sigue siendo la acoplada, la música sigue sonando y los
     * frames llevan 3 ciclos congelados (~9 s), destruye el efecto huérfano.
     *
     * 518-QOBUZ (2026-12-03) — el desalojo es INMEDIATO (closeSessionNow) y
     * ARMA la guarda de huérfano con la sesión desalojada
     * (orphanGuardSessionAfterEviction): con closeSession() la gracia de 2 s
     * era cancelada en el MISMO ciclo por el doctor (NOT_ATTACHED →
     * RETRY_ATTACH → openSession cancelaba el cierre y re-acoplaba el MISMO
     * omega muerto), así que el desalojo nunca liberaba nada y Qobuz se
     * quedaba sin DSP pegado a la sesión muerta. Con la guarda armada, el
     * re-acople a esa sesión queda suprimido hasta que la descubierta
     * cambie (rotación de Qobuz: acople inmediato a la viva) o pasen 60 s
     * (ORPHAN_GUARD_TIMEOUT_MS: una sonda fresca tras un transitorio).
     * Anti-churn: como mucho 1 recreación cada 20 s (v2.5.525: 30 s →
     * 20 s para que el anti-bucle 3/min de la auditoría §3a sea
     * alcanzable) y como mucho 3 en 60 s — a la tercera, el motor se
     * marca DISABLED_BY_HAL_ERROR (sin desalojos 60 s). Fail-closed:
     * si el beacon no se puede leer, no se destruye nada.
     *
     * v2.5.525 (ítem 1, fast path NO_EFFECT): antes del conteo por
     * ciclos (9 s), el timestamp del beacon desaloja si lleva >2 s
     * congelado con música sonando (decideNoEffectRecreation).
     * Detección efectiva 3–6 s por la granularidad del ciclo de 3 s.
     *
     * @return true si se desalojó el efecto huérfano, false en caso contrario.
     */
    @Synchronized
    internal fun checkAttachedEffectOrphan(): Boolean {
        val attached = discoveredAttachedSessionId
        if (attached <= 0) {
            orphanBeaconState = OrphanBeaconState(-1, 0)
            noEffectHeartbeat = NoEffectHeartbeat(-1, -1, 0)
            return false
        }
        val frames = runCatching { com.ivanna.omega.dsp.DSPBridge.effectBeaconFrames() }.getOrDefault(-1L)
        // La música suena si el AudioManager lo dice Y (el sondeo reflejó la
        // sesión acoplada como activa, O el ROM anonimizó las configs — en
        // ese caso el conjunto está vacío y no se puede probar que esté en
        // pausa, así que se confía en isMusicActive()).
        val musicActive = runCatching { audioManager?.isMusicActive }.getOrDefault(false) == true
        val playing = musicActive &&
            (activePlayingSessionIds.isEmpty() || activePlayingSessionIds.contains(attached))
        val now = System.currentTimeMillis()
        // v2.5.525 — DISABLED_BY_HAL_ERROR: mientras está armado no se
        // desaloja nada (ni fast path ni ciclos); expira a los 60 s
        // (misma ventana que la guarda de huérfano) y el watchdog vuelve
        // a vigilar. El re-acople a la sesión desalojada sigue suprimido
        // por la guarda de huérfano (detachedOrphanSessionId).
        if (noEffectHalError) {
            if (now < noEffectHalErrorUntilMs) return false
            noEffectHalError = false
            Log.i(TAG, "NO_EFFECT: DISABLED_BY_HAL_ERROR expirado (60 s) — el watchdog vuelve a vigilar")
        }
        // v2.5.525 — FAST PATH por timestamp (2 s, auditoría §3a): antes
        // que el conteo por ciclos (9 s). Si el beacon lleva >2 s
        // congelado con música sonando, se desaloja sin esperar los 3
        // ciclos. La decisión por ciclos queda como respaldo (si el
        // fast path no dispara, p. ej. por reloj).
        val fast = decideNoEffectRecreation(
            attachedSessionId = attached,
            sessionActivelyPlaying = playing,
            beaconFrames = frames,
            state = noEffectHeartbeat,
            nowMs = now
        )
        noEffectHeartbeat = fast.nextState
        val decision = if (fast.recreate) {
            OrphanDecision(true, OrphanBeaconState(-1, 0))
        } else {
            decideOrphanRecreation(
                attachedSessionId = attached,
                discoveredSessionId = lastDiscoveredSessionId,
                sessionActivelyPlaying = playing,
                beaconFrames = frames,
                state = orphanBeaconState
            )
        }
        orphanBeaconState = decision.nextState
        if (!decision.recreate) return false
        if (now - lastOrphanRecreateMs < orphanRecreateMinIntervalMs) return false
        lastOrphanRecreateMs = now
        // v2.5.525 — Anti-bucle 3/min (auditoría §3a) + telemetría: como
        // mucho 3 desalojos en 60 s. A la tercera se marca el motor
        // DISABLED_BY_HAL_ERROR: sin más desalojos durante 60 s (el
        // motor deja de churnear contra un HAL roto). recovery_event=1
        // es la marca de telemetría (grepeable en logcat).
        noEffectRecreateTimes.removeAll { now - it > 60_000L }
        noEffectRecreateTimes.addLast(now)
        Log.i(TAG, "recovery_event=1 no_effect_recreate session=$attached " +
            "recreations_last_min=${noEffectRecreateTimes.size}")
        if (noEffectRecreateTimes.size >= 3 && !noEffectHalError) {
            noEffectHalError = true
            noEffectHalErrorUntilMs = now + ORPHAN_GUARD_TIMEOUT_MS
            Log.w(TAG, "recovery_event=1 no_effect_hal_error session=$attached — " +
                "3 desalojos en 60 s: motor marcado DISABLED_BY_HAL_ERROR " +
                "(sin desalojos ${ORPHAN_GUARD_TIMEOUT_MS / 1000} s)")
        }
        Log.w(TAG, "Ruta B HUÉRFANA: efecto acoplado a sesión $attached sin procesar frames " +
            "(${orphanBeaconState.unchangedCycles} ciclos × 3 s) mientras la música sigue sonando — " +
            "desalojando el efecto en la sesión muerta")
        // 518-QOBUZ — liberación INMEDIATA, no con gracia: closeSession()
        // programa el release a 2 s y el doctor, en ESTE mismo ciclo,
        // diagnostica NOT_ATTACHED y re-acopla la misma sesión con
        // RETRY_ATTACH → openSession() cancela el cierre pendiente y el
        // omega muerto sobrevive (bucle de 9 s que nunca libera nada).
        // closeSessionNow() libera el objeto AHORA (y limpia su backoff).
        closeSessionNow(attached)
        discoveredAttachedSessionId = 0
        // 518-QOBUZ — armar la guarda con la sesión desalojada: sin esto el
        // próximo ciclo re-acoplaría la misma sesión muerta que el daemon
        // sigue publicando (el beacon es global: su silencio no distingue
        // la sesión muerta de la viva). La guarda expira al cambiar la
        // sesión descubierta o a los 60 s (ver tryAttachDiscoveredSession).
        detachedOrphanSessionId = orphanGuardSessionAfterEviction(attached)
        detachedOrphanSessionAtMs = SystemClock.elapsedRealtime()
        orphanBeaconState = OrphanBeaconState(-1, 0)
        return true
    }

    // ── v2.5.443 — Doctor de Ruta B (RouteBDoctor) ──────────────────────────
    // Ciclo del doctor (cada 3 s, tras checkAttachedEffectOrphan): construye
    // la evidencia, diagnostica la puerta exacta y ejecuta la reparación de
    // la whitelist. Todo es fail-closed: si no hay nada que reparar, no se
    // toca nada; si la reparación no se puede verificar, se reporta.
    @Synchronized
    internal fun runRouteBDoctorCycle() {
        // F4b — Puerta cerrada (selector en Ruta A): el doctor no
        // diagnostica ni repara nada; sus reparaciones son de attach
        // (RETRY_ATTACH / RECREATE_ORPHAN) y están desactivadas.
        if (!routeBAttachEnabled) return
        val evidence = buildRouteBEvidence()
        // F5b — ROTACIÓN POR PISTA (el doctor la dispara, no solo el
        // huérfano congelado): el daemon ya publica la sesión nueva
        // pero el efecto sigue acoplado a la vieja. tryAttach ya lo
        // gestiona cuando puede; si llegó hasta aquí es porque el
        // attach falló (backoff/circuito/creación) y la vieja quedó
        // reteniendo la cadena sin procesar. Soltarla AHORA: el
        // próximo ciclo re-acopla la viva con reintento inmediato
        // (F5c, sesión fresca sin backoff heredado). La guarda de
        // huérfano no aplica a la sesión nueva (otro ID). Si no hay
        // rotación, el ciclo del doctor sigue como antes.
        if (isSessionRotated(evidence.attachedSessionId, evidence.discoveredSessionId)) {
            val oldSession = evidence.attachedSessionId
            Log.w(TAG, "Doctor Ruta B: la sesión rotó por pista ($oldSession → ${evidence.discoveredSessionId}) con el efecto aún acoplado a la vieja — soltando la vieja para que el próximo ciclo re-acople la viva")
            closeSessionNow(oldSession)
            discoveredAttachedSessionId = 0
            orphanBeaconState = OrphanBeaconState(-1, 0)
            routeBDoctor.resetOrphanCounters()
            return
        }
        // Sin sesión descubierta ni acoplada no hay nada que diagnosticar
        // (el doctor no crea efectos sin sesión: fail-closed).
        if (evidence.attachedSessionId <= 0 && evidence.discoveredSessionId <= 0) return
        val outcome = routeBDoctor.runCycle(evidence)
        val diagnosis = outcome.diagnosis
        if (outcome.repairVerified) {
            Log.i(TAG, "Doctor Ruta B: reparación verificada — ${diagnosis.gate} resuelto, efecto procesa")
        }
        if (outcome.repairFailed) {
            Log.w(TAG, "Doctor Ruta B: reparación FALLÓ — puerta ${diagnosis.gate}: ${diagnosis.explanation} " +
                "Se reporta; no se reintenta en bucle.")
            // 0038-addendum (SIN REVISAR POR EL CONSEJO): reparación fallida
            // tras N ciclos sin procesar = efecto huérfano CONFIRMADO (con el
            // beacon sano por el fix 0038, BEACON_NEVER_EXISTED ya no es un
            // beacon ciego: el efecto de verdad no procesa). Dejarlo acoplado
            // RETIENE la sesión: ocupa el hueco de la cadena, bloquea la
            // inyección de los demás efectos y el sonido queda bofo hasta que
            // la app de música se fuerza a cerrar (experimento 16:40 CST).
            // Desenganche limpio: soltar la sesión y suprimir el re-acople
            // (fail-closed: la música sigue sonando, limpia, sin DSP).
            val failedSession = evidence.attachedSessionId
            if (failedSession > 0) {
                closeSession(failedSession)
                discoveredAttachedSessionId = 0
                detachedOrphanSessionId = failedSession
                detachedOrphanSessionAtMs = SystemClock.elapsedRealtime()
                Log.w(TAG, "Doctor Ruta B: efecto huérfano de sesión $failedSession DESENGANCHADO (reparación fallida) — sesión liberada, sin re-acople hasta que cambie la sesión o pasen 60 s")
            }
        }
        when (outcome.repair) {
            RouteBRepair.NONE -> Unit
            RouteBRepair.REPORT_ONLY -> {
                Log.w(TAG, "Doctor Ruta B: puerta ${diagnosis.gate} — ${diagnosis.explanation}")
            }
            else -> executeRouteBRepair(outcome.repair, evidence)
        }
    }

    /** Construye la evidencia del ciclo desde el estado del manager + DSP + daemon. */
    @Synchronized
    internal fun buildRouteBEvidence(): RouteBEvidence {
        val attached = discoveredAttachedSessionId
        val discovered = lastDiscoveredSessionId
        val evidence = runCatching {
            com.ivanna.omega.magisk.OmegaEngineBridge.requestControlPlaneEvidence()
        }.getOrNull()
        val fusion = runCatching { com.ivanna.omega.dsp.DSPBridge.fusionState() }.getOrNull()
        // M9 — lado ARCHIVO de la alerta: snapshot aplicado por el efecto
        // (bus local vía JNI readLatest). null = sin binding / sin dato
        // (el doctor no dispara la alerta, fail-closed).
        val fileSnapshot = runCatching {
            com.ivanna.omega.magisk.OmegaEngineBridge.readFileSnapshot()
        }.getOrNull()
        // FIX 4 (v2.5.465): frames del beacon leídos UNA vez por ciclo (antes
        // se leían inline). El crecimiento entre ciclos (frames avanzando =
        // Ruta B procesando, aunque effectState nunca sea PROCESSING en este
        // HAL) lo calcula el doctor en runCycle con SU propia línea base:
        // orphanBeaconState.lastFrames ya es el ciclo actual aquí (el bucle
        // de huérfano corre antes que el doctor), así que no sirve para
        // comparar. beaconFramesGrowing queda en su default (false) y el
        // doctor lo pone con su baseline anterior.
        val beaconFrames = runCatching { com.ivanna.omega.dsp.DSPBridge.effectBeaconFrames() }.getOrDefault(-1L)
        return RouteBEvidence(
            attachedSessionId = attached,
            discoveredSessionId = if (discovered > 0) discovered else (evidence?.discoveredSessionId ?: 0),
            daemonReachable = evidence != null,
            effectAttached = attached > 0 && activeSessions[attached]?.omega != null,
            beaconFrames = beaconFrames,
            effectState = runCatching { com.ivanna.omega.dsp.DSPBridge.effectState() }
                .getOrDefault(com.ivanna.omega.dsp.DSPBridge.EffectState.UNAVAILABLE),
            beaconFileExists = runCatching {
                java.io.File(RouteBDoctor.BEACON_PATH).exists()
            }.getOrDefault(false),
            fusionActive = fusion?.active,
            psiActive = fusion?.psiActive,
            ratio = fusion?.ratio,
            musicPlaying = runCatching { audioManager?.isMusicActive }.getOrDefault(false) == true,
            logGates = emptySet(),
            lastAttachFailure = lastOmegaFailureKind,
            beaconNeverSeenCycles = routeBDoctor.currentNeverSeenCycles,
            frozenCycles = routeBDoctor.currentFrozenCycles,
            // M9 — los 4 campos STATUS que el doctor ya sabía leer pero el
            // manager nunca le pasaba (por eso SNAPSHOT_NEUTRAL era
            // inalcanzable en 512). Los file* vienen del accesorio JNI
            // nativeReadControlBusSnapshot (lado archivo de la alerta).
            snapshotGeneration = evidence?.publishedSnapshotGeneration,
            perceptualGeneration = evidence?.perceptualGeneration,
            snapshotOrbeAmount = evidence?.snapshotOrbeAmount,
            snapshotHolosAmount = evidence?.snapshotHolosAmount,
            fileSnapshotGeneration = fileSnapshot?.generation,
            fileSnapshotOrbeAmount = fileSnapshot?.orbeAmount,
            fileSnapshotHolosAmount = fileSnapshot?.holosAmount
        )
    }

    /**
     * Ejecuta una reparación de la whitelist del doctor (SOLO runtime).
     * PRECREATE_BEACON incluye recrear el efecto: un efecto ya creado no
     * re-abre el beacon (open() solo corre en onEnable), así que tras
     * pre-crear el archivo hay que soltarlo para que la instancia nueva lo
     * mapee. RECREATE_ORPHAN resetea el detector de huérfanos (punto ciego:
     * beacon nunca existió).
     */
    @Synchronized
    internal fun executeRouteBRepair(repair: RouteBRepair, evidence: RouteBEvidence) {
        val session = evidence.attachedSessionId
        when (repair) {
            RouteBRepair.PRECREATE_BEACON -> {
                val ok = routeBDoctor.precreateBeaconFile()
                if (!ok) {
                    Log.w(TAG, "Doctor Ruta B: no se pudo pre-crear el beacon (sin root o /data/adb/ivanna_omega no escribible) — se reporta")
                    return
                }
                if (session > 0) {
                    closeSession(session)
                    discoveredAttachedSessionId = 0
                    orphanBeaconState = OrphanBeaconState(-1, 0)
                    routeBDoctor.resetOrphanCounters()
                    Log.i(TAG, "Doctor Ruta B: beacon pre-creado; efecto de sesión $session soltado para que la instancia nueva lo mapee")
                }
                routeBDoctor.noteRepairExecuted(RouteBRepair.PRECREATE_BEACON, session)
            }
            RouteBRepair.RECREATE_ORPHAN -> {
                if (session <= 0) return
                closeSession(session)
                discoveredAttachedSessionId = 0
                orphanBeaconState = OrphanBeaconState(-1, 0)
                routeBDoctor.resetOrphanCounters()
                Log.w(TAG, "Doctor Ruta B: efecto huérfano de sesión $session soltado — el próximo ciclo lo re-acopla en la sesión real")
                routeBDoctor.noteRepairExecuted(RouteBRepair.RECREATE_ORPHAN, session)
            }
            RouteBRepair.RETRY_ATTACH -> {
                val discovered = evidence.discoveredSessionId
                if (discovered <= 0) return
                omegaRetryAttempts.remove(discovered)
                omegaLastAttemptMs.remove(discovered)
                val attached = tryAttachDiscoveredSession()
                if (attached) routeBDoctor.noteRepairExecuted(RouteBRepair.RETRY_ATTACH, discovered)
                else Log.w(TAG, "Doctor Ruta B: reintento de acople a sesión $discovered falló (backoff; se reintentará)")
            }
            RouteBRepair.RESET_ORPHAN_DETECTOR -> {
                orphanBeaconState = OrphanBeaconState(-1, 0)
                routeBDoctor.resetOrphanCounters()
                Log.i(TAG, "Doctor Ruta B: detector de huérfanos reseteado (línea base nueva)")
            }
            RouteBRepair.NONE, RouteBRepair.REPORT_ONLY -> Unit
        }
    }

    @Synchronized
    internal fun scanActivePlaybackSessions(): Int {
        // F4b — Puerta cerrada (selector en Ruta A): el sondeo no abre
        // nada. El conjunto de sesiones en reproducción no se actualiza
        // (el bucle de huérfano es moot sin sesión acoplada).
        if (!routeBAttachEnabled) return 0
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return 0
        val am = audioManager ?: return 0
        val configs: List<AudioPlaybackConfiguration> =
            runCatching { am.activePlaybackConfigurations }.getOrNull() ?: return 0
        if (configs.isEmpty()) {
            // v2.5.386 — sin configs no hay nada sonando: el conjunto de
            // sesiones en reproducción queda vacío (el bucle de huérfano
            // usa isMusicActive() como respaldo, que aquí es false).
            activePlayingSessionIds = emptySet()
            return 0
        }
        var opened = 0
        var reflected = 0
        var anonymized = 0
        // v2.5.386 — sesiones sonando AHORA (playerState STARTED por reflexión),
        // para el bucle de huérfano: un beacon congelado solo es orfandad si la
        // sesión sigue sonando; en pausa los frames congelados son lo esperado.
        val playing = mutableSetOf<Int>()
        for (config in configs) {
            val sessionId = reflectSessionId(config)
            if (!isUsableSessionId(sessionId)) { anonymized++; continue }
            reflected++
            if (reflectIsPlaying(config)) playing.add(sessionId)
            val uid = reflectClientUid(config)
            val pkg = resolvePackageForUid(uid)
            // FASE A — sesión propia excluida (ver isExcludedOwnSession):
            // el escaneo ve la sesión de MÚSICA con ID real (las configs
            // propias no se anonimizan) y sin este filtro le enganchaba
            // omega = doble procesado. No cuenta como sesión abierta.
            // v2.5.531: también se excluye por ID publicado (SET_OWN_SESSION):
            // el paquete puede llegar null y el filtro de paquete no verla.
            if (OwnAudioSession.isOwn(sessionId)) {
                Log.d(TAG, "scanActivePlaybackSessions: sesión propia $sessionId omitida por ID publicado (puente, solo-telemetría)")
                continue
            }
            if (isExcludedOwnSession(pkg, context.packageName)) {
                Log.d(TAG, "scanActivePlaybackSessions: sesión propia $sessionId omitida (Ruta A local, sin efectos globales)")
                continue
            }
            if (!activeSessions.containsKey(sessionId)) {
                openSession(sessionId, pkg)
                opened++
            }
        }
        activePlayingSessionIds = playing
        Log.i(TAG, "scanActivePlaybackSessions: ${configs.size} configs, $reflected con sessionId real, " +
            "$anonymized anonimizadas (-1/0), $opened sesiones abiertas por sondeo")
        // v2.5.380 — ELIMINADO el fallback a omega global (sesión 0).
        // CAUSA RAÍZ del muteo de YTM (2026-11-10 00:08 CST, reproducible):
        // cuando el sondeo no ve sessionIds reales (anonimizados) y ningún
        // omega está acoplado, el fallback creaba el omega global en la
        // sesión 0 (AudioOut_15, donde suena YTM). Ese efecto NUNCA procesa
        // frames en este G85 (beacon frames=0, magic vacío) y su creación
        // deja a YTM sin audio (sigue "reproduciendo" sin sonido) aunque el
        // efecto ni siquiera se acople a la sesión real. La sesión 0 no
        // procesa nada de todos modos, así que el global no aporta nada y
        // solo rompe el audio. La vía correcta es el descubrimiento por
        // daemon (tryAttachDiscoveredSession); si no hay sesión descubierta,
        // NO se crea ningún efecto (fail-closed: YTM sigue sonando sin DSP
        // en vez de quedarse mudo).
        // v2.5.486 — Barrido de sesiones muertas (fuga de instancias del
        // efecto, 2026-11-20): el sondeo ABRE una sesión por cada config
        // que ve, pero nada cerraba las que desaparecen del sondeo (Qobuz
        // abre sesión nueva por rola y libera la vieja). Cada sesión
        // muerta retenía su efecto omega en AudioFlinger (0 clientes) y
        // agotaba el presupuesto del APM (512 KB / 128 KB por instancia =
        // 4): el acople a la sesión viva fallaba con "memory limit
        // exceeded" (Error -3). El barrido cierra las sesiones de
        // activeSessions cuya config ya no aparece en el sondeo. Fail-closed:
        // si el sondeo no devolvió ningún sessionId real (todo anonimizado),
        // no se cierra nada (no se puede probar qué sesión murió). La sesión
        // acoplada descubierta la gestionan el attach/orphan, no el barrido.
        // El cierre tiene gracia de 2 s (closeSession): si la sesión
        // reaparece en el próximo sondeo, el cierre se cancela.
        if (reflected > 0) {
            val liveIds = configs.mapNotNullTo(mutableSetOf()) { cfg ->
                reflectSessionId(cfg).takeIf(::isUsableSessionId)
            }
            for (sid in activeSessions.keys.toList()) {
                if (sid == discoveredAttachedSessionId) continue
                if (!liveIds.contains(sid)) {
                    Log.i(TAG, "scanActivePlaybackSessions: sesión $sid sin config en el sondeo — cerrando (fuga de instancia)")
                    closeSession(sid)
                }
            }
        }
        return opened
    }

    private fun probeStatus(fx: SessionEffects): Int {
        val probe: android.media.audiofx.AudioEffect = fx.omega ?: fx.equalizer ?: fx.bassBoost
            ?: fx.virtualizer ?: fx.loudness ?: fx.dynamics ?: fx.reverb
            ?: return EffectLiveness.SUCCESS   // sin efectos creados: nada que sondear
        return runCatching { probe.setEnabled(true) }.getOrDefault(EffectLiveness.DEAD)
    }

    /** Devuelve cuantas sesiones se recrearon. */
    @Synchronized
    internal fun recoverDeadSessions(): Int {
        // F4b — Puerta cerrada (selector en Ruta A): no se recrea nada;
        // las sesiones ya están sueltas por el detach del selector.
        if (!routeBAttachEnabled) return 0
        var recovered = 0
        for ((sid, fx) in activeSessions.entries.toList()) {
            val status = probeStatus(fx)
            if (EffectLiveness.isAlive(status)) continue
            Log.w(TAG, "Sesion $sid: efecto muerto (status=$status) — recreando tras reinicio de audioserver")
            val pkg = fx.sourcePackage
            // 518-QOBUZ — liberación INMEDIATA, no con gracia: closeSession()
            // programa el release a 2 s y el openSession() de la línea
            // siguiente lo CANCELA (pendingClose.remove().cancel(false)) y
            // sale temprano por containsKey — la "recuperación" era un
            // no-op que dejaba los objetos muertos en activeSessions y el
            // contador recovered++ mentía. Con closeSessionNow() la sesión
            // queda realmente liberada y openSession() crea efectos nuevos.
            closeSessionNow(sid)
            openSession(sid, pkg)
            recovered++
        }
        if (recovered > 0) republishOmegaEq()
        return recovered
    }

    // ── Reintento de attach Omega (Ruta B) ────────────────────────────────────
    /**
     * Intenta crear el efecto Omega en una sesión YA ABIERTA que quedó sin él
     * (efectos stock). Si tiene éxito, libera los efectos stock (para no
     * duplicar procesado: en una sesión con omega los stock van en bypass por
     * diseño, ver openSession) y deja la sesión acoplada al efecto nativo.
     * Si falla, registra la causa real y deja la sesión como estaba (stock),
     * para que el watchdog lo reintente con backoff.
     *
     * @return true si el efecto quedó acoplado (o ya lo estaba), false si no
     *         se pudo crear.
     */
    @Synchronized
    fun tryAttachOmega(sessionId: Int, alreadyReserved: Boolean = false): Boolean {
        // F4b — Puerta cerrada (selector en Ruta A): no se crea omega.
        if (!routeBAttachEnabled) return false
        // F5 — Guarda anti-loop (Rol 3): sin reserva no hay attach (el
        // camino descubierto ya reservó y pasa alreadyReserved=true para
        // no consumir dos reservas en el mismo ciclo; el reintento del
        // watchdog reserva aquí). El circuito abierto corta el intento
        // sin tocar el binder.
        val nowMs = System.currentTimeMillis()
        if (!alreadyReserved && !reattachGuard.tryReserveAttach(sessionId, nowMs)) return false
        if (reattachGuard.isCircuitOpen(sessionId, nowMs)) return false
        val fx = activeSessions[sessionId] ?: return false
        if (fx.omega != null) {
            omegaRetryAttempts.remove(sessionId)
            omegaLastAttemptMs.remove(sessionId)
            reattachGuard.noteAttachSuccess(sessionId)
            return true
        }
        val omega = createOmegaEffect(sessionId) ?: run {
            val attempts = (omegaRetryAttempts[sessionId] ?: 0) + 1
            omegaRetryAttempts[sessionId] = attempts
            omegaLastAttemptMs[sessionId] = System.currentTimeMillis()
            if (reattachGuard.noteAttachFailure(sessionId, nowMs)) {
                Log.w(TAG, "tryAttachOmega: circuito ABIERTO para sesión $sessionId tras ${ROUTE_B_MAX_CONSECUTIVE_ATTACH_FAILURES} fallos consecutivos — sin reintentos 60 s (corte duro anti-loop)")
            }
            Log.d(TAG, "Omega no disponible en sesión $sessionId (intento $attempts, " +
                "próximo reintento en ${OmegaAttachBackoff.delayMs(attempts)} ms)")
            return false
        }
        // Éxito: liberar los stock (el diseño es omega-solo por sesión) y
        // acoplar el efecto nativo.
        releaseEffects(fx)
        activeSessions[sessionId] = fx.copy(
            equalizer = null, bassBoost = null, virtualizer = null,
            loudness = null, dynamics = null, reverb = null, omega = omega
        )
        omegaRetryAttempts.remove(sessionId)
        omegaLastAttemptMs.remove(sessionId)
        reattachGuard.noteAttachSuccess(sessionId)
        applyProfileToSession(sessionId, activeProfile)
        republishOmegaEq()
        Log.i(TAG, "Sesión $sessionId acoplada a libomega_effect nativo por reintento " +
            "(efectos stock liberados para no duplicar procesado)")
        // Ruta B confirmada: avisar al selector para que re-evalúe el backend
        // y detenga el fallback local sin esperar al ciclo de 10 s.
        AudioBackendSelector.notifyOmegaAttached()
        return true
    }

    /**
     * Pase del watchdog: reintenta crear Omega en cada sesión viva sin efecto,
     * respetando el backoff por sesión. Devuelve cuántas sesiones se acoplaron.
     */
    @Synchronized
    internal fun retryOmegaAttachForSessions(): Int {
        // F4b — Puerta cerrada (selector en Ruta A): no se reintenta nada.
        if (!routeBAttachEnabled) return 0
        val now = System.currentTimeMillis()
        var attached = 0
        for ((sid, fx) in activeSessions.entries.toList()) {
            if (fx.omega != null) continue
            val attempts = omegaRetryAttempts[sid] ?: 0
            val last = omegaLastAttemptMs[sid] ?: 0L
            if (now - last < OmegaAttachBackoff.delayMs(attempts)) continue
            if (tryAttachOmega(sid)) attached++
        }
        return attached
    }

    // ── F4b (v2.5.512, Lote 6) — Detach SINCRONO de Ruta B ─────────────
    // Diferencia con closeSession(): la gracia de 2 s (anti-flapping
    // 2.5.474) es correcta para un cierre por broadcast, pero el
    // selector necesita la liberación AHORA y CONFIRMADA antes de
    // activar la ruta nueva. closeSessionNow() cancela el cierre
    // pendiente (si lo hay) y libera de inmediato, en el hilo que
    // llama (hilo de control del selector, nunca audio).
    @Synchronized
    internal fun closeSessionNow(audioSession: Int) {
        pendingClose.remove(audioSession)?.cancel(false)
        activeSessions.remove(audioSession)?.let { releaseEffects(it) }
        omegaRetryAttempts.remove(audioSession)
        omegaLastAttemptMs.remove(audioSession)
        if (!isVideoStreamingActive) ContentProfileEngine.noteSource(null, false)
        Log.i(TAG, "Sesión $audioSession cerrada AHORA (selector, sin gracia)")
    }

    /**
     * F4b — Teardown LIMPIO de Ruta B (condición 3 del consejo).
     *
     * Orden (inverso al arranque; el arranque acopla global → sesión
     * descubierta → escáner):
     *  1. Puerta de attach OFF (defensivo: aunque el selector ya la
     *     cerró, el detach implica desactivación; reabrirla es
     *     explícito vía setRouteBAttachEnabled(true)).
     *  2. Cancelar todos los cierres pendientes (gracia 2 s): no debe
     *     quedar ningún release programado que toque el estado después.
     *  3. Liberar TODAS las sesiones AHORA (detach explícito +
     *     release + nulling: el mapa pierde la referencia; los objetos
     *     AudioEffect quedan sin dueño en el proceso).
     *  4. Liberar el omega global (sesión 0, preexistente).
     *  5. Reset del estado de sesión ACOPLADA descubierta y de la
     *     guarda de huérfano (las "referencias cruzadas" del lado app:
     *     si discoveredAttachedSessionId quedara apuntando a una sesión
     *     muerta, el watchdog re-acoplaría en ≤3 s; si la guarda de
     *     huérfano quedara, bloquearía un attach futuro legítimo).
     *     lastDiscoveredSessionId NO se resetea: es evidencia fresca
     *     del daemon, se refresca en cada GET_STATUS.
     *  6. Verificación local: cero instancias omega. El daemon NO
     *     guarda referencias a nuestros AudioEffect (su descubrimiento
     *     es por dumpsys, no por handle): no hay nada que soltar en el
     *     daemon; lo que se confirma es que del lado app no queda
     *     sesión viva, listener (el receiver pasa por openSession, ya
     *     cerrado por la puerta) ni referencia que re-enganche.
     *
     * Se liberan también los efectos STOCK de las sesiones (no solo
     * omega): en Ruta A la captura es el único procesado; un EQ/Bass
     * stock sobre la misma sesión sería doble procesado con la
     * captura (el manager entero es el lado B, no solo omega).
     *
     * @return informe con la confirmación local (verifiedLocalClean).
     * La confirmación del beacon (efecto quieto en audioserver) la
     * hace el selector aparte, con su propio tope.
     */
    @Synchronized
    fun detachRouteBNow(): RouteBDetachReport {
        routeBAttachEnabled = false
        val sessions = activeSessions.keys.toList()
        for (sid in sessions) closeSessionNow(sid)
        val detached = sessions.size
        val hadGlobal = globalOmega != null
        releaseGlobalOmega()
        omegaRetryAttempts.clear()
        omegaLastAttemptMs.clear()
        discoveredAttachedSessionId = 0
        detachedOrphanSessionId = 0
        detachedOrphanSessionAtMs = 0
        orphanBeaconState = OrphanBeaconState(-1, 0)
        // F5 — teardown limpio también de la guarda anti-loop: el
        // próximo arranque de Ruta B no hereda fallos, circuitos ni
        // reservas del ciclo anterior.
        reattachGuard.reset()
        lastDiscoveredGen = 0
        ContentProfileEngine.noteSource(null, false)
        val remaining = omegaAttachedCount
        Log.i(
            TAG,
            "Ruta B desmontada por el selector: $detached sesiones liberadas, " +
                "global=${if (hadGlobal) "sí" else "no"}, omega restantes=$remaining"
        )
        return RouteBDetachReport(
            detachedSessions = detached,
            hadGlobalOmega = hadGlobal,
            omegaRemaining = remaining,
            verifiedLocalClean = remaining == 0
        )
    }

    // ── Cierra y libera efectos de una sesión ─────────────────────────────────
    fun closeSession(audioSession: Int) {
        // FIX 2.5.474 — Gracia anti-flapping (ver pendingClose): no liberar
        // de inmediato. Si la sesión ya tiene un cierre pendiente, no
        // reprogramar; si no está activa, no hay nada que cerrar.
        if (!activeSessions.containsKey(audioSession)) return
        if (pendingClose.containsKey(audioSession)) return
        Log.i(TAG, "Sesión $audioSession cerrando (gracia ${CLOSE_GRACE_MS} ms: si reabre, no se libera)")
        // F5a — la gracia se programa en el executor del watchdog (que
        // ensureWatchdog() re-crea si murió). Sin executor, cierre
        // inmediato: no dejar la sesión colgada por no poder programar.
        ensureWatchdog()
        val exec = watchdogExecutor
        if (exec == null || exec.isShutdown || exec.isTerminated) {
            Log.w(TAG, "Sesión $audioSession: sin executor del watchdog — cierre inmediato (sin gracia)")
            activeSessions.remove(audioSession)?.let { releaseEffects(it) }
            omegaRetryAttempts.remove(audioSession)
            omegaLastAttemptMs.remove(audioSession)
            if (!isVideoStreamingActive) ContentProfileEngine.noteSource(null, false)
            return
        }
        val future = exec.schedule({
            pendingClose.remove(audioSession)
            activeSessions.remove(audioSession)?.let { releaseEffects(it) }
            omegaRetryAttempts.remove(audioSession)
            omegaLastAttemptMs.remove(audioSession)
            // El origen (video/streaming) del perfil por contenido debe seguir a las
            // sesiones vivas: al cerrar la última de video ya no se debe seguir en MOVIE.
            if (!isVideoStreamingActive) ContentProfileEngine.noteSource(null, false)
            Log.i(TAG, "Sesión $audioSession cerrada")
        }, CLOSE_GRACE_MS, java.util.concurrent.TimeUnit.MILLISECONDS)
        pendingClose[audioSession] = future
    }

    // ── Aplica un perfil a todas las sesiones activas ─────────────────────────
    /**
     * SAFMUS valida los límites antes de enviar el perfil a los AudioEffects existentes.
     * No crea una ruta DSP nueva: normaliza la propuesta y conserva el dueño actual de la sesión.
     */
    private fun safmusBoundedInt(value: Int, min: Int, max: Int, fallback: Int = min): Int =
        SafmusUniversalKernel.sanitizeControlValue(value.toFloat(), min.toFloat(), max.toFloat())
            ?.toInt() ?: fallback

    private fun validateProfileWithSafmus(profile: IvannaEffectProfile): IvannaEffectProfile {
        val eq = IntArray(10) { i ->
            safmusBoundedInt(profile.eqBands.getOrElse(i) { 0 }, -1500, 1500, 0)
        }
        val threshold = SafmusUniversalKernel.sanitizeControlValue(
            profile.compThresholdDb, -60f, 0f
        ) ?: -18f
        val ratio = SafmusUniversalKernel.sanitizeControlValue(
            profile.compRatio, 1f, 20f
        ) ?: 2.2f
        return profile.copy(
            eqBands = eq,
            bassStrength = safmusBoundedInt(profile.bassStrength.toInt(), 0, 1000, 420).toShort(),
            virtualizerStrength = safmusBoundedInt(profile.virtualizerStrength.toInt(), 0, 1000, 380).toShort(),
            loudnessGainMb = safmusBoundedInt(profile.loudnessGainMb, 0, 1000, 80),
            compThresholdDb = threshold,
            compRatio = ratio,
            reverbRoomLevelMb = safmusBoundedInt(profile.reverbRoomLevelMb, -9000, 0, -9000),
            reverbDecayTimeMs = safmusBoundedInt(profile.reverbDecayTimeMs, 100, 20_000, 1000),
            reverbReflectionsLevelMb = safmusBoundedInt(profile.reverbReflectionsLevelMb, -9000, 1000, -9000)
        )
    }

    @Synchronized
    fun applyProfile(profile: IvannaEffectProfile) {
        activeProfile = validateProfileWithSafmus(profile)
        // Selecting a preset clears transient controls, preserving independent ISO compensation.
        tuning = tuning.copy(live = null, safSigma = null, trebleMb = 0, bassStrength = null, loudnessReliefMb = 0)
        runCatching { EffectProfileStore.save(context, activeProfile) }
            .onFailure { Log.w(TAG, "No se pudo guardar el perfil", it) }
        reapplySessions()
    }

    @Synchronized
    fun adjustLiveParams(eqGainDb: Float, stereoWidth: Float, compThresholdDb: Float, compRatio: Float) {
        val next = EffectTuningPolicy.live(eqGainDb, stereoWidth, compThresholdDb, compRatio)
        if (next == tuning.live) return
        tuning = tuning.copy(live = next)
        reapplySessions()
    }

    /** Called on output changes as well as parameter changes; stock virtualization obeys line-out. */
    @Synchronized
    fun refreshOutputRoute() = reapplySessions(spatialOnly = true)

    private fun reapplySessions(spatialOnly: Boolean = false) {
        activeSessions.keys.forEach { applyProfileToSession(it, activeProfile, spatialOnly) }
        republishOmegaEq()
    }

    /**
     * v2.5.198: con el efecto nativo (omega) los efectos stock van en bypass, asi que elegir un perfil o
     * mover ISO/SAF/EQ en vivo no cambiaba nada audible: solo el calibrador ISO escribia SET_EQ_BANDS.
     * Ahora la MISMA curva compuesta que recibe el Equalizer stock se publica al daemon. Si el daemon no
     * esta conectado no se afirma nada (devuelve false y queda en el log); el EQ stock sigue como antes.
     */
    @Synchronized
    fun republishOmegaEq(): Boolean {
        // 0038+0040 Parche D: con todo apagado (neutral-off), no emitir
        // SET_EQ_BANDS al daemon (la curva negativa es el "cono de cartón").
        if (EffectsOffTransition.isNeutralOffActive()) return false
        if (!com.ivanna.omega.magisk.OmegaEngineBridge.isConnected) return false
        val curve = EffectTuningPolicy.curve(activeProfile.eqBands, tuning, video = isVideoStreamingActive)
        val gains = EffectTuningPolicy.omegaBandsDb(curve)
        val arr = org.json.JSONArray().apply { gains.forEach { put(it.toDouble()) } }
        val ok = com.ivanna.omega.magisk.OmegaEngineBridge.sendCommand(org.json.JSONObject().apply {
            put("action", "SET_EQ_BANDS"); put("gains", arr); put("timestamp", System.currentTimeMillis())
        })
        Log.i(TAG, "Perfil -> daemon SET_EQ_BANDS ${if (ok) "enviado" else "FALLO"}: ${gains.joinToString { "%.1f".format(it) }}")
        return ok
    }

    // ── Ajustes puntuales de voz sin cambiar de perfil completo ────────────────
    /**
     * FIX (bug real reportado por el flanco de integración cruzada, ver
     * AGENT_CLAIMS.md): "bass_boost"/"treble_reduce"/"auto_optimize" caían
     * al else de VoiceController ("comando desconocido") mientras
     * IvannaDSPOrchestrator.executeCommand() confirmaba applied=true
     * hardcodeado, sin leer ningún resultado real — IVANNA le decía al
     * usuario "graves potenciados" sin que el audio cambiara una sola vez.
     *
     * BassBoost.setStrength(): el efecto ya se creaba por sesión
     * (createBassBoost) pero su intensidad nunca se ajustaba desde ningún
     * punto del código — otro bug del mismo patrón, encontrado en esta
     * misma auditoría (fx.bassBoost confirmado sin ningún .setStrength()
     * real en todo el archivo antes de este fix).
     */
    @Synchronized
    fun boostBass(strength: Short = 700) {
        tuning = tuning.copy(bassStrength = strength.toInt().coerceIn(0, BASS_STRENGTH_CAP.toInt()))
        reapplySessions()
    }

    /**
     * Alivio real de clipping antes de reforzar graves: reduce la ganancia
     * del LoudnessEnhancer ya abierto en cada sesión (mismo mecanismo real
     * usado en el resto de esta clase — toca el AudioEffect en vivo, no
     * calcula nada nuevo). Se llama desde VoiceController "clip_relief",
     * usado por el flujo "bass_boost_safe" de IvannaCognitiveCore cuando
     * ya hay clipping detectado (ver AgentState.health.clipCountDelta).
     *
     * @param reductionMb cuánto bajar el targetGain del LoudnessEnhancer,
     *                     en mB (100 mB = 1 dB). 300 mB (~3 dB) es
     *                     suficiente margen para absorber el boost de
     *                     graves sin percibirse como un "bajón" de volumen.
     */
    @Synchronized
    fun relieveClipping(reductionMb: Int = 300) {
        tuning = tuning.copy(loudnessReliefMb =
            (tuning.loudnessReliefMb + reductionMb.coerceIn(0, 1000)).coerceAtMost(1000))
        reapplySessions()
    }

    /** Android no tiene un efecto "Treble" dedicado equivalente a BassBoost
     *  — se usa el Equalizer real ya abierto, con offset negativo en las
     *  últimas 2 bandas (agudas) del perfil activo, sin tocar el resto. */
    @Synchronized
    fun reduceTreble(offsetDb: Float = -6f) {
        val cut = if (offsetDb.isFinite()) (offsetDb.coerceIn(-18f, 0f) * 100f).toInt() else 0
        tuning = tuning.copy(trebleMb = cut)
        reapplySessions()
    }

    /** Reset transient adjustments without baking them into the base profile. */
    @Synchronized
    fun autoOptimize() {
        tuning = tuning.copy(live = null, safSigma = null, trebleMb = 0, bassStrength = null, loudnessReliefMb = 0)
        reapplySessions()
    }

    /** Absolute SAF overlay: repeated polling cannot accumulate gain or undo the user's controls. */
    @Synchronized
    fun applySafState(diagnostics: FloatArray) {
        val sigma = diagnostics.getOrNull(3)?.takeIf { it.isFinite() }?.coerceIn(0f, 1f) ?: return
        if (sigma == tuning.safSigma) return
        tuning = tuning.copy(safSigma = sigma)
        reapplySessions(spatialOnly = true)
    }

    // ── Cierra todas las sesiones ─────────────────────────────────────────────

    /** Libera todos los AudioEffect activos. Llamar en onTerminate(). */
    fun releaseAll() {
        activeSessions.values.forEach {
            releaseEffects(it)
        }

        activeSessions.clear()
        omegaRetryAttempts.clear()
        omegaLastAttemptMs.clear()
        releaseGlobalOmega()   // v2.5.375: liberar también el omega global (sesión 0)
        ContentProfileEngine.noteSource(null, false)

        Log.i(
            TAG,
            "Todas las sesiones liberadas"
        )
    }

    // ─────────────────────────────────────────────────────────────────────────
    @Synchronized
    private fun applyProfileToSession(sessionId: Int, profile: IvannaEffectProfile, spatialOnly: Boolean = false) {
        val fx = activeSessions[sessionId] ?: return
        val state = tuning
        val route = AudioRouteManager.detectOutputRoute()
        val lineOut = runCatching {
            ExternalStereoPolicy.usesExternalSpeakers(route,
                com.ivanna.omega.ui.SpatialAudioPrefs.load(context).externalStereoLineOut)
        }.getOrDefault(false)
        val virtualAllowed = !fx.isVideo && !lineOut && route != OutputRoute.SPEAKER && route != OutputRoute.UNKNOWN
        // Each effect is independent: an unsupported EQ band must not skip the final limiter.
        fun apply(name: String, action: () -> Unit) {
            runCatching(action).onFailure { Log.w(TAG, "$name en sesión $sessionId: ${it.message}") }
        }
        apply("EQ") {
            fx.equalizer?.let { eq ->
                if (!eq.enabled) return@let
                val centers = IntArray(eq.numberOfBands.toInt()) { eq.getCenterFreq(it.toShort()) }
                val range = eq.bandLevelRange
                val curve = EffectTuningPolicy.curve(profile.eqBands, state, fx.isVideo)
                val targets = EffectTuningPolicy.deviceBands(curve, centers,
                    range[0].toInt(), range[1].toInt())
                targets.forEachIndexed { i, gain -> eq.setBandLevel(i.toShort(), gain.toShort()) }
            }
        }
        apply("Virtualizer") {
            fx.virtualizer?.let {
                it.enabled = virtualAllowed
                if (it.strengthSupported) it.setStrength(EffectTuningPolicy.virtualizer(
                    profile.virtualizerStrength.toInt(), state, virtualAllowed, VIRT_STRENGTH_CAP.toInt()))
            }
        }
        if (!spatialOnly) {
            apply("BassBoost") {
                fx.bassBoost?.let { if (it.strengthSupported) it.setStrength(
                    EffectTuningPolicy.bass(profile.bassStrength.toInt(), state, BASS_STRENGTH_CAP.toInt())) }
            }
            apply("Reverb") {
                fx.reverb?.let {
                    // Existing stock reverb stays disabled; native/physical room stages own reverberation.
                    it.enabled = false
                    it.setRoomLevel(profile.reverbRoomLevelMb.toShort())
                    it.setDecayTime(profile.reverbDecayTimeMs)
                    it.setReflectionsLevel(profile.reverbReflectionsLevelMb.toShort())
                }
            }
            apply("Loudness") {
                fx.loudness?.setTargetGain(EffectTuningPolicy.loudness(profile.loudnessGainMb, state,
                    fx.dynamics != null, LOUDNESS_CAP_WITH_LIMITER_MB))
            }
            val live = state.live
            applyDynamicsProfile(fx.dynamics, if (live == null) profile else profile.copy(
                compThresholdDb = live.thresholdDb, compRatio = live.ratio))
        }
    }

    private fun applyDynamicsProfile(dyn: DynamicsProcessing?, profile: IvannaEffectProfile) {
        if (dyn == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.P) return
        runCatching {
            // FIX (pumping + imagen estereo desbalanceada): antes solo se configuraba
            // el canal 0 (el derecho pasaba sin compresion), con rodilla dura 0 dB,
            // ataque 5 ms (modula los graves = bombeo) y sin limitador. Ahora:
            // ambos canales con la misma curva, rodilla suave, ataque/release lentos
            // y un limiter de seguridad a -1.5 dBFS como ultima etapa de la sesion.
            val band = DynamicsProcessing.MbcBand(
                true,                                         // enabled
                20000f,                                       // cutoff: banda unica full-range
                12f,                                          // attack ms
                160f,                                         // release ms
                profile.compRatio.coerceIn(1f, 6f),           // ratio
                profile.compThresholdDb.coerceIn(-40f, 0f),   // threshold dBFS
                8f,                                           // knee dB (suave)
                -90f,                                         // noise gate off
                1f,                                           // expander off
                0f,                                           // preGain
                0f                                            // postGain: sin make-up
            )
            dyn.setMbcBandAllChannelsTo(0, band)
            val limiter = DynamicsProcessing.Limiter(
                true, true, 0,
                1f,       // attack ms
                60f,      // release ms
                20f,      // ratio ~ brickwall
                -1.5f,    // threshold dBFS
                0f        // postGain
            )
            dyn.setLimiterAllChannelsTo(limiter)
            dyn.setEnabled(true)
        }.onFailure { Log.w(TAG, "Error aplicando Dynamics a la sesión", it) }
    }

    // ─── Creadores con manejo de error (muchos dispositivos no soportan todos) ─

    /**
     * AUDIT FIX: instancia el efecto IVANNA Omega por UUID sobre la sesión.
     * Tipo nulo (UUID 0) + uuid propio es el patrón estándar para efectos
     * custom registrados vía audio_effects.conf/xml (módulo Magisk soundfx).
     * Nombre de clase completo: la interface com.ivanna.omega.audio.effects
     * .AudioEffect ensombrece la clase del SDK en este paquete de imports.
     * Devuelve null —sin ruido— si la librería no está instalada (no-root).
     */
    private fun createOmegaEffect(session: Int): android.media.audiofx.AudioEffect? = runCatching {
        // FIX (build 2026-08-10): el constructor AudioEffect(UUID, UUID, Int, Int)
        // existe en el framework en runtime pero es package-private en los SDK
        // stubs de compileSdk 35 → "Cannot access '<init>': it is package-private".
        // Patrón estándar de la industria para efectos custom (ViPER4Android,
        // JamesDSP): invocarlo por reflection sobre la clase real del runtime.
        val ctor = android.media.audiofx.AudioEffect::class.java.getConstructor(
            java.util.UUID::class.java,
            java.util.UUID::class.java,
            Int::class.javaPrimitiveType!!,
            Int::class.javaPrimitiveType!!
        )
        ctor.newInstance(
            EFFECT_TYPE_NULL_UUID,
            OMEGA_EFFECT_UUID,
            0,          // prioridad: el control de parámetros va por el bus SHM
            session
        ).also { it.enabled = true }
    }.onFailure {
        // La causa real viene envuelta en InvocationTargetException con mensaje
        // null; loguear solo it.message ocultaba el diagnóstico (el 07 solo
        // veía "null"). omegaRootCauseMessage desenrolla hasta la causa raíz.
        // v2.5.374: se clasifica el fallo (ver classifyOmegaFailure) para
        // que un -38 (inserción rechazada) o un -3 genérico queden visibles
        // y accionables en vez de un "-3" opaco. El reintento con backoff lo
        // hace el watchdog (retryOmegaAttachForSessions); aquí solo se
        // registra la causa, sin crashear.
        val kind = classifyOmegaFailure(it)
        lastOmegaFailureKind = kind
        Log.d(TAG, "Omega effect no disponible en sesión $session: ${omegaRootCauseMessage(it)} [$kind] ${omegaFailureHint(kind)} " +
            "(si el módulo está instalado, el HAL de efectos no conoce el UUID — ver docs/RUTA_B_DAEMON_FIX.md)")
    }.getOrNull()

    private fun createEqualizer(session: Int): Equalizer? = runCatching {
        Equalizer(Int.MAX_VALUE, session).also { it.enabled = true }
    }.getOrNull()

    private fun createBassBoost(session: Int): BassBoost? = runCatching {
        BassBoost(Int.MAX_VALUE, session).also { it.enabled = true }
    }.getOrNull()

    private fun createVirtualizer(session: Int): Virtualizer? = runCatching {
        Virtualizer(Int.MAX_VALUE, session).also { it.enabled = true }
    }.getOrNull()

    // FIX (RIR sin root): EnvironmentalReverb es el equivalente estándar de
    // Android a una respuesta de sala — sin convolución con IR medida real
    // (eso vive solo en el motor nativo del daemon, root-only), pero con los
    // mismos parámetros conceptuales: nivel de sala, decaimiento RT60,
    // primeras reflexiones. Disponible sin root desde API 9.
    private fun createEnvironmentalReverb(session: Int): EnvironmentalReverb? = runCatching {
        // En reposo por defecto para evitar eco tipo canyon en películas / llamadas.
        EnvironmentalReverb(Int.MAX_VALUE, session).also { it.enabled = false }
    }.getOrNull()

    private fun createLoudness(session: Int): LoudnessEnhancer? = runCatching {
        LoudnessEnhancer(session).also { it.enabled = true }
    }.getOrNull()

    private fun createDynamics(session: Int, isVideo: Boolean = false): DynamicsProcessing? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) return null
        return runCatching {
            val variant = if (isVideo) {
                DynamicsProcessing.VARIANT_FAVOR_TIME_RESOLUTION
            } else {
                DynamicsProcessing.VARIANT_FAVOR_FREQUENCY_RESOLUTION
            }
            val frameDuration = if (isVideo) 0.5f else 2.5f
            val config = DynamicsProcessing.Config.Builder(
                variant,
                2,    // canales
                false, 0,   // sin preEQ
                true,  1,   // MBC: 1 banda (compresor broadband)
                false, 0,   // sin postEQ
                true         // limiter de seguridad (ultima etapa de la sesion)
            ).setPreferredFrameDuration(frameDuration).build()
            DynamicsProcessing(Int.MAX_VALUE, session, config).also { it.enabled = true }
        }.getOrNull()
    }
}
