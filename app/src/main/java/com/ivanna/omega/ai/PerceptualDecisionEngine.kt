package com.ivanna.omega.ai
import com.ivanna.omega.ai.SAFCore

import com.ivanna.omega.audio.RouteBOutput
import com.ivanna.omega.audio.FusedBrainMode
import com.ivanna.omega.magisk.OmegaEngineBridge
import com.ivanna.omega.saf.SaFRoomBridge
// coerceIn is stdlib — no import needed

/**
 * Decide spatialMode con histéresis para evitar parpadeo en el borde del umbral.
 * FIX (2026-10-24): antes era un `when` sin estado — con spatialWidth
 * rondando 0.9-0.95 por defecto (immersión alta × spatialPreference=1.2),
 * cualquier micro-fluctuación de telemetría hacía que el modo nunca se
 * "asentara" en 3D_SURROUND de forma visible para el usuario, y una sesión
 * real con immersión/perfil ligeramente más bajos de lo esperado se quedaba
 * permanentemente en STEREO_NEUTRAL sin margen de recuperación. Función pura
 * y testeable en host — ver PerceptualDecisionEngineTest.
 */
object SpatialModeHysteresis {
    const val SURROUND_ENTER = 0.85f
    const val SURROUND_EXIT = 0.75f
    const val HOLOGRAM_ENTER = 1.3f
    const val HOLOGRAM_EXIT = 1.2f

    fun next(spatialWidth: Float, previous: String): String = when (previous) {
        "3D_HOLOGRAM" -> if (spatialWidth >= HOLOGRAM_EXIT) "3D_HOLOGRAM" else next(spatialWidth, "3D_SURROUND")
        "3D_SURROUND" -> when {
            spatialWidth >= HOLOGRAM_ENTER -> "3D_HOLOGRAM"
            spatialWidth >= SURROUND_EXIT -> "3D_SURROUND"
            else -> "STEREO_NEUTRAL"
        }
        else -> when {
            spatialWidth >= HOLOGRAM_ENTER -> "3D_HOLOGRAM"
            spatialWidth >= SURROUND_ENTER -> "3D_SURROUND"
            else -> "STEREO_NEUTRAL"
        }
    }
}

/**
 * F3b (v2.5.512) — Puerta ÚNICA de escritura del cerebro sobre sus 7 campos.
 *
 * Función pura (sin Android, sin socket): el cerebro solo puede despachar
 * en modo AUTO y con la cadena encendida. En MANUAL el cerebro observa
 * (la decisión se calcula y se muestra) pero NO actúa: ni el poll de
 * 500 ms ni setAggressiveness ni ningún otro llamador de dispatchDecision
 * deben enviar nada. La puerta vive aquí para que TODOS los callers la
 * compartan — un solo `if`, no un guard copiado en cada sitio — y para
 * poder unit-testearla en host (PerceptualBrainModeTest).
 *
 * La fuente del modo es UNA sola: FusedControls.brain.mode, persistido
 * en ParameterStore ("fused_brain_mode", default AUTO). Esta puerta NO
 * guarda modo: solo lo recibe.
 */
object BrainWriteGate {
    fun mayDispatch(mode: FusedBrainMode, neutralOffActive: Boolean): Boolean =
        mode == FusedBrainMode.AUTO && !neutralOffActive
}

/**
 * F3b (v2.5.512) — Últimos 7 campos del cerebro EFECTIVAMENTE aplicados.
 *
 * Telemetría de solo lectura: dispatchDecision publica aquí el payload
 * mínimo SOLO cuando OmegaEngineBridge.sendCommand() devuelve true
 * (el daemon lo aceptó). Es el valor VIVO aplicado — no el calculado ni
 * el propuesto — y es lo que el panel de Fusión muestra en AUTO para
 * los 3 campos solapados (spatialWidth, compressor, harmonicGain) y en
 * la tarjeta NEURO·Ω para los 7. null = el cerebro aún no ha despachado
 * nada en esta sesión (la UI muestra "—", nunca un valor inventado).
 *
 * NO es un almacén de modo ni un escritor: nadie escribe el DSP desde
 * aquí; solo el cerebro publica y la UI lee.
 */
object BrainAppliedState {
    private val _fields = kotlinx.coroutines.flow.MutableStateFlow<Map<String, Float>?>(null)
    val fields: kotlinx.coroutines.flow.StateFlow<Map<String, Float>?> = _fields

    internal fun publish(fields: Map<String, Float>) {
        _fields.value = fields
    }
}

class PerceptualDecisionEngine {
    private var currentProfile: UserProfile = UserProfile()
    // FIX (fatiga temporal siempre 0): durationMin era constante 0f —
    // la componente temporal del fatigueWeight nunca contribuía.
    // Ahora se mide desde que se instanció el engine (inicio de sesión).
    private val sessionStartMs = System.currentTimeMillis()
    private var lastSpatialMode: String = "STEREO_NEUTRAL"

    fun updateProfile(profile: UserProfile) {
        this.currentProfile = profile
    }

    fun evaluate(snapshot: PerceptualSnapshot): DSPDecision {
        val fatigueFactor = snapshot.fatigue.coerceIn(0f, 1f)
        val immersionFactor = snapshot.immersion.coerceIn(0f, 1f)
        // FIX (2026-08-29, escala de unidades): iso226LoudnessDb tenía DOS
        // escalas incompatibles según el productor — PerceptualCortex lo
        // alimenta con LUFS reales (BS.1770, negativo, ~-60..0) y
        // PerceptualBrainEngine con pseudo-dBSPL positivo (80+rms*20).
        // Las fórmulas de abajo estaban calibradas para dBSPL (-84f,
        // coerceIn(0f,100f)) y con LUFS producían absurdos: envNoise=0 y
        // targetLoudness pegado al máximo -8 LUFS → el motor siempre subía
        // el volumen. El contrato queda normalizado a LUFS (la medición
        // real del pipeline); ver PerceptualBrainEngine/PerceptualCortex.
        val loudnessLufs = snapshot.iso226LoudnessDb.coerceIn(-70f, 0f)
        val maskingEff = snapshot.maskingEfficiency
        val dynRange = snapshot.dynamicRangeDb
        val confidence = snapshot.convNextConfidence.coerceIn(0f, 1f)
        val mood = snapshot.emotion.coerceIn(0f, 1f)
        // Duración real de la sesión en minutos — contribuye a la fatiga temporal.
        // El modelo de fatiga ITU-R BS.1770 considera que la fatiga auditiva
        // crece con el tiempo de exposición continua a niveles altos.
        val durationMin = (System.currentTimeMillis() - sessionStartMs) / 60_000f

        val aggress = currentProfile.aggressiveness

        // ISO 226 & ITU-R BS.1770 Equal Loudness & Fatigue Mitigation Calculation
        val fatigueWeight = (fatigueFactor * 0.6f + (durationMin / 120f).coerceIn(0f, 1f) * 0.4f) * currentProfile.fatigueSensitivity
        // Tope AUTO del consejo (DICTAMEN-CONSEJO-512.md, Rol 2): exciterRed
        // con clamp por preset — la fórmula va guiada por aggressiveness
        // (preset 0.0 conservador / 0.5 balanceado / 1.0 agresivo) y acotada,
        // nunca heurística libre sin tope.
        val exciterRed = (fatigueWeight * 0.6f * aggress + (1.0f - confidence) * 0.2f).coerceIn(EXCITER_RED_MIN, EXCITER_RED_MAX)
        // Tope AUTO del consejo (Rol 2): highCut [12000, 20000] Hz — nunca
        // por debajo de 12000, ni con fatiga fuerte.
        val highCut = if (fatigueWeight > 0.4f) (20000f - fatigueWeight * 5000f * aggress).coerceIn(HIGH_CUT_MIN_HZ, HIGH_CUT_MAX_HZ) else 20000f

        // Dynamic Range & Multiband Compressor target.
        // Tope AUTO del consejo (Rol 2): compressor con clamp por preset
        // (aggressiveness), acotado — nunca heurística libre sin tope.
        val compAmount = (0.25f + (1.0f - (dynRange / 24f).coerceIn(0f, 1f)) * 0.4f + fatigueWeight * 0.25f + aggress * 0.1f).coerceIn(COMPRESSOR_MIN, COMPRESSOR_MAX)

        // HRTF Spatial Width.
        // Tope AUTO del consejo (Rol 2): spatialWidth [0.75, 1.4]
        // (el rango anterior 0.5..2.0 era demasiado amplio).
        val spatialWidth = (immersionFactor * currentProfile.spatialPreference * (1.0f - fatigueWeight * 0.25f)).coerceIn(SPATIAL_WIDTH_MIN, SPATIAL_WIDTH_MAX)

        // Environment Noise & ISO 226 Loudness target (LUFS).
        // loudnessLufs: nivel integrado real del contenido (BS.1770).
        // Referencia de programa musical típico ≈ -20 LUFS: por encima hay
        // margen para subir, por debajo el contenido ya es ruidoso y el
        // target baja para no amplificar un programa ya caliente.
        // Tope AUTO del consejo (Rol 2): loudnessTarget [-18, -10] LUFS
        // (-24 demasiado conservador, -8 roza compresión agresiva).
        val loudnessHeadroom = (-20f - loudnessLufs) * 0.08f   // >0 si el contenido está por debajo de -20
        val targetLoudness = (currentProfile.preferredLoudnessTarget + loudnessHeadroom + maskingEff * 1.5f).coerceIn(LOUDNESS_TARGET_MIN_LUFS, LOUDNESS_TARGET_MAX_LUFS)

        val moodColoration = (mood * 0.5f + (1f - fatigueWeight) * 0.5f).coerceIn(0f, 1f)
        // Tope AUTO del consejo (Rol 2): harmonicGain [0.6, 1.2]
        // (el rango anterior 0.2..1.5 era muy extremo).
        val harmonicGain = ((1.0f - exciterRed) * (1.0f + currentProfile.treblePreferenceDb * 0.05f)).coerceIn(HARMONIC_GAIN_MIN, HARMONIC_GAIN_MAX)
        // CRNN class scores are weak content cues, never evidence of room geometry.
        val speechCue = snapshot.contentSpeech.coerceIn(0f, 1f)
        val musicCue = snapshot.contentMusic.coerceIn(0f, 1f)
        val bassCue = snapshot.contentBass.coerceIn(0f, 1f)
        val contentBias = musicCue * 0.10f + bassCue * 0.06f - speechCue * 0.08f
        // Tope AUTO del consejo (Rol 2): antiDolby con clamp por preset
        // (aggressiveness), acotado — nunca heurística libre sin tope.
        val antiDolby = (compAmount * 0.72f + aggress * 0.18f + contentBias + 0.10f).coerceIn(ANTI_DOLBY_MIN, ANTI_DOLBY_MAX)

        val sMode = SpatialModeHysteresis.next(spatialWidth, lastSpatialMode)
        lastSpatialMode = sMode

        return DSPDecision(
            compressorAmount = compAmount,
            exciterReduction = exciterRed,
            eqHighCut = highCut,
            spatialWidth = spatialWidth,
            loudnessTarget = targetLoudness,
            moodAdaptation = moodColoration,
            spatialMode = sMode,
            harmonicGain = harmonicGain,
            antiDolbyIntensity = antiDolby,
            confidence = (confidence * 0.7f + 0.3f).coerceIn(0f, 1f),
            executionLatencyMs = 0.8f + (1.0f - confidence) * 0.5f
        )
    }

    /**
     * F3a (v2.5.512) — Construye el payload DEL CEREBRO: ÚNICAMENTE sus
     * 7 campos propios (compressor, exciterRed, highCut, spatialWidth,
     * loudnessTarget, harmonicGain, antiDolby). NUNCA orbe/holos ni el resto
     * de FusedControls: esos los escribe el panel (pushFusedToDaemon) y el
     * daemon los conserva por merge (campo ausente = se conserva el vigente;
     * daemon_command_responder.h:174 + perceptual_state.h:330, merge() solo
     * sobrescribe campos NO-NaN).
     *
     * Función pura (sin Android, sin socket) para poder unit-testear el
     * contrato de payload en host: las keys exactas y los topes AUTO.
     *
     * Los 4 primeros campos llegan filtrados por SAFCore (safState) y los 3
     * últimos directos de la decisión. El re-clamp aquí es OBLIGATORIO
     * además del de evaluate(): SAFCore.project() admite highCut hasta
     * 2000 Hz y spatialWidth hasta 2.0 — fuera de los topes del consejo —
     * así que la frontera de envío es la que garantiza el contrato.
     * Topes AUTO del consejo (DICTAMEN-CONSEJO-512.md, Rol 2).
     */
    fun buildBrainFields(decision: DSPDecision, safState: DoubleArray): Map<String, Float> {
        return mapOf(
            "compressor" to safState[0].toFloat().coerceIn(COMPRESSOR_MIN, COMPRESSOR_MAX),
            "exciterRed" to safState[1].toFloat().coerceIn(EXCITER_RED_MIN, EXCITER_RED_MAX),
            "highCut" to safState[2].toFloat().coerceIn(HIGH_CUT_MIN_HZ, HIGH_CUT_MAX_HZ),
            "spatialWidth" to safState[3].toFloat().coerceIn(SPATIAL_WIDTH_MIN, SPATIAL_WIDTH_MAX),
            "loudnessTarget" to decision.loudnessTarget.coerceIn(LOUDNESS_TARGET_MIN_LUFS, LOUDNESS_TARGET_MAX_LUFS),
            "harmonicGain" to decision.harmonicGain.coerceIn(HARMONIC_GAIN_MIN, HARMONIC_GAIN_MAX),
            "antiDolby" to decision.antiDolbyIntensity.coerceIn(ANTI_DOLBY_MIN, ANTI_DOLBY_MAX)
        )
    }

    fun dispatchDecision(decision: DSPDecision, rt60: Float = 0.3f) {
        // FIX: usar SAFCore.stepRoom() — Φ_SAF-Room^∞ con M_t = G_t + λ_t·I.
        // dispatchDecision usaba SAFCore.update() directamente (sin acoplamiento
        // de sala). Ahora M_t se regula según rt60 (T60 de la sala), hMismatch
        // (exciterReduction proxea distorsión HRTF) y diffuseness (spatialWidth).
        val hMismatch   = decision.exciterReduction.coerceIn(0f, 1f)
        val diffuseness = ((decision.spatialWidth - 0.5f) / 1.5f).coerceIn(0f, 1f)

        val (safState, alphaRoom) = SAFCore.stepRoom(
            current = doubleArrayOf(
                decision.compressorAmount.toDouble(),
                decision.exciterReduction.toDouble(),
                decision.eqHighCut.toDouble(),
                decision.spatialWidth.toDouble()
            ),
            target = doubleArrayOf(0.5, 0.0, 16000.0, 1.0),
            metric = doubleArrayOf(1.0, 1.0, 1.0, 1.0),
            rt60        = rt60,
            hMismatch   = hMismatch,
            diffuseness = diffuseness
        )

        val safTelemetry = SAFCore.getState()

        OmegaEngineBridge.pushSAFState(
            safTelemetry[0].toFloat(),
            safTelemetry[1].toFloat(),
            safTelemetry[2].toFloat(),
            // gain modulado por α*(R,H,S) — conservador en sala incierta
            (safTelemetry[3] * alphaRoom.coerceIn(0f, 1f)).toFloat()
        )

        // Unificación 2.5.509 (paso 6) + F3a (v2.5.512): el cerebro publica
        // SOLO AL CAMBIAR. SAFCore.stepRoom SIEMPRE corre (la dinámica M_t
        // debe avanzar) y pushSAFState es incondicional; pero el SEND al
        // daemon se deduplica EN EL ORIGEN: se construye el payload MÍNIMO
        // del cerebro — SOLO sus 7 campos propios vía buildBrainFields(),
        // nunca el mapa fused completo — y solo se envía si cambió más allá
        // de epsilon Y pasó ≥1 s desde el último envío (cadencia mínima
        // 1 Hz). El payload parcial es seguro porque el daemon hace merge
        // (ausente = conservar): orbe/holos y el resto de FusedControls
        // quedan como los dejó el panel. El parámetro `fused` se ELIMINÓ de
        // esta función en F3a: el cerebro ya no lee ParameterStore ni
        // construye el mapa fused; si lo necesitara para calcular alguno de
        // sus 7 campos, volvería aquí documentado — hoy no lo necesita.
        // El dedup/throttle de OmegaEngineBridge.sendCommand
        // (PerceptualStateDedup + cadencia mínima 1 s) sigue vigente y ahora
        // opera sobre el payload mínimo.
        runCatching {
            val fields = buildBrainFields(decision, safState)
            val output = runCatching {
                com.ivanna.omega.audio.AudioRouteManager
                    .routeBState(com.ivanna.omega.core.IVANNAApplication.instance).output
            }.getOrNull() ?: RouteBOutput.SPEAKERS
            val nowMs = android.os.SystemClock.elapsedRealtime()
            val changed = lastDispatchedFields == null ||
                !payloadsEqualWithinEpsilon(lastDispatchedFields!!, fields)
            val due = nowMs - lastDispatchMs >= MIN_DISPATCH_INTERVAL_MS
            if (changed && due) {
                val json = com.ivanna.omega.magisk.PerceptualStatePayload.buildSend(fields, output)
                if (OmegaEngineBridge.sendCommand(json)) {
                    lastDispatchedFields = fields
                    lastDispatchMs = nowMs
                    // F3b: publicar el valor EFECTIVAMENTE aplicado para
                    // que el panel lo muestre en AUTO (BrainAppliedState).
                    BrainAppliedState.publish(fields)
                }
            }
        }.onFailure { android.util.Log.w("PerceptualDecisionEngine", "dispatch SEND falló: ${it.message}") }

        // Actualizar SaFRoomBridge con el resultado de la decisión perceptual
        runCatching {
            SaFRoomBridge.setRoomState(rt60 = rt60, drr = 6.0f)
            SaFRoomBridge.setHrtfState(mismatchEnergy = hMismatch)
            SaFRoomBridge.setSoundFieldState(diffuseness = diffuseness)
        }
    }

    companion object {
        /** Cadencia mínima entre SENDs del cerebro (1 Hz). */
        const val MIN_DISPATCH_INTERVAL_MS = 1000L
        /** Epsilon de cambio de payload (comparación por campo). */
        const val DISPATCH_EPSILON = 1e-3f

        // ── TOPES AUTO DEL CONSEJO (DICTAMEN-CONSEJO-512.md, Rol 2) ──
        // Aplicados en evaluate() (cálculo) y re-aplicados en
        // buildBrainFields() (frontera de envío, porque SAFCore.project()
        // admite rangos más amplios: highCut 2000 Hz, spatialWidth 2.0).
        /** highCut [12000, 20000] Hz — nunca por debajo de 12000, ni con fatiga fuerte. */
        const val HIGH_CUT_MIN_HZ = 12000f
        const val HIGH_CUT_MAX_HZ = 20000f
        /** loudnessTarget [-18, -10] LUFS (-24 demasiado conservador, -8 roza compresión agresiva). */
        const val LOUDNESS_TARGET_MIN_LUFS = -18f
        const val LOUDNESS_TARGET_MAX_LUFS = -10f
        /** spatialWidth [0.75, 1.4] (el rango anterior 0.5..2.0 era demasiado amplio). */
        const val SPATIAL_WIDTH_MIN = 0.75f
        const val SPATIAL_WIDTH_MAX = 1.4f
        /** harmonicGain [0.6, 1.2] (el rango anterior 0.2..1.5 era muy extremo). */
        const val HARMONIC_GAIN_MIN = 0.6f
        const val HARMONIC_GAIN_MAX = 1.2f
        /** compressor / exciterRed / antiDolby: clamps por preset
         * (aggressiveness 0.0 conservador / 0.5 balanceado / 1.0 agresivo),
         * acotados — nunca heurística libre sin tope. Rangos heredados
         * (sin cambio numérico: el consejo no fijó valores distintos). */
        const val COMPRESSOR_MIN = 0.1f
        const val COMPRESSOR_MAX = 0.95f
        const val EXCITER_RED_MIN = 0f
        const val EXCITER_RED_MAX = 0.85f
        const val ANTI_DOLBY_MIN = 0.1f
        const val ANTI_DOLBY_MAX = 1.0f

        /** Las 7 keys DSP propiedad del cerebro (F3a). Nada más sale en su SEND. */
        val BRAIN_FIELD_KEYS: Set<String> = setOf(
            "compressor", "exciterRed", "highCut", "spatialWidth",
            "loudnessTarget", "harmonicGain", "antiDolby"
        )
    }

    private var lastDispatchedFields: Map<String, Float>? = null
    private var lastDispatchMs: Long = 0L

    private fun payloadsEqualWithinEpsilon(a: Map<String, Float>, b: Map<String, Float>): Boolean {
        if (a.keys != b.keys) return false
        for ((key, va) in a) {
            val vb = b[key] ?: return false
            if (kotlin.math.abs(va - vb) > DISPATCH_EPSILON) return false
        }
        return true
    }
}
