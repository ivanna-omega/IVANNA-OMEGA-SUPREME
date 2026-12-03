package com.ivanna.omega.audio

import kotlin.math.abs

/**
 * Reloj de escritura: estima la deriva del reloj del DAC sin AudioTimestamp.
 *
 * PROBLEMA (518, causa raíz del «ASRC no está activo»): el revival 0033
 * (f9155554) esperaba `AudioTrackBufferPll.isDriftLocked`, que exige
 * `AudioTrack.getTimestamp()` con éxito. En la ruta direct_pcm de Esse
 * (USB Hi-Fi 0030, la que usa a diario: G85 → DAC USB → Genezi) la
 * lectura de la marca NO devuelve nunca — documentado en el propio
 * código (0039, IvannaBridgePlayer: «la lectura de la marca no devuelve
 * nunca») — así que cada sondeo (250 ms) caía en la rama `else` y hacía
 * `bufferPll.reset()`: la ventana del PLL se borraba sin parar,
 * `isDriftLocked` jamás se cumplía y `tryReviveIfClockValid` nunca se
 * llamaba. El ASRC quedaba en BYPASS (0033) para siempre en la ruta
 * real de escucha, y la telemetría tampoco tenía medida de reloj.
 *
 * MEDIDA (sin timestamp, sin daemon, sin socket): la escritura es
 * bloqueante (`WRITE_BLOCKING`): el hilo del reproductor solo puede
 * entregar frames al ritmo al que el DAC drena el buffer (el propio
 * código ya lo afirma: «la escritura bloqueante ya frena al productor
 * con el buffer lleno»). Por tanto la pendiente
 * `submittedFrames / tiempo-de-pared` ES el reloj del DAC, medible con
 * los dos datos que el sondeo ya tiene. Este estimador la mide con la
 * misma técnica robusta del PLL (Theil-Sen sobre pares, mediana): tolera
 * el jitter de entrega por ráfagas y el burst de priming (ventana de
 * calentamiento de 2 s que descarta el llenado inicial del buffer).
 *
 * Fail-closed: sin ventana madura no hay lock (`isLocked` exige ≥8
 * puntos y span ≥10 s), sin lock no hay deriva ni ocupación fiables y
 * el llamador no debe revivir ni corregir. Un hueco >2 s (pausa, seek,
 * reroute) resetea la ventana y se re-adquiere desde cero, igual que el
 * PLL. La deriva que alimenta al actuador es la FILTRADA (α=0.2, como
 * el PLL) y el llamador la clampa al riel ±500 ppm del contrato SAFMUS.
 *
 * Puro Kotlin, sin Android: testeable en host
 * (WriteClockDriftEstimatorTest). No toca el PLL (contrato SAFMUS) ni
 * el camino de audio: solo observa.
 */
internal class WriteClockDriftEstimator(private val nominalSampleRateHz: Int) {
    companion object {
        // Calentamiento: el llenado inicial (priming) mete ~320 ms de
        // buffer en <1 s; esas pendientes no son reloj. Se descartan los
        // primeros 2 s tras la primera muestra.
        private const val WARMUP_NS = 2_000_000_000L
        // Hueco máximo entre sondeos: una pausa/seek/reroute rompe la
        // continuidad (el track no drena mientras no suena) y la ventana
        // se re-adquiere. Mismo umbral que el PLL (MAX_INTERVAL_NS).
        private const val MAX_GAP_NS = 2_000_000_000L
        // Lock maduro: ≥8 puntos y ≥10 s de baseline. El revival anterior
        // se gastaba su único intento con 4 muestras (~0.75 s), la estima
        // más ruidosa del PLL (el propio PLL dice que el feedforward
        // necesita ~20 s de ventana); aquí el primer intento llega con
        // una estima ya estabilizada.
        private const val MIN_POINTS = 8
        private const val MIN_SPAN_SECONDS = 10.0
        private const val REGRESSION_WINDOW = 48
        private const val MAX_PAIR_POINTS = 40
        private const val MAX_PAIR_SLOPES = MAX_PAIR_POINTS * (MAX_PAIR_POINTS - 1) / 2
        private const val MAX_MEASURED_DRIFT_PPM = 2_000.0
        private const val DRIFT_FILTER_ALPHA = 0.2
    }

    private val frameHistory = LongArray(REGRESSION_WINDOW)
    private val timeHistoryNs = LongArray(REGRESSION_WINDOW)
    private var historyCount = 0
    private var historyNext = 0
    private var filteredDriftPpm = 0.0
    private var hasDriftEstimate = false
    private var windowSpanSeconds = 0.0
    // Ancla de ocupación: primera muestra alimentada (≈ play(), el track
    // acaba de arrancar y aún no ha consumido nada apreciable). El consumo
    // estimado es tasa-medida × tiempo-desde-el-ancla; la ocupación es lo
    // enviado menos eso. Independiente de la ventana de regresión: un
    // descarte de estima de reloj no borra el ancla de nivel.
    private var anchorSubmittedFrames = -1L
    private var anchorTimeNs = 0L
    private var warmupStartNs = 0L
    private var previousSubmittedFrames = -1L
    private var previousTimeNs = 0L
    private val pairSlopes = DoubleArray(MAX_PAIR_SLOPES)

    var measuredRateHz: Double = 0.0
        private set
    var measuredDriftPpm: Double = 0.0
        private set
    /** Deriva filtrada (α=0.2): la que alimenta al actuador y a la puerta. */
    val driftPpm: Double get() = filteredDriftPpm

    val isLocked: Boolean
        get() = historyCount >= MIN_POINTS && hasDriftEstimate &&
            windowSpanSeconds >= MIN_SPAN_SECONDS

    /**
     * @param submittedFrames frames acumulados aceptados por el AudioTrack.
     * @param nowNs tiempo monotónico de pared (elapsedRealtimeNanos).
     */
    fun observe(submittedFrames: Long, nowNs: Long) {
        if (nominalSampleRateHz !in 8_000..768_000 ||
            submittedFrames < 0L || nowNs <= 0L
        ) {
            reset()
            return
        }
        if (anchorTimeNs == 0L) {
            // Primera muestra: ancla de ocupación + inicio del calentamiento.
            anchorSubmittedFrames = submittedFrames
            anchorTimeNs = nowNs
            warmupStartNs = nowNs
            previousSubmittedFrames = submittedFrames
            previousTimeNs = nowNs
            return
        }
        if (nowNs <= previousTimeNs || submittedFrames < previousSubmittedFrames) {
            reset()
            anchorSubmittedFrames = submittedFrames
            anchorTimeNs = nowNs
            warmupStartNs = nowNs
            previousSubmittedFrames = submittedFrames
            previousTimeNs = nowNs
            return
        }
        val gapNs = nowNs - previousTimeNs
        if (gapNs > MAX_GAP_NS) {
            // Hueco largo (pausa/seek): la pendiente a través del hueco
            // mediría silencio, no reloj. Re-adquirir desde cero, con
            // nueva ancla (el nivel tras el hueco es el de ahora).
            reset()
            anchorSubmittedFrames = submittedFrames
            anchorTimeNs = nowNs
            warmupStartNs = nowNs
            previousSubmittedFrames = submittedFrames
            previousTimeNs = nowNs
            return
        }
        previousSubmittedFrames = submittedFrames
        previousTimeNs = nowNs
        // Calentamiento: descartar el burst de priming (el buffer se llena
        // mucho más rápido de lo que el DAC drena; esas pendientes no son
        // reloj). La ancla de ocupación ya está fijada; solo la regresión
        // espera.
        if (nowNs - warmupStartNs < WARMUP_NS) return
        addClockSample(submittedFrames, nowNs)
        estimateClockDrift()
    }

    /**
     * Ocupación estimada del track AHORA, sin AudioTimestamp: lo enviado
     * menos el consumo estimado a la tasa medida desde el ancla (≈ play).
     * Antes del lock no hay tasa medida: se usa la nominal (el error de
     * deriva, decenas de ppm, mueve la estima <1 frame por sondeo). Sin
     * ancla, lo enviado (sobre-estimar al inicio es seguro). Nunca
     * negativa. Solo fiable como gate «hay hueco» (occupancy < capacity);
     * no es una medida de nivel fina.
     */
    fun estimateOccupancy(submittedFrames: Long, nowNs: Long): Long {
        if (submittedFrames <= 0L) return 0L
        if (anchorTimeNs == 0L) return submittedFrames
        val rate = if (hasDriftEstimate && measuredRateHz > 0.0) {
            measuredRateHz
        } else {
            nominalSampleRateHz.toDouble()
        }
        val elapsedSec = (nowNs - anchorTimeNs).coerceAtLeast(0L) / 1_000_000_000.0
        val consumedEst = (elapsedSec * rate).toLong()
        return (submittedFrames - consumedEst).coerceAtLeast(0L)
    }

    private fun addClockSample(submittedFrames: Long, timestampNs: Long) {
        if (historyCount > 0) {
            val previousIndex = if (historyNext == 0) REGRESSION_WINDOW - 1 else historyNext - 1
            if (timestampNs <= timeHistoryNs[previousIndex] ||
                submittedFrames <= frameHistory[previousIndex]
            ) return
        }
        frameHistory[historyNext] = submittedFrames
        timeHistoryNs[historyNext] = timestampNs
        historyNext = (historyNext + 1) % REGRESSION_WINDOW
        if (historyCount < REGRESSION_WINDOW) historyCount++
    }

    /**
     * Theil-Sen sobre pares (submitted, tiempo): mediana de las pendientes
     * de una submuestra (≤40 puntos) de la ventana. Misma técnica que
     * AudioTrackBufferPll.estimateClockDrift: tolera hasta ~29% de puntos
     * atípicos (ráfagas de escritura, jitter del scheduler).
     */
    private fun estimateClockDrift() {
        if (historyCount < 2) return
        val oldest = if (historyCount == REGRESSION_WINDOW) historyNext else 0
        val t0 = timeHistoryNs[oldest]
        val f0 = frameHistory[oldest]
        val newestIdx = (oldest + historyCount - 1) % REGRESSION_WINDOW
        windowSpanSeconds = (timeHistoryNs[newestIdx] - t0) * 1.0e-9

        val stride = (historyCount + MAX_PAIR_POINTS - 1) / MAX_PAIR_POINTS
        var m = 0
        var i = 0
        while (i < historyCount) {
            val ia = (oldest + i) % REGRESSION_WINDOW
            val ta = (timeHistoryNs[ia] - t0) * 1.0e-9
            val fa = (frameHistory[ia] - f0).toDouble()
            var j = i + stride
            while (j < historyCount) {
                val ib = (oldest + j) % REGRESSION_WINDOW
                val dt = (timeHistoryNs[ib] - t0) * 1.0e-9 - ta
                if (dt > 1.0e-6 && m < MAX_PAIR_SLOPES) {
                    pairSlopes[m++] = ((frameHistory[ib] - f0).toDouble() - fa) / dt
                }
                j += stride
            }
            i += stride
        }
        if (m == 0) return
        java.util.Arrays.sort(pairSlopes, 0, m)
        val rate = if (m % 2 == 1) pairSlopes[m / 2] else 0.5 * (pairSlopes[m / 2 - 1] + pairSlopes[m / 2])
        val drift = (rate / nominalSampleRateHz.toDouble() - 1.0) * 1_000_000.0
        if (!rate.isFinite() || !drift.isFinite() ||
            rate < nominalSampleRateHz * 0.5 ||
            rate > nominalSampleRateHz * 1.5 ||
            abs(drift) > MAX_MEASURED_DRIFT_PPM
        ) {
            // Punto rechazado: fail-closed para el feed-forward, re-adquirir
            // desde el par más reciente; la ancla de ocupación no se toca.
            resetClockEstimateToLatest()
            return
        }
        measuredRateHz = rate
        measuredDriftPpm = drift
        filteredDriftPpm = if (hasDriftEstimate) {
            filteredDriftPpm + DRIFT_FILTER_ALPHA * (drift - filteredDriftPpm)
        } else {
            drift
        }
        hasDriftEstimate = true
    }

    private fun resetClockEstimateToLatest() {
        val latest = if (historyCount == 0) -1 else
            if (historyNext == 0) REGRESSION_WINDOW - 1 else historyNext - 1
        val latestFrame = if (latest >= 0) frameHistory[latest] else previousSubmittedFrames
        val latestTime = if (latest >= 0) timeHistoryNs[latest] else previousTimeNs
        frameHistory.fill(0L)
        timeHistoryNs.fill(0L)
        historyCount = 0
        historyNext = 0
        filteredDriftPpm = 0.0
        hasDriftEstimate = false
        windowSpanSeconds = 0.0
        measuredRateHz = 0.0
        measuredDriftPpm = 0.0
        if (latestFrame >= 0L && latestTime > 0L) {
            frameHistory[0] = latestFrame
            timeHistoryNs[0] = latestTime
            historyCount = 1
            historyNext = 1
        }
    }

    fun reset() {
        frameHistory.fill(0L)
        timeHistoryNs.fill(0L)
        historyCount = 0
        historyNext = 0
        filteredDriftPpm = 0.0
        hasDriftEstimate = false
        windowSpanSeconds = 0.0
        anchorSubmittedFrames = -1L
        anchorTimeNs = 0L
        warmupStartNs = 0L
        previousSubmittedFrames = -1L
        previousTimeNs = 0L
        measuredRateHz = 0.0
        measuredDriftPpm = 0.0
    }
}
