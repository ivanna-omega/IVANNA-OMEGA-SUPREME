package com.ivanna.omega.audio.usb539

import android.media.AudioDeviceInfo
import kotlin.math.abs

/**
 * RouteInspector539 — foto honesta de la ruta de audio (v2.5.539).
 *
 * Modelo + texto simple de fuente → motor → salida: sample rate y bits en
 * cada tramo, deriva en ppm si se midió, tamaño de buffer y veredicto
 * bit-perfect / procesado / sin datos suficientes.
 *
 * Honestidad: lo que no se sabe va como null y el texto dice "sin dato",
 * nunca se rellena con un número plausible. El veredicto BIT_PERFECT solo
 * sale si TODOS los tramos conocidos coinciden en tasa y bits, no hay
 * procesamiento activo, la ganancia software es 0 dB con balance al centro
 * y no hay dither; si falta un dato clave el veredicto es UNKNOWN, y si
 * algo toca la señal es PROCESSED con las razones en palabras simples.
 *
 * HOOK EXACTO (no cableado aquí: esta tarea no toca archivos ajenos):
 * construir el snapshot donde ya viven los datos reales — p. ej. en la
 * pantalla de ajustes/diagnóstico del DAC o al conectar, en
 * UsbAudioProManager.activateUnifiedDacPath(device) tras
 * negotiateSampleRate(...) — con:
 *   val snapshot = RouteSnapshot539(
 *       sourceName = <nombre del archivo/stream>, sourceSampleRateHz = <tasa fuente>,
 *       sourceBits = <bits fuente>, engineName = "IVANNA",
 *       engineSampleRateHz = <tasa del motor>, engineBits = 32,
 *       outputName = device.productName ?: device.deviceName,
 *       outputSampleRateHz = negotiatedSampleRate, outputBits = <bits salida>,
 *       driftPpm = <ppm medido o null>, bufferFrames = <frames o null>,
 *       processingActive = profile.mode == DacMode539.IVANNA_PROCESSED,
 *       softwareVolumeDb = <dB software aplicado>, balance = profile.balance,
 *       ditherActive = <true solo si se cuantiza con dither>)
 *   textoParaMostrar = snapshot.renderSimpleText()
 * Las tasas que un AudioDeviceInfo declara como soportadas salen de
 * [RouteInspector539.supportedSampleRatesHz]; la tasa NEGOCIADA real no la
 * expone AudioDeviceInfo y debe venir del motor/ruta, no de esa lista.
 */

enum class RouteVerdict539 {
    BIT_PERFECT,
    PROCESSED,
    UNKNOWN
}

data class RouteSnapshot539(
    val sourceName: String = "Fuente",
    val sourceSampleRateHz: Int? = null,
    val sourceBits: Int? = null,
    val engineName: String = "IVANNA",
    val engineSampleRateHz: Int? = null,
    val engineBits: Int? = null,
    val outputName: String = "Salida",
    val outputSampleRateHz: Int? = null,
    val outputBits: Int? = null,
    /** Deriva medida en ppm (positivo = salida más rápida); null = no medida. */
    val driftPpm: Double? = null,
    /** Buffer de salida en frames; null = desconocido. */
    val bufferFrames: Int? = null,
    /** true si ORBE/HOLOS/sala o cualquier efecto está tocando la señal. */
    val processingActive: Boolean = false,
    /** Ganancia software aplicada en dB (0 = intacta). */
    val softwareVolumeDb: Float = 0f,
    /** Balance aplicado (-1..+1; 0 = centro). */
    val balance: Float = 0f,
    /** true si se está cuantizando con dither TPDF. */
    val ditherActive: Boolean = false
) {
    /** Copia con valores imposibles convertidos a "sin dato" o recortados. */
    fun validated(): RouteSnapshot539 = copy(
        sourceName = cleanName(sourceName, "Fuente"),
        sourceSampleRateHz = cleanRate(sourceSampleRateHz),
        sourceBits = cleanBits(sourceBits),
        engineName = cleanName(engineName, "IVANNA"),
        engineSampleRateHz = cleanRate(engineSampleRateHz),
        engineBits = cleanBits(engineBits),
        outputName = cleanName(outputName, "Salida"),
        outputSampleRateHz = cleanRate(outputSampleRateHz),
        outputBits = cleanBits(outputBits),
        driftPpm = driftPpm?.takeIf { it.isFinite() && abs(it) <= MAX_ABS_PPM },
        bufferFrames = bufferFrames?.takeIf { it in 1..MAX_BUFFER_FRAMES },
        softwareVolumeDb = UsbVolumeMath539.clampDb(softwareVolumeDb),
        balance = if (balance.isFinite()) balance.coerceIn(-1f, 1f) else 0f
    )

    /** true si algún tramo conocido cambia la tasa respecto a la fuente. */
    fun isResampled(): Boolean {
        val s = validated()
        val source = s.sourceSampleRateHz ?: return false
        return listOf(s.engineSampleRateHz, s.outputSampleRateHz)
            .any { it != null && it != source }
    }

    /** Buffer en milisegundos a la tasa de salida; null si falta un dato. */
    fun bufferMs(): Double? {
        val s = validated()
        val frames = s.bufferFrames ?: return null
        val rate = s.outputSampleRateHz ?: s.engineSampleRateHz ?: return null
        return frames * 1000.0 / rate
    }

    /**
     * Razones por las que la señal NO va intacta, en palabras simples.
     * Vacía solo si todo lo conocido es intacto (ver [verdict]).
     */
    fun processedReasons(): List<String> {
        val s = validated()
        val reasons = mutableListOf<String>()
        if (s.processingActive) reasons += "el motor IVANNA está procesando"
        if (s.isResampled()) reasons += "hay cambio de sample rate en el camino"
        val bits = listOf(s.sourceBits, s.engineBits, s.outputBits).filterNotNull()
        if (bits.size >= 2 && bits.distinct().size > 1) {
            reasons += "hay cambio de bits en el camino"
        }
        if (s.softwareVolumeDb != 0f) reasons += "hay volumen aplicado por software"
        if (s.balance != 0f) reasons += "hay balance aplicado por software"
        if (s.ditherActive) reasons += "hay dither al cuantizar"
        return reasons
    }

    /**
     * BIT_PERFECT solo con datos completos de tasa y bits en los tres
     * tramos y cero razones de proceso. Con huecos: UNKNOWN, no se promete.
     */
    fun verdict(): RouteVerdict539 {
        if (processedReasons().isNotEmpty()) return RouteVerdict539.PROCESSED
        val s = validated()
        val complete = listOf(
            s.sourceSampleRateHz, s.engineSampleRateHz, s.outputSampleRateHz,
            s.sourceBits, s.engineBits, s.outputBits
        ).all { it != null }
        return if (complete) RouteVerdict539.BIT_PERFECT else RouteVerdict539.UNKNOWN
    }

    /** Texto simple para mostrar tal cual, sin tecnicismos innecesarios. */
    fun renderSimpleText(): String {
        val s = validated()
        val lines = mutableListOf<String>()
        lines += "${s.sourceName} → ${s.engineName} → ${s.outputName}"
        lines += "Fuente: ${formatRate(s.sourceSampleRateHz)}, ${formatBits(s.sourceBits)}"
        lines += "Motor: ${formatRate(s.engineSampleRateHz)}, ${formatBits(s.engineBits)}"
        lines += "Salida: ${formatRate(s.outputSampleRateHz)}, ${formatBits(s.outputBits)}"
        lines += "Deriva: " + (s.driftPpm?.let { formatPpm(it) } ?: "sin dato")
        lines += "Buffer: " + when {
            s.bufferFrames == null -> "sin dato"
            s.bufferMs() != null ->
                "${s.bufferFrames} frames (${formatOneDecimal(s.bufferMs()!!)} ms)"
            else -> "${s.bufferFrames} frames"
        }
        lines += when (s.verdict()) {
            RouteVerdict539.BIT_PERFECT ->
                "Señal intacta (bit-perfect): nadie toca el audio en el camino."
            RouteVerdict539.PROCESSED ->
                "Señal procesada: " + s.processedReasons().joinToString("; ") + "."
            RouteVerdict539.UNKNOWN ->
                "No se puede confirmar si la señal va intacta: faltan datos de la ruta."
        }
        return lines.joinToString("\n")
    }

    companion object {
        const val MAX_ABS_PPM = 10_000.0
        const val MAX_BUFFER_FRAMES = 1_000_000

        private fun cleanName(name: String, fallback: String): String =
            name.trim().replace(Regex("\\s+"), " ").take(80)
                .ifEmpty { fallback }

        private fun cleanRate(rate: Int?): Int? =
            rate?.takeIf {
                it in DacProfile539.MIN_SAMPLE_RATE_HZ..DacProfile539.MAX_SAMPLE_RATE_HZ
            }

        private fun cleanBits(bits: Int?): Int? = bits?.takeIf { it in 8..64 }

        internal fun formatRate(rateHz: Int?): String {
            if (rateHz == null) return "sin dato"
            val whole = rateHz / 1000
            val rest = rateHz % 1000
            if (rest == 0) return "$whole kHz"
            // 44100 -> "44.1 kHz", 22050 -> "22.05 kHz", 11025 -> "11.025 kHz".
            val fraction = "%03d".format(rest).trimEnd('0')
            return "$whole.$fraction kHz"
        }

        internal fun formatBits(bits: Int?): String =
            bits?.let { "$it bits" } ?: "sin dato"

        internal fun formatPpm(ppm: Double): String {
            val sign = if (ppm > 0) "+" else ""
            return "$sign${formatOneDecimal(ppm)} ppm"
        }

        /** Un decimal, punto decimal siempre (sin depender del idioma). */
        internal fun formatOneDecimal(value: Double): String {
            val rounded = kotlin.math.round(value * 10.0) / 10.0
            val whole = rounded.toLong()
            val tenth = abs((rounded - whole) * 10.0).toInt()
            val sign = if (rounded < 0 && whole == 0L) "-" else ""
            return "$sign$whole.$tenth"
        }
    }
}

/** Ayudas puras + lectura de capacidades declaradas por la salida. */
object RouteInspector539 {

    /**
     * Tasas que la salida DECLARA soportar. Ojo: es la lista de
     * capacidades, no la tasa negociada real (esa la sabe el motor).
     */
    fun supportedSampleRatesHz(device: AudioDeviceInfo?): IntArray =
        device?.sampleRates?.filter {
            it in DacProfile539.MIN_SAMPLE_RATE_HZ..DacProfile539.MAX_SAMPLE_RATE_HZ
        }?.sorted()?.toIntArray() ?: IntArray(0)

    /**
     * Tasa de salida a pedir: la de la fuente si el DAC la soporta y no
     * pasa el techo del perfil; si no, la mayor soportada bajo el techo;
     * si el DAC no declara tasas, el techo efectivo del perfil.
     * Función pura. Nunca devuelve más que el techo.
     */
    fun chooseOutputSampleRateHz(
        sourceSampleRateHz: Int?,
        profile: DacProfile539,
        supportedHz: IntArray
    ): Int {
        val ceiling = profile.effectiveMaxSampleRateHz()
        val usable = supportedHz.filter { it in 1..ceiling }
        if (sourceSampleRateHz != null && sourceSampleRateHz in usable) {
            return sourceSampleRateHz
        }
        return usable.maxOrNull() ?: ceiling
    }

    /** Snapshot rápido desde perfil + salida, con lo desconocido en null. */
    fun snapshotFromProfile(
        profile: DacProfile539,
        outputName: String?,
        outputSampleRateHz: Int?,
        outputBits: Int?,
        sourceName: String = "Fuente",
        sourceSampleRateHz: Int? = null,
        sourceBits: Int? = null,
        engineSampleRateHz: Int? = null,
        driftPpm: Double? = null,
        bufferFrames: Int? = null,
        softwareVolumeDb: Float = 0f,
        ditherActive: Boolean = false
    ): RouteSnapshot539 {
        val p = profile.validated()
        return RouteSnapshot539(
            sourceName = sourceName,
            sourceSampleRateHz = sourceSampleRateHz,
            sourceBits = sourceBits,
            engineSampleRateHz = engineSampleRateHz,
            // En bit-perfect la señal no pasa por el motor float: el tramo
            // "motor" conserva los bits de la fuente/salida. Procesando, el
            // motor trabaja en float de 32 bits.
            engineBits = if (p.mode == DacMode539.BIT_PERFECT) {
                sourceBits ?: outputBits
            } else {
                32
            },
            outputName = outputName ?: p.displayName.ifEmpty { "DAC USB" },
            outputSampleRateHz = outputSampleRateHz,
            outputBits = outputBits,
            driftPpm = driftPpm,
            bufferFrames = bufferFrames,
            processingActive = p.mode == DacMode539.IVANNA_PROCESSED &&
                (p.orbeAmount > 0f || p.holosAmount > 0f || p.roomWet > 0f),
            softwareVolumeDb = softwareVolumeDb,
            balance = p.balance,
            ditherActive = ditherActive
        ).validated()
    }
}
