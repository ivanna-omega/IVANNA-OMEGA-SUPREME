package com.ivanna.omega.audio

import com.ivanna.omega.audio.engine.CaptureBlockRing
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F7 (v2.5.512, Lote 9) — anillo SPSC captura->DSP (CaptureBlockRing,
 * logica pura, JVM): drop contado, sin corrupcion; ring full/empty,
 * overflow, underrun, reset.
 *
 * NOTA: Gradle local esta BLOQUEADO estructuralmente en esta VM
 * (cliente-daemon localhost); estos tests se verifican en CI con:
 *   ./gradlew :app:testDebugUnitTest --tests "*PlaybackCaptureService*"
 */
class PlaybackCaptureServiceRingTest {

    /** Anillo pequeno (4 slots x 4 frames estereo) para que full/overflow salgan rapido. */
    private fun smallRing() = CaptureBlockRing(slots = 4, blockSamples = 8)

    private fun blockWithMarker(marker: Float, frames: Int = 4): FloatArray =
        FloatArray(frames * 2) { marker }

    @Test fun offerAndPollRoundTripPreservesData() {
        val ring = smallRing()
        assertTrue(ring.offer(blockWithMarker(0.5f), 4))
        assertEquals(1, ring.pending())
        assertEquals(1L, ring.offeredBlocks)
        val slot = ring.beginRead()
        assertNotNull(slot)
        assertEquals(4, slot!!.frames)
        for (v in slot.data) assertEquals(0.5f, v, 0f)
        ring.endRead()
        assertEquals(0, ring.pending())
        assertEquals(1L, ring.polledBlocks)
    }

    @Test fun emptyRingReturnsNullUnderrun() {
        val ring = smallRing()
        assertNull("anillo vacio: beginRead es null (underrun, no se inventa audio)", ring.beginRead())
        assertEquals(0, ring.pending())
        assertEquals(0L, ring.offeredBlocks)
        assertEquals(0L, ring.droppedBlocks)
    }

    @Test fun fullRingDropsAndCounts() {
        val ring = smallRing()
        for (i in 0 until 4) assertTrue("slot $i debe aceptar", ring.offer(blockWithMarker(i.toFloat()), 4))
        assertEquals(4, ring.pending())
        assertFalse("anillo lleno: offer devuelve false (nunca bloquea al lector)", ring.offer(blockWithMarker(99f), 4))
        assertEquals("el drop se cuenta", 1L, ring.droppedBlocks)
        assertEquals(4L, ring.offeredBlocks)
        assertEquals(4, ring.pending())
        // El bloque descartado NO corrompe los 4 publicados: se leen intactos.
        for (i in 0 until 4) {
            val slot = ring.beginRead()
            assertNotNull(slot)
            assertEquals(i.toFloat(), slot!!.data[0], 0f)
            ring.endRead()
        }
        assertEquals(0, ring.pending())
    }

    @Test fun wraparoundPreservesData() {
        val ring = smallRing()
        // 20 bloques por un anillo de 4 slots: varias vueltas completas.
        for (i in 0 until 20) {
            assertTrue(ring.offer(blockWithMarker(i.toFloat()), 4))
            val slot = ring.beginRead()
            assertNotNull(slot)
            assertEquals("vuelta $i: el dato leido es el ofrecido", i.toFloat(), slot!!.data[0], 0f)
            ring.endRead()
        }
        assertEquals(0L, ring.droppedBlocks)
        assertEquals(20L, ring.offeredBlocks)
        assertEquals(20L, ring.polledBlocks)
    }

    @Test fun resetClearsCountersAndReusesSlots() {
        val ring = smallRing()
        repeat(4) { ring.offer(blockWithMarker(1f), 4) }
        assertFalse(ring.offer(blockWithMarker(1f), 4))
        assertEquals(1L, ring.droppedBlocks)
        ring.reset()
        assertEquals(0L, ring.offeredBlocks)
        assertEquals(0L, ring.droppedBlocks)
        assertEquals(0L, ring.polledBlocks)
        assertEquals(0, ring.pending())
        assertTrue("tras reset los slots se reutilizan", ring.offer(blockWithMarker(7f), 4))
        val slot = ring.beginRead()
        assertNotNull(slot)
        assertEquals(7f, slot!!.data[0], 0f)
        ring.endRead()
    }

    @Test fun invalidOfferDoesNotCountAsDrop() {
        val ring = smallRing()
        assertFalse("frames 0 no es un bloque", ring.offer(FloatArray(8), 0))
        assertFalse("mas muestras que blockSamples no cabe", ring.offer(FloatArray(8), 5))
        assertEquals("ofertas invalidas no son drops del anillo", 0L, ring.droppedBlocks)
        assertEquals(0L, ring.offeredBlocks)
    }

    @Test fun beginReadWithoutEndReadReturnsSameSlot() {
        val ring = smallRing()
        assertTrue(ring.offer(blockWithMarker(3f), 4))
        val first = ring.beginRead()
        val second = ring.beginRead()
        assertNotNull(first)
        assertNotNull(second)
        assertTrue("sin endRead el slot sigue reservado (misma instancia de datos)", first!!.data === second!!.data)
        assertEquals(3f, second!!.data[0], 0f)
        ring.endRead()
        assertNull("tras endRead el anillo queda vacio", ring.beginRead())
    }

    @Test fun pendingCountsUnconsumedBlocks() {
        val ring = smallRing()
        repeat(3) { ring.offer(blockWithMarker(1f), 4) }
        assertEquals(3, ring.pending())
        ring.beginRead()
        ring.endRead()
        assertEquals(2, ring.pending())
    }
}
