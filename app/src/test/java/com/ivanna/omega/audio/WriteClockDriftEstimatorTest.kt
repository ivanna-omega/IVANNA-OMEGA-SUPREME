package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * WriteClockDriftEstimator (518, fix del revival 0033): el reloj del DAC
 * medido desde (submittedFrames, pared), sin AudioTimestamp — la única
 * medida de reloj que existe en direct_pcm. Simula el sondeo del
 * BridgePlayer: una muestra cada 250 ms, submitted creciendo al ritmo
 * al que el DAC drena (la escritura bloqueante solo acepta frames a ese
 * ritmo). La deriva real en estas simulaciones es +300 ppm (dentro del
 * riel ±500 del servo ivanna_asrcd medido en vivo: +221/+308 ppm).
 */
class WriteClockDriftEstimatorTest {

    /** Avanza el estimador [seconds] segundos a [stepMs] por muestra. */
    private fun feedSeconds(
        est: WriteClockDriftEstimator,
        seconds: Double,
        stepMs: Long = 250L,
        rateHz: Double = 48_000.0,
        startSubmitted: Double = 0.0,
        startTimeNs: Long = 1_000_000_000L,
    ): Pair<Double, Long> {
        var submitted = startSubmitted
        var timeNs = startTimeNs
        val steps = (seconds * 1000.0 / stepMs).toInt()
        repeat(steps) {
            est.observe(submitted.toLong(), timeNs)
            submitted += rateHz * stepMs / 1000.0
            timeNs += stepMs * 1_000_000L
        }
        return submitted to timeNs
    }

    @Test fun noLockBeforeMatureWindow() {
        val est = WriteClockDriftEstimator(48_000)
        // 5 s a ritmo nominal exacto: hay puntos pero el span (<10 s) no
        // basta. Sin lock no hay revival ni corrección (fail-closed).
        feedSeconds(est, 5.0)
        assertFalse("sin ventana madura no hay lock", est.isLocked)
    }

    @Test fun locksAndMeasuresPositiveDrift() {
        val est = WriteClockDriftEstimator(48_000)
        // DAC un 300 ppm más rápido que nominal, 16 s de sondeo.
        feedSeconds(est, 16.0, rateHz = 48_000.0 * (1.0 + 300e-6))
        assertTrue("con ventana madura debe enganchar", est.isLocked)
        assertEquals(300.0, est.measuredDriftPpm, 30.0)
        assertEquals(300.0, est.driftPpm, 30.0)
        assertEquals(48_000.0 * (1.0 + 300e-6), est.measuredRateHz, 2.0)
    }

    @Test fun primingBurstDoesNotBiasDrift() {
        val est = WriteClockDriftEstimator(48_000)
        // El primer sondeo ya trae el buffer lleno (priming ~15k frames);
        // después el submitted crece al ritmo del DAC (+300 ppm). El
        // calentamiento de 2 s debe descartar el salto inicial.
        feedSeconds(
            est, 16.0,
            rateHz = 48_000.0 * (1.0 + 300e-6),
            startSubmitted = 15_000.0,
        )
        assertTrue("el burst de priming no debe impedir el lock", est.isLocked)
        assertEquals(300.0, est.measuredDriftPpm, 30.0)
    }

    @Test fun driftBeyondRailIsReportedNotClamped() {
        val est = WriteClockDriftEstimator(48_000)
        // +800 ppm: fuera del riel ±500. El estimador lo REPORTA (no lo
        // clampa: eso es trabajo de la puerta tryReviveIfClockValid y del
        // clamp del actuador). El lock sí se da: la medida es válida.
        feedSeconds(est, 16.0, rateHz = 48_000.0 * (1.0 + 800e-6))
        assertTrue(est.isLocked)
        assertEquals(800.0, est.measuredDriftPpm, 30.0)
    }

    @Test fun longGapResetsWindowAndRelocks() {
        val est = WriteClockDriftEstimator(48_000)
        val (_, endTimeNs) = feedSeconds(
            est, 14.0, rateHz = 48_000.0 * (1.0 + 300e-6),
            startSubmitted = 15_000.0,
        )
        assertTrue(est.isLocked)
        // Pausa de 5 s: mismo submitted, pared 5 s después. La pendiente
        // a través del hueco mediría silencio, no reloj: la ventana se
        // resetea y se pierde el lock.
        val gapTimeNs = endTimeNs + 5_000_000_000L
        est.observe(15_000L + (48_000.0 * (1.0 + 300e-6) * 14.0).toLong(), gapTimeNs)
        assertFalse("un hueco >2 s debe soltar el lock", est.isLocked)
        // 13 s más de sondeo tras el hueco: re-engancha con la deriva real.
        feedSeconds(
            est, 13.0, rateHz = 48_000.0 * (1.0 + 300e-6),
            startSubmitted = 15_000.0 + 48_000.0 * (1.0 + 300e-6) * 14.0,
            startTimeNs = gapTimeNs,
        )
        assertTrue("tras el hueco debe re-enganchar", est.isLocked)
        assertEquals(300.0, est.measuredDriftPpm, 30.0)
    }

    @Test fun occupancyEstimateTracksBufferLevel() {
        val est = WriteClockDriftEstimator(48_000)
        // Buffer con ~15k frames (priming) y submitted creciendo al ritmo
        // del DAC: el nivel se queda en ~15k. La puerta «hay hueco» lo
        // necesita: occupancy < capacity (92_256 en la 459).
        val (submitted, timeNs) = feedSeconds(
            est, 14.0, rateHz = 48_000.0 * (1.0 + 300e-6),
            startSubmitted = 15_000.0,
        )
        assertTrue(est.isLocked)
        val occ = est.estimateOccupancy(submitted.toLong(), timeNs)
        assertEquals(15_000.0, occ.toDouble(), 1_000.0)
        assertTrue("hay hueco: occupancy < capacity", occ < 92_256L)
    }

    @Test fun invalidInputResetsSafely() {
        val est = WriteClockDriftEstimator(48_000)
        feedSeconds(est, 14.0, rateHz = 48_000.0 * (1.0 + 300e-6))
        assertTrue(est.isLocked)
        est.observe(-1L, 1_000_000_000L)
        assertFalse("entrada inválida: fail-closed, sin lock", est.isLocked)
        est.reset()
        assertFalse(est.isLocked)
        assertEquals(0.0, est.measuredDriftPpm, 0.0)
    }
}
