package com.ivanna.omega.audio

import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioTrack
import android.util.Log
import kotlin.math.max
import kotlin.math.min

/**
 * MeasurementOutput — salida de las mediciones (sala / barrido Genezi).
 *
 * FIX 2.5.540 — la medición creaba la pista en MONO y nunca comprobaba que
 * hubiera quedado inicializada. Con el DAC USB estéreo conectado la pista
 * mono puede nacer muerta (STATE_UNINITIALIZED) y el primer write() truena
 * con "Unable to retrieve AudioTrack pointer for write()" (captura de Esse
 * 2026-12-12, "Validación fallida"). Ahora:
 *  - Se intenta ESTÉREO primero (el tono mono se duplica en L y R, que es
 *    lo que el Genezi/DAC espera), con respaldo escalonado de formato.
 *  - Cada intento comprueba state == STATE_INITIALIZED antes de aceptarse;
 *    una pista muerta se libera y se prueba el siguiente formato.
 *  - Si hay DAC USB, se fija como salida preferida explícita.
 *  - Si ningún formato abre, se devuelve null y el llamador falla con un
 *    mensaje simple, sin tronar.
 */
object MeasurementOutput {
    private const val TAG = "MeasurementOutput"

    /** Formato de salida de un intento. channels: 1 mono, 2 estéreo. */
    data class Spec(val channels: Int, val encoding: Int) {
        val channelMask: Int
            get() = if (channels == 2) AudioFormat.CHANNEL_OUT_STEREO else AudioFormat.CHANNEL_OUT_MONO
        val bytesPerSample: Int
            get() = if (encoding == AudioFormat.ENCODING_PCM_FLOAT) 4 else 2
    }

    /** Orden de intentos: estéreo primero (DAC/Genezi), mono al final. */
    fun candidateSpecs(): List<Spec> = listOf(
        Spec(2, AudioFormat.ENCODING_PCM_FLOAT),
        Spec(2, AudioFormat.ENCODING_PCM_16BIT),
        Spec(1, AudioFormat.ENCODING_PCM_FLOAT),
        Spec(1, AudioFormat.ENCODING_PCM_16BIT)
    )

    /** Tipos de salida USB que cuentan como DAC para la preferencia. */
    fun isUsbOutputType(type: Int): Boolean =
        type == AudioDeviceInfo.TYPE_USB_DEVICE ||
            type == AudioDeviceInfo.TYPE_USB_HEADSET ||
            type == AudioDeviceInfo.TYPE_USB_ACCESSORY

    class Opened(val track: AudioTrack, val spec: Spec, val deviceName: String?)

    /**
     * Abre la primera pista que quede INICIALIZADA. Devuelve null si ningún
     * formato abre. [sampleRate] se mantiene fijo: la secuencia de medición
     * está construida a esa velocidad y cambiarla falsearía los tiempos.
     */
    fun open(am: AudioManager?, sampleRate: Int): Opened? {
        val usb = am?.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
            ?.firstOrNull { it.isSink && isUsbOutputType(it.type) }
        for (spec in candidateSpecs()) {
            val minBuf = AudioTrack.getMinBufferSize(sampleRate, spec.channelMask, spec.encoding)
            if (minBuf <= 0) {
                Log.w(TAG, "formato rechazado por getMinBufferSize: ch=${spec.channels} enc=${spec.encoding}")
                continue
            }
            val track = try {
                AudioTrack.Builder()
                    .setAudioAttributes(
                        AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_MEDIA)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                            .build()
                    )
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setEncoding(spec.encoding)
                            .setSampleRate(sampleRate)
                            .setChannelMask(spec.channelMask)
                            .build()
                    )
                    .setBufferSizeInBytes(max(minBuf * 2, sampleRate * spec.channels * spec.bytesPerSample / 2))
                    .setTransferMode(AudioTrack.MODE_STREAM)
                    .build()
            } catch (t: Throwable) {
                Log.w(TAG, "build falló ch=${spec.channels} enc=${spec.encoding}: ${t.message}")
                null
            } ?: continue
            if (track.state != AudioTrack.STATE_INITIALIZED) {
                Log.w(TAG, "pista muerta al nacer ch=${spec.channels} enc=${spec.encoding} state=${track.state}; siguiente formato")
                runCatching { track.release() }
                continue
            }
            if (usb != null) {
                val ok = runCatching { track.setPreferredDevice(usb) }.getOrDefault(false)
                Log.i(TAG, "salida de medición ch=${spec.channels} enc=${spec.encoding} preferida USB=${usb.productName} ok=$ok")
            } else {
                Log.i(TAG, "salida de medición ch=${spec.channels} enc=${spec.encoding} sin DAC USB")
            }
            return Opened(track, spec, usb?.productName?.toString())
        }
        return null
    }

    /**
     * Escribe la secuencia mono [seq] en la pista según su formato:
     * estéreo duplica cada muestra en L/R; PCM16 convierte con saturación.
     * Devuelve true si se escribió completa. Bloqueante; llamar en IO.
     */
    fun writeMonoSequence(opened: Opened, seq: FloatArray, isActive: () -> Boolean): Boolean {
        val track = opened.track
        val spec = opened.spec
        if (track.state != AudioTrack.STATE_INITIALIZED) return false
        val chunkFrames = 4800
        var off = 0
        while (off < seq.size && isActive()) {
            val frames = min(chunkFrames, seq.size - off)
            val writtenFrames: Int = when {
                spec.encoding == AudioFormat.ENCODING_PCM_FLOAT && spec.channels == 1 -> {
                    val n = track.write(seq, off, frames, AudioTrack.WRITE_BLOCKING)
                    if (n <= 0) return false
                    n
                }
                spec.encoding == AudioFormat.ENCODING_PCM_FLOAT -> {
                    val buf = FloatArray(frames * 2)
                    for (i in 0 until frames) {
                        buf[i * 2] = seq[off + i]
                        buf[i * 2 + 1] = seq[off + i]
                    }
                    val n = track.write(buf, 0, buf.size, AudioTrack.WRITE_BLOCKING)
                    if (n <= 0) return false
                    n / 2
                }
                else -> {
                    val buf = ShortArray(frames * spec.channels)
                    for (i in 0 until frames) {
                        val s = (seq[off + i].coerceIn(-1f, 1f) * 32767f).toInt().toShort()
                        for (c in 0 until spec.channels) buf[i * spec.channels + c] = s
                    }
                    val n = track.write(buf, 0, buf.size, AudioTrack.WRITE_BLOCKING)
                    if (n <= 0) return false
                    n / spec.channels
                }
            }
            if (writtenFrames <= 0) return false
            off += writtenFrames
        }
        return off >= seq.size
    }
}
