package com.ivanna.omega.fotoholo

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/**
 * Activación FotoHolo 518 (orden de Esse: FotoHolo ACTIVO).
 *
 * ANTES: `FotoHoloEngine.load()` leía `enabled` con valor por defecto
 * `false` y nada lo encendía salvo el interruptor manual de la tarjeta.
 * Con la 518 instalada, el motor publicaba SET_FOTOHOLO_STATE
 * enabled=0 y la puerta "FotoHolo apagado" de FotoHoloCallerPolicy
 * bloqueaba además el demonio de sensado Wi-Fi: FotoHolo estaba
 * cableado de principio a fin pero APAGADO por defecto.
 *
 * AHORA: la primera carga tras esta versión enciende FotoHolo aunque
 * hubiera un `false` guardado de antes (marcador
 * `enabled_activated_518`, una sola vez). Un apagado EXPLÍCITO
 * posterior del usuario se respeta: con el marcador puesto, load()
 * vuelve a leer el valor guardado.
 *
 * QUÉ NO CUBRE (queda para la CI y para el G85): que el demonio de
 * sensado arranque de verdad en el teléfono (exige además opt-in
 * Wi-Fi, permiso de ubicación precisa, ubicación activa y ruta
 * USB/SPEAKER) ni que el daemon aplique el estado (SET_FOTOHOLO_STATE
 * → snapshot → omega_effect; verificado solo por lectura de código).
 */
@RunWith(RobolectricTestRunner::class)
class FotoHoloEngineActivationTest {

    private lateinit var context: Context

    @Before
    fun setUp() {
        context = ApplicationProvider.getApplicationContext()
        context.getSharedPreferences("ivanna_fotoholo", Context.MODE_PRIVATE)
            .edit().clear().apply()
    }

    private fun prefs() =
        context.getSharedPreferences("ivanna_fotoholo", Context.MODE_PRIVATE)

    @Test
    fun `prefs vacias encienden FotoHolo y persisten el encendido`() {
        FotoHoloEngine.load(context)
        assertTrue(FotoHoloEngine.enabled)
        assertTrue(prefs().getBoolean("enabled", false))
        assertTrue(prefs().getBoolean("enabled_activated_518", false))
    }

    @Test
    fun `false guardado sin marcador se activa una sola vez`() {
        prefs().edit().putBoolean("enabled", false).apply()
        FotoHoloEngine.load(context)
        assertTrue(FotoHoloEngine.enabled)
        assertTrue(prefs().getBoolean("enabled", false))
        assertTrue(prefs().getBoolean("enabled_activated_518", false))
    }

    @Test
    fun `apagado explicito posterior se respeta`() {
        prefs().edit()
            .putBoolean("enabled", false)
            .putBoolean("enabled_activated_518", true)
            .apply()
        FotoHoloEngine.load(context)
        assertFalse(FotoHoloEngine.enabled)
    }

    @Test
    fun `setEnabled false tras la activacion no se reenciende al recargar`() {
        FotoHoloEngine.load(context)
        assertTrue(FotoHoloEngine.enabled)
        FotoHoloEngine.setEnabled(context, false)
        assertFalse(FotoHoloEngine.enabled)
        assertFalse(prefs().getBoolean("enabled", true))
        FotoHoloEngine.load(context)
        assertFalse(FotoHoloEngine.enabled)
    }

    @Test
    fun `setEnabled true persiste el encendido`() {
        FotoHoloEngine.load(context)
        FotoHoloEngine.setEnabled(context, true)
        assertTrue(FotoHoloEngine.enabled)
        assertTrue(prefs().getBoolean("enabled", false))
    }
}
