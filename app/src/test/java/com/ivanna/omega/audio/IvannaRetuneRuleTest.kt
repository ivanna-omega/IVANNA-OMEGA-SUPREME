// IvannaRetuneRuleTest.kt — Unit test de la regla de re-afinación Fase A →
// Fase B (v2.5.523, orden de Esse 2026-12-04).
//
// Función pura (sin Android): test JVM sin Robolectric. Los valores
// esperados son los MEDIDOS en la re-afinación 2112 (coordinador
// 33d54899, 2026-12-04 06:30): Volterra 0.55→0.20, HOLOS 0.5→0.35,
// Phi 0.5→0.4, roomWet 0.22→0.08, NEURO 1.0→0.3, ORBE nunca bajo 0.6,
// presence = v1 + (déficit/0.67) tope 2.5 financiada por LOW (neto 0),
// compresor intacto.
package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class IvannaRetuneRuleTest {

    private fun v1File(
        orbe: Float = 1.0f,
        holos: Float = 0.5f,
        phi: Float = 0.5f,
        volterraEnabled: Boolean = true,
        volterraMix: Float = 0.55f,
        roomWet: Float = 0.22f,
        brain: Float = 1.0f,
        low: Float = 1.0f,
        presence: Float = 1.5f,
    ) = IvannaOmegaFile(
        format = "IVANNA OMEGA",
        format_version = "1.0",
        track = "2112",
        artist = "Rush",
        engine = IvannaOmegaEngine(
            orbe_amount = orbe,
            holos_amount = holos,
            phi_amount = phi,
            volterra_enabled = volterraEnabled,
            volterra_mix = volterraMix,
            room_wet = roomWet,
            brain_adaptation = brain,
            eq_bands_db = mapOf("low_60_120" to low, "presence_4k_8k" to presence),
            compressor = IvannaOmegaCompressor(threshold_db = -12.0f, ratio = 2.0f),
        ),
    )

    @Test fun retune2112MeasuredValues() {
        // Déficit grande (3 dB de aire): presence llega al tope 2.5 y LOW
        // financia la diferencia (1.5 → 2.5 = +1.0; LOW 1.0 → 0.0).
        val refined = IvannaRetuneRule.retune(v1File(), airDeficitDb = 3.0f)
        val e = refined.engine
        assertEquals(0.20f, e.volterra_mix)
        assertEquals(0.35f, e.holos_amount)
        assertEquals(0.4f, e.phi_amount)
        assertEquals(1.0f, e.orbe_amount) // ≥ 0.6, se queda en 1.0.
        assertEquals(0.08f, e.room_wet)
        assertEquals(0.3f, e.brain_adaptation)
        assertEquals(2.5f, e.eq_bands_db["presence_4k_8k"]!!)
        assertEquals(0.0f, e.eq_bands_db["low_60_120"]!!)
        // Compresor intacto.
        assertEquals(-12.0f, e.compressor.threshold_db)
        assertEquals(2.0f, e.compressor.ratio)
        // Neto 0: lo que sube presence lo baja LOW.
        val net = (e.eq_bands_db["presence_4k_8k"]!! - 1.5f) +
            (e.eq_bands_db["low_60_120"]!! - 1.0f)
        assertEquals(0.0f, net, 1e-6f)
    }

    @Test fun smallDeficitBelowCap() {
        // Déficit 0.5 dB: presence 1.5 + 0.5/0.67 = 2.25 (sin tope),
        // LOW 1.0 − 0.75 = 0.25.
        val refined = IvannaRetuneRule.retune(v1File(), airDeficitDb = 0.5f)
        val e = refined.engine
        assertEquals(2.25f, e.eq_bands_db["presence_4k_8k"]!!, 0.01f)
        assertEquals(0.25f, e.eq_bands_db["low_60_120"]!!, 0.01f)
    }

    @Test fun noDeficitLeavesEqUntouched() {
        val refined = IvannaRetuneRule.retune(v1File(), airDeficitDb = 0.0f)
        assertEquals(1.5f, refined.engine.eq_bands_db["presence_4k_8k"]!!)
        assertEquals(1.0f, refined.engine.eq_bands_db["low_60_120"]!!)
        // Los topes de operador sí se aplican aunque no haya déficit.
        assertEquals(0.20f, refined.engine.volterra_mix)
        assertEquals(0.35f, refined.engine.holos_amount)
    }

    @Test fun orbeFloorAndVolterraNeverZero() {
        // ORBE 0.4 → piso 0.6; Volterra encendido con mix 0 → tope 0.20
        // (nunca 0: apagarlo quita cuerpo).
        val refined = IvannaRetuneRule.retune(
            v1File(orbe = 0.4f, volterraMix = 0.0f), airDeficitDb = 1.0f
        )
        assertEquals(0.6f, refined.engine.orbe_amount)
        assertEquals(0.20f, refined.engine.volterra_mix)
    }

    @Test fun volterraOffStaysOff() {
        val refined = IvannaRetuneRule.retune(
            v1File(volterraEnabled = false, volterraMix = 0.0f), airDeficitDb = 1.0f
        )
        assertFalse(refined.engine.volterra_enabled)
        assertEquals(0.0f, refined.engine.volterra_mix)
    }

    @Test fun alreadyBelowCapsStay() {
        // Un v1 ya por debajo de los topes no se sube: HOLOS 0.2 se queda.
        val refined = IvannaRetuneRule.retune(
            v1File(holos = 0.2f, phi = 0.3f, volterraMix = 0.1f), airDeficitDb = 1.0f
        )
        assertEquals(0.2f, refined.engine.holos_amount)
        assertEquals(0.3f, refined.engine.phi_amount)
        assertEquals(0.1f, refined.engine.volterra_mix)
    }

    @Test fun originalNotModified() {
        val v1 = v1File()
        IvannaRetuneRule.retune(v1, airDeficitDb = 3.0f)
        assertEquals(0.55f, v1.engine.volterra_mix)
        assertEquals(0.5f, v1.engine.holos_amount)
    }

    // ── Guardarraíles v2.5.525 (fail-closed) ──────────────────────────

    @Test fun nonFiniteDeficitReturnsInputUnchanged() {
        // Déficit NaN/Infinity: no se produce un perfil corrupto, se
        // devuelve el v1 tal cual (describe() vacío = nada cambió).
        val v1 = v1File()
        assertEquals(v1, IvannaRetuneRule.retune(v1, airDeficitDb = Float.NaN))
        assertEquals(v1, IvannaRetuneRule.retune(v1, airDeficitDb = Float.POSITIVE_INFINITY))
        assertTrue(IvannaRetuneRule.describe(v1, IvannaRetuneRule.retune(v1, Float.NaN)).isEmpty())
    }

    @Test fun nonFiniteEngineValueReturnsInputUnchanged() {
        // Un valor no finito en el engine (p. ej. HOLOS NaN, que el
        // parser dejaría pasar si viniera como literal en el JSON) no
        // debe propagarse al perfil refinado: v1 sin cambios.
        val v1 = v1File(holos = Float.NaN)
        assertEquals(v1, IvannaRetuneRule.retune(v1, airDeficitDb = 3.0f))
        val v1b = v1File().copy(
            engine = v1File().engine.copy(
                eq_bands_db = mapOf("low_60_120" to Float.NaN, "presence_4k_8k" to 1.5f)
            )
        )
        assertEquals(v1b, IvannaRetuneRule.retune(v1b, airDeficitDb = 3.0f))
    }

    @Test fun lowFloorCapsPresenceDelta() {
        // LOW en −11.5 solo puede financiar 0.5 dB: presence sube 1.0 →
        // 1.5 (no al tope 2.5) y LOW queda en −12.0 (piso). Neto 0.
        val refined = IvannaRetuneRule.retune(
            v1File(low = -11.5f, presence = 1.0f), airDeficitDb = 3.0f
        )
        val e = refined.engine
        assertEquals(1.5f, e.eq_bands_db["presence_4k_8k"]!!, 1e-6f)
        assertEquals(-12.0f, e.eq_bands_db["low_60_120"]!!, 1e-6f)
        val net = (e.eq_bands_db["presence_4k_8k"]!! - 1.0f) +
            (e.eq_bands_db["low_60_120"]!! - (-11.5f))
        assertEquals(0.0f, net, 1e-6f)
    }

    @Test fun hugeDeficitIsClampedNotChased() {
        // Déficit absurdo (100 dB = medición rota): se clampa a 12 dB;
        // presence no pasa del tope 2.5 y LOW no baja de −12.
        val refined = IvannaRetuneRule.retune(v1File(), airDeficitDb = 100.0f)
        val e = refined.engine
        assertTrue(e.eq_bands_db["presence_4k_8k"]!! <= 2.5f)
        assertTrue(e.eq_bands_db["low_60_120"]!! >= -12.0f)
    }

    @Test fun orbeAboveOneIsClamped() {
        // ORBE 1.5 (fuera del rango del motor) no se hereda tal cual.
        val refined = IvannaRetuneRule.retune(v1File(orbe = 1.5f), airDeficitDb = 0.0f)
        assertEquals(1.0f, refined.engine.orbe_amount)
    }

    @Test fun exciterFrozenToZero() {
        // Congelado 525 (ítem 4): el refinado fuerza exciter 0.0 aunque
        // el v1 lo traiga en 0.3, y describe() lo muestra.
        val v1 = v1File().copy(
            engine = v1File().engine.copy(exciter_amount = 0.3f)
        )
        val refined = IvannaRetuneRule.retune(v1, airDeficitDb = 1.0f)
        assertEquals(0.0f, refined.engine.exciter_amount)
        assertTrue(IvannaRetuneRule.describe(v1, refined).any { it.startsWith("Exciter") })
    }
}
