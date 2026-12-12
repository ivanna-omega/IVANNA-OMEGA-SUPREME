package com.ivanna.omega.audio.usb539

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import kotlin.math.abs
import kotlin.math.log10
import kotlin.math.pow
import kotlin.math.roundToLong
import kotlin.math.sqrt

/**
 * UsbVolume539 — volumen del DAC USB con fallback honesto (v2.5.539).
 *
 * La verdad de Android: NO existe API pública para poner el volumen de
 * hardware de UN DAC USB concreto. Lo único público es el volumen del
 * stream de música ([AudioManager.setStreamVolume]), que en algunos
 * teléfonos/DAC se mapea al volumen del DAC (absolute volume) y en otros
 * solo atenúa en el mezclador. Por eso este módulo:
 *
 *  1. Solo intenta el stream si el llamador confirma que la ruta activa
 *     ES el DAC USB ([trySetHardwareVolume] con usbIsActiveRoute=true).
 *     Sin esa confirmación no toca nada: mover el stream con la bocina
 *     activa cambiaría el volumen de la bocina, no el del DAC.
 *  2. Lee de vuelta el índice del stream. Si coincide con el pedido, el
 *     estado es [UsbVolumeStatus539.VERIFIED] — verificado el ÍNDICE del
 *     stream, no la etapa analógica del DAC, y el detalle lo dice así.
 *     Si no coincide o algo falla, es UNVERIFIED/FAILED y el llamador
 *     aplica el volumen por software (atenuar de más es seguro; sonar
 *     más fuerte de lo pedido, no).
 *  3. El balance L/R siempre es software (no hay balance de hardware
 *     público), y el dither TPDF es función pura para cuando se cuantiza
 *     a PCM entero tras atenuar.
 *
 * Bit-perfect: volumen software distinto de 0 dB, balance distinto de 0
 * o dither activo rompen bit-perfect por definición; [isBitPerfectGain]
 * lo dice sin maquillar.
 *
 * HOOK EXACTO (no cableado aquí: esta tarea no toca archivos ajenos):
 *  - Volumen: donde hoy se aplica el perfil al conectar el DAC (ver hook
 *    en DacProfile539.kt), llamar trySetHardwareVolume(...) con
 *    usbIsActiveRoute = (AudioRouteManager.detectOutputRoute() == USB).
 *  - Ganancia software + balance: en el loop de AudioPipeline
 *    (audio/AudioPipeline.kt, justo antes de `track.write(buf, 0, read, ...)`
 *    y SOLO si la ruta activa es USB) llamar
 *    UsbVolumeMath539.applyStereoGainInPlace(buf, read / 2, softwareDb, balance)
 *    con softwareDb = result.softwareVolumeDb del intento de hardware.
 *    En el bypass URB directo, el mismo punto antes de
 *    usbManager.writeAudio(buf, read / 2).
 *  - Dither: solo donde se cuantice a entero tras atenuar (p. ej. la
 *    conversión a S32 de UsbAudioProManager.writeAudio); en float no se
 *    ditherea. Usar [TpdfDither539] persistente por sesión, no uno nuevo
 *    por bloque (semilla repetida = patrón audible).
 */

/** Resultado honesto del intento de volumen por hardware/stream. */
enum class UsbVolumeStatus539 {
    /** Índice del stream leído de vuelta = índice pedido. */
    VERIFIED,

    /** Se intentó, pero la lectura de vuelta no confirma el índice pedido. */
    UNVERIFIED,

    /** No se intentó: sin DAC USB presente o la ruta activa no es el DAC. */
    UNSUPPORTED,

    /** Se intentó y el sistema lanzó error. */
    FAILED
}

data class UsbVolumeResult539(
    val status: UsbVolumeStatus539,
    /** Volumen pedido, en dB (-60..0). */
    val requestedDb: Float,
    /**
     * Volumen que el llamador debe aplicar por software para no duplicar:
     * 0 dB si el hardware quedó verificado; el pedido completo si no
     * (puede atenuar de más si el DAC aplicó algo sin confirmar, nunca
     * de menos).
     */
    val softwareVolumeDb: Float,
    /** Índice del stream pedido, si se intentó. */
    val streamIndex: Int? = null,
    /** Índice del stream leído de vuelta, si se intentó. */
    val readbackIndex: Int? = null,
    /** Explicación en palabras simples para mostrar tal cual. */
    val detail: String
)

/** Matemática pura de volumen/balance/dither. Sin Android, testeable. */
object UsbVolumeMath539 {

    const val MIN_DB = -60f
    const val MAX_DB = 0f

    fun clampDb(db: Float): Float =
        if (db.isFinite()) db.coerceIn(MIN_DB, MAX_DB) else MIN_DB

    /** dB -> ganancia lineal. -60 dB o menos = silencio práctico (0). */
    fun dbToLinear(db: Float): Float {
        val clean = clampDb(db)
        if (clean <= MIN_DB) return 0f
        return 10f.pow(clean / 20f)
    }

    /** Ganancia lineal -> dB, acotado a -60..0. 0 o negativo = -60. */
    fun linearToDb(linear: Float): Float {
        if (!linear.isFinite() || linear <= 0f) return MIN_DB
        return clampDb(20f * log10(linear))
    }

    /**
     * Ganancias de balance (izquierda, derecha) para balance -1..+1.
     * Centro = (1, 1) exacto (sin caída de -3 dB); el lado contrario cae
     * con raíz cuadrada (ley de potencia) hasta 0 en el extremo.
     */
    fun balanceGains(balance: Float): Pair<Float, Float> {
        val b = if (balance.isFinite()) balance.coerceIn(-1f, 1f) else 0f
        return when {
            b > 0f -> sqrt(1f - b) to 1f
            b < 0f -> 1f to sqrt(1f + b)
            else -> 1f to 1f
        }
    }

    /** true solo si nada toca la señal: 0 dB, centro y sin dither. */
    fun isBitPerfectGain(volumeDb: Float, balance: Float, ditherActive: Boolean): Boolean =
        clampDb(volumeDb) == 0f &&
            (if (balance.isFinite()) balance else 0f) == 0f &&
            !ditherActive

    /**
     * Aplica volumen + balance a un bloque estéreo intercalado, en sitio,
     * sin asignar memoria. Con ganancia distinta de la identidad, las
     * muestras no finitas salen como 0 (nunca NaN al DAC); con identidad
     * exacta (0 dB, centro) el bloque no se toca, bit a bit.
     * Devuelve los frames procesados.
     */
    fun applyStereoGainInPlace(
        interleaved: FloatArray,
        frameCount: Int,
        volumeDb: Float,
        balance: Float
    ): Int {
        val frames = frameCount.coerceIn(0, interleaved.size / 2)
        if (frames == 0) return 0
        val volume = dbToLinear(volumeDb)
        val (leftGain, rightGain) = balanceGains(balance)
        val gl = volume * leftGain
        val gr = volume * rightGain
        if (gl == 1f && gr == 1f) return frames // identidad exacta, no tocar
        var i = 0
        val end = frames * 2
        while (i < end) {
            val l = interleaved[i]
            val r = interleaved[i + 1]
            interleaved[i] = if (l.isFinite()) (l * gl).coerceIn(-1f, 1f) else 0f
            interleaved[i + 1] = if (r.isFinite()) (r * gr).coerceIn(-1f, 1f) else 0f
            i += 2
        }
        return frames
    }

    /**
     * Cuantiza una muestra float [-1,1] a PCM entero de [bits] (8..32) con
     * dither TPDF de ±1 LSB ya sumado en [ditherLsb]. Función pura: el
     * dither lo genera [TpdfDither539]. Sin dither (0) es redondeo simple.
     * El resultado cabe en Long para 32 bits sin desbordar.
     */
    fun quantizeToPcm(sample: Float, bits: Int, ditherLsb: Float): Long {
        val cleanBits = bits.coerceIn(8, 32)
        val maxCode = (1L shl (cleanBits - 1)) - 1L
        val minCode = -(1L shl (cleanBits - 1))
        val cleanSample = if (sample.isFinite()) sample.coerceIn(-1f, 1f) else 0f
        val cleanDither = if (ditherLsb.isFinite()) ditherLsb.coerceIn(-1f, 1f) else 0f
        val scaled = cleanSample.toDouble() * maxCode.toDouble() + cleanDither.toDouble()
        return scaled.roundToLong().coerceIn(minCode, maxCode)
    }

    /**
     * Mapea dB (-60..0) al índice de un stream con rango [minIndex, maxIndex].
     * Función pura; el mapeo real dB/índice lo decide cada teléfono, así
     * que esto es una aproximación lineal en dB, no una promesa acústica.
     */
    fun dbToStreamIndex(db: Float, minIndex: Int, maxIndex: Int): Int {
        if (maxIndex <= minIndex) return minIndex
        val fraction = (clampDb(db) - MIN_DB) / (MAX_DB - MIN_DB) // 0..1
        val index = minIndex + fraction * (maxIndex - minIndex)
        return index.toInt().let {
            // Redondeo al más cercano sin importar Math.round de float.
            if (index - it >= 0.5f) it + 1 else it
        }.coerceIn(minIndex, maxIndex)
    }
}

/**
 * Generador de dither TPDF: suma de dos uniformes independientes menos 1,
 * distribución triangular en (-1, +1) LSB. Semilla fija = secuencia
 * reproducible (tests); en producción sembrar una vez por sesión con algo
 * variable (p. ej. System.nanoTime) y reutilizar la instancia.
 * Xorshift64 propio: sin librerías y sin asignar memoria por muestra.
 */
class TpdfDither539(seed: Long = DEFAULT_SEED) {

    private var state: Long = if (seed == 0L) DEFAULT_SEED else seed

    fun reset(seed: Long = DEFAULT_SEED) {
        state = if (seed == 0L) DEFAULT_SEED else seed
    }

    /** Siguiente valor TPDF en LSB, en (-1, +1). */
    fun nextLsb(): Float {
        val a = nextUniform()
        val b = nextUniform()
        return (a + b - 1.0).toFloat()
    }

    /** Uniforme en [0, 1) con 53 bits de mantisa. */
    private fun nextUniform(): Double {
        var x = state
        x = x xor (x shl 13)
        x = x xor (x ushr 7)
        x = x xor (x shl 17)
        state = x
        return (x ushr 11).toDouble() / (1L shl 53).toDouble()
    }

    companion object {
        // Constante impar no nula (xorshift muere con estado 0).
        const val DEFAULT_SEED: Long = 0x2545F4914F6CDD1DL
    }
}

/**
 * Intento de volumen por hardware vía el stream de música, con lectura de
 * vuelta. Ver la cabecera del archivo para los límites reales de Android.
 */
class UsbVolume539(context: Context) {

    private val audioManager: AudioManager =
        context.applicationContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    /**
     * Busca la salida USB presente (TYPE_USB_DEVICE o TYPE_USB_HEADSET).
     * Si [nameHint] no es nulo, prefiere la que contenga ese nombre.
     * AudioDeviceInfo no expone VID/PID públicos: el nombre es lo que hay.
     */
    fun findUsbOutputDevice(nameHint: String? = null): AudioDeviceInfo? {
        val usbOutputs = runCatching {
            audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
                .filter {
                    it.type == AudioDeviceInfo.TYPE_USB_DEVICE ||
                        it.type == AudioDeviceInfo.TYPE_USB_HEADSET
                }
        }.getOrDefault(emptyList())
        if (usbOutputs.isEmpty()) return null
        if (!nameHint.isNullOrBlank()) {
            val hint = DacProfile539.normalizeName(nameHint)
            usbOutputs.firstOrNull { device ->
                val product = DacProfile539.normalizeName(
                    device.productName?.toString() ?: ""
                )
                product.isNotEmpty() && (product.contains(hint) || hint.contains(product))
            }?.let { return it }
        }
        return usbOutputs.first()
    }

    /**
     * Intenta poner [volumeDb] por el stream de música SOLO si el DAC USB
     * está presente y el llamador confirma que es la ruta activa.
     * Nunca lanza: todo fallo vuelve como estado en el resultado.
     */
    fun trySetHardwareVolume(
        volumeDb: Float,
        usbIsActiveRoute: Boolean,
        nameHint: String? = null
    ): UsbVolumeResult539 {
        val requested = UsbVolumeMath539.clampDb(volumeDb)
        if (!usbIsActiveRoute) {
            return UsbVolumeResult539(
                status = UsbVolumeStatus539.UNSUPPORTED,
                requestedDb = requested,
                softwareVolumeDb = requested,
                detail = "La ruta activa no es el DAC USB; no se tocó el volumen " +
                    "del sistema y el volumen se aplica por software."
            )
        }
        val device = findUsbOutputDevice(nameHint)
            ?: return UsbVolumeResult539(
                status = UsbVolumeStatus539.UNSUPPORTED,
                requestedDb = requested,
                softwareVolumeDb = requested,
                detail = "No se ve ningún DAC USB en las salidas; el volumen " +
                    "se aplica por software."
            )
        return runCatching {
            val minIndex = audioManager.getStreamMinVolume(AudioManager.STREAM_MUSIC)
            val maxIndex = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC)
            val target = UsbVolumeMath539.dbToStreamIndex(requested, minIndex, maxIndex)
            // flags=0: sin mostrar la UI de volumen del sistema.
            audioManager.setStreamVolume(AudioManager.STREAM_MUSIC, target, 0)
            val readback = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC)
            if (readback == target) {
                UsbVolumeResult539(
                    status = UsbVolumeStatus539.VERIFIED,
                    requestedDb = requested,
                    softwareVolumeDb = 0f,
                    streamIndex = target,
                    readbackIndex = readback,
                    detail = "Volumen puesto por el sistema para " +
                        "${device.productName ?: "el DAC USB"} y confirmado al " +
                        "leerlo de vuelta (índice $readback de $maxIndex). " +
                        "Confirma el índice del sistema, no la etapa " +
                        "analógica del DAC."
                )
            } else {
                UsbVolumeResult539(
                    status = UsbVolumeStatus539.UNVERIFIED,
                    requestedDb = requested,
                    softwareVolumeDb = requested,
                    streamIndex = target,
                    readbackIndex = readback,
                    detail = "Se pidió el índice $target pero el sistema " +
                        "devuelve $readback; no se da por bueno y el volumen " +
                        "se aplica por software."
                )
            }
        }.getOrElse { error ->
            UsbVolumeResult539(
                status = UsbVolumeStatus539.FAILED,
                requestedDb = requested,
                softwareVolumeDb = requested,
                detail = "El sistema rechazó el cambio de volumen " +
                    "(${error.message ?: error.javaClass.simpleName}); el " +
                    "volumen se aplica por software."
            )
        }
    }

    companion object {
        /** true si dos dB están a menos de 0.01 dB (para no re-aplicar). */
        fun sameDb(a: Float, b: Float): Boolean =
            a.isFinite() && b.isFinite() && abs(a - b) < 0.01f
    }
}
