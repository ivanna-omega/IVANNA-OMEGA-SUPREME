package com.ivanna.omega.audio

import android.media.AudioDeviceInfo
import android.media.AudioFormat
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** FIX 2.5.540 — orden de formatos de la salida de medición con DAC. */
class MeasurementOutputTest {

    @Test
    fun stereoFirstMonoLast() {
        val specs = MeasurementOutput.candidateSpecs()
        assertEquals(4, specs.size)
        // Estéreo primero: es lo que el DAC USB / Genezi espera; la pista
        // mono era la que nacía muerta con el DAC conectado.
        assertEquals(2, specs[0].channels)
        assertEquals(AudioFormat.ENCODING_PCM_FLOAT, specs[0].encoding)
        assertEquals(2, specs[1].channels)
        assertEquals(AudioFormat.ENCODING_PCM_16BIT, specs[1].encoding)
        assertEquals(1, specs[2].channels)
        assertEquals(1, specs[3].channels)
    }

    @Test
    fun channelMaskAndBytes() {
        assertEquals(
            AudioFormat.CHANNEL_OUT_STEREO,
            MeasurementOutput.Spec(2, AudioFormat.ENCODING_PCM_FLOAT).channelMask
        )
        assertEquals(
            AudioFormat.CHANNEL_OUT_MONO,
            MeasurementOutput.Spec(1, AudioFormat.ENCODING_PCM_16BIT).channelMask
        )
        assertEquals(4, MeasurementOutput.Spec(2, AudioFormat.ENCODING_PCM_FLOAT).bytesPerSample)
        assertEquals(2, MeasurementOutput.Spec(2, AudioFormat.ENCODING_PCM_16BIT).bytesPerSample)
    }

    @Test
    fun usbOutputTypes() {
        assertTrue(MeasurementOutput.isUsbOutputType(AudioDeviceInfo.TYPE_USB_DEVICE))
        assertTrue(MeasurementOutput.isUsbOutputType(AudioDeviceInfo.TYPE_USB_HEADSET))
        assertTrue(MeasurementOutput.isUsbOutputType(AudioDeviceInfo.TYPE_USB_ACCESSORY))
        assertFalse(MeasurementOutput.isUsbOutputType(AudioDeviceInfo.TYPE_BUILTIN_SPEAKER))
        assertFalse(MeasurementOutput.isUsbOutputType(AudioDeviceInfo.TYPE_BLUETOOTH_A2DP))
    }
}
