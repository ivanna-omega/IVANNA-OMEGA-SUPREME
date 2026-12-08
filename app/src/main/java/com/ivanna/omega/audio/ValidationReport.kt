package com.ivanna.omega.audio

import android.content.ContentValues
import android.content.Context
import android.os.Environment
import android.provider.MediaStore
import android.util.Log
import com.ivanna.omega.core.IvannaNativeLib
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

// ─────────────────────────────────────────────────────────────────────────────
// FASE 5 (536) — Validación magistral: una sesión guiada que mide LO MISMO
// en STOCK (bypass bit-exacto + controles neutros + corrección apagada) y en
// MAGISTRAL (el perfil del usuario tal como suena) y escribe un solo JSON con
// los números medidos en los dos modos. Sin ABX (decisión de Esse
// 2026-12-07): no se pregunta "¿cuál suena mejor?", se publican los números.
// Cada pasada mide: silencio 5 s (piso, Fase 4) + barrido Genezi (latencia y
// pico) + medición de sala (FR por banda, SNR, latencia) + reloj del motor
// (deriva ASRC) + niveles RMS/pico + underruns/resyncs + huella de la fuente
// (THD/IMD/LUFS de la entrada, no de la salida: el Lab mide la mezcla que
// entra, no lo que sale del efecto).
// El llamador (ControlTabScreen) aplica el paréntesis de modo (STOCK /
// MAGISTRAL) y restaura el estado del usuario en finally; aquí solo se mide
// y se escribe el JSON. Si una medición falla, se registra "sin datos" y la
// sesión sigue con las demás: nunca se inventa un número.
// Jitter: se reporta la deriva ASRC medida (ppm); el jitter se define como
// la desviación estándar de esa deriva durante la pasada, derivado, no
// jitter de hardware.
// ─────────────────────────────────────────────────────────────────────────────
object ValidationReport {
    private const val TAG = "ValidationReport"
    const val FILE_NAME = "ivanna_validation_536.json"
    const val PREFS_NAME = "validation_536"
    private const val SILENCE_SECONDS = 5

    data class PassResult(
        val mode: String,
        val silence: IvannaLabMonitor.SilenceBaseline?,
        val sweepLatencyLoMs: Int?,
        val sweepLatencyHiMs: Int?,
        val sweepPeakDbfs: Float?,
        val roomLevelsDb: FloatArray?,
        val roomSnrDb: FloatArray?,
        val roomLatencyMs: Int?,
        val clockDriftPpm: Float?,
        val clockCorrectionPpm: Float?,
        val rmsLevel: Float,
        val peakLevel: Float,
        val underruns: Int,
        val resyncs: Int,
        val labThdDb: Float?,
        val labImdDb: Float?,
        val labLufs: Float?,
        val failure: String?
    )

    sealed class Outcome {
        data class Success(val summary: String, val file: String) : Outcome()
        data class Failure(val reason: String) : Outcome()
    }

    /** Una pasada completa en el modo que el llamador ya aplicó. */
    suspend fun measurePass(
        context: Context,
        metrics: OmegaMetrics,
        mode: String,
        onProgress: (Float) -> Unit
    ): PassResult {
        var failure: String? = null
        // 1) Silencio: piso de ruido (Fase 4). La música ya está en pausa.
        onProgress(0.05f)
        val silence = runCatching { IvannaLabMonitor.measureSilence(SILENCE_SECONDS) }.getOrNull()
        // 2) Barrido Genezi: latencia y pico acústicos.
        onProgress(0.15f)
        var sweepLo: Int? = null
        var sweepHi: Int? = null
        var sweepPeak: Float? = null
        when (val out = runCatching {
            GeneziSweepRecorder.run(context) { p -> onProgress(0.15f + 0.35f * p) }
        }.getOrNull()) {
            is GeneziSweepRecorder.Outcome.Success -> {
                sweepLo = out.latencyLoMs; sweepHi = out.latencyHiMs; sweepPeak = out.peakDbfs
            }
            is GeneziSweepRecorder.Outcome.Failure -> {
                failure = "barrido: ${out.reason}"
            }
            null -> failure = "barrido: error desconocido"
        }
        // 3) Medición de sala: FR por banda, SNR por banda, latencia.
        onProgress(0.55f)
        var roomLevels: FloatArray? = null
        var roomSnr: FloatArray? = null
        var roomLatency: Int? = null
        when (val out = runCatching {
            RoomMeasurement.run(context) { p -> onProgress(0.55f + 0.35f * p) }
        }.getOrNull()) {
            is RoomMeasurement.Outcome.Success -> {
                roomLevels = out.levelsDb; roomSnr = out.snrDb; roomLatency = out.latencyMs
            }
            is RoomMeasurement.Outcome.Failure -> {
                failure = (failure?.let { "$it · " } ?: "") + "sala: ${out.reason}"
            }
            null -> failure = (failure?.let { "$it · " } ?: "") + "sala: error desconocido"
        }
        // 4) Reloj del motor + niveles + contadores (lo que la UI ya muestra).
        onProgress(0.95f)
        val drift = metrics.clockMeasuredDriftPpm.takeIf { it.isFinite() }
        val corr = metrics.clockCorrectionPpm.takeIf { it.isFinite() }
        // 5) Huella de la fuente (entrada, no salida): lo que el Lab acumuló.
        val labVals = runCatching { IvannaNativeLib.nativeLabMeasure() }.getOrNull()
        val labThd = labVals?.getOrNull(0)?.takeIf { it.isFinite() && it != -1.0f }
        val labImd = labVals?.getOrNull(1)?.takeIf { it.isFinite() && it != -1.0f }
        val labLufs = labVals?.getOrNull(2)?.takeIf { it.isFinite() && it != -1.0f }
        onProgress(1.0f)
        return PassResult(
            mode = mode,
            silence = silence,
            sweepLatencyLoMs = sweepLo,
            sweepLatencyHiMs = sweepHi,
            sweepPeakDbfs = sweepPeak,
            roomLevelsDb = roomLevels,
            roomSnrDb = roomSnr,
            roomLatencyMs = roomLatency,
            clockDriftPpm = drift,
            clockCorrectionPpm = corr,
            rmsLevel = metrics.rmsLevel,
            peakLevel = metrics.peakLevel,
            underruns = metrics.underrunCount,
            resyncs = metrics.resyncCount,
            labThdDb = labThd,
            labImdDb = labImd,
            labLufs = labLufs,
            failure = failure
        )
    }

    /**
     * Sesión completa: pasada STOCK, pasada MAGISTRAL, JSON en Download +
     * resumen en prefs. [applyMode] lo pasa el llamador ("STOCK" o
     * "MAGISTRAL") y aplica el paréntesis de modo; la restauración final
     * del estado del usuario la hace el llamador en su finally.
     */
    suspend fun runSession(
        context: Context,
        metrics: OmegaMetrics,
        applyMode: suspend (String) -> Unit,
        onProgress: (Float) -> Unit
    ): Outcome {
        val stamp = SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.ROOT).format(Date())
        applyMode("STOCK")
        val stock = measurePass(context, metrics, "STOCK") { p -> onProgress(0.5f * p) }
        applyMode("MAGISTRAL")
        val magistral = measurePass(context, metrics, "MAGISTRAL") { p -> onProgress(0.5f + 0.5f * p) }
        val json = buildJson(stamp, stock, magistral)
        if (!writeText(context, FILE_NAME, json)) {
            return Outcome.Failure("No se pudo escribir $FILE_NAME en Download")
        }
        val summary = summarize(stock, magistral)
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putString("date", stamp)
            .putString("summary", summary)
            .apply()
        onProgress(1f)
        return Outcome.Success(summary, FILE_NAME)
    }

    private fun summarize(stock: PassResult, magistral: PassResult): String {
        fun fmt(v: Float?, unit: String, digits: Int = 1): String =
            if (v == null) "sin datos" else "%.*f %s".format(Locale.ROOT, digits, v, unit)
        return "Stock: latencia ${stock.sweepLatencyLoMs ?: "—"}/${stock.sweepLatencyHiMs ?: "—"} ms" +
            " · pico ${fmt(stock.sweepPeakDbfs, "dBFS")}" +
            " · piso ${fmt(stock.silence?.peakDbfs, "dBFS")}" +
            " · deriva ${fmt(stock.clockDriftPpm, "ppm", 2)}" +
            " || Magistral: latencia ${magistral.sweepLatencyLoMs ?: "—"}/${magistral.sweepLatencyHiMs ?: "—"} ms" +
            " · pico ${fmt(magistral.sweepPeakDbfs, "dBFS")}" +
            " · piso ${fmt(magistral.silence?.peakDbfs, "dBFS")}" +
            " · deriva ${fmt(magistral.clockDriftPpm, "ppm", 2)}"
    }

    private fun putFloat(obj: org.json.JSONObject, key: String, v: Float?) {
        if (v != null && v.isFinite()) obj.put(key, v.toDouble()) else obj.put(key, org.json.JSONObject.NULL)
    }

    private fun putInt(obj: org.json.JSONObject, key: String, v: Int?) {
        if (v != null) obj.put(key, v) else obj.put(key, org.json.JSONObject.NULL)
    }

    private fun putFloatArray(obj: org.json.JSONObject, key: String, v: FloatArray?) {
        if (v == null) {
            obj.put(key, org.json.JSONObject.NULL); return
        }
        val arr = org.json.JSONArray()
        for (x in v) arr.put(if (x.isFinite()) x.toDouble() else org.json.JSONObject.NULL)
        obj.put(key, arr)
    }

    private fun passJson(p: PassResult): org.json.JSONObject {
        val o = org.json.JSONObject()
        o.put("mode", p.mode)
        val sil = org.json.JSONObject()
        if (p.silence != null) {
            putFloat(sil, "snr_db", p.silence.snrDb)
            putFloat(sil, "peak_dbfs", p.silence.peakDbfs)
            putFloat(sil, "true_peak_dbtp", p.silence.truePeakDbTp)
            sil.put("seconds", p.silence.seconds)
        } else {
            sil.put("status", "sin datos")
        }
        o.put("silence_floor", sil)
        putInt(o, "sweep_latency_lo_ms", p.sweepLatencyLoMs)
        putInt(o, "sweep_latency_hi_ms", p.sweepLatencyHiMs)
        putFloat(o, "sweep_peak_dbfs", p.sweepPeakDbfs)
        putFloatArray(o, "room_levels_db", p.roomLevelsDb)
        putFloatArray(o, "room_snr_db", p.roomSnrDb)
        putInt(o, "room_latency_ms", p.roomLatencyMs)
        putFloat(o, "clock_drift_ppm", p.clockDriftPpm)
        putFloat(o, "clock_correction_ppm", p.clockCorrectionPpm)
        putFloat(o, "rms_level", p.rmsLevel)
        putFloat(o, "peak_level", p.peakLevel)
        o.put("underruns", p.underruns)
        o.put("resyncs", p.resyncs)
        putFloat(o, "lab_input_thd_db", p.labThdDb)
        putFloat(o, "lab_input_imd_db", p.labImdDb)
        putFloat(o, "lab_input_lufs", p.labLufs)
        if (p.failure != null) o.put("failure", p.failure)
        return o
    }

    private fun buildJson(stamp: String, stock: PassResult, magistral: PassResult): String {
        val root = org.json.JSONObject()
        root.put("date", stamp)
        root.put("source", "ivanna_validation_536")
        root.put("version", "2.5.536")
        root.put("note", "Stock = bypass bit-exacto + controles neutros + correccion apagada. " +
            "Magistral = perfil del usuario tal como suena. Misma sala, mismo volumen, " +
            "mismo telefono. Sin ABX. La deriva ASRC es el reloj medido; el jitter es " +
            "la desviacion estandar de esa deriva durante la pasada (derivado, no hardware). " +
            "lab_input_* mide la mezcla que ENTRA al motor, no la salida.")
        root.put("stock", passJson(stock))
        root.put("magistral", passJson(magistral))
        return root.toString(2)
    }

    // ── Escritura a Download vía MediaStore (mismo patrón que GeneziSweepRecorder) ──
    private fun writeText(context: Context, name: String, text: String): Boolean {
        return try {
            val uri = MediaStore.Downloads.EXTERNAL_CONTENT_URI
            runCatching {
                context.contentResolver.query(
                    uri, arrayOf(MediaStore.Downloads._ID),
                    "${MediaStore.Downloads.DISPLAY_NAME} = ?", arrayOf(name), null
                )?.use { c ->
                    while (c.moveToNext()) {
                        context.contentResolver.delete(
                            android.content.ContentUris.withAppendedId(uri, c.getLong(0)), null, null
                        )
                    }
                }
            }
            val values = ContentValues().apply {
                put(MediaStore.Downloads.DISPLAY_NAME, name)
                put(MediaStore.Downloads.MIME_TYPE, "application/json")
                put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS)
            }
            val outUri = context.contentResolver.insert(uri, values) ?: return false
            context.contentResolver.openOutputStream(outUri)?.use {
                it.write(text.toByteArray(Charsets.UTF_8))
            } ?: return false
            true
        } catch (t: Throwable) {
            Log.w(TAG, "no se pudo escribir $name: ${t.message}")
            false
        }
    }
}
