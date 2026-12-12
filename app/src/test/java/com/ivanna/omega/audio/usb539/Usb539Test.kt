package com.ivanna.omega.audio.usb539

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

/**
 * Tests puros de usb539 (sin Android): perfil, volumen/balance/dither y
 * foto de ruta. El store sobre SharedPreferences y el intento de volumen
 * por stream necesitan dispositivo/Robolectric y no se prueban aquí.
 */
class Usb539Test {

    // ── DacProfile539 ────────────────────────────────────────────────────

    @Test
    fun profileClampsEverything() {
        val p = DacProfile539(
            vendorId = 0x1_0000, productId = -5, displayName = "  DAC | raro\n ",
            maxSampleRateHz = 9_999_999, volumeDb = 12f, balance = 7f,
            padMs = 99_999, orbeAmount = 2f, holosAmount = Float.NaN,
            roomRt60Sec = 99f, roomSizeM = 0f, roomWet = -1f
        ).validated()
        assertEquals(0xFFFF, p.vendorId)
        assertEquals(0, p.productId)
        assertEquals("DAC raro", p.displayName)
        assertEquals(DacProfile539.MAX_SAMPLE_RATE_HZ, p.maxSampleRateHz)
        assertEquals(0f, p.volumeDb, 0f)
        assertEquals(1f, p.balance, 0f)
        assertEquals(3_000, p.padMs)
        assertEquals(1f, p.orbeAmount, 0f)
        assertEquals(0f, p.holosAmount, 0f)
        assertEquals(1.5f, p.roomRt60Sec, 0f)
        assertEquals(2f, p.roomSizeM, 0f)
        assertEquals(0f, p.roomWet, 0f)
    }

    @Test
    fun effectiveCeilingSnapsDownNeverUp() {
        assertEquals(
            96_000,
            DacProfile539(maxSampleRateHz = 100_000).effectiveMaxSampleRateHz()
        )
        assertEquals(
            192_000,
            DacProfile539(maxSampleRateHz = 192_000).effectiveMaxSampleRateHz()
        )
        assertEquals(
            44_100,
            DacProfile539(maxSampleRateHz = 47_999).effectiveMaxSampleRateHz()
        )
    }

    @Test
    fun encodeDecodeRoundTrip() {
        val original = DacProfile539(
            vendorId = 0x1234, productId = 0x5678,
            displayName = "Genezi %100 | USB",
            mode = DacMode539.BIT_PERFECT, maxSampleRateHz = 96_000,
            volumeDb = -18.5f, balance = -0.25f, padMs = 1_500,
            pauseOnCall = false, orbeAmount = 0.5f, holosAmount = 1f,
            roomRt60Sec = 0.34f, roomSizeM = 7f, roomWet = 0.22f
        ).validated()
        val decoded = DacProfile539.decode(original.encode())
        assertNotNull(decoded)
        assertEquals(original, decoded)
    }

    @Test
    fun decodeRejectsGarbage() {
        assertNull(DacProfile539.decode(null))
        assertNull(DacProfile539.decode(""))
        assertNull(DacProfile539.decode("otra-cosa"))
        assertNull(DacProfile539.decode("dac539v99|1|2|DAC|BIT_PERFECT|48000|0|0|0|1|0|0|0.34|5|0.22"))
        assertNull(DacProfile539.decode("dac539v1|1|2|DAC|MODO_RARO|48000|0|0|0|1|0|0|0.34|5|0.22"))
        assertNull(DacProfile539.decode("dac539v1|1|2|DAC|BIT_PERFECT|no-numero|0|0|0|1|0|0|0.34|5|0.22"))
    }

    @Test
    fun selectBestCascadesByIdentity() {
        val genezi = DacProfile539(0x1111, 0x2222, "Genezi USB", volumeDb = -10f)
        val otro = DacProfile539(0x3333, 0x4444, "Genezi USB", volumeDb = -20f)
        val all = listOf(genezi, otro)
        // Exacto VID+PID+nombre.
        assertEquals(-10f, DacProfile539.selectBest(all, 0x1111, 0x2222, "genezi usb")!!.volumeDb, 0f)
        // Mismo VID+PID, nombre cambiado por firmware.
        assertEquals(-10f, DacProfile539.selectBest(all, 0x1111, 0x2222, "Nombre Nuevo")!!.volumeDb, 0f)
        // IDs desconocidos: cae al nombre.
        assertNotNull(DacProfile539.selectBest(all, 0, 0, "Genezi USB"))
        // Otro DAC con el mismo nombre NO hereda el perfil.
        assertNull(DacProfile539.selectBest(all, 0x9999, 0x8888, "Genezi USB"))
        // Nada parecido: null, no se inventa.
        assertNull(DacProfile539.selectBest(all, 0x9999, 0x8888, "Desconocido"))
    }

    // ── UsbVolumeMath539 / TpdfDither539 ─────────────────────────────────

    @Test
    fun dbLinearRoundTrip() {
        assertEquals(1f, UsbVolumeMath539.dbToLinear(0f), 1e-6f)
        assertEquals(0.5f, UsbVolumeMath539.dbToLinear(-6.0206f), 1e-4f)
        assertEquals(0f, UsbVolumeMath539.dbToLinear(-60f), 0f)
        assertEquals(0f, UsbVolumeMath539.dbToLinear(Float.NaN), 0f)
        assertEquals(-6.0206f, UsbVolumeMath539.linearToDb(0.5f), 1e-3f)
        assertEquals(-60f, UsbVolumeMath539.linearToDb(0f), 0f)
    }

    @Test
    fun balanceCenterIsExactUnity() {
        val (l, r) = UsbVolumeMath539.balanceGains(0f)
        assertEquals(1f, l, 0f)
        assertEquals(1f, r, 0f)
        val (lOnly, rSilent) = UsbVolumeMath539.balanceGains(-1f)
        assertEquals(1f, lOnly, 0f)
        assertEquals(0f, rSilent, 0f)
        assertTrue(UsbVolumeMath539.isBitPerfectGain(0f, 0f, ditherActive = false))
        assertFalse(UsbVolumeMath539.isBitPerfectGain(-1f, 0f, ditherActive = false))
        assertFalse(UsbVolumeMath539.isBitPerfectGain(0f, 0f, ditherActive = true))
    }

    @Test
    fun applyGainInPlace() {
        val buf = floatArrayOf(1f, 1f, -0.5f, Float.NaN, 0.25f, -0.25f)
        // -6.0206 dB = mitad; balance +1 = solo derecho.
        val frames = UsbVolumeMath539.applyStereoGainInPlace(buf, 3, -6.0206f, 1f)
        assertEquals(3, frames)
        assertEquals(0f, buf[0], 1e-6f)
        assertEquals(0.5f, buf[1], 1e-4f)
        assertEquals(0f, buf[2], 1e-6f)
        assertEquals(0f, buf[3], 0f) // NaN sale como 0, nunca NaN al DAC
        // Identidad exacta: 0 dB y centro no tocan ni un bit.
        val intact = floatArrayOf(0.123456f, -0.654321f)
        UsbVolumeMath539.applyStereoGainInPlace(intact, 1, 0f, 0f)
        assertEquals(0.123456f, intact[0], 0f)
        assertEquals(-0.654321f, intact[1], 0f)
    }

    @Test
    fun tpdfDitherIsTriangularAndReproducible() {
        val a = TpdfDither539(seed = 42L)
        val b = TpdfDither539(seed = 42L)
        var sum = 0.0
        var sumSq = 0.0
        val n = 20_000
        repeat(n) {
            val va = a.nextLsb()
            val vb = b.nextLsb()
            assertEquals(va, vb, 0f) // misma semilla, misma secuencia
            assertTrue(va > -1f && va < 1f)
            sum += va
            sumSq += va.toDouble() * va
        }
        // TPDF: media ~0, varianza ~1/6 de LSB².
        assertTrue(abs(sum / n) < 0.02)
        assertTrue(abs(sumSq / n - 1.0 / 6.0) < 0.02)
    }

    @Test
    fun quantizeClampsToCodeRange() {
        assertEquals(32_767L, UsbVolumeMath539.quantizeToPcm(1f, 16, 0f))
        assertEquals(-32_767L, UsbVolumeMath539.quantizeToPcm(-1f, 16, 0f))
        assertEquals(0L, UsbVolumeMath539.quantizeToPcm(Float.NaN, 16, 0f))
        assertEquals(
            (1L shl 23) - 1L,
            UsbVolumeMath539.quantizeToPcm(5f, 24, 1f)
        )
        // Dither de +1 LSB mueve el código en 1.
        assertEquals(1L, UsbVolumeMath539.quantizeToPcm(0f, 16, 1f))
    }

    @Test
    fun dbToStreamIndexMapsRange() {
        assertEquals(0, UsbVolumeMath539.dbToStreamIndex(-60f, 0, 25))
        assertEquals(25, UsbVolumeMath539.dbToStreamIndex(0f, 0, 25))
        assertEquals(13, UsbVolumeMath539.dbToStreamIndex(-30f, 0, 25))
        assertEquals(5, UsbVolumeMath539.dbToStreamIndex(-30f, 5, 5))
    }

    // ── RouteInspector539 ────────────────────────────────────────────────

    @Test
    fun verdictBitPerfectOnlyWithCompleteIntactRoute() {
        val intact = RouteSnapshot539(
            sourceSampleRateHz = 96_000, sourceBits = 24,
            engineSampleRateHz = 96_000, engineBits = 24,
            outputSampleRateHz = 96_000, outputBits = 24
        )
        assertEquals(RouteVerdict539.BIT_PERFECT, intact.verdict())
        assertTrue(intact.renderSimpleText().contains("bit-perfect"))

        // Mismo camino pero falta un dato: no se promete nada.
        val incomplete = intact.copy(outputBits = null)
        assertEquals(RouteVerdict539.UNKNOWN, incomplete.verdict())
        assertTrue(incomplete.renderSimpleText().contains("sin dato"))

        // Remuestreo = procesado, con razón en palabras simples.
        val resampled = intact.copy(outputSampleRateHz = 48_000)
        assertEquals(RouteVerdict539.PROCESSED, resampled.verdict())
        assertTrue(resampled.isResampled())
        assertTrue(resampled.renderSimpleText().contains("cambio de sample rate"))

        // Volumen software también rompe bit-perfect.
        val attenuated = intact.copy(softwareVolumeDb = -6f)
        assertEquals(RouteVerdict539.PROCESSED, attenuated.verdict())
    }

    @Test
    fun bufferMsAndPpmFormatting() {
        val s = RouteSnapshot539(
            outputSampleRateHz = 48_000, bufferFrames = 480, driftPpm = 12.34
        )
        assertEquals(10.0, s.bufferMs()!!, 1e-9)
        val text = s.renderSimpleText()
        assertTrue(text.contains("480 frames (10.0 ms)"))
        assertTrue(text.contains("+12.3 ppm"))
        assertTrue(text.contains("48 kHz"))
        // ppm imposible = sin dato, no un número inventado.
        assertNull(s.copy(driftPpm = 999_999.0).validated().driftPpm)
    }

    @Test
    fun chooseRateRespectsCeilingAndSource() {
        val profile = DacProfile539(maxSampleRateHz = 96_000)
        val supported = intArrayOf(44_100, 48_000, 96_000, 192_000)
        // La fuente manda si cabe bajo el techo.
        assertEquals(
            48_000,
            RouteInspector539.chooseOutputSampleRateHz(48_000, profile, supported)
        )
        // Fuente sobre el techo: la mayor soportada bajo el techo.
        assertEquals(
            96_000,
            RouteInspector539.chooseOutputSampleRateHz(192_000, profile, supported)
        )
        // Sin tasas declaradas: el techo efectivo.
        assertEquals(
            96_000,
            RouteInspector539.chooseOutputSampleRateHz(192_000, profile, IntArray(0))
        )
    }
}
