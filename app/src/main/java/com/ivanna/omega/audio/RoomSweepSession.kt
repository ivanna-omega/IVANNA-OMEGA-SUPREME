package com.ivanna.omega.audio

import android.Manifest
import android.content.ContentUris
import android.content.ContentValues
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Environment
import android.provider.MediaStore
import android.util.Log
import com.ivanna.omega.core.IvannaNativeLib
import com.ivanna.omega.dsp.DSPBridge
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.coroutines.coroutineContext
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.ln
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject

/**
 * RoomSweepSession — Frente 10 (2.5.531): sesión guiada de barrido de
 * calibración de sala. La construye y la corre la 531 por orden de Esse:
 * no se deja solo preparada.
 *
 * QUÉ HACE EL SISTEMA SOLO (app + teléfono, sin Esse):
 * - Genera el barrido logarítmico (20 Hz–20 kHz, 4 s, dos niveles +6 dB),
 *   lo toca por el Genezi (un altavoz cada vez: L y luego R) y lo graba
 *   con el micrófono del teléfono (AudioRecord, mismo anclaje al mic
 *   interno que GeneziSweepRecorder: MicRouteAnchor).
 * - Calcula por toma la respuesta de la sala (RoomSweepAnalyzer, nativo:
 *   H por banda, modos, decaimiento, trayectorias, headroom), agrega los
 *   puntos, valida con holdout y guarda el perfil MEDIDO (N2,
 *   aproxProfile=false) + llena el atlas de trayectorias en vivo.
 *
 * QUÉ NECESITA A ESSE PRESENTE (15 minutos tranquilos):
 * - Mover el teléfono a cada punto (5–9: asiento, lados, delante/detrás,
 *   de pie) y dejarlo quieto mientras suena el barrido.
 * - Silencio: sin hablar, sin tele, sin música de fondo mientras suena.
 * - El equipo como escucha siempre: Genezi en flat, sub ON, surround OFF,
 *   micrófono del teléfono libre (sin funda que lo tape).
 * - Confirmar cada punto en la app («quieto, sonando» → «listo, al
 *   siguiente»): la sesión se queda esperando su confirmación en cada
 *   punto y no avanza sola.
 *
 * QUÉ DESBLOQUEA CADA MEDICIÓN (cableado aquí, §3 del anexo 531):
 * - H medida → 21 pasa de estimada a medida (misma perilla, dato medido).
 * - Headroom medido → 22 se abre (0–3 dB, por banda, linealidad lo/hi).
 * - Trayectorias medidas + confianza ≥ 0.65 → ORBIT se abre (atlas β_R).
 * - Malla + intensidad (N3) → ARRAY se abre. ESTA sesión NO mide
 *   intensidad (un solo micrófono no es sensor P-U): el flujo queda en 0
 *   y ARRAY sigue bloqueado aunque la curvatura sí se mida. Honesto.
 *
 * La APROX no se toca: sigue siendo modelo + datasheets. El barrido la
 * reemplaza donde hay medida (perfil N2 medido), no la exige.
 *
 * Instalación: la app NO puede escribir /data/adb/ivanna_omega/ (solo
 * lee ahí). El perfil medido se guarda en filesDir + Descargas y el
 * nativo intenta además la ruta del motor; el resultado dice si llegó
 * (`installed`). Sin instalación, el atlas en vivo igual se llena y la
 * confianza medida ya vive en esta sesión (ORBIT puede abrirse); la
 * corrección medida (21) y el refuerzo (22) esperan a instalar el
 * archivo por root + autoLoad. Ver reporte 531.
 *
 * El llamador debe tener RECORD_AUDIO concedido y la música pausada
 * (igual que GeneziSweepRecorder: el paréntesis neutro lo hace el
 * llamador). Una sola sesión a la vez.
 */
object RoomSweepSession {
    private const val TAG = "RoomSweepSession"
    const val SAMPLE_RATE = 48_000
    private const val SWEEP_S = 4.0f
    private const val SWEEP_F0_HZ = 20.0f
    private const val SWEEP_F1_HZ = 20000.0f
    private const val AMP_LO = 0.18f // −14.9 dBFS, como ess_lo
    private const val AMP_HI = 0.36f // −8.9 dBFS, +6 dB exactos
    private const val SILENCE_S = 1.0f
    private const val BURST_S = 0.3f
    private const val BURST_GAP_S = 0.5f
    private const val TAIL_S = 1.5f
    const val PREFS_NAME = "room_sweep"
    const val PROFILE_FILE_NAME = "portal_hcr_profile_measured.json"
    const val DOWNLOAD_NAME = "ivanna_hcr_profile_measured.json"
    const val HOLDOUT_PASS_DB = 3.0f
    const val ORBIT_MIN_CONFIDENCE = 0.65f

    // ── Puntos de medición (sala de Esse: 4.0 × 7.0 m, escucha a 3 m) ────
    // Coordenadas en metros: x = izquierda(−)/derecha(+), y = distancia
    // al frente (Genezi), z = altura. El asiento principal es (0, 3.0).
    data class SweepPoint(
        val name: String,
        val instruction: String,
        val xM: Float,
        val yM: Float,
        val zM: Float = 1.1f
    )

    fun defaultPoints(count: Int): List<SweepPoint> {
        val seat = SweepPoint(
            "Asiento principal",
            "Deja el teléfono en el asiento, micrófono libre, quieto.",
            0f, 3.0f
        )
        val left = SweepPoint(
            "A la izquierda",
            "Mueve el teléfono unos 80 cm a la izquierda del asiento.",
            -0.8f, 3.0f
        )
        val right = SweepPoint(
            "A la derecha",
            "Mueve el teléfono unos 80 cm a la derecha del asiento.",
            0.8f, 3.0f
        )
        val front = SweepPoint(
            "Delante",
            "Mueve el teléfono 1 m hacia las bocinas.",
            0f, 2.0f
        )
        val back = SweepPoint(
            "Detrás",
            "Mueve el teléfono 1 m detrás del asiento.",
            0f, 4.0f
        )
        val standing = SweepPoint(
            "De pie",
            "Levanta el teléfono a la altura de tu cabeza, de pie en el asiento.",
            0f, 3.0f, 1.6f
        )
        val backLeft = SweepPoint(
            "Detrás a la izquierda",
            "Mueve el teléfono detrás y a la izquierda del asiento.",
            -0.8f, 4.0f
        )
        val frontRight = SweepPoint(
            "Delante a la derecha",
            "Mueve el teléfono delante y a la derecha del asiento.",
            0.8f, 2.0f
        )
        val corner = SweepPoint(
            "Esquina",
            "Mueve el teléfono a la esquina izquierda de la sala.",
            -1.6f, 1.0f
        )
        return when {
            count <= 3 -> listOf(seat, left, right)
            count <= 5 -> listOf(seat, left, right, front, back)
            count <= 7 -> listOf(seat, left, right, front, back, standing, backLeft)
            else -> listOf(seat, left, right, front, back, standing, backLeft, frontRight, corner)
        }
    }

    // ── Fases (la UI las muestra tal cual; lenguaje público) ─────────────
    sealed interface Phase {
        data object Idle : Phase
        data class Checking(val note: String) : Phase
        data class AwaitingPoint(val index: Int, val total: Int, val point: SweepPoint, val isFirst: Boolean) : Phase
        data class Measuring(val index: Int, val total: Int, val point: SweepPoint, val speaker: String, val level: String, val progress: Float) : Phase
        data class Analyzing(val done: Int, val total: Int) : Phase
        data class Saving(val note: String) : Phase
        data class Done(val result: SweepResult) : Phase
        data class Failed(val reason: String) : Phase
    }

    data class SweepResult(
        val profileLevel: Int,
        val profileId: String,
        val measuredPoints: Int,
        val holdoutPoints: Int,
        val holdoutErrorDb: Float,
        val trajectoryConfidence: Float,
        val headroomMinDb: Float,
        val installed: Boolean,
        val orbitOpen: Boolean,
        val boostOpen: Boolean,
        val arrayOpen: Boolean,
        val message: String
    )

    // ── Seam JNI (RoomSweepAnalyzer.cpp; no se toca ivanna_omega_jni.cpp) ─
    private external fun nativeAnalyzeSweep(rec: FloatArray, sweep: FloatArray, sampleRate: Int): String
    private external fun nativeSaveMeasuredProfile(
        hDb: FloatArray, decayDbPerSec: FloatArray, xi: FloatArray, headroomDb: FloatArray,
        modalFreq: FloatArray, modalDamp: FloatArray,
        curvature: FloatArray, curvatureConfidence: Float,
        pathEnergy: FloatArray, pathDelaySpread: FloatArray, pathPhaseSpread: FloatArray, pathConfidence: FloatArray,
        holdoutErrorDb: Float, holdoutPoints: Int, measuredPoints: Int,
        maxExcursionProxy: Float, reserveDbL: Float, reserveDbR: Float,
        timestampMs: Long, appPath: String
    ): String

    @Volatile private var confirmDeferred: CompletableDeferred<Unit>? = null
    @Volatile private var activeJob: Job? = null

    /** Esse confirma el punto: el teléfono ya está quieto en su sitio. */
    fun confirmPoint() {
        confirmDeferred?.complete(Unit)
    }

    /** Cancela la sesión (la tarjeta la llama al salir o con CANCELAR). */
    fun cancel() {
        confirmDeferred?.cancel()
        activeJob?.cancel()
    }

    private fun s2n(sec: Float): Int = (sec * SAMPLE_RATE).toInt()
    private fun db(x: Float): Float = 20f * log10(max(x, 1e-9f))

    /**
     * Corre la sesión completa. Suspende en cada punto hasta que Esse
     * confirme ([confirmPoint]); [onPhase] siempre llega en el hilo
     * principal. Devuelve el resultado (Done) o lanza CancellationException
     * si se cancela (el llamador la deja pasar, no la convierte en fallo).
     */
    suspend fun run(
        context: Context,
        points: List<SweepPoint> = defaultPoints(5),
        onPhase: (Phase) -> Unit
    ): SweepResult {
        // FIX 2.5.543 — sensor pausado en toda la sesión multipunto (ver
        // MeasurementOutput.SensorPauseGate): tenía el micrófono ocupado
        // y cada toma nacía en ceros.
        MeasurementOutput.acquireSensorPause()
        try {
            return runInner(context, points, onPhase)
        } finally {
            MeasurementOutput.releaseSensorPause(context)
        }
    }

    private suspend fun runInner(
        context: Context,
        points: List<SweepPoint> = defaultPoints(5),
        onPhase: (Phase) -> Unit
    ): SweepResult = withContext(Dispatchers.IO) {
        activeJob = coroutineContext[Job]
        suspend fun emit(p: Phase) = withContext(Dispatchers.Main) { onPhase(p) }
        try {
            if (points.size < 3 || points.size > 9) {
                val r = "Elige entre 3 y 9 lugares para medir tu sala."
                emit(Phase.Failed(r))
                return@withContext SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, r)
            }
            emit(Phase.Checking("Revisando que el equipo esté listo…"))
            precheck(context)?.let { reason ->
                emit(Phase.Failed(reason))
                return@withContext SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, reason)
            }
            if (!IvannaNativeLib.isLoaded) {
                val r = "El motor nativo no está cargado: cierra y vuelve a abrir la app."
                emit(Phase.Failed(r))
                return@withContext SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, r)
            }
            // Arma la máquina de estados de calibración (existente):
            // layout 2.1, puntos 2..9, política N2. Sin HCR prendido no hay sesión.
            if (!DSPBridge.startHcrCalibration(2, points.size, 2)) {
                val r = "No se pudo armar la calibración (¿HCR apagado?). Enciende el portal y repite."
                emit(Phase.Failed(r))
                return@withContext SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, r)
            }
            val sweepLo = logSweep(AMP_LO)
            val sweepHi = logSweep(AMP_HI)
            val takes = ArrayList<Take>()
            for ((index, point) in points.withIndex()) {
                emit(Phase.AwaitingPoint(index, points.size, point, index == 0))
                val gate = CompletableDeferred<Unit>()
                confirmDeferred = gate
                try {
                    gate.await() // ← Esse mueve el teléfono y confirma
                } finally {
                    if (confirmDeferred === gate) confirmDeferred = null
                }
                for (speaker in listOf(Speaker.LEFT, Speaker.RIGHT)) {
                    for ((levelName, sweep, amp) in listOf(
                        Triple("bajo", sweepLo, AMP_LO),
                        Triple("alto", sweepHi, AMP_HI)
                    )) {
                        val rec = recordTake(context, point, speaker, sweep) { p ->
                            // Emisión de progreso (Main) sin saturar la UI.
                            launch(Dispatchers.Main) {
                                onPhase(Phase.Measuring(index, points.size, point, speaker.label, levelName, p))
                            }
                        }
                        if (rec is TakeResult.Fail) {
                            DSPBridge.cancelHcrCalibration()
                            val r = "Punto ${point.name}, ${speaker.label} ($levelName): ${rec.reason}"
                            emit(Phase.Failed(r))
                            return@withContext SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, r)
                        }
                        takes += Take(point, index, speaker, levelName, amp, (rec as TakeResult.Ok).samples, sweep)
                    }
                }
                emit(Phase.Measuring(index, points.size, point, "—", "—", 1f))
            }
            emit(Phase.Analyzing(0, takes.size))
            val analyses = ArrayList<TakeAnalysis.Ok>()
            for ((i, take) in takes.withIndex()) {
                val a = analyzeTake(take)
                if (a is TakeAnalysis.Failed) {
                    DSPBridge.cancelHcrCalibration()
                    val r = "No se pudo analizar la toma de ${take.point.name} (${take.speaker.label}): ${a.reason}"
                    emit(Phase.Failed(r))
                    return@withContext SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, r)
                }
                analyses += a as TakeAnalysis.Ok
                emit(Phase.Analyzing(i + 1, takes.size))
            }
            emit(Phase.Saving("Ajustando el modelo de tu sala y guardando el perfil medido…"))
            val result = aggregateAndSave(context, points, analyses)
            DSPBridge.cancelHcrCalibration()
            when (result) {
                is AggregateResult.Done -> {
                    emit(Phase.Done(result.result))
                    result.result
                }
                is AggregateResult.Failed -> {
                    emit(Phase.Failed(result.reason))
                    SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, result.reason)
                }
            }
        } catch (t: Throwable) {
            if (t is kotlin.coroutines.cancellation.CancellationException) {
                runCatching { DSPBridge.cancelHcrCalibration() }
                throw t
            }
            runCatching { DSPBridge.cancelHcrCalibration() }
            val r = "La sesión se interrumpió: ${t.message}"
            emit(Phase.Failed(r))
            SweepResult(0, "", 0, 0, 0f, 0f, 0f, false, false, false, false, r)
        } finally {
            activeJob = null
        }
    }

    // ── Prechequeo (mismo criterio que GeneziSweepRecorder, sin ESS) ────
    private fun precheck(context: Context): String? {
        if (context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED)
            return "Falta el permiso de micrófono: concédelo en Ajustes → IVANNA → Permisos y repite."
        val am = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
            ?: return "Sin AudioManager"
        val types = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS).map { it.type }.toIntArray()
        // FIX 2.5.535 — el mensaje sonaba a que el DAC hiciera falta para
        // GRABAR; el DAC solo hace falta para SONAR (sin él no suena el
        // Genezi). El que graba es el micrófono del teléfono (regla de Esse).
        if (!RouteBDeviceGate.hasUsbDac(types) &&
            !types.contains(AudioDeviceInfo.TYPE_USB_HEADSET))
            return "El DAC es solo para que suene el Genezi. El que graba es el micrófono del teléfono: si la entrada se va al USB, la medición no se graba."
        val mode = TransducerProfileFactory.resolveMode(types, UsbDacTarget.SPEAKERS)
        if (mode != TransducerMode.SPEAKERS_GENEZI)
            return "La salida no es Genezi (modo $mode): pon la salida en bocinas."
        return null
    }

    // ── Barrido logarítmico 20 Hz–20 kHz ──────────────────────────────────
    internal fun logSweep(amp: Float): FloatArray {
        val n = s2n(SWEEP_S)
        val out = FloatArray(n)
        val fade = s2n(0.02f)
        val ratio = SWEEP_F1_HZ / SWEEP_F0_HZ
        for (i in 0 until n) {
            val t = i / SAMPLE_RATE.toFloat()
            // Fase del barrido log: φ(t) = 2π·f0·T/ln(r)·(r^(t/T) − 1).
            val phase = 2.0 * PI * SWEEP_F0_HZ * SWEEP_S / ln(ratio.toDouble()) *
                (Math.pow(ratio.toDouble(), (t / SWEEP_S).toDouble()) - 1.0)
            val env = when {
                i < fade -> i / fade.toFloat()
                i > n - fade -> (n - i) / fade.toFloat()
                else -> 1f
            }
            out[i] = amp * env * sin(phase).toFloat()
        }
        return out
    }

    private enum class Speaker(val label: String, val channel: Int) {
        LEFT("izquierdo", 0), RIGHT("derecho", 1)
    }

    private data class Take(
        val point: SweepPoint,
        val pointIndex: Int,
        val speaker: Speaker,
        val levelName: String,
        val amp: Float,
        val samples: FloatArray,
        val sweep: FloatArray
    )

    private sealed class TakeResult {
        class Ok(val samples: FloatArray) : TakeResult()
        class Fail(val reason: String) : TakeResult()
    }

    // ── Una toma: secuencia estéreo + grabación con anclaje de mic ───────
    // Secuencia (igual patrón que GeneziSweepRecorder): 1.0 s silencio →
    // 0.3 s ráfaga 1 kHz (en el altavoz que se mide: sincronía) → 0.5 s
    // gap → barrido 4 s → 1.5 s cola. La pista es ESTÉREO y el barrido va
    // solo en un canal: así se mide cada altavoz por separado.
    private fun buildSequence(sweep: FloatArray, speaker: Speaker): FloatArray {
        val total = s2n(SILENCE_S) + s2n(BURST_S) + s2n(BURST_GAP_S) + sweep.size
        val out = FloatArray(total * 2) // estéreo entrelazado
        val fade = s2n(0.02f)
        val burstStart = s2n(SILENCE_S)
        val burstLen = s2n(BURST_S)
        for (i in 0 until burstLen) {
            val env = when {
                i < fade -> i / fade.toFloat()
                i > burstLen - fade -> (burstLen - i) / fade.toFloat()
                else -> 1f
            }
            val v = 0.2f * env * sin(2.0 * PI * 1000f * i / SAMPLE_RATE).toFloat()
            out[(burstStart + i) * 2 + speaker.channel] = v
        }
        val sweepStart = s2n(SILENCE_S) + s2n(BURST_S) + s2n(BURST_GAP_S)
        for (i in sweep.indices) {
            out[(sweepStart + i) * 2 + speaker.channel] = sweep[i]
        }
        return out
    }

    private suspend fun recordTake(
        context: Context,
        point: SweepPoint,
        speaker: Speaker,
        sweep: FloatArray,
        onProgress: (Float) -> Unit
    ): TakeResult = withContext(Dispatchers.IO) {
        val seq = buildSequence(sweep, speaker)
        val rec = FloatArray(seq.size / 2 + s2n(TAIL_S))
        val minRec = AudioRecord.getMinBufferSize(SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_FLOAT)
        val minTrk = AudioTrack.getMinBufferSize(SAMPLE_RATE, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_FLOAT)
        if (minRec <= 0 || minTrk <= 0) return@withContext TakeResult.Fail("Este teléfono no admite la medición (formato de audio)")
        var recorder: AudioRecord? = null
        var track: AudioTrack? = null
        var writer: Job? = null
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
            val rcd: AudioRecord = recorder ?: return@withContext TakeResult.Fail("No se pudo abrir el micrófono")
            if (rcd.state != AudioRecord.STATE_INITIALIZED) return@withContext TakeResult.Fail("No se pudo abrir el micrófono")
            // Anclaje al mic interno (mismo patrón que GeneziSweepRecorder,
            // 2.5.531): con el DAC JieLi, Android re-rutea la entrada al
            // mic del audífono USB (vacío) y la toma sale en silencio.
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
                    }
                    is MicRouteAnchor.AnchorOutcome.NoBuiltinMic ->
                        Log.w(TAG, "sin mic interno: se sigue con el ruteo por defecto")
                    is MicRouteAnchor.AnchorOutcome.AnchorFailed ->
                        Log.w(TAG, "ancla del mic falló (${outcome.reason}): se sigue con el ruteo por defecto")
                }
            }
            val trk: AudioTrack = AudioTrack.Builder()
                .setAudioAttributes(AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setAudioFormat(AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_PCM_FLOAT)
                    .setSampleRate(SAMPLE_RATE)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
                .setBufferSizeInBytes(max(minTrk * 2, SAMPLE_RATE * 2))
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
            // FIX 2.5.540 — comprobar que la pista nació viva y fijar el
            // DAC USB como salida preferida; sin esto el primer write
            // tronaba con el DAC conectado.
            if (trk.state != AudioTrack.STATE_INITIALIZED) {
                runCatching { trk.release() }
                return@withContext TakeResult.Fail("No se pudo abrir la salida de audio para medir (ni por el DAC ni por la bocina)")
            }
            am?.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
                ?.firstOrNull { it.isSink && MeasurementOutput.isUsbOutputType(it.type) }
                ?.let { usb -> runCatching { trk.setPreferredDevice(usb) } }
            track = trk
            rcd.startRecording()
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
                    }
                    is MicRouteAnchor.ConfirmOutcome.NotConfirmed -> {
                        val name = c.routed?.let { MicRouteAnchor.deviceTypeName(it.type) } ?: "desconocida"
                        return@withContext TakeResult.Fail(
                            "El micrófono no quedó en el interno (${c.reason}): la entrada está en $name — el DAC USB desvía la entrada"
                        )
                    }
                }
                MicRouteAnchor.drainPendingInput(rcd)
            }
            try { trk.play() } catch (t: Throwable) {
                return@withContext TakeResult.Fail("La salida de audio no arrancó para medir: revisa el DAC y el volumen, y repite")
            }
            if (trk.playState != AudioTrack.PLAYSTATE_PLAYING)
                return@withContext TakeResult.Fail("La salida de audio no arrancó para medir: revisa el DAC y el volumen, y repite")
            if (micPort != null) {
                when (val c = MicRouteAnchor.confirmRoutedBuiltin(micPort)) {
                    is MicRouteAnchor.ConfirmOutcome.Confirmed -> {
                        micStatus = micStatus.copy(
                            reanchorCount = micStatus.reanchorCount + c.reanchors,
                            lastCheckMs = System.currentTimeMillis()
                        )
                    }
                    is MicRouteAnchor.ConfirmOutcome.NotConfirmed -> {
                        val name = c.routed?.let { MicRouteAnchor.deviceTypeName(it.type) } ?: "desconocida"
                        return@withContext TakeResult.Fail(
                            "El micrófono no quedó en el interno al sonar (${c.reason}): la entrada está en $name — el DAC USB desvía la entrada"
                        )
                    }
                }
                MicRouteAnchor.drainPendingInput(rcd)
            }
            writer = launch {
                var off = 0
                while (off < seq.size && isActive) {
                    // FIX 2.5.543 — write sobre pista liberada no truena.
                    val n = try {
                        trk.write(seq, off, min(9600, seq.size - off), AudioTrack.WRITE_BLOCKING)
                    } catch (t: IllegalStateException) {
                        Log.w(TAG, "write sobre pista muerta: ${t.message}")
                        -1
                    }
                    if (n <= 0) break
                    off += n
                }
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
                        return@withContext TakeResult.Fail(
                            "el micrófono da ceros con el DAC puesto (pico ${"%.1f".format(java.util.Locale.ROOT, livePeakDb)} dBFS en 0.5 s)"
                        )
                    }
                }
                onProgress(got.toFloat() / rec.size)
                if (micPort != null && ++readsSinceCheck >= 10) {
                    readsSinceCheck = 0
                    when (val v = MicRouteAnchor.verify(micPort)) {
                        is MicRouteAnchor.VerifyOutcome.Drifted -> {
                            Log.w(TAG, "ruta del mic derivó a ${MicRouteAnchor.deviceTypeName(v.device?.type ?: AudioDeviceInfo.TYPE_UNKNOWN)}; re-anclando")
                            micStatus = MicRouteAnchor.reanchor(micPort, micStatus, System.currentTimeMillis())
                        }
                        else -> Unit
                    }
                }
            }
            writer?.join()
            if (got < rec.size) return@withContext TakeResult.Fail("La grabación se interrumpió")
        } catch (t: Throwable) {
            if (t is kotlin.coroutines.cancellation.CancellationException) throw t
            Log.w(TAG, "toma falló: ${t.message}")
            return@withContext TakeResult.Fail("No se pudo medir: revisa el DAC, el volumen y repite en silencio")
        } finally {
            runCatching { recorder?.stop() }; runCatching { recorder?.release() }
            // FIX 2.5.543 — esperar al escritor antes de liberar la pista.
            runCatching { track?.stop() }
            withContext(NonCancellable) { writer?.cancelAndJoin() }
            runCatching { track?.release() }
        }
        var peak = 0f
        for (v in rec) peak = max(peak, abs(v))
        if (peak >= 0.98f) return@withContext TakeResult.Fail("El micrófono saturó: baja el volumen del Genezi y repite")
        // Ráfaga de sincronía (mismo criterio que GeneziSweepRecorder):
        // sin ráfaga ≥ 12 dB sobre el ruido, la toma no vale.
        analyzeBurst(rec)?.let { return@withContext TakeResult.Fail(it) }
        TakeResult.Ok(rec)
    }

    // null = ráfaga bien; texto = motivo del rechazo (lenguaje público).
    private fun analyzeBurst(rec: FloatArray): String? {
        val win = s2n(0.02f); val hop = s2n(0.01f)
        val noiseWin = rec.copyOfRange(s2n(0.1f), s2n(0.9f))
        val noise1k = IvannaNativeLib.nativeRoomLockIn(noiseWin, noiseWin.size, SAMPLE_RATE, 1000f)
        var maxLevel = 0f
        val env = ArrayList<Float>()
        var p = 0
        // FIX 2.5.542 — misma ventana acotada que RoomMeasurement: buscar
        // en toda la grabación inventaba latencias absurdas (7150 ms).
        val burstSearchEnd = min(rec.size - s2n(0.3f), s2n(SILENCE_S + BURST_S + TAIL_S))
        while (p + win <= burstSearchEnd) {
            val seg = rec.copyOfRange(p, p + win)
            val a = IvannaNativeLib.nativeRoomLockIn(seg, seg.size, SAMPLE_RATE, 1000f)
            env.add(a); maxLevel = max(maxLevel, a)
            p += hop
        }
        val burstDb = db(maxLevel)
        val noiseDb = db(noise1k)
        val marginDb = burstDb - noiseDb
        val gate = runCatching { IvannaNativeLib.nativeRoomBurstGate(maxLevel, noise1k) }.getOrDefault(-1)
        if (gate != 0) {
            val fmt = { v: Float -> "%.1f".format(Locale.ROOT, v) }
            return when (gate) {
                1 -> "el micrófono grabó en silencio (ráfaga ${fmt(burstDb)} dBFS): revisa que el micrófono del teléfono esté libre y que el DAC USB no desvíe la entrada"
                2 -> "hay música o ruido durante la medición (ruido a 1 kHz ${fmt(noiseDb)} dBFS, margen ${fmt(marginDb)} dB < 12 dB): pausa la música y repite en silencio"
                3 -> "la ráfaga llegó demasiado débil (ráfaga ${fmt(burstDb)} dBFS, margen ${fmt(marginDb)} dB < 12 dB): sube un poco el volumen o acerca el teléfono a las bocinas"
                else -> "sube un poco el volumen o acerca el teléfono a las bocinas"
            }
        }
        val thr = max(noise1k * 4f, maxLevel * 0.3f)
        if (env.indexOfFirst { it >= thr } < 0) return "No se detectó el inicio de la señal de prueba"
        return null
    }

    // ── Análisis por toma (nativo) ────────────────────────────────────────
    private data class TakeAnalysisOk(
        val take: Take,
        val hDb: FloatArray,
        val peakDbfs: FloatArray,
        val decayDbPerSec: FloatArray,
        val modes: List<Pair<Float, Float>>, // (freqHz, damping)
        val paths: List<PathAgg>, // delayMs, energy, confidence, freqHz
        val directDelayMs: Float,
        val noiseDbfs: Float,
        val peakDbfsOverall: Float, // pico global de la toma (el array peakDbfs de arriba es por banda)
        val maxExcursionProxy: Float
    )

    private sealed class TakeAnalysis {
        class Ok(val v: TakeAnalysisOk) : TakeAnalysis()
        class Failed(val reason: String) : TakeAnalysis()
    }

    private data class PathAgg(
        val delayMs: Float,
        val energy: Float,
        val confidence: Float,
        val freqHz: Float
    )

    private fun analyzeTake(take: Take): TakeAnalysis {
        val jsonStr = runCatching {
            nativeAnalyzeSweep(take.samples, take.sweep, SAMPLE_RATE)
        }.getOrNull() ?: return TakeAnalysis.Failed("El análisis nativo no respondió")
        val json = runCatching { JSONObject(jsonStr) }.getOrNull()
            ?: return TakeAnalysis.Failed("El análisis nativo devolvió algo ilegible")
        if (!json.optBoolean("ok", false))
            return TakeAnalysis.Failed(json.optString("reason", "Análisis fallido"))
        val bands = json.optJSONArray("bands") ?: return TakeAnalysis.Failed("Sin bandas en el análisis")
        val hDb = FloatArray(8); val peak = FloatArray(8); val decay = FloatArray(8)
        for (i in 0 until 8) {
            val b = bands.optJSONObject(i) ?: return TakeAnalysis.Failed("Banda $i incompleta")
            hDb[i] = b.optDouble("hDb", 0.0).toFloat()
            peak[i] = b.optDouble("peakDbfs", -120.0).toFloat()
            decay[i] = b.optDouble("decayDbPerSec", 0.0).toFloat()
        }
        val modes = ArrayList<Pair<Float, Float>>()
        json.optJSONArray("modes")?.let { arr ->
            for (i in 0 until arr.length()) {
                val m = arr.optJSONObject(i) ?: continue
                modes += m.optDouble("freqHz", 0.0).toFloat() to
                    m.optDouble("damping", 0.0).toFloat()
            }
        }
        val paths = ArrayList<PathAgg>()
        json.optJSONArray("paths")?.let { arr ->
            for (i in 0 until arr.length()) {
                val p = arr.optJSONObject(i) ?: continue
                paths += PathAgg(
                    p.optDouble("delayMs", 0.0).toFloat(),
                    p.optDouble("energy", 0.0).toFloat(),
                    p.optDouble("confidence", 0.0).toFloat(),
                    p.optDouble("freqHz", 1000.0).toFloat()
                )
            }
        }
        return TakeAnalysis.Ok(
            TakeAnalysisOk(
                take, hDb, peak, decay, modes, paths,
                json.optDouble("directDelayMs", 0.0).toFloat(),
                json.optDouble("noiseDbfs", -120.0).toFloat(),
                json.optDouble("peakDbfs", -120.0).toFloat(),
                json.optDouble("maxExcursionProxy", 0.0).toFloat()
            )
        )
    }

    // ── Agregación + guardado ─────────────────────────────────────────────
    private sealed class AggregateResult {
        class Done(val result: SweepResult) : AggregateResult()
        class Failed(val reason: String) : AggregateResult()
    }

    private suspend fun aggregateAndSave(
        context: Context,
        points: List<SweepPoint>,
        analyses: List<TakeAnalysis.Ok>
    ): AggregateResult {
        val n = points.size
        // Holdout: puntos guardados para validar (no entran en el ajuste).
        val holdoutIdx = when {
            n >= 5 -> setOf(1, n - 2)
            n >= 3 -> setOf(1)
            else -> emptySet()
        }
        val fit = analyses.filter { it.v.take.pointIndex !in holdoutIdx }
        val holdout = analyses.filter { it.v.take.pointIndex in holdoutIdx }
        if (fit.isEmpty() || holdout.isEmpty())
            return AggregateResult.Failed("Sin puntos de holdout: no se puede validar el ajuste.")

        fun hiTakes(list: List<TakeAnalysis.Ok>) = list.filter { it.v.take.levelName == "alto" }
        val fitHi = hiTakes(fit)
        if (fitHi.isEmpty())
            return AggregateResult.Failed("Sin tomas de nivel alto para el ajuste.")

        // H por banda: mediana de las tomas de ajuste (nivel alto).
        val hDb = FloatArray(8) { b -> median(fitHi.map { it.v.hDb[b] }) }
        val decay = FloatArray(8) { b -> median(fitHi.map { it.v.decayDbPerSec[b] }) }
        // ξ por banda: 1 − dispersión de H entre puntos / 6 dB.
        val xi = FloatArray(8) { b ->
            (1f - (std(fitHi.map { it.v.hDb[b] }) / 6f)).coerceIn(0f, 1f)
        }
        // Headroom por banda: linealidad lo/hi por altavoz.
        val headroom = FloatArray(8)
        val reservePerSpeaker = FloatArray(2) // L, R
        for (s in 0..1) {
            val sp = if (s == 0) Speaker.LEFT else Speaker.RIGHT
            var worst = 3f
            for (b in 0 until 8) {
                val fitSp = fit.filter { it.v.take.speaker == sp }
                val hi = median(fitSp.filter { it.v.take.levelName == "alto" }.map { it.v.hDb[b] })
                val lo = median(fitSp.filter { it.v.take.levelName == "bajo" }.map { it.v.hDb[b] })
                val gain = hi - lo // debe ser ≈ +6 dB si la banda es lineal
                val peakHi = median(fitSp.filter { it.v.take.levelName == "alto" }.map { it.v.peakDbfs[b] })
                val hr = if (gain in 5.0f..7.0f) (-peakHi - 3f).coerceIn(0f, 3f) else 0f
                if (s == 0) headroom[b] = hr else headroom[b] = min(headroom[b], hr)
                worst = min(worst, hr)
            }
            reservePerSpeaker[s] = worst
        }
        val headroomMin = headroom.minOrNull() ?: 0f

        // Modos: cluster por frecuencia (±5 %), apoyo ≥ mitad de tomas.
        val allModes = fitHi.flatMap { it.v.modes }
        val modes = clusterModes(allModes, fitHi.size)
        if (modes.isEmpty())
            return AggregateResult.Failed("No se encontraron modos de sala en las tomas: revisa el volumen y repite.")

        // Trayectorias: cluster por retardo (±2 ms), apoyo ≥ mitad.
        val allPaths = fitHi.flatMap { it.v.paths }
        val paths = clusterPaths(allPaths, fitHi.size)

        // Curvatura: gradiente de retardos directos entre puntos (plano
        // delay = a + b·x + c·y por banda... aquí un solo plano sobre el
        // retardo medio: el mapa por banda usa el retardo de cada banda
        // aproximado por el directo). Con < 5 puntos de ajuste no se mide.
        val fitPointIdx = fitHi.map { it.v.take.pointIndex }.toSet()
        val curvature = FloatArray(8)
        var curvatureConfidence = 0f
        if (fitPointIdx.size >= 5) {
            val delaysByPoint = fitPointIdx.associateWith { idx ->
                median(fitHi.filter { it.v.take.pointIndex == idx }.map { it.v.directDelayMs })
            }
            val (residualMs, _) = planeFitResidual(
                fitPointIdx.map { idx ->
                    val p = points[idx]
                    Triple(p.xM, p.yM, delaysByPoint[idx] ?: 0f)
                }
            )
            val conf = (1f - residualMs / 2f).coerceIn(0f, 1f)
            for (b in 0 until 8) curvature[b] = residualMs
            curvatureConfidence = conf
        }

        // Holdout: error medio absoluto por banda y punto guardado.
        var holdoutErr = 0f
        var holdoutCount = 0
        for (a in hiTakes(holdout)) {
            for (b in 0 until 8) {
                holdoutErr += abs(a.v.hDb[b] - hDb[b])
                holdoutCount++
            }
        }
        holdoutErr = if (holdoutCount > 0) holdoutErr / holdoutCount else 999f
        if (holdoutErr > HOLDOUT_PASS_DB) {
            return AggregateResult.Failed(
                "El ajuste no pasó la validación: error de holdout %.1f dB (máximo %.1f dB). ".format(Locale.ROOT, holdoutErr, HOLDOUT_PASS_DB) +
                    "La sala cambió durante la medición o hubo ruido: repite la sesión en silencio."
            )
        }

        val maxExcursion = fitHi.maxOfOrNull { it.v.maxExcursionProxy } ?: 0f
        val appFile = File(context.filesDir, PROFILE_FILE_NAME)
        val saveJson = runCatching {
            nativeSaveMeasuredProfile(
                hDb, decay, xi, headroom,
                modes.map { it.first }.toFloatArray(),
                modes.map { it.second }.toFloatArray(),
                curvature, curvatureConfidence,
                paths.map { it.energy }.toFloatArray(),
                paths.map { it.delaySpreadS }.toFloatArray(),
                paths.map { it.phaseSpreadRad }.toFloatArray(),
                paths.map { it.confidence }.toFloatArray(),
                holdoutErr, holdoutIdx.size, n,
                maxExcursion, reservePerSpeaker[0], reservePerSpeaker[1],
                System.currentTimeMillis(), appFile.absolutePath
            )
        }.getOrNull() ?: return AggregateResult.Failed("El guardado nativo no respondió.")
        val save = runCatching { JSONObject(saveJson) }.getOrNull()
            ?: return AggregateResult.Failed("El guardado nativo devolvió algo ilegible.")
        if (!save.optBoolean("ok", false))
            return AggregateResult.Failed(save.optString("reason", "No se pudo guardar el perfil medido."))
        val trajectoryConfidence = save.optDouble("trajectoryConfidence", 0.0).toFloat()
        val installed = save.optBoolean("installed", false)
        val profileId = save.optString("profileId", "")

        // Publicar: autoLoad lee el archivo instalado (o el APROX si no se
        // instaló), recalcula la confianza desde el atlas ya lleno y
        // empuja a Ruta A + daemon. Sin esto la UI seguiría en el nivel viejo.
        val level = DSPBridge.autoLoadHcrProfile().coerceIn(0, 4)
        val liveId = DSPBridge.getHcrProfileId()
        val effectiveLevel = if (installed && level >= 2) 2 else level
        val orbitOpen = effectiveLevel >= 2 && trajectoryConfidence >= ORBIT_MIN_CONFIDENCE
        val boostOpen = installed && effectiveLevel >= 2 && headroomMin > 0f

        // Copia en Descargas (respaldo legible + instalación manual por root).
        copyProfileToDownloads(context, appFile)
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putString("date", SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.ROOT).format(Date()))
            .putString("profile_id", profileId)
            .putInt("points", n)
            .putInt("level", effectiveLevel)
            .putFloat("holdout_error_db", holdoutErr)
            .putFloat("trajectory_confidence", trajectoryConfidence)
            .putBoolean("installed", installed)
            .apply()

        // Chequeo de cables/lados (2.5.542): nivel por bocina en los
        // puntos laterales; si el lado contrario suena más fuerte en
        // ambos lados, los cables L/R están cruzados.
        val sideTakes = points.indices.mapNotNull { idx ->
            val hi = analyses.filter { it.v.take.pointIndex == idx && it.v.take.levelName == "alto" }
            val l = hi.firstOrNull { it.v.take.speaker == Speaker.LEFT }?.v?.peakDbfsOverall
            val r = hi.firstOrNull { it.v.take.speaker == Speaker.RIGHT }?.v?.peakDbfsOverall
            if (l != null && r != null) SpeakerSideCheck.Take(points[idx].xM, l, r) else null
        }
        val sideMessage = SpeakerSideCheck.message(SpeakerSideCheck.verdict(sideTakes))
        // Nota de sala 0-100 desde el error de comprobación + historial.
        val roomScore = RoomScore.scoreFromErrorDb(holdoutErr)
        RoomScore.record(context, roomScore, roomScore, n)
        val stamp = SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.ROOT).format(Date())
        val message = buildString {
            append("Medición del $stamp: $n puntos, perfil N$effectiveLevel medido (antes APROX). ")
            append("Nota de tu sala: $roomScore de 100 (${RoomScore.label(roomScore)}), medida en $n lugares y promediada. ")
            if (sideMessage != null) append("$sideMessage ")
            append("Confianza de trayectoria %.2f. ".format(Locale.ROOT, trajectoryConfidence))
            if (orbitOpen) append("ORBIT abierto. ") else append("ORBIT aún cerrado (confianza < 0.65). ")
            if (boostOpen) append("Refuerzo abierto hasta %.1f dB. ".format(Locale.ROOT, headroomMin))
            else append("Refuerzo aún en 0 dB. ")
            append("ARRAY sigue cerrado: hace falta sensor de intensidad (N3). ")
            if (!installed) append("El perfil quedó guardado en la app y en Descargas ($DOWNLOAD_NAME): falta instalarlo en el motor por root para que la corrección (21) use la medida.")
            else append("Perfil instalado en el motor: la corrección (21) ya usa la medida.")
        }
        return AggregateResult.Done(
            SweepResult(
                profileLevel = effectiveLevel,
                profileId = if (liveId.isNotEmpty()) liveId else profileId,
                measuredPoints = n,
                holdoutPoints = holdoutIdx.size,
                holdoutErrorDb = holdoutErr,
                trajectoryConfidence = trajectoryConfidence,
                headroomMinDb = headroomMin,
                installed = installed,
                orbitOpen = orbitOpen,
                boostOpen = boostOpen,
                arrayOpen = false,
                message = message
            )
        )
    }

    // ── Agregación: medianas, clusters, plano ─────────────────────────────
    private fun median(values: List<Float>): Float {
        if (values.isEmpty()) return 0f
        val s = values.sorted()
        return if (s.size % 2 == 1) s[s.size / 2] else (s[s.size / 2 - 1] + s[s.size / 2]) / 2f
    }

    private fun std(values: List<Float>): Float {
        if (values.size < 2) return 0f
        val m = values.average().toFloat()
        var s = 0f
        for (v in values) s += (v - m) * (v - m)
        return sqrt(s / values.size)
    }

    // Modos: agrupa por frecuencia (±5 %); apoyo = tomas distintas que lo
    // vieron / tomas de ajuste. Devuelve (freq, damping) por mediana.
    private fun clusterModes(
        modes: List<Pair<Float, Float>>,
        fitTakes: Int
    ): List<Pair<Float, Float>> {
        if (modes.isEmpty() || fitTakes == 0) return emptyList()
        val sorted = modes.sortedBy { it.first }
        val groups = ArrayList<ArrayList<Pair<Float, Float>>>()
        for (m in sorted) {
            val g = groups.lastOrNull()
            if (g != null && abs(m.first - g.last().first) <= 0.05f * m.first) g += m
            else groups += arrayListOf(m)
        }
        return groups
            .filter { it.size * 2 >= fitTakes }
            .map { g -> median(g.map { it.first }) to median(g.map { it.second }) }
            .sortedBy { it.first }
            .take(16)
    }

    // Trayectorias: agrupa por retardo (±2 ms). La dispersión de retardo
    // es la desviación entre puntos; la de fase, 2π·f·σ_τ (rad, ≤ π).
    private data class ClusteredPath(
        val energy: Float,
        val delaySpreadS: Float,
        val phaseSpreadRad: Float,
        val confidence: Float
    )

    private fun clusterPaths(paths: List<PathAgg>, fitTakes: Int): List<ClusteredPath> {
        if (paths.isEmpty() || fitTakes == 0) return emptyList()
        val sorted = paths.sortedBy { it.delayMs }
        val groups = ArrayList<ArrayList<PathAgg>>()
        for (p in sorted) {
            val g = groups.lastOrNull()
            if (g != null && abs(p.delayMs - g.last().delayMs) <= 2f) g += p
            else groups += arrayListOf(p)
        }
        return groups
            .filter { it.size * 2 >= fitTakes }
            .map { g ->
                val delayStdMs = std(g.map { it.delayMs })
                val freq = median(g.map { it.freqHz })
                val delaySpreadS = delayStdMs / 1000f
                val phaseSpread = min(PI.toFloat(), (2f * PI.toFloat() * freq * delaySpreadS))
                val support = g.size.toFloat() / fitTakes
                ClusteredPath(
                    energy = median(g.map { it.energy }),
                    delaySpreadS = delaySpreadS,
                    phaseSpreadRad = phaseSpread,
                    confidence = (median(g.map { it.confidence }) * support).coerceIn(0f, 1f)
                )
            }
            .sortedByDescending { it.energy }
            .take(16)
    }

    // Ajuste de plano delay = a + b·x + c·y por mínimos cuadrados (3×3).
    // Devuelve (residuo std en ms, confianza no usada aquí).
    private fun planeFitResidual(
        pts: List<Triple<Float, Float, Float>>
    ): Pair<Float, Float> {
        if (pts.size < 3) return 0f to 0f
        // Normal equations: MᵀM · coef = Mᵀd.
        val ata = Array(3) { DoubleArray(3) }
        val atb = DoubleArray(3)
        for ((x, y, d) in pts) {
            val row = doubleArrayOf(1.0, x.toDouble(), y.toDouble())
            for (i in 0..2) {
                for (j in 0..2) ata[i][j] += row[i] * row[j]
                atb[i] += row[i] * d
            }
        }
        // Eliminación gaussiana 3×3.
        val a = Array(3) { i -> DoubleArray(4) { j -> if (j < 3) ata[i][j] else atb[i] } }
        for (col in 0..2) {
            var piv = col
            for (r in col + 1..2) if (abs(a[r][col]) > abs(a[piv][col])) piv = r
            if (abs(a[piv][col]) < 1e-12) return 0f to 0f
            val tmp = a[col]; a[col] = a[piv]; a[piv] = tmp
            for (r in col + 1..2) {
                val f = a[r][col] / a[col][col]
                for (c in col..3) a[r][c] -= f * a[col][c]
            }
        }
        val coef = DoubleArray(3)
        for (i in 2 downTo 0) {
            var s = a[i][3]
            for (j in i + 1..2) s -= a[i][j] * coef[j]
            coef[i] = s / a[i][i]
        }
        var ss = 0.0
        for ((x, y, d) in pts) {
            val pred = coef[0] + coef[1] * x + coef[2] * y
            ss += (d - pred) * (d - pred)
        }
        return sqrt(ss / pts.size).toFloat() to 1f
    }

    // ── Respaldo en Descargas (MediaStore, como GeneziSweepRecorder) ──────
    private fun copyProfileToDownloads(context: Context, appFile: File) {
        if (!appFile.isFile) return
        runCatching {
            val bytes = appFile.readBytes()
            val uri = MediaStore.Downloads.EXTERNAL_CONTENT_URI
            context.contentResolver.query(
                uri, arrayOf(MediaStore.Downloads._ID),
                "${MediaStore.Downloads.DISPLAY_NAME} = ?", arrayOf(DOWNLOAD_NAME), null
            )?.use { c ->
                while (c.moveToNext()) {
                    context.contentResolver.delete(ContentUris.withAppendedId(uri, c.getLong(0)), null, null)
                }
            }
            val values = ContentValues().apply {
                put(MediaStore.Downloads.DISPLAY_NAME, DOWNLOAD_NAME)
                put(MediaStore.Downloads.MIME_TYPE, "application/json")
                put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS)
            }
            val outUri = context.contentResolver.insert(uri, values) ?: return
            context.contentResolver.openOutputStream(outUri)?.use { it.write(bytes) }
        }.onFailure { Log.w(TAG, "no se pudo copiar el perfil a Descargas: ${it.message}") }
    }
}
