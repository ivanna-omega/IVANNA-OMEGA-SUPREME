package com.ivanna.omega.audio

import android.util.Log
import com.ivanna.omega.core.IvannaNativeLib
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch

// ─────────────────────────────────────────────────────────────────────────────
// IvannaLabMonitor — puente a nativeLabFeed/Measure/Report/Reset (FASE 3A).
// feed() se llama desde el loop real de captura de PlaybackCaptureService
// (audio ya intercalado L,R capturado por MediaProjection — mismo buffer que
// alimenta IvannaNpeEngine/SpatialAudioEngineV2, no un buffer sintético).
// startAutoMeasure() dispara measure()+report() cada 30s en un coroutine
// propio; el resultado se expone como StateFlow<LabSnapshot?> para
// IvannaLabScreen (o cualquier otra pantalla) sin acoplarse al ciclo de vida
// de la captura.
// ─────────────────────────────────────────────────────────────────────────────
object IvannaLabMonitor {

    private const val TAG = "IvannaLabMonitor"
    private const val AUTO_MEASURE_INTERVAL_MS = 30_000L

    data class LabSnapshot(
        val thd: Float,
        val imd: Float,
        val lufs: Float,
        val luRange: Float,
        val snr: Float,
        val peak: Float,
        val truepeak: Float,
        val report: String,
        val timestampMs: Long
    )

    // FASE 4 (536) — piso de ruido en silencio total (medición DIGITAL de la
    // captura, no analógica: el RMS de la captura no ve ruido de LDO/fuente).
    data class SilenceBaseline(
        val snrDb: Float,
        val peakDbfs: Float,
        val truePeakDbTp: Float,
        val seconds: Int,
        val timestampMs: Long
    )

    private val _silenceBaseline = MutableStateFlow<SilenceBaseline?>(null)
    val silenceBaseline: StateFlow<SilenceBaseline?> = _silenceBaseline

    private val _snapshot = MutableStateFlow<LabSnapshot?>(null)
    val snapshot: StateFlow<LabSnapshot?> = _snapshot

    private val _autoMeasureActive = MutableStateFlow(false)
    val autoMeasureActive: StateFlow<Boolean> = _autoMeasureActive

    private val scope = CoroutineScope(Dispatchers.Default + SupervisorJob())
    private var autoJob: Job? = null

    /** Alimenta el analizador con [frames] frames estéreo intercalados. */
    fun feed(interleavedStereo: FloatArray, frames: Int) {
        if (!IvannaNativeLib.isLoaded || frames <= 0) return
        try {
            IvannaNativeLib.nativeLabFeed(interleavedStereo, frames)
        } catch (e: Throwable) {
            Log.w(TAG, "feed: $e")
        }
    }

    /** Mide una vez ahora mismo y actualiza el StateFlow (no bloquea el hilo de audio). */
    fun measureNow() {
        if (!IvannaNativeLib.isLoaded) return
        scope.launch {
            try {
                val vals = IvannaNativeLib.nativeLabMeasure() ?: return@launch
                if (vals.size < 7) return@launch
                val report = runCatching { IvannaNativeLib.nativeLabReport() }.getOrDefault("")
                _snapshot.value = LabSnapshot(
                    thd = vals[0], imd = vals[1], lufs = vals[2], luRange = vals[3],
                    snr = vals[4], peak = vals[5], truepeak = vals[6],
                    report = report, timestampMs = System.currentTimeMillis()
                )
            } catch (e: Throwable) {
                Log.w(TAG, "measureNow: $e")
            }
        }
    }

    fun startAutoMeasure() {
        if (autoJob?.isActive == true) return
        _autoMeasureActive.value = true
        autoJob = scope.launch {
            while (_autoMeasureActive.value) {
                measureNow()
                delay(AUTO_MEASURE_INTERVAL_MS)
            }
        }
    }

    fun stopAutoMeasure() {
        _autoMeasureActive.value = false
        autoJob?.cancel()
        autoJob = null
    }

    fun resetAndStart() {
        if (IvannaNativeLib.isLoaded) {
            runCatching { IvannaNativeLib.nativeLabReset() }
            runCatching { IvannaNativeLib.nativeResetClipCount() }
        }
        _snapshot.value = null
        startAutoMeasure()
    }

    /**
     * FASE 4 (536) — mide el piso de ruido en silencio total.
     * El llamador debe haber pausado la música y dejado la sala en silencio;
     * la captura real sigue alimentando el analizador vía feed() (si no
     * llega ningún buffer nuevo, el nativo devuelve el centinela -1.0f
     * "no medido" y se devuelve null: NO se inventa un número).
     * Devuelve el piso medido (snr/peak/truepeak) o null si no hubo datos.
     */
    suspend fun measureSilence(seconds: Int = 5): SilenceBaseline? {
        if (!IvannaNativeLib.isLoaded) return null
        val secs = seconds.coerceIn(2, 30)
        runCatching { IvannaNativeLib.nativeLabReset() }
        delay(secs * 1000L)
        val vals = runCatching { IvannaNativeLib.nativeLabMeasure() }.getOrNull() ?: return null
        if (vals.size < 7) return null
        // Centinela nativo: peak == -1.0f Y snr == -1.0f = "no medido".
        if (vals[5] == -1.0f && vals[4] == -1.0f) return null
        val base = SilenceBaseline(
            snrDb = vals[4], peakDbfs = vals[5], truePeakDbTp = vals[6],
            seconds = secs, timestampMs = System.currentTimeMillis()
        )
        _silenceBaseline.value = base
        return base
    }
}
