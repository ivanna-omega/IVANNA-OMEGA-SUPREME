package com.ivanna.omega.audio

import android.media.AudioFormat
import android.media.AudioRecord
import android.util.Log
import com.ivanna.omega.core.NativeLibraryLoader
import kotlinx.coroutines.*

/**
 * Clock telemetry read from the native effect beacon.
 * callbackRateHz/driftPpm describe software callback cadence, not DAC clock.
 * hardwareClockValid is true only when real HAL/PCM timestamps are published.
 */
data class AudioClockTelemetry(
    val callbackValid: Boolean = false,
    val callbackRateHz: Float = 0f,
    val callbackDriftPpm: Float = 0f,
    val hardwareClockValid: Boolean = false,
    val hardwareRateHz: Float = 0f,
    val hardwareDriftPpm: Float = 0f
)

/**
 * v2.5.531 (§5.3) — Handshake de arranque del puente [BRIDGE_START].
 *
 * El puente de la app (audioRouteBridgeLoop, hilo nativo que lee el bus
 * local del efecto cada 30 ms) nunca arrancaba en la 530 y nadie lo
 * veía: cero líneas en el registro. Este objeto deja constancia con
 * CINCO estados nombrados y UNA línea de registro por paso:
 *  1. veredicto de la puerta (IntegrityGate: verificado / cerrado + motivo),
 *  2. lib cargada (sí/no),
 *  3. init DSP alcanzado (sí/no + resultado),
 *  4. hilo del puente arrancado (sí/no + hora),
 *  5. última lectura del puente (edad de la última muestra del bus).
 * La pantalla «Salud del sistema» lee [snapshot] y muestra los cinco
 * datos + daemon / sesión viva + sello / fuente LPC / estado del
 * árbitro. Sin esto, el próximo «no arranca» vuelve a ser un misterio.
 *
 * Reintento con backoff: si el hilo del puente muere o nunca arranca,
 * se reintenta al reanudar (MainActivity.onResume →
 * checkAndRetryNow()) y cada 30 s hasta [MAX_RETRIES] veces, con
 * constancia en el registro; nunca un puente muerto en silencio. El
 * reintento re-ejecuta el init DSP (nativeInitDSP es idempotente y su
 * guard se resetea si la creación del hilo falló, lado JNI).
 */
object BridgeStartHandshake {
    private const val TAG = "BRIDGE_START"
    const val RETRY_INTERVAL_MS = 30_000L
    const val MAX_RETRIES = 10

    data class Snapshot(
        /** null = aún sin veredicto (la app no llegó a verificar). */
        val gateVerified: Boolean? = null,
        val gateLocked: Boolean? = null,
        val gateReason: String = "—",
        val libLoaded: Boolean? = null,
        val dspInitReached: Boolean? = null,
        val dspInitOk: Boolean? = null,
        val bridgeStarted: Boolean? = null,
        val bridgeRunning: Boolean? = null,
        /** Hora (wall clock, ms) en que arrancó el hilo; null = nunca. */
        val bridgeStartedAtMs: Long? = null,
        /** Edad de la última lectura del puente en ms; -1 = nunca leyó. */
        val lastBridgeReadAgeMs: Long? = null,
        val bridgeFrames: Long = 0L,
        val retryAttempts: Int = 0,
        val maxRetries: Int = MAX_RETRIES
    ) {
        /** El puente está vivo: hilo arrancado y corriendo. */
        val bridgeAlive: Boolean get() = bridgeStarted == true && bridgeRunning == true
    }

    private val _snapshot = kotlinx.coroutines.flow.MutableStateFlow(Snapshot())
    val snapshot: kotlinx.coroutines.flow.StateFlow<Snapshot> = _snapshot

    /** 1. Veredicto de la puerta (IVANNAApplication + MainActivity).
     * Una sola línea por paso: si el veredicto no cambió (los dos call
     * sites informan lo mismo), no se vuelve a registrar. */
    fun noteGate(verified: Boolean, locked: Boolean, reason: String = "") {
        val prev = _snapshot.value
        val r = reason.ifBlank { if (locked) "puerta cerrada" else "verificado" }
        if (prev.gateVerified == verified && prev.gateLocked == locked && prev.gateReason == r) return
        _snapshot.value = prev.copy(
            gateVerified = verified, gateLocked = locked,
            gateReason = r
        )
        android.util.Log.i(TAG, "[BRIDGE_START] paso=puerta verificado=$verified bloqueado=$locked motivo=${_snapshot.value.gateReason}")
    }

    /** 2. Lib cargada (MainActivity, antes del init DSP). Una sola línea
     * por valor: repetir el mismo valor no vuelve a registrar. */
    fun noteLibLoaded(loaded: Boolean) {
        if (_snapshot.value.libLoaded == loaded) return
        _snapshot.value = _snapshot.value.copy(libLoaded = loaded)
        android.util.Log.i(TAG, "[BRIDGE_START] paso=lib cargada=$loaded")
    }

    /** 3. Init DSP alcanzado (MainActivity, resultado de nativeInitDSP).
     * Una sola línea por valor (el reintento ya registra su propia
     * línea «reintento N/10»). */
    fun noteDspInit(reached: Boolean, ok: Boolean) {
        val prev = _snapshot.value
        if (prev.dspInitReached == reached && prev.dspInitOk == ok) return
        _snapshot.value = prev.copy(dspInitReached = reached, dspInitOk = ok)
        android.util.Log.i(TAG, "[BRIDGE_START] paso=init_dsp alcanzado=$reached ok=$ok")
    }

    /**
     * 4+5. Estado del hilo del puente (leído del JNI). Se registra UNA
     * línea solo cuando cambia (arrancado/parado) o en la primera
     * lectura: el refresco periódico (30 s) no spamea el registro.
     */
    fun noteBridgeStatus(started: Boolean, running: Boolean, lastReadAgeMs: Long, frames: Long, startedAtMs: Long?) {
        val prev = _snapshot.value
        val changed = prev.bridgeStarted != started || prev.bridgeRunning != running ||
            prev.bridgeStartedAtMs == null && startedAtMs != null
        // 2.5.534 (Fase 1, punto 6): el puente observado vivo resetea el
        // presupuesto de reintentos — si no, un agotamiento viejo dejaba
        // sin reintentos para siempre al próximo fallo real. También se
        // limpia el aviso de agotamiento para que un próximo agotamiento
        // vuelva a avisar una vez.
        val aliveReset = started && running && (prev.retryAttempts != 0 || retryExhaustedLogged)
        _snapshot.value = prev.copy(
            bridgeStarted = started, bridgeRunning = running,
            bridgeStartedAtMs = startedAtMs ?: prev.bridgeStartedAtMs,
            lastBridgeReadAgeMs = lastReadAgeMs, bridgeFrames = frames,
            retryAttempts = if (aliveReset) 0 else prev.retryAttempts
        )
        if (aliveReset) retryExhaustedLogged = false
        if (changed) {
            android.util.Log.i(TAG, "[BRIDGE_START] paso=hilo_puente arrancado=$started corriendo=$running ultima_lectura_hace_ms=$lastReadAgeMs frames=$frames")
        }
    }

    /**
     * Lee el estado del hilo desde el JNI y lo anota (pasos 4+5).
     * Devuelve true si el puente está vivo. Sin lib cargada o sin
     * símbolo, no inventa nada: devuelve false y conserva el último
     * snapshot conocido.
     */
    fun refreshBridgeStatus(): Boolean {
        val v = runCatching { AudioEngine.bridgeThreadStatusStatic() }.getOrNull() ?: return false
        if (v.size < 5) return false
        val started = v[0] >= 0.5f
        val running = v[1] >= 0.5f
        val lastReadAgeMs = v[2].toLong()
        val frames = v[3].toLong()
        val startedAtAgeMs = v[4].toLong()
        val startedAtMs = if (startedAtAgeMs >= 0L) System.currentTimeMillis() - startedAtAgeMs else null
        noteBridgeStatus(started, running, lastReadAgeMs, frames, startedAtMs)
        return started && running
    }

    // ── Reintento con backoff ──────────────────────────────────────────
    @Volatile private var retryAction: (() -> Boolean)? = null
    @Volatile private var retryLoopStarted = false
    // 2.5.534 (Fase 1, punto 6): el aviso de agotamiento se registra
    // una sola vez por episodio (ver checkAndRetryNow).
    @Volatile private var retryExhaustedLogged = false

    /**
     * Registra cómo reintentar el arranque (MainActivity: re-ejecutar
     * nativeInitDSP con la SR del HAL). La acción devuelve true si el
     * init llegó a ok. No se ejecuta aquí: la ejecuta el bucle de
     * reintento o checkAndRetryNow().
     */
    fun registerRetry(action: () -> Boolean) {
        retryAction = action
    }

    /** Un intento de reintento, con constancia. Devuelve true si el puente quedó vivo. */
    fun checkAndRetryNow(): Boolean {
        if (refreshBridgeStatus()) return true
        val action = retryAction ?: return false
        val cur = _snapshot.value
        if (cur.retryAttempts >= cur.maxRetries) {
            // 2.5.534 (Fase 1, punto 6): el aviso de agotamiento se
            // registra UNA vez por episodio — antes el bucle de 30 s lo
            // repetía para siempre. El bucle sigue como monitor (una
            // llamada JNI por tick); el presupuesto vuelve solo cuando
            // el puente se observa vivo (noteBridgeStatus).
            if (!retryExhaustedLogged) {
                retryExhaustedLogged = true
                android.util.Log.w(TAG, "[BRIDGE_START] reintento agotado (${cur.retryAttempts}/${cur.maxRetries}) — puente muerto, sin más reintentos automáticos")
            }
            return false
        }
        _snapshot.value = cur.copy(retryAttempts = cur.retryAttempts + 1)
        android.util.Log.i(TAG, "[BRIDGE_START] reintento ${cur.retryAttempts + 1}/${cur.maxRetries} del arranque del puente")
        val ok = runCatching { action() }.getOrDefault(false)
        noteDspInit(reached = true, ok = ok)
        return refreshBridgeStatus()
    }

    /**
     * Bucle de reintento cada 30 s hasta MAX_RETRIES (hilo daemon, una
     * sola vez). Solo reintenta si el puente NO está vivo; si está
     * vivo, duerme sin tocar nada. Arranca en MainActivity.onCreate.
     */
    fun startRetryLoop() {
        if (retryLoopStarted) return
        retryLoopStarted = true
        Thread({
            while (true) {
                try {
                    Thread.sleep(RETRY_INTERVAL_MS)
                } catch (_: InterruptedException) {
                    break
                }
                runCatching { checkAndRetryNow() }
            }
        }, "bridge-start-retry").apply { isDaemon = true }.start()
    }
}

/**
 * Estado del core ASRC software (AsrcClockController), publicado por el
 * daemon de la ruta Magisk desde 2026-10-24 — antes el controlador compilaba
 * y tenía tests propios pero ningún consumidor real lo instanciaba, así que
 * el módulo instalado nunca mostraba nada distinto para el usuario. Sigue
 * siendo un servo software sobre el resampler, no un actuador físico.
 */
enum class AsrcSoftwareState { UNKNOWN, INIT, WAITING_FOR_SAMPLES, TRACKING, HOLD, BYPASS, FAULT }

data class AsrcSoftwareTelemetry(
    val valid: Boolean = false,
    val state: AsrcSoftwareState = AsrcSoftwareState.UNKNOWN,
    val driftPpm: Float = 0f,
    val targetPpm: Float = 0f,
    val appliedRatio: Float = 1f
)

/**
 * Telemetría VIVA del ASRC del daemon (518, asrc_telemetry.shm, JNI directo).
 * Es el lazo que sí actúa sobre el audio: el puente del efecto + ivanna_asrcd.
 * framesState: 0=ok 1=ausente 2=inválido 3=viejo (sin música o efecto parado).
 * bridgeAppliedRatio es el ratio que el puente APLICA al PCM: si es 1.0 con
 * locked=true, el resampler no está actuando. valid=false = "no disponible".
 * La pantalla que lo muestra la cablea el coordinador de telemetría (G-47).
 */
data class DaemonAsrcTelemetry(
    val valid: Boolean = false,
    val locked: Boolean = false,
    val driftPpm: Float = 0f,
    val ratio: Float = 1f,
    val bridgeAppliedRatio: Float = 1f,
    val servoSamples: Int = 0,
    val framesAgeMs: Long = -1L,
    val framesState: Int = 3,
    val killDaemon: Boolean = false,
    val killBridge: Boolean = false,
    val servoUpdates: Long = 0L,
    val bridgeUnderflow: Int = 0,
    val bridgeFallbacks: Int = 0
)

/**
 * Write-stage ASRC PAL (v5): el actuador real en la ruta de audio viva.
 * La .so interpuesta en el HAL (/vendor/bin/hw/android.hardware.audio.service_64)
 * reescribe /data/vendor/ivanna_audio/pal_asrc_stage.txt cada 5 s; el daemon
 * (root) lo lee y lo releva en GET_CLOCK_TELEMETRY (ver
 * include/write_stage_asrc_telemetry.hpp). valid=false = dump ausente,
 * viejo o inválido: el panel muestra "no disponible", nunca un valor simulado.
 * Distinto del "core ASRC software" de arriba, que es solo telemetría del
 * servo sin consumidor en ninguna ruta de audio.
 */
data class WriteStageAsrcTelemetry(
    val valid: Boolean = false,
    val pid: Int = 0,
    val enabled: Boolean = false,
    val ratio: Float = 1f,
    val driftPpm: Float = 0f,
    val kalmanDriftPpm: Float = 0f,
    val clock: String = "unknown",
    val opens: Long = 0L,
    val ok: Long = 0L,
    val saturated: Boolean = false,
    val firTaps: Int = 0,
    val neon: Boolean = false,
    val ageMs: Long = 0L,
    // Bug #4 residual (513): el motivo de ausencia del write-stage
    // (write_stage_reason) lo emite el daemon pero nadie lo leia.
    val reason: String = ""
)

/**
 * AudioEngine v1.5 — Motor de audio DSP.
 */
class AudioEngine {
    companion object {
        private const val TAG = "AudioEngine"
        /** SR real del hardware — hardcodear 96kHz rompía la captura en dispositivos 48k. */
        @Volatile var SAMPLE_RATE: Int = android.media.AudioTrack.getNativeOutputSampleRate(
            android.media.AudioManager.STREAM_MUSIC).takeIf { it in 8000..384000 } ?: 48000  // paridad con gates nativos 1caeb1cb: nativas directas hasta 384k
        private const val CHANNEL_CONFIG = AudioFormat.CHANNEL_IN_STEREO
        private const val AUDIO_FORMAT = AudioFormat.ENCODING_PCM_FLOAT

        @Volatile private var libLoaded = NativeLibraryLoader.ensureLoaded()

        fun homeostasis(n: Float, omega: Float, mu: Float = 0.3f): Float {
            if (omega.isNaN() || omega.isInfinite()) return n
            if (n.isNaN() || n.isInfinite()) return omega
            return (n + mu * omega) / (1.0f + mu)
        }

        fun nativeSetAntiDolbyScoresStatic(speech: Float, music: Float, bass: Float) {
            if (!libLoaded) return
            try {
                nativeSetAntiDolbyScoresJni(speech, music, bass)
            } catch (e: UnsatisfiedLinkError) {
                Log.w(TAG, "nativeSetAntiDolbyScores JNI no disponible")
            }
        }

        @JvmStatic
        private external fun nativeSetAntiDolbyScoresJni(speech: Float, music: Float, bass: Float)

        /**
         * Returns true only when the app-process JNI setter was dispatched without an exception.
         * This is NOT a DSP read-back and must not be reported as confirmed application.
         */
        fun nativeSetRouteProfileStatic(bassBoostDb: Float, dialogBoostDb: Float, widenerMult: Float): Boolean {
            if (!libLoaded) return false
            val b = if (bassBoostDb.isFinite()) bassBoostDb.coerceIn(-18f, 18f) else 0f
            val d = if (dialogBoostDb.isFinite()) dialogBoostDb.coerceIn(-18f, 18f) else 0f
            val w = if (widenerMult.isFinite()) widenerMult.coerceIn(0f, 3f) else 1f
            return runCatching {
                nativeSetRouteProfileJni(b, d, w)
                true
            }.onFailure { Log.w(TAG, "nativeSetRouteProfileStatic: $it") }.getOrDefault(false)
        }

        @JvmStatic
        private external fun nativeSetRouteProfileJni(bassBoostDb: Float, dialogBoostDb: Float, widenerMult: Float)

        // FIX DAC USB-C: bypass del HRTF al cambiar ruta de audio a USB-C.
        // Llamar nativeSetHrtfWetDryStatic(0f) + nativeFlushHrtfHistoryStatic()
        // cuando Android rota al DAC; restaurar con nativeSetHrtfWetDryStatic(1f)
        // tras ~150ms (History ya limpio, sin riesgo de ruido).
        fun nativeSetHrtfWetDryStatic(wet: Float) {
            if (!libLoaded) return
            runCatching { nativeSetHrtfWetDryJni(wet.coerceIn(0f, 1f)) }
                .onFailure { Log.w(TAG, "nativeSetHrtfWetDry: $it") }
        }

        fun nativeFlushHrtfHistoryStatic() {
            if (!libLoaded) return
            runCatching { nativeFlushHrtfHistoryJni() }
                .onFailure { Log.w(TAG, "nativeFlushHrtfHistory: $it") }
        }

        @JvmStatic private external fun nativeSetHrtfWetDryJni(wet: Float)
        @JvmStatic private external fun nativeFlushHrtfHistoryJni()

        /**
         * Low-frequency diagnostics for the clock path. Does not alter audio.
         * Invalid/missing beacon data is reported as unavailable, never guessed.
         */
        fun getClockTelemetryStatic(): AudioClockTelemetry {
            val direct = if (!libLoaded) AudioClockTelemetry() else runCatching {
                val v = nativeGetClockTelemetryJni() ?: return@runCatching AudioClockTelemetry()
                if (v.size < 6) return@runCatching AudioClockTelemetry()
                AudioClockTelemetry(
                    callbackValid = v[0] >= 0.5f,
                    callbackRateHz = v[1],
                    callbackDriftPpm = v[2],
                    hardwareClockValid = v[3] >= 0.5f,
                    hardwareRateHz = v[4],
                    hardwareDriftPpm = v[5]
                )
            }.getOrElse {
                Log.w(TAG, "Clock telemetry unavailable: $it")
                AudioClockTelemetry()
            }
            // El beacon vive en /data/adb/ivanna_omega (ivanna_data_file): una app untrusted_app normalmente NO puede
            // abrirlo y el JNI devuelve "no válido" aunque el efecto sí publique. El daemon (root) lo relevará.
            if (direct.callbackValid || direct.hardwareClockValid) return direct
            val d = DaemonClockRelay.fetch() ?: return direct
            return AudioClockTelemetry(
                // Hallazgo app 513 (H1): el respondedor vivo emite snake_case
                // (callback_valid, ...); el camelCase era del command_server
                // muerto. Con camelCase todo leia false siempre.
                callbackValid = d.optBoolean("callback_valid", false),
                callbackRateHz = d.optDouble("callback_rate_hz", 0.0).toFloat(),
                callbackDriftPpm = d.optDouble("callback_drift_ppm", 0.0).toFloat(),
                hardwareClockValid = d.optBoolean("hardware_valid", false),
                hardwareRateHz = d.optDouble("hardware_rate_hz", 0.0).toFloat(),
                hardwareDriftPpm = d.optDouble("hardware_drift_ppm", 0.0).toFloat()
            )
        }

        @JvmStatic private external fun nativeGetClockTelemetryJni(): FloatArray?

        /**
         * v2.5.531 — Estado del hilo del puente (audioRouteBridgeLoop,
         * ivanna_omega_jni.cpp). FloatArray[5]: [0] arrancado (1/0),
         * [1] corriendo (1/0), [2] edad de la última lectura del bus en
         * ms (-1 = nunca leyó), [3] frames publicados, [4] edad del
         * arranque en ms (-1 = nunca arrancó). null = sin lib / sin símbolo.
         */
        fun bridgeThreadStatusStatic(): FloatArray? {
            if (!libLoaded) return null
            return runCatching { nativeBridgeThreadStatusJni() }
                .onFailure { Log.w(TAG, "bridgeThreadStatus JNI no disponible: $it") }
                .getOrNull()
        }

        @JvmStatic private external fun nativeBridgeThreadStatusJni(): FloatArray?

        /**
         * 2.5.531 (LPC Ruta B, criterio de Esse) — último frame LPC del
         * efecto (bus local, ABI v23), leído por el puente JNI.
         * FloatArray[6]: [válido 1/0, confianza 0..1, ganancia dB,
         * transitorio 1/0, edad ms (-1 = nunca), sessionId].
         * null = sin lib / sin símbolo. Válido solo si el frame es
         * fresco (≤2000 ms): un frame viejo no es un modelo real.
         */
        fun routeBPredictiveStatic(): FloatArray? {
            if (!libLoaded) return null
            return runCatching { nativeRouteBPredictiveJni() }
                .onFailure { Log.w(TAG, "routeBPredictive JNI no disponible: $it") }
                .getOrNull()
        }

        @JvmStatic private external fun nativeRouteBPredictiveJni(): FloatArray?

        /**
         * Estado del core ASRC software leído del canal IPC del daemon
         * (asrc_state_bridge.hpp). valid=false si el daemon no está corriendo
         * con --hal-clock (Ruta A sin Magisk, o módulo detenido) — se reporta
         * "no disponible" en vez de simular TRACKING.
         */
        fun getAsrcStateStatic(): AsrcSoftwareTelemetry {
            val direct = if (!libLoaded) AsrcSoftwareTelemetry() else getAsrcStateDirect()
            if (direct.valid) return direct
            // /data/vendor/ivanna_audio/asrc_state es 0660 root: la app no lo abre. Relevo por el daemon.
            val d = DaemonClockRelay.fetch() ?: return direct
            if (!d.optBoolean("asrc_valid", false)) return direct
            return AsrcSoftwareTelemetry(
                valid = true,
                state = asrcStateFromCode(d.optInt("asrc_state", -1)),
                driftPpm = d.optDouble("asrc_drift_ppm", 0.0).toFloat(),
                targetPpm = d.optDouble("asrc_target_ppm", 0.0).toFloat(),
                appliedRatio = d.optDouble("asrc_ratio", 1.0).toFloat()
            )
        }

        /**
         * Write-stage ASRC PAL (v5) relevado por el daemon en
         * GET_CLOCK_TELEMETRY (campos writeStage*). valid=false si el daemon
         * no lo ve (dump ausente/viejo/inválido o módulo principal sin el
         * write-stage): se reporta "no disponible", nunca un valor simulado.
         */
        fun getWriteStageAsrcStatic(): WriteStageAsrcTelemetry {
            val d = DaemonClockRelay.fetch() ?: return WriteStageAsrcTelemetry()
            // Hallazgo app 513 (H1/H4): claves snake_case del respondedor
            // vivo; el motivo viaja aunque valid=false (es el caso que
            // importa: v5 retirado). El respondedor no emite pid: queda 0.
            val reason = d.optString("write_stage_reason", "")
            if (!d.optBoolean("write_stage_valid", false))
                return WriteStageAsrcTelemetry(reason = reason)
            return WriteStageAsrcTelemetry(
                valid = true,
                pid = 0,
                enabled = d.optBoolean("write_stage_enabled", false),
                ratio = d.optDouble("write_stage_ratio", 1.0).toFloat(),
                driftPpm = d.optDouble("write_stage_drift_ppm", 0.0).toFloat(),
                kalmanDriftPpm = d.optDouble("write_stage_kalman_ppm", 0.0).toFloat(),
                clock = d.optString("write_stage_clock", "unknown"),
                opens = d.optLong("write_stage_opens", 0L),
                ok = d.optLong("write_stage_ok", 0L),
                saturated = d.optInt("write_stage_sat", 0) != 0,
                firTaps = d.optInt("write_stage_fir_taps", 0),
                neon = d.optInt("write_stage_neon", 0) != 0,
                ageMs = d.optLong("write_stage_age_ms", 0L),
                reason = reason
            )
        }

        private fun asrcStateFromCode(code: Int): AsrcSoftwareState = when (code) {
            0 -> AsrcSoftwareState.INIT
            1 -> AsrcSoftwareState.WAITING_FOR_SAMPLES
            2 -> AsrcSoftwareState.TRACKING
            3 -> AsrcSoftwareState.HOLD
            4 -> AsrcSoftwareState.BYPASS
            5 -> AsrcSoftwareState.FAULT
            else -> AsrcSoftwareState.UNKNOWN
        }

        private fun getAsrcStateDirect(): AsrcSoftwareTelemetry {
            return runCatching {
                val v = nativeGetAsrcStateJni() ?: return@runCatching AsrcSoftwareTelemetry()
                if (v.size < 5 || v[0] < 0.5f) return@runCatching AsrcSoftwareTelemetry()
                val state = when (v[1].toInt()) {
                    0 -> AsrcSoftwareState.INIT
                    1 -> AsrcSoftwareState.WAITING_FOR_SAMPLES
                    2 -> AsrcSoftwareState.TRACKING
                    3 -> AsrcSoftwareState.HOLD
                    4 -> AsrcSoftwareState.BYPASS
                    5 -> AsrcSoftwareState.FAULT
                    else -> AsrcSoftwareState.UNKNOWN
                }
                AsrcSoftwareTelemetry(
                    valid = true,
                    state = state,
                    driftPpm = v[2],
                    targetPpm = v[3],
                    appliedRatio = v[4]
                )
            }.getOrElse {
                Log.w(TAG, "ASRC state telemetry unavailable: $it")
                AsrcSoftwareTelemetry()
            }
        }

        @JvmStatic private external fun nativeGetAsrcStateJni(): FloatArray?

        /**
         * Telemetría VIVA del ASRC del daemon (518). Lectura JNI directa de
         * asrc_telemetry.shm; valid=false si el canal no existe todavía
         * (daemon sin arrancar o módulo sin la 518). Sin relevo por el
         * daemon todavía: el respondedor no emite estos campos (el relevo
         * es seguimiento del coordinador de telemetría; el archivo lo lee
         * también el daemon mismo, así que el relevo es trivial cuando se
         * quiera). Se reporta "no disponible", nunca un valor simulado.
         */
        fun getDaemonAsrcTelemetryStatic(): DaemonAsrcTelemetry {
            if (!libLoaded) return DaemonAsrcTelemetry()
            return runCatching {
                val v = nativeGetDaemonAsrcTelemetryJni()
                    ?: return@runCatching DaemonAsrcTelemetry()
                if (v.size < 13 || v[0] < 0.5f) return@runCatching DaemonAsrcTelemetry()
                DaemonAsrcTelemetry(
                    valid = true,
                    locked = v[1] >= 0.5f,
                    driftPpm = v[2],
                    ratio = v[3],
                    bridgeAppliedRatio = v[4],
                    servoSamples = v[5].toInt(),
                    framesAgeMs = v[6].toLong(),
                    framesState = v[7].toInt(),
                    killDaemon = v[8] >= 0.5f,
                    killBridge = v[9] >= 0.5f,
                    servoUpdates = v[10].toLong(),
                    bridgeUnderflow = v[11].toInt(),
                    bridgeFallbacks = v[12].toInt()
                )
            }.getOrElse {
                Log.w(TAG, "Daemon ASRC telemetry unavailable: $it")
                DaemonAsrcTelemetry()
            }
        }

        @JvmStatic private external fun nativeGetDaemonAsrcTelemetryJni(): FloatArray?
    }

    private var audioRecord: AudioRecord? = null
    private var processingJob: Job? = null
    private val scope = CoroutineScope(Dispatchers.Default + SupervisorJob())

    private var exciterAmount = 0.3f
    private var eqGainAmount = 0.0f
    private var widthAmount = 0.5f

    fun initialize(sampleRate: Int = SAMPLE_RATE) {
        // Seguridad anti-piratería (v2.5.369): si la integridad falló
        // (IntegrityGate.isLocked), no inicializar el DSP. Fail-closed:
        // el audio pasa en limpio y el teléfono sigue funcionando.
        if (com.ivanna.omega.security.IntegrityGate.isLocked) {
            Log.w(TAG, "Integridad bloqueada — DSP no inicializado (fail-closed)")
            return
        }
        if (!libLoaded) {
            Log.w(TAG, "Librería nativa no disponible — modo degradado")
            return
        }
        runCatching { nativeInit(sampleRate) }
            .onSuccess { Log.i(TAG, "AudioEngine inicializado @ $sampleRate Hz") }
            .onFailure { Log.w(TAG, "nativeInit sin símbolo — modo degradado: $it") }
    }

    fun setExciter(amount: Float) {
        exciterAmount = amount.coerceIn(0f, 1f)
        if (libLoaded) runCatching { nativeSetExciter(exciterAmount) }
            .onFailure { Log.w(TAG, "setExciter: símbolo ausente — $it") }
    }

    fun setGain(gain: Float) {
        if (!libLoaded) return
        val safe = if (gain.isFinite()) gain.coerceIn(-24f, 24f) else 0f
        runCatching { nativeSetGain(safe) }
            .onFailure { Log.e(TAG, "setGain crash-guard: $it") }
    }

    fun setMasterGain(gain: Float) {
        if (!libLoaded) return
        val safe = if (gain.isFinite()) gain.coerceIn(-24f, 24f) else 0f
        runCatching { nativeSetGain(safe) }
            .onFailure { Log.e(TAG, "setMasterGain crash-guard: $it") }
    }

    fun setBypass(bypass: Boolean) {
        if (libLoaded) runCatching { nativeSetBypass(bypass) }
            .onFailure { Log.w(TAG, "setBypass: símbolo ausente — $it") }
    }

    fun setEqGain(gain: Float) {
        eqGainAmount = gain.coerceIn(-12f, 12f)
        if (libLoaded) runCatching { nativeSetEqGain(eqGainAmount) }
            .onFailure { Log.w(TAG, "setEqGain: símbolo ausente — $it") }
    }

    fun setWidth(width: Float) {
        widthAmount = width.coerceIn(0f, 1f)
        if (libLoaded) runCatching { nativeSetWidth(widthAmount) }
            .onFailure { Log.w(TAG, "setWidth: símbolo ausente — $it") }
    }

    fun release() {
        processingJob?.cancel()
        audioRecord?.stop()
        audioRecord?.release()
        audioRecord = null
        scope.cancel()
    }

    private external fun nativeInit(sampleRate: Int)
    private external fun nativeSetGain(gain: Float)
    private external fun nativeSetExciter(amount: Float)
    private external fun nativeSetEqGain(gain: Float)
    private external fun nativeSetWidth(width: Float)
    private external fun nativeSetBypass(bypass: Boolean)
    private external fun nativeSetRouteProfile(bassBoostDb: Float, dialogBoostDb: Float, widenerMult: Float)
    private external fun nativeSetManifoldEnabled(enabled: Boolean)
    // Auditoria 2026-08-19: nativeProcessAudio (in/out por bloque) fue eliminada.
    // Era la unica declaracion nativa del proyecto sin simbolo JNI y sin caller: si algun
    // dia se hubiese llamado, habria lanzado UnsatisfiedLinkError. El procesado real
    // pasa por nativeSetGain/nativeSetExciter/... (parametros, si implementados).
    private external fun nativeGetLufs(): Float
    private external fun nativeGetPeakDbfs(): Float
    private external fun nativeSetAntiDolbyScores(speech: Float, music: Float, bass: Float)

    // ── Benchmark logger (benchmark_logger.cpp) ───────────────────────────────
    // FASE 2: el brief de auditoría asumía nativeLogBenchmark(tag: String), pero
    // el símbolo JNI real (Java_com_ivanna_omega_audio_AudioEngine_nativeLogBenchmark)
    // toma 6 floats/int, no un tag. Firma tomada directo de benchmark_logger.cpp:77-90.
    private external fun nativeLogBenchmark(
        lufs: Float, peak: Float, speech: Float, music: Float, bass: Float, dolbyState: Int
    )
    private external fun nativeGetBenchmarkPath(): String

    fun logBenchmark(lufs: Float, peak: Float, speech: Float, music: Float, bass: Float, dolbyState: Int) {
        if (!libLoaded) return
        runCatching { nativeLogBenchmark(lufs, peak, speech, music, bass, dolbyState) }
            .onFailure { Log.w(TAG, "logBenchmark: $it") }
    }

    fun getLufs(): Float {
        if (!libLoaded) return -70f
        return runCatching { nativeGetLufs() }.getOrDefault(-70f)
    }

    fun getPeakDbfs(): Float {
        if (!libLoaded) return -96f
        return runCatching { nativeGetPeakDbfs() }.getOrDefault(-96f)
    }

    fun setRouteProfile(bassBoostDb: Float, dialogBoostDb: Float, widenerMult: Float) {
        if (!libLoaded) return
        val b = if (bassBoostDb.isFinite()) bassBoostDb.coerceIn(-18f, 18f) else 0f
        val d = if (dialogBoostDb.isFinite()) dialogBoostDb.coerceIn(-18f, 18f) else 0f
        val w = if (widenerMult.isFinite()) widenerMult.coerceIn(0f, 3f) else 1f
        runCatching { nativeSetRouteProfile(b, d, w) }
            .onFailure { Log.w(TAG, "setRouteProfile: $it") }
    }

    fun setAntiDolbyScores(speech: Float, music: Float, bass: Float) {
        if (!libLoaded) return
        val s = if (speech.isFinite()) speech.coerceIn(0f, 1f) else 0f
        val m = if (music.isFinite()) music.coerceIn(0f, 1f) else 0f
        val b = if (bass.isFinite()) bass.coerceIn(0f, 1f) else 0f
        runCatching { nativeSetAntiDolbyScores(s, m, b) }
            .onFailure { Log.w(TAG, "setAntiDolbyScores: $it") }
    }

    fun setManifoldEnabled(enabled: Boolean) {
        if (!libLoaded) return
        runCatching { nativeSetManifoldEnabled(enabled) }
            .onFailure { Log.w(TAG, "setManifoldEnabled: $it") }
    }

    fun logCurrentBenchmark(speech: Float, music: Float, bass: Float, dolbyState: Int) {
        logBenchmark(getLufs(), getPeakDbfs(), speech, music, bass, dolbyState)
    }

    fun getBenchmarkPath(): String? {
        if (!libLoaded) return null
        return runCatching { nativeGetBenchmarkPath() }.getOrNull()
    }
}

/**
 * Relevo de telemetría de reloj vía daemon (GET_CLOCK_TELEMETRY). Caché de 400 ms para que beacon y ASRC
 * compartan una sola consulta por refresco del Profiler. Devuelve null si el daemon no responde (nunca simula).
 */
internal object DaemonClockRelay {
    private const val TTL_MS = 400L
    @Volatile private var lastAt = 0L
    @Volatile private var last: org.json.JSONObject? = null

    @Synchronized
    fun fetch(): org.json.JSONObject? {
        val now = android.os.SystemClock.elapsedRealtime()
        if (now - lastAt < TTL_MS) return last
        lastAt = now
        last = runCatching {
            val raw = com.ivanna.omega.magisk.MagiskBridge.sendCommand("{\"action\":\"GET_CLOCK_TELEMETRY\"}")
            if (raw.isBlank() || raw == "ACK") null
            else org.json.JSONObject(raw).takeIf { it.optBoolean("ok", false) }
        }.getOrNull()
        return last
    }
}
