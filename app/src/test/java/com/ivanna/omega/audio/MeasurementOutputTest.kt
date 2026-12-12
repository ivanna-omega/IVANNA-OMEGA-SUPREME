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

    // FIX 2.5.543 — la guarda que pausa el sensor (tenía el micrófono
    // ocupado y Medir sala nacía en ceros) con sesiones anidadas.
    @Test
    fun sensorPauseGateNested() {
        val gate = MeasurementOutput.SensorPauseGate()
        // Sensor encendido: la primera medición lo para…
        assertTrue(gate.acquire(running = true))
        // …una anidada (validación → sala) no lo vuelve a parar…
        assertFalse(gate.acquire(running = false))
        // …y al salir la anidada NO se reanuda todavía.
        assertFalse(gate.release())
        // Al salir la de fuera sí se reanuda.
        assertTrue(gate.release())
    }

    @Test
    fun sensorPauseGateAlreadyStopped() {
        val gate = MeasurementOutput.SensorPauseGate()
        // La UI ya lo paró: ni parar ni reanudar aquí.
        assertFalse(gate.acquire(running = false))
        assertFalse(gate.release())
        // Y la siguiente sesión con sensor encendido sí lo para.
        assertTrue(gate.acquire(running = true))
        assertTrue(gate.release())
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
