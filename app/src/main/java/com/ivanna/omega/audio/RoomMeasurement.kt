package com.ivanna.omega.audio

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.util.Log
import com.ivanna.omega.core.IvannaNativeLib
import com.ivanna.omega.safmus.SafmusUniversalKernel
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sin
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * RoomMeasurement — mide la respuesta de sala + bocinas con el micrófono del teléfono y diseña la corrección.
 *
 * Secuencia (una sola reproducción continua, una sola grabación continua):
 *   1.0 s silencio                → piso de ruido por frecuencia
 *   0.3 s ráfaga de 1 kHz         → sincronía: mide la LATENCIA REAL de la salida (cable, USB o Bluetooth), por lo
 *                                   que no hay que adivinarla; los tonos se localizan a partir de ahí
 *   27 tonos de 0.9 s (+0.1 s)    → rejilla de 1/3 de octava, 25 Hz–12.7 kHz, amplitud fija −14 dBFS
 * Para cada tono se analiza la ventana estable (0.3–0.8 s) con detección síncrona nativa (RoomProbe::lockInAmplitude)
 * y el diseño de la corrección también es nativo y probado en el host (RoomProbe::designCorrection).
 *
 * Límites honestos: el micrófono de un teléfono no está calibrado; se corrige el balance tonal amplio entre 50 Hz y
 * 6 kHz, no modos de sala estrechos ni la fase, y se mide el punto donde está el teléfono. Dura ~35 s.
 */
object RoomMeasurement {
    private const val TAG = "RoomMeasurement"
    const val SAMPLE_RATE = 48_000
    const val POINTS = 27
    private const val AMPLITUDE = 0.2f
    private const val SILENCE_S = 1.0f
    private const val BURST_S = 0.3f
    private const val BURST_GAP_S = 0.5f
    private const val TONE_S = 0.9f
    private const val GAP_S = 0.1f
    private const val TAIL_S = 2.0f            // margen para la latencia de la salida (Bluetooth)
    private const val WIN_FROM_S = 0.3f
    private const val WIN_TO_S = 0.8f

    sealed class Outcome {
        class Success(val gainsDb: FloatArray, val levelsDb: FloatArray, val snrDb: FloatArray, val latencyMs: Int) : Outcome()
        class Failure(val reason: String) : Outcome()
    }

    fun probeHz(i: Int): Float = (25.0 * 2.0.pow(i / 3.0)).toFloat()

    private fun s2n(sec: Float): Int = (sec * SAMPLE_RATE).toInt()

    private fun buildSequence(): FloatArray {
        val total = s2n(SILENCE_S) + s2n(BURST_S) + s2n(BURST_GAP_S) + POINTS * (s2n(TONE_S) + s2n(GAP_S))
        val out = FloatArray(total)
        fun tone(start: Int, len: Int, f: Float) {
            val fade = s2n(0.02f)
            for (i in 0 until len) {
                val env = when {
                    i < fade -> i / fade.toFloat()
                    i > len - fade -> (len - i) / fade.toFloat()
                    else -> 1f
                }
                out[start + i] = AMPLITUDE * env * sin(2.0 * PI * f * i / SAMPLE_RATE).toFloat()
            }
        }
        tone(s2n(SILENCE_S), s2n(BURST_S), 1000f)
        var pos = s2n(SILENCE_S) + s2n(BURST_S) + s2n(BURST_GAP_S)
        for (k in 0 until POINTS) { tone(pos, s2n(TONE_S), probeHz(k)); pos += s2n(TONE_S) + s2n(GAP_S) }
        return out
    }

    private fun db(x: Float): Float = 20f * log10(max(x, 1e-9f))

    /** Ejecuta la medición completa. El llamador debe tener RECORD_AUDIO concedido. */
    suspend fun run(context: Context, onProgress: (Float) -> Unit): Outcome = withContext(Dispatchers.IO) {
        if (!IvannaNativeLib.isLoaded) return@withContext Outcome.Failure("El motor nativo no está cargado")
        val seq = buildSequence()
        val rec = FloatArray(seq.size + s2n(TAIL_S))
        val minRec = AudioRecord.getMinBufferSize(SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_FLOAT)
        if (minRec <= 0) return@withContext Outcome.Failure("Este teléfono no admite la medición (formato de audio)")

        var recorder: AudioRecord? = null
        var track: AudioTrack? = null
        var writer: Job? = null
        // FIX 2.5.543 — pausar el sensor que tiene el micrófono ocupado
        // (ver MeasurementOutput.SensorPauseGate); se reanuda en el finally.
        MeasurementOutput.acquireSensorPause()
        try {
            recorder = try {
                AudioRecord(MediaRecorder.AudioSource.UNPROCESSED, SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_FLOAT, max(minRec * 4, SAMPLE_RATE * 4))
            } catch (t: Throwable) { null }
            if (recorder == null || recorder.state != AudioRecord.STATE_INITIALIZED) {
                recorder?.release()
                recorder = AudioRecord(MediaRecorder.AudioSource.MIC, SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_FLOAT, max(minRec * 4, SAMPLE_RATE * 4))
            }
            val rcd: AudioRecord = recorder ?: return@withContext Outcome.Failure("No se pudo abrir el micrófono")
            if (rcd.state != AudioRecord.STATE_INITIALIZED) return@withContext Outcome.Failure("No se pudo abrir el micrófono")
            // FIX 2.5.527 — Ancla del mic integrado con VERIFICACIÓN y
            // RE-ANCLAJE durante la medición (MicRouteAnchor, mismo patrón
            // que Ruta A y que GeneziSweepRecorder). El forzado de una sola
            // vez de la 2.5.492 no aguantaba en el G85 con el DAC JieLi
            // puesto: Android re-rutea la entrada al mic del audífono USB
            // (vacío) y la medición sale en silencio. El ancla se verifica
            // cada ~1 s y si la ruta se fue al USB se re-ancla en caliente.
            // FIX 2.5.531 — eso NO bastó: la 527 juzgaba el éxito por la
            // preferencia, no por la ruta enrutada, y la toma volvió a
            // marcar −180.0 dBFS (2026-12-06 23:51). La puerta real es
            // MicRouteAnchor.confirmRoutedBuiltin() tras arrancar la
            // grabación y tras arrancar la pista (abajo): sin ruta
            // enrutada en el interno NO suena la ráfaga — se falla pronto
            // con el dispositivo enrutado en el mensaje.
            val am = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
            val micPort = am?.let { MicRouteAnchor.AndroidMicDevicePort(rcd, it) }
            var micStatus = MicRouteAnchor.RouteStatus()
            if (micPort != null) {
                when (val outcome = MicRouteAnchor.anchor(micPort)) {
                    is MicRouteAnchor.AnchorOutcome.Anchored -> {
                        micStatus = micStatus.copy(
                            anchored = true,
                            routedType = outcome.device.type,
                            routedTypeName = MicRouteAnchor.deviceTypeName(outcome.device.type)
                        )
                        Log.i(TAG, "mic anclado al interno: ${outcome.device.name}")
                    }
                    is MicRouteAnchor.AnchorOutcome.NoBuiltinMic ->
                        Log.w(TAG, "sin mic interno: se sigue con el ruteo por defecto")
                    is MicRouteAnchor.AnchorOutcome.AnchorFailed ->
                        Log.w(TAG, "ancla del mic falló (${outcome.reason}): se sigue con el ruteo por defecto")
                }
            }

            // FIX 2.5.540 — salida estéreo primero con estado comprobado y
            // DAC USB como preferida (MeasurementOutput). La pista mono sin
            // comprobar nacía muerta con el DAC y tronaba en el primer write.
            val opened = MeasurementOutput.open(am, SAMPLE_RATE)
                ?: return@withContext Outcome.Failure("No se pudo abrir la salida de audio para medir (ni por el DAC ni por la bocina)")
            val trk: AudioTrack = opened.track
            track = trk
            rcd.startRecording()
            // FIX 2.5.531 — CONFIRMAR la ruta ANTES de sonar (igual que
            // GeneziSweepRecorder): la verificación de la 527 corría antes
            // de que la pista sonara y juzgaba por la preferencia; con el
            // DAC JieLi la entrada quedaba en el mic USB (vacío) y la
            // toma salía en ceros (ráfaga −180.0 dBFS, 2026-12-06 23:51).
            // Sin ruta enrutada en el interno se falla PRONTO con el
            // dispositivo que quedó enrutado, en vez de medir 35 s de
            // silencio. El drenado deja la toma en t=0 limpio.
            if (micPort != null) {
                when (val c = MicRouteAnchor.confirmRoutedBuiltin(micPort)) {
                    is MicRouteAnchor.ConfirmOutcome.Confirmed -> {
                        micStatus = micStatus.copy(
                            anchored = true,
                            routedType = c.device?.type ?: AudioDeviceInfo.TYPE_BUILTIN_MIC,
                            routedTypeName = MicRouteAnchor.deviceTypeName(
                                c.device?.type ?: AudioDeviceInfo.TYPE_BUILTIN_MIC
                            ),
                            reanchorCount = micStatus.reanchorCount + c.reanchors,
                            lastCheckMs = System.currentTimeMillis()
                        )
                        Log.i(TAG, "mic confirmado en el interno antes de sonar (re-anclajes=${c.reanchors})")
                    }
                    is MicRouteAnchor.ConfirmOutcome.NotConfirmed -> {
                        val name = c.routed?.let { MicRouteAnchor.deviceTypeName(it.type) } ?: "desconocida"
                        return@withContext Outcome.Failure(
                            "El micrófono no quedó en el interno (${c.reason}, ${c.reanchors} re-anclajes sin cambio): la entrada está en $name — el DAC USB desvía la entrada"
                        )
                    }
                }
                MicRouteAnchor.drainPendingInput(rcd)
            }
            if (!MeasurementOutput.playChecked(opened))
                return@withContext Outcome.Failure("La salida de audio no arrancó para medir: revisa el DAC y el volumen, y repite")
            // Segunda confirmación: al arrancar la pista la ruta se
            // (re)decide — la salida al DAC puede llevarse la entrada al
            // USB justo cuando va a sonar la ráfaga.
            if (micPort != null) {
                when (val c = MicRouteAnchor.confirmRoutedBuiltin(micPort)) {
                    is MicRouteAnchor.ConfirmOutcome.Confirmed -> {
                        micStatus = micStatus.copy(
                            reanchorCount = micStatus.reanchorCount + c.reanchors,
                            lastCheckMs = System.currentTimeMillis()
                        )
                        if (c.reanchors > 0) Log.i(TAG, "mic re-confirmado en el interno tras arrancar la pista (re-anclajes=${c.reanchors})")
                    }
                    is MicRouteAnchor.ConfirmOutcome.NotConfirmed -> {
                        val name = c.routed?.let { MicRouteAnchor.deviceTypeName(it.type) } ?: "desconocida"
                        return@withContext Outcome.Failure(
                            "El micrófono no quedó en el interno al sonar (${c.reason}, ${c.reanchors} re-anclajes sin cambio): la entrada está en $name — el DAC USB desvía la entrada"
                        )
                    }
                }
                MicRouteAnchor.drainPendingInput(rcd)
            }
            writer = launch {
                MeasurementOutput.writeMonoSequence(opened, seq) { isActive }
            }
            var got = 0
            var readsSinceCheck = 0
            var liveMicChecked = false
            while (got < rec.size && isActive) {
                val n = rcd.read(rec, got, min(4800, rec.size - got), AudioRecord.READ_BLOCKING)
                if (n <= 0) break
                got += n
                // Sonda de micrófono vivo 2.5.535 — tras el primer 0,5 s
                // (24 000 muestras = 5 lecturas de 4800): si el pico es
                // cero exacto, el mic no está entrando (el DAC se llevó la
                // entrada) y se falla en <1 s con el motivo real, en vez
                // de grabar 35 s de silencio y marcar −180 dBFS en la
                // ráfaga. Umbral −150 dBFS: un mic vivo jamás baja de ahí
                // (ruido propio ~−70…−50 dBFS). Integrada en el bucle
                // para no retrasar la escritura ni falsear la latencia.
                if (!liveMicChecked && got >= s2n(0.5f)) {
                    liveMicChecked = true
                    var livePeak = 0f
                    for (i in 0 until s2n(0.5f)) livePeak = max(livePeak, abs(rec[i]))
                    val livePeakDb = db(livePeak)
                    Log.i(TAG, "sonda mic vivo: pico ${"%.1f".format(java.util.Locale.ROOT, livePeakDb)} dBFS en 0.5 s")
                    if (livePeakDb < -150f) {
                        return@withContext Outcome.Failure(
                            "el micrófono da ceros con el DAC puesto (pico ${"%.1f".format(java.util.Locale.ROOT, livePeakDb)} dBFS en 0.5 s)"
                        )
                    }
                }
                onProgress(got.toFloat() / rec.size)
                // Re-anclaje ~1 s (Ruta A): si Android movió la entrada al
                // USB en mitad de la medición, se corrige en caliente (2.5.527).
                if (micPort != null && ++readsSinceCheck >= 10) {
                    readsSinceCheck = 0
                    when (val v = MicRouteAnchor.verify(micPort)) {
                        is MicRouteAnchor.VerifyOutcome.Drifted -> {
                            Log.w(TAG, "ruta del mic derivó a ${MicRouteAnchor.deviceTypeName(v.device?.type ?: AudioDeviceInfo.TYPE_UNKNOWN)}; re-anclando (${micStatus.reanchorCount + 1})")
                            micStatus = MicRouteAnchor.reanchor(micPort, micStatus, System.currentTimeMillis())
                        }
                        else -> Unit
                    }
                }
            }
            if (micStatus.reanchorCount > 0) Log.i(TAG, "medición: mic re-anclado ${micStatus.reanchorCount} veces")
            writer?.join()
            if (got < rec.size) return@withContext Outcome.Failure("La grabación se interrumpió")
        } catch (t: Throwable) {
            // Hallazgo app 513 (H8): tragar CancellationException rompe la
            // cancelación de la corrutina (el job termina como éxito con
            // Failure en vez de cancelarse). Se re-lanza.
            if (t is kotlin.coroutines.cancellation.CancellationException) throw t
            Log.w(TAG, "medición falló: ${t.message}")
            return@withContext Outcome.Failure("No se pudo medir: revisa el DAC, el volumen y repite en silencio")
        } finally {
            runCatching { recorder?.stop() }; runCatching { recorder?.release() }
            // FIX 2.5.543 — parar la pista y ESPERAR al escritor antes de
            // liberarla: liberar con el escritor escribiendo tronaba con
            // el mensaje en inglés y tapaba el motivo real del fallo.
            runCatching { track?.stop() }
            withContext(NonCancellable) { writer?.cancelAndJoin() }
            runCatching { track?.release() }
            MeasurementOutput.releaseSensorPause(context)
        }
        analyze(rec)
    }


    sealed class VerifiedOutcome {
        data class Success(val gainsDb: FloatArray, val latencyMs: Int, val beforeErrorDb: Float,
                           val afterErrorDb: Float, val decisionId: Long,
                           val scoreBefore: Int = 0, val scoreAfter: Int = 0) : VerifiedOutcome()
        data class Failure(val reason: String, val rolledBack: Boolean, val decisionId: Long) : VerifiedOutcome()
    }

    private var nextDecisionId = 1L

    private fun auditDecision(context: Context, id: Long, decision: String, reason: String,
                              beforeDb: Float? = null, afterDb: Float? = null, rolledBack: Boolean) {
        runCatching {
            val prefs = context.getSharedPreferences("ivanna_agent_audit", Context.MODE_PRIVATE)
            val old = runCatching { org.json.JSONArray(prefs.getString("records", "[]")) }.getOrElse { org.json.JSONArray() }
            val entry = org.json.JSONObject()
                .put("id", id).put("timeUtcMs", System.currentTimeMillis())
                .put("decision", decision).put("reason", reason).put("rolledBack", rolledBack)
            if (beforeDb != null && beforeDb.isFinite()) entry.put("beforeErrorDb", beforeDb.toDouble())
            if (afterDb != null && afterDb.isFinite()) entry.put("afterErrorDb", afterDb.toDouble())
            old.put(entry)
            val bounded = org.json.JSONArray()
            for (i in (old.length() - 50).coerceAtLeast(0) until old.length()) bounded.put(old.getJSONObject(i))
            prefs.edit().putString("records", bounded.toString()).apply()
        }
    }

    /**
     * Ciclo cerrado real: mide sin corrección, aplica el perfil propuesto, vuelve a medir y compara.
     * La aplicación/rollback se delega a la API nativa existente. Nunca persiste el perfil aquí.
     * Ejecutar desde una corrutina de trabajo; cada transacción puede durar hasta ~70 s.
     */
    suspend fun runVerified(
        context: Context,
        previousGains: FloatArray?,
        previousEnabled: Boolean,
        applyCorrection: (FloatArray?, Boolean) -> Unit,
        onProgress: (Float) -> Unit
    ): VerifiedOutcome {
        // FIX 2.5.543 — sensor pausado durante TODO el ciclo (las dos
        // mediciones); la guarda interna de run() es anidada y no lo
        // reanuda entre una y otra.
        MeasurementOutput.acquireSensorPause()
        try {
            return runVerifiedInner(context, previousGains, previousEnabled, applyCorrection, onProgress)
        } finally {
            MeasurementOutput.releaseSensorPause(context)
        }
    }

    private suspend fun runVerifiedInner(
        context: Context,
        previousGains: FloatArray?,
        previousEnabled: Boolean,
        applyCorrection: (FloatArray?, Boolean) -> Unit,
        onProgress: (Float) -> Unit
    ): VerifiedOutcome {
        val id = synchronized(this) { nextDecisionId++ }
        applyCorrection(null, false)
        kotlinx.coroutines.delay(800)
        val baseline = when (val result = run(context) { onProgress(it * 0.45f) }) {
            is Outcome.Success -> result
            is Outcome.Failure -> {
                applyCorrection(previousGains, previousEnabled)
                auditDecision(context, id, "ROLLED_BACK", "baseline:${result.reason}", rolledBack = true)
                return VerifiedOutcome.Failure(result.reason, true, id)
            }
        }
        val beforeError = profileError(baseline.levelsDb, baseline.snrDb)
        if (!beforeError.isFinite()) {
            applyCorrection(previousGains, previousEnabled)
            auditDecision(context, id, "ROLLED_BACK", "baseline_profile_unreliable", beforeDb = beforeError, rolledBack = true)
            return VerifiedOutcome.Failure("La primera medición no salió confiable: repite en silencio, con el teléfono donde te sientas", true, id)
        }
        val measuredEvidence = baseline.levelsDb.size == POINTS &&
            baseline.snrDb.size == POINTS && beforeError.isFinite() &&
            baseline.latencyMs in -50..(TAIL_S * 1000f).toInt()
        val candidateSafe = baseline.gainsDb.size == 10 && baseline.gainsDb.all {
            it.isFinite() && it in -9.0f..3.0f
        }
        // RoomCorrectionEq now sanitizes the active filter input and applies a linked
        // post-EQ ceiling. This is a guaranteed headroom guard, not a calibrated SPL claim.
        val roomGate = SafmusUniversalKernel.gateRoomCorrection(
            measurementAvailable = measuredEvidence,
            playbackChainIdentified = baseline.latencyMs in -50..(TAIL_S * 1000f).toInt(),
            candidateFiniteAndStable = candidateSafe,
            headroomValid = candidateSafe
        )
        if (!roomGate.allowed) {
            applyCorrection(previousGains, previousEnabled)
            val reason = "safmus_room_gate:${roomGate.reason}"
            auditDecision(context, id, "ROLLED_BACK", reason, beforeDb = beforeError, rolledBack = true)
            return VerifiedOutcome.Failure("La corrección propuesta no pasó la revisión de seguridad: no se aplicó nada", true, id)
        }
        applyCorrection(baseline.gainsDb, true)
        kotlinx.coroutines.delay(800)
        val verified = when (val result = run(context) { onProgress(0.45f + it * 0.55f) }) {
            is Outcome.Success -> result
            is Outcome.Failure -> {
                applyCorrection(previousGains, previousEnabled)
                auditDecision(context, id, "ROLLED_BACK", "verification:${result.reason}", beforeDb = beforeError, rolledBack = true)
                return VerifiedOutcome.Failure("Al comprobar la corrección, la segunda medición falló: ${result.reason}", true, id)
            }
        }
        val afterError = profileError(verified.levelsDb, verified.snrDb)
        // Reject unstable/weak measurements and revert if the measured profile did not improve.
        if (!afterError.isFinite() || beforeError - afterError < 0.25f) {
            applyCorrection(previousGains, previousEnabled)
            val reason = if (!afterError.isFinite()) "La comprobación no salió confiable: repite en silencio"
                else "La corrección no mejoró tu sala al comprobarla, así que dejé todo como estaba"
            auditDecision(context, id, "ROLLED_BACK", reason, beforeError, afterError, true)
            return VerifiedOutcome.Failure(reason, true, id)
        }
        auditDecision(context, id, "COMMITTED", "verified_improvement", beforeError, afterError, false)
        // Nota de sala 0-100 antes/después + historial (2.5.542). La
        // verificación ya mide con la corrección aplicada: esa segunda
        // medición es la que da la nota final.
        val scoreBefore = RoomScore.scoreFromErrorDb(beforeError)
        val scoreAfter = RoomScore.scoreFromErrorDb(afterError)
        RoomScore.record(context, scoreBefore, scoreAfter, 1)
        return VerifiedOutcome.Success(baseline.gainsDb, baseline.latencyMs, beforeError, afterError, id, scoreBefore, scoreAfter)
    }

    /** RMS residual from the 250 Hz–2 kHz reference, only reliable points between 50 Hz and 6 kHz. */
    internal fun profileError(levels: FloatArray, snr: FloatArray): Float {
        if (levels.size != POINTS || snr.size != POINTS) return Float.NaN
        var refSum = 0.0; var refN = 0
        for (i in 0 until POINTS) {
            val hz = probeHz(i)
            if (hz in 250f..2000f && levels[i].isFinite() && snr[i].isFinite() && snr[i] >= 10f) {
                refSum += levels[i]; refN++
            }
        }
        if (refN < 3) return Float.NaN
        val reference = (refSum / refN).toFloat()
        var sumSq = 0.0; var n = 0
        for (i in 0 until POINTS) {
            val hz = probeHz(i)
            if (hz in 50f..6000f && levels[i].isFinite() && snr[i].isFinite() && snr[i] >= 10f) {
                val d = levels[i] - reference
                sumSq += d * d; n++
            }
        }
        return if (n >= 5) kotlin.math.sqrt(sumSq / n).toFloat() else Float.NaN
    }

    /** Análisis puro de la grabación (separado para poder revisarlo/probarlo): latencia, ruido, niveles, diseño. */
    internal fun analyze(rec: FloatArray): Outcome {
        var peak = 0f
        for (v in rec) peak = max(peak, abs(v))
        if (peak >= 0.98f) return Outcome.Failure("El micrófono saturó: baja el volumen y repite")

        // 1) Ráfaga de sincronía de 1 kHz: busca su inicio con ventanas de 20 ms (paso 10 ms).
        val win = s2n(0.02f); val hop = s2n(0.01f)
        val noiseWin = rec.copyOfRange(s2n(0.1f), s2n(0.9f))
        val noise1k = IvannaNativeLib.nativeRoomLockIn(noiseWin, noiseWin.size, SAMPLE_RATE, 1000f)
        var maxLevel = 0f
        val env = ArrayList<Float>()
        var p = 0
        // FIX 2.5.540 — la ráfaga se busca SOLO en su ventana posible
        // (silencio + ráfaga + margen de latencia). Antes se buscaba en
        // toda la grabación: si la ráfaga llegaba débil por el DAC, el
        // máximo salía de un tono tardío y la "latencia" daba absurdos
        // como 7150 ms (captura de Esse 2026-12-12), revirtiendo una
        // medición que pudo ser buena.
        val burstSearchEnd = min(rec.size - s2n(0.3f), s2n(SILENCE_S + BURST_S + TAIL_S))
        while (p + win <= burstSearchEnd) {
            val seg = rec.copyOfRange(p, p + win)
            val a = IvannaNativeLib.nativeRoomLockIn(seg, seg.size, SAMPLE_RATE, 1000f)
            env.add(a); maxLevel = max(maxLevel, a)
            p += hop
        }
        // Bug #6 (513): la puerta histórica era muda — el mismo texto para
        // mic en silencio, música sonando o volumen bajo. Se clasifica con
        // los valores medidos (RoomProbe::burstGate, nativo; 0=se oyó,
        // 1=mic en silencio, 2=fondo ruidoso, 3=ráfaga débil) y el motivo
        // con números va en el texto. Si el símbolo nativo falta, se cae
        // al mensaje histórico (sin romper la medición).
        val burstDb = db(maxLevel)
        val noiseDb = db(noise1k)
        val marginDb = burstDb - noiseDb
        val gate = runCatching { IvannaNativeLib.nativeRoomBurstGate(maxLevel, noise1k) }.getOrDefault(-1)
        if (gate != 0) {
            val fmt = { v: Float -> "%.1f".format(java.util.Locale.ROOT, v) }
            val why = when (gate) {
                1 -> "el micrófono grabó en silencio (ráfaga ${fmt(burstDb)} dBFS): revisa que el micrófono del teléfono esté libre y que el DAC USB no desvíe la entrada"
                2 -> "hay música o ruido durante la medición (ruido a 1 kHz ${fmt(noiseDb)} dBFS, ráfaga ${fmt(burstDb)} dBFS, margen ${fmt(marginDb)} dB < 12 dB): pausa la música y repite en silencio"
                3 -> "la ráfaga llegó demasiado débil (ráfaga ${fmt(burstDb)} dBFS, ruido ${fmt(noiseDb)} dBFS, margen ${fmt(marginDb)} dB < 12 dB): sube un poco el volumen o acerca el teléfono a las bocinas"
                else -> "sube un poco el volumen o acerca el teléfono a las bocinas"
            }
            return Outcome.Failure("No se oyó la señal de prueba: $why")
        }
        val thr = max(noise1k * 4f, maxLevel * 0.3f)
        val onsetIdx = env.indexOfFirst { it >= thr }
        if (onsetIdx < 0) return Outcome.Failure("No se detectó el inicio de la señal de prueba")
        val onset = onsetIdx * hop                         // muestra de la grabación donde empieza la ráfaga
        val shift = onset - s2n(SILENCE_S)                 // retardo salida→micrófono (latencia real + sala)
        val latencyMs = (shift * 1000L / SAMPLE_RATE).toInt()
        if (shift < -s2n(0.05f) || shift > s2n(TAIL_S)) return Outcome.Failure("La señal de prueba no llegó a tiempo por la salida: revisa el DAC y el volumen, y repite")

        // 2) Piso de ruido por frecuencia y nivel de cada tono (ventana estable 0.3–0.8 s)
        val levels = FloatArray(POINTS); val snr = FloatArray(POINTS)
        var pos = s2n(SILENCE_S) + s2n(BURST_S) + s2n(BURST_GAP_S)
        for (k in 0 until POINTS) {
            val f = probeHz(k)
            val noiseK = IvannaNativeLib.nativeRoomLockIn(noiseWin, noiseWin.size, SAMPLE_RATE, f)
            val from = pos + shift + s2n(WIN_FROM_S)
            val to = pos + shift + s2n(WIN_TO_S)
            if (to > rec.size) return Outcome.Failure("La grabación quedó corta")
            val seg = rec.copyOfRange(from, to)
            val a = IvannaNativeLib.nativeRoomLockIn(seg, seg.size, SAMPLE_RATE, f)
            levels[k] = db(a)
            snr[k] = db(a) - db(noiseK)
            pos += s2n(TONE_S) + s2n(GAP_S)
        }
        val gains = IvannaNativeLib.nativeRoomDesign(levels, snr, SAMPLE_RATE)
        if (gains.size != 10) return Outcome.Failure("Sin referencia fiable (¿mucho ruido ambiente o volumen muy bajo?)")
        return Outcome.Success(gains, levels, snr, latencyMs)
    }
}
