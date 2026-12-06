package com.ivanna.omega.demo

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Tests del reloj de la demo (v2.5.529).
 *
 * Lógica pura + store en memoria, sin Android: corren en la JVM sin
 * Robolectric, como LicenseKeyUtilsTest. La hora es fija (el arranque
 * es 2026-12-06T00:00:00Z) para que ningún caso tenga que esperar un
 * día de verdad: se fuerza la hora guardada y se mueve el "ahora".
 *
 * NOTA: no hay Android SDK ni Gradle local funcional en esta VM:
 * estos tests están escritos para correr en CI
 * (`testDemoDebugUnitTest` / `testFullDebugUnitTest`). No se declaran
 * como pasados sin ejecutarlos.
 */
class DemoGateTest {

    private val startMillis = 1796515200000L // 2026-12-06T00:00:00Z
    private val hour = DemoClock.HOUR_MILLIS

    private fun demoGate(
        isDemo: Boolean = true,
        firstRunMillis: Long? = null,
        nowMillis: Long = startMillis,
        hasValidLicense: Boolean = false,
    ): DemoGate {
        val store = InMemoryDemoStore()
        if (firstRunMillis != null) store.setFirstRunMillis(firstRunMillis)
        return DemoGate(
            isDemo = isDemo,
            store = store,
            nowMillis = { nowMillis },
            hasValidLicense = { hasValidLicense },
        )
    }

    // ── Los 4 casos del encargo ──────────────────────────────────────

    @Test fun sinInicioGuardado_activaCon24Horas() {
        val gate = demoGate(firstRunMillis = null, nowMillis = startMillis)
        val status = gate.status()
        assertEquals(DemoStatus.Active(24), status)
        assertFalse(gate.isExpired())
    }

    @Test fun inicioMas23Horas_activaCon1HoraRestante() {
        val gate = demoGate(firstRunMillis = startMillis, nowMillis = startMillis + 23 * hour)
        assertEquals(DemoStatus.Active(1), gate.status())
        assertFalse(gate.isExpired())
    }

    @Test fun inicioMas24Horas_vencida() {
        val gate = demoGate(firstRunMillis = startMillis, nowMillis = startMillis + 24 * hour)
        assertEquals(DemoStatus.Expired, gate.status())
        assertTrue(gate.isExpired())
    }

    @Test fun inicioMas25Horas_vencida() {
        val gate = demoGate(firstRunMillis = startMillis, nowMillis = startMillis + 25 * hour)
        assertEquals(DemoStatus.Expired, gate.status())
        assertTrue(gate.isExpired())
    }

    // ── El sabor full nunca se bloquea ───────────────────────────────

    @Test fun saborFull_nuncaSeBloqueaAunqueExistanDatosDeDemo() {
        // Datos de una demo que venció hace días, en el mismo teléfono.
        val gate = demoGate(
            isDemo = false,
            firstRunMillis = startMillis - 10 * 24 * hour,
            nowMillis = startMillis,
        )
        assertEquals(DemoStatus.NotADemo, gate.status())
        assertFalse(gate.isExpired())
    }

    @Test fun saborFull_noGuardaInicio() {
        val store = InMemoryDemoStore()
        val gate = DemoGate(isDemo = false, store = store, nowMillis = { startMillis })
        gate.status()
        // En full no se escribe nada: no hay reloj que correr.
        assertEquals(null, store.getFirstRunMillis())
    }

    // ── El primer arranque se guarda una sola vez ────────────────────

    @Test fun primerArranque_seGuardaUnaSolaVez() {
        val store = InMemoryDemoStore()
        val first = DemoGate(isDemo = true, store = store, nowMillis = { startMillis })
        first.status()
        assertEquals(startMillis, store.getFirstRunMillis())
        // Una segunda comprobación, una hora después, NO reescribe el inicio.
        val later = DemoGate(isDemo = true, store = store, nowMillis = { startMillis + hour })
        assertEquals(DemoStatus.Active(23), later.status())
        assertEquals(startMillis, store.getFirstRunMillis())
    }

    // ── La licencia válida levanta el bloqueo ──────────────────────

    @Test fun licenciaValida_levantaElBloqueoDeDemoVencida() {
        val gate = demoGate(
            firstRunMillis = startMillis,
            nowMillis = startMillis + 25 * hour,
            hasValidLicense = true,
        )
        assertEquals(DemoStatus.Licensed, gate.status())
        assertFalse(gate.isExpired())
    }

    @Test fun licenciaInvalida_noLevantaElBloqueo() {
        val gate = demoGate(
            firstRunMillis = startMillis,
            nowMillis = startMillis + 25 * hour,
            hasValidLicense = false,
        )
        assertEquals(DemoStatus.Expired, gate.status())
        assertTrue(gate.isExpired())
    }

    @Test fun licenciaValida_demoVivaSigueActiva() {
        val gate = demoGate(
            firstRunMillis = startMillis,
            nowMillis = startMillis + 23 * hour,
            hasValidLicense = true,
        )
        assertEquals(DemoStatus.Active(1), gate.status())
        assertFalse(gate.isExpired())
    }

    // ── La mirada sin escribir (para el restore de boot) ───────────

    @Test fun mirada_noRegistraElPrimerArranque() {
        val store = InMemoryDemoStore()
        val gate = DemoGate(
            isDemo = true,
            store = store,
            nowMillis = { startMillis },
            hasValidLicense = { false },
        )
        assertFalse(gate.peekExpired())
        assertEquals(null, store.getFirstRunMillis())
    }

    @Test fun mirada_vencidaSinLicencia_esVerdad() {
        val gate = demoGate(
            firstRunMillis = startMillis,
            nowMillis = startMillis + 25 * hour,
            hasValidLicense = false,
        )
        assertTrue(gate.peekExpired())
    }

    @Test fun mirada_vencidaConLicencia_esFalso() {
        val gate = demoGate(
            firstRunMillis = startMillis,
            nowMillis = startMillis + 25 * hour,
            hasValidLicense = true,
        )
        assertFalse(gate.peekExpired())
    }

    // ── Texto del aviso ──────────────────────────────────────────────

    @Test fun textoAviso_horasRestantes() {
        assertEquals("Demo: te quedan 24 horas", demoBannerText(DemoStatus.Active(24)))
        assertEquals("Demo: te quedan 5 horas", demoBannerText(DemoStatus.Active(5)))
        assertEquals("Demo: te queda 1 hora", demoBannerText(DemoStatus.Active(1)))
        assertEquals("Demo: te queda menos de 1 hora", demoBannerText(DemoStatus.Active(0)))
    }
}
