package com.ivanna.omega.audio

import com.ivanna.omega.audio.engine.ShedMixController
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F7a (v2.5.512, Lote 9) — shed con rampa (ShedMixController, logica pura, JVM).
 *
 * Cubre lo que pide el consejo (Rol 4): secuencia sobrecarga -> dspMix
 * 1 -> 0 SUAVE -> recuperacion 0 -> 1 SUAVE, sin escalon de un bloque, y
 * en saturacion extrema dspMix forzado a 0 con el DSP cortado.
 *
 * NOTA: Gradle local esta BLOQUEADO estructuralmente en esta VM
 * (cliente-daemon localhost); estos tests se verifican en CI con:
 *   ./gradlew :app:testDebugUnitTest --tests "*PlaybackCaptureService*"
 */
class PlaybackCaptureServiceShedTest {

    /** dt real de un bloque: 320 frames @ 48 kHz = 6.6667 ms. */
    private val dtMs = 320f * 1000f / 48000f

    private fun cleanBlock(c: ShedMixController) =
        c.update(overloaded = false, ringPending = 0, newDrops = 0, newUnderruns = 0, dtMs = dtMs)

    private fun overloadBlock(c: ShedMixController) =
        c.update(overloaded = true, ringPending = 0, newDrops = 0, newUnderruns = 0, dtMs = dtMs)

    /** Estabiliza el controlador en DSP completo (dspMix ~= 1). */
    private fun stabilizeFull(c: ShedMixController) {
        repeat(60) { cleanBlock(c) }
        assertEquals("tras 60 bloques limpios el DSP debe estar completo", 1.0f, c.dspMix, 0.001f)
        assertTrue(c.shouldRunDsp)
        assertFalse(c.needsBlend)
    }

    @Test fun tauElegidoEs40MsYAlphaPorBloqueEsLaDelCalculo() {
        assertEquals(40f, ShedMixController.TAU_MS_DEFAULT, 0f)
        assertEquals(0.01f, ShedMixController.SKIP_THRESHOLD, 0f)
        assertEquals(0.99f, ShedMixController.FULL_THRESHOLD, 0f)
        val c = ShedMixController()
        stabilizeFull(c)
        overloadBlock(c)
        // alpha = 1 - exp(-6.6667/40) ~= 0.15352 -> dspMix ~= 0.84648 tras 1 bloque.
        assertEquals(0.84648f, c.dspMix, 0.001f)
    }

    @Test fun rampDownIsSmoothWithoutSingleBlockStep() {
        val c = ShedMixController()
        stabilizeFull(c)
        val seq = mutableListOf<Float>()
        repeat(60) { seq += overloadBlock(c) }
        // Sin escalon: ningun bloque mueve dspMix mas de 0.20 (el paso
        // maximo real es el primero, ~0.154; el interruptor duro movia 1.0).
        var maxStep = 0f
        var prev = 1.0f
        for (v in seq) {
            maxStep = maxOf(maxStep, kotlin.math.abs(v - prev))
            prev = v
        }
        assertTrue("max paso por bloque $maxStep debe ser < 0.20", maxStep < 0.20f)
        // Monotono decreciente hacia 0 (la rampa exponencial no rebota).
        for (i in 1 until seq.size) {
            assertTrue("dspMix debe ser no-creciente en sobrecarga", seq[i] <= seq[i - 1] + 1e-6f)
        }
        // A los 28 bloques ya esta por debajo del umbral de omision; a los
        // 30 la sobrecarga sostenida dispara el corte extremo (valor 0 exacto).
        assertTrue("a los 28 bloques dspMix debe ser < 0.01", seq[27] < 0.01f)
        assertEquals("a los 30 bloques el corte extremo pone 0 exacto", 0f, seq[29], 0f)
        assertFalse("con dspMix 0 el DSP no debe correr", c.shouldRunDsp)
        assertFalse("con dspMix 0 no hay mezcla", c.needsBlend)
        assertTrue("sobreccarga sostenida debe marcar extremo", c.extremeActive)
        assertTrue("motivo debe ser sobrecarga sostenida", c.extremeReason.contains("sobrecarga-sostenida"))
    }

    @Test fun recoveryRampsUpSmoothly() {
        val c = ShedMixController()
        stabilizeFull(c)
        repeat(60) { overloadBlock(c) }
        assertEquals(0f, c.dspMix, 0f)
        val seq = mutableListOf<Float>()
        repeat(60) { seq += cleanBlock(c) }
        var maxStep = 0f
        var prev = 0f
        for (v in seq) {
            maxStep = maxOf(maxStep, kotlin.math.abs(v - prev))
            prev = v
        }
        assertTrue("max paso por bloque en recuperacion $maxStep debe ser < 0.20", maxStep < 0.20f)
        for (i in 1 until seq.size) {
            assertTrue("dspMix debe ser no-decreciente en recuperacion", seq[i] >= seq[i - 1] - 1e-6f)
        }
        assertTrue("a los 40 bloques limpios dspMix debe ser > 0.99", seq[39] > 0.99f)
        assertTrue(c.shouldRunDsp)
        assertFalse("al final no hay extremo activo", c.extremeActive)
    }

    @Test fun extremeBacklogForcesZeroMidRamp() {
        val c = ShedMixController()
        stabilizeFull(c)
        repeat(5) { overloadBlock(c) }
        assertTrue("a medio camino debe haber mezcla", c.needsBlend)
        assertTrue("dspMix a medio camino ~0.43", c.dspMix in 0.40f..0.47f)
        c.update(overloaded = true, ringPending = 12, newDrops = 0, newUnderruns = 0, dtMs = dtMs)
        assertEquals("backlog extremo fuerza dspMix a 0 en el mismo bloque", 0f, c.dspMix, 0f)
        assertFalse("con corte extremo el DSP no corre", c.shouldRunDsp)
        assertTrue(c.extremeActive)
        assertTrue("motivo debe ser backlog del anillo", c.extremeReason.contains("backlog-anillo"))
    }

    @Test fun extremeDropsForceZeroMidRamp() {
        val c = ShedMixController()
        stabilizeFull(c)
        repeat(5) { overloadBlock(c) }
        c.update(overloaded = true, ringPending = 0, newDrops = 1, newUnderruns = 0, dtMs = dtMs)
        assertEquals("drops con sobrecarga fuerzan dspMix a 0", 0f, c.dspMix, 0f)
        assertFalse(c.shouldRunDsp)
        assertTrue(c.extremeReason.contains("drops"))
    }

    @Test fun extremeUnderrunsForceZeroMidRamp() {
        val c = ShedMixController()
        stabilizeFull(c)
        repeat(5) { overloadBlock(c) }
        c.update(overloaded = true, ringPending = 0, newDrops = 0, newUnderruns = 1, dtMs = dtMs)
        assertEquals("underruns con sobrecarga fuerzan dspMix a 0", 0f, c.dspMix, 0f)
        assertFalse(c.shouldRunDsp)
        assertTrue(c.extremeReason.contains("underruns"))
    }

    @Test fun backlogAloneIsExtremeEvenWithoutOverload() {
        val c = ShedMixController()
        stabilizeFull(c)
        // El backlog mide la cola del DSP directamente: 12/16 pendientes es
        // extremo aunque el flag de sobrecarga de la vuelta no este puesto.
        c.update(overloaded = false, ringPending = 12, newDrops = 0, newUnderruns = 0, dtMs = dtMs)
        assertTrue(c.extremeActive)
        assertEquals(0f, c.dspMix, 0f)
    }

    @Test fun dropsOrUnderrunsAloneAreNotExtreme() {
        val c = ShedMixController()
        stabilizeFull(c)
        // Un drop o un underrun aislado SIN sobrecarga no apaga el DSP: el
        // bucle va al ritmo y el corte no ayudaria (fue un hipo transitorio).
        c.update(overloaded = false, ringPending = 0, newDrops = 3, newUnderruns = 2, dtMs = dtMs)
        assertFalse("sin sobrecarga no hay extremo", c.extremeActive)
        assertEquals("dspMix se queda en 1", 1.0f, c.dspMix, 0.001f)
        assertTrue(c.shouldRunDsp)
    }

    @Test fun blendInPlaceIsDryAtZeroFullAtOneAndMidpoint() {
        val dry = FloatArray(8) { 0.2f }
        val proc = FloatArray(8) { 0.8f }
        // dspMix 0 (recien creado): salida = seco exacto.
        val c0 = ShedMixController()
        assertEquals(0f, c0.dspMix, 0f)
        val buf0 = proc.copyOf()
        c0.blendInPlace(buf0, dry, 8)
        for (v in buf0) assertEquals(0.2f, v, 0f)
        // dspMix 1: salida = procesado exacto (no se toca el buffer).
        val c1 = ShedMixController()
        stabilizeFull(c1)
        val buf1 = proc.copyOf()
        c1.blendInPlace(buf1, dry, 8)
        for (v in buf1) assertEquals(0.8f, v, 0f)
        // dspMix a medio camino: punto medio ponderado por el valor real.
        val cm = ShedMixController()
        stabilizeFull(cm)
        repeat(5) { overloadBlock(cm) }
        val m = cm.dspMix
        assertTrue(cm.needsBlend)
        val bufm = proc.copyOf()
        cm.blendInPlace(bufm, dry, 8)
        val expected = 0.2f + m * (0.8f - 0.2f)
        for (v in bufm) assertEquals(expected, v, 1e-6f)
        // No toca las muestras a partir de `samples`.
        val bufS = FloatArray(10) { 0.8f }
        cm.blendInPlace(bufS, dry, 8)
        assertEquals("muestras fuera del rango no se tocan", 0.8f, bufS[8], 0f)
        assertEquals(0.8f, bufS[9], 0f)
    }

    @Test fun resetStartsFromZeroAndRampsUp() {
        val c = ShedMixController()
        assertEquals("al crear, dspMix es 0 (fade-in al arrancar)", 0f, c.dspMix, 0f)
        assertFalse("al crear, el DSP no corre hasta que sube la rampa", c.shouldRunDsp)
        stabilizeFull(c)
        c.reset()
        assertEquals(0f, c.dspMix, 0f)
        assertEquals(0, c.overloadStreak)
        assertFalse(c.extremeActive)
        repeat(40) { cleanBlock(c) }
        assertTrue("tras reset y 40 bloques limpios dspMix > 0.99", c.dspMix > 0.99f)
    }

    @Test fun nonFiniteDtDoesNotThrowAndStaysFinite() {
        val c = ShedMixController()
        stabilizeFull(c)
        c.update(overloaded = true, ringPending = 0, newDrops = 0, newUnderruns = 0, dtMs = Float.NaN)
        assertTrue("dt NaN no debe producir NaN en dspMix", c.dspMix.isFinite())
        c.update(overloaded = true, ringPending = 0, newDrops = 0, newUnderruns = 0, dtMs = -5f)
        assertTrue("dt negativo no debe producir NaN en dspMix", c.dspMix.isFinite())
    }
}
