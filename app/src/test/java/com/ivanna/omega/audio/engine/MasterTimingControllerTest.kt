package com.ivanna.omega.audio.engine

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/**
 * Tests de MasterTimingController — drenado de nivel (v2.5.513, Bug #3).
 *
 * Bug: latencia física 101.5 ms (Captura→DAC) con la cola ~28,5 ms sobre el
 * objetivo. El micro-slip drenaba 1 frame cada 32 bloques (4,7 f/s): un
 * exceso de 1368 f tardaba ~292 s. El servo ppm (±500 ppm = 24 f/s)
 * tampoco puede con un error de nivel, y el resync catastrófico es
 * inalcanzable en esta ruta (objetivo + 250 ms > capacidad del track).
 *
 * Fix: sobre el doble de tolerancia (20 ms sobre el objetivo a 48 kHz) el
 * slip se aplica EN CADA BLOQUE (1 f/bloque = 150 f/s = 3,1 ms/s; el
 * exceso de 28,5 ms drena en ~9 s). En régimen nominal (deriva ≤ 2x
 * tolerancia) no hay slip, exactamente como antes.
 *
 * Robolectric: MasterTimingController referencia android.media.AudioTrack
 * (parámetro) y android.util.Log; aquí el track es null y Log no se llama.
 */
@RunWith(RobolectricTestRunner::class)
class MasterTimingControllerTest {

    private val sampleRate = 48_000
    private val blockFrames = 320
    private val targetHeadroomFrames = 3_504L // 73 ms: objetivo USB-DAC con clamp

    private fun block(): FloatArray = FloatArray(blockFrames * 2) { 0.5f }

    @Test fun excessOverTwiceTolerance_slipsEveryBlock513() {
        val ctrl = MasterTimingController(sampleRate)
        val buf = block()
        // Deriva +2000 f (+41,7 ms) sobre el objetivo: > 2x tolerancia (960 f).
        repeat(10) { k ->
            val out = ctrl.processAndCompensate(
                buf, blockFrames, targetHeadroomFrames,
                targetHeadroomFrames + 2_000L, null, {}
            )
            assertEquals("bloque ${k}: debe soltar 1 frame", blockFrames - 1, out)
        }
        assertEquals(10L, ctrl.totalSlipsApplied)
    }

    @Test fun driftWithinTolerance_neverSlips513() {
        val ctrl = MasterTimingController(sampleRate)
        val buf = block()
        // Deriva +100 f (+2,1 ms): dentro de la tolerancia (480 f). Régimen
        // nominal: el bloque sale intacto, sin empalmes de fase.
        repeat(10) {
            val out = ctrl.processAndCompensate(
                buf, blockFrames, targetHeadroomFrames,
                targetHeadroomFrames + 100L, null, {}
            )
            assertEquals(blockFrames, out)
        }
        assertEquals(0L, ctrl.totalSlipsApplied)
    }

    @Test fun driftBetweenOneAndTwiceTolerance_neverSlips513() {
        val ctrl = MasterTimingController(sampleRate)
        val buf = block()
        // Deriva +700 f (+14,6 ms): entre 1x y 2x tolerancia. Antes no había
        // slip en esta banda y sigue sin haberlo: el fix solo cambia el
        // caso > 2x tolerancia.
        repeat(40) {
            val out = ctrl.processAndCompensate(
                buf, blockFrames, targetHeadroomFrames,
                targetHeadroomFrames + 700L, null, {}
            )
            assertEquals(blockFrames, out)
        }
        assertEquals(0L, ctrl.totalSlipsApplied)
    }

    @Test fun catastrophicExcessWithoutTrack_fallsBackToPerBlockSlip513() {
        val ctrl = MasterTimingController(sampleRate)
        val buf = block()
        // Deriva +14400 f (+300 ms): superaría el resync catastrófico, pero
        // sin track no hay resync; el drenado por bloque es el único que
        // queda y debe actuar.
        val out = ctrl.processAndCompensate(
            buf, blockFrames, targetHeadroomFrames,
            targetHeadroomFrames + 14_400L, null, {}
        )
        assertEquals(blockFrames - 1, out)
        assertTrue(ctrl.totalSlipsApplied >= 1L)
    }

    @Test fun emptyQueue_passesBlockThrough513() {
        val ctrl = MasterTimingController(sampleRate)
        val buf = block()
        val out = ctrl.processAndCompensate(buf, blockFrames, targetHeadroomFrames, 0L, null, {})
        assertEquals(blockFrames, out)
        assertEquals(0L, ctrl.totalSlipsApplied)
    }
}
