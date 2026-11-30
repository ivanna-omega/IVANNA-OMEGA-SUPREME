package com.ivanna.omega.audio

import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F4b (v2.5.512, Lote 6) — Tests JVM del selector de ruta.
 *
 * Puros (JUnit4, sin Android/Robolectric): el motor
 * [RouteSelectorEngine] solo depende de [RouteGates], así que las
 * puertas son falsas y el `sleep` es no-op (los polls acotados corren
 * instantáneos y deterministas).
 *
 * Verificación: `./gradlew :app:testDebugUnitTest --tests "*RouteSelector*"`.
 * NO corridos en Gradle local (bloqueo estructural cliente→daemon en
 * esta VM, ver AGENTS.md compile 508): verificación por CI + chequeo
 * local con kotlinc standalone (mismo patrón que RouteMetricsTest).
 */
class RouteSelectorTest {

    /** Puertas falsas: cada flag simula un fallo o estado del mundo real. */
    private class FakeGates(
        var captureRunning: Boolean = false,
        var routeBProcessing: Boolean = false,
        var attachedOmega: Int = 0,
        /** false = el detach deja instancias colgadas (teardown fallido). */
        var detachClean: Boolean = true,
        /** false = el usuario niega el consentimiento de MediaProjection. */
        var captureStartsOnRequest: Boolean = true,
        /** false = stopService no detiene la captura (teardown fallido). */
        var captureStopsOnRequest: Boolean = true,
        /** true = el beacon sigue procesando tras el detach (rancio/colgado). */
        var beaconStaysProcessingAfterDetach: Boolean = false,
        /** El beacon se aquieta tras N lecturas de observe() (0 = ya quieto). */
        var beaconQuietAfterObserves: Int = 0,
        /** null = queryEffects no pudo enumerar (daemon/ROM sin respuesta). */
        var routeBPresent: Boolean? = true
    ) : RouteGates {
        val calls = mutableListOf<String>()
        var attachEnabled: Boolean = true
        var lastDetachReport: RouteBDetachReport? = null
        private var observes = 0

        override fun observe(): ObservedRoutes {
            observes++
            if (beaconQuietAfterObserves > 0 && observes >= beaconQuietAfterObserves) {
                routeBProcessing = false
            }
            return ObservedRoutes(captureRunning, routeBProcessing, routeBPresent)
        }

        override fun stopCapture() {
            calls += "stopCapture"
            if (captureStopsOnRequest) captureRunning = false
        }

        override fun requestCaptureStart() {
            calls += "requestCaptureStart"
            if (captureStartsOnRequest) captureRunning = true
        }

        override fun isRouteBAttached(): Boolean = attachedOmega > 0
        override fun routeBAttachedCount(): Int = attachedOmega

        override fun setRouteBAttachEnabled(enabled: Boolean) {
            calls += "setAttachEnabled($enabled)"
            attachEnabled = enabled
        }

        override fun isRouteBAttachEnabled(): Boolean = attachEnabled

        override fun detachRouteBNow(): RouteBDetachReport {
            calls += "detachRouteBNow"
            attachEnabled = false
            val detached = attachedOmega
            if (detachClean) attachedOmega = 0
            if (!beaconStaysProcessingAfterDetach) routeBProcessing = false
            val report = RouteBDetachReport(
                detachedSessions = detached,
                hadGlobalOmega = false,
                omegaRemaining = attachedOmega,
                verifiedLocalClean = attachedOmega == 0
            )
            lastDetachReport = report
            return report
        }
    }

    private val noSleep: suspend (Long) -> Unit = {}

    private fun activeAuto(
        captureRunning: Boolean = false,
        routeBProcessing: Boolean = false
    ) = RouteSelectorState(
        selection = RouteSelection.AUTO,
        lifecycle = RouteLifecycle.ACTIVE,
        captureRunning = captureRunning,
        routeBProcessing = routeBProcessing
    )

    // ── Persistencia: parseo fail-closed ─────────────────────────────────

    @Test fun `parse null es AUTO`() {
        assertEquals(RouteSelection.AUTO, RouteSelection.parse(null))
    }

    @Test fun `parse ROUTE_A y ROUTE_B`() {
        assertEquals(RouteSelection.ROUTE_A, RouteSelection.parse("ROUTE_A"))
        assertEquals(RouteSelection.ROUTE_B, RouteSelection.parse("ROUTE_B"))
    }

    @Test fun `parse desconocido es AUTO fail-closed`() {
        assertEquals(RouteSelection.AUTO, RouteSelection.parse("basura"))
        assertEquals(RouteSelection.AUTO, RouteSelection.parse(""))
        assertEquals(RouteSelection.AUTO, RouteSelection.parse("route_a"))
    }

    @Test fun `serialize round-trip`() {
        for (sel in RouteSelection.entries) {
            assertEquals(sel, RouteSelection.parse(RouteSelection.serialize(sel)))
        }
    }

    // ── Transiciones ─────────────────────────────────────────────────────

    @Test fun `A a B detiene captura y arma attach sin solape`() = runBlocking {
        val gates = FakeGates(captureRunning = true, attachedOmega = 0)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_B, activeAuto(captureRunning = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertEquals(RouteSelection.ROUTE_B, result.selection)
        assertFalse(result.captureRunning)
        assertTrue(gates.attachEnabled)
        assertTrue(gates.calls.contains("stopCapture"))
        assertTrue(gates.calls.contains("setAttachEnabled(true)"))
        assertFalse(gates.calls.contains("detachRouteBNow"))
        // Exclusividad: captura parada antes de armar la B.
        assertFalse(result.captureRunning && gates.attachedOmega > 0)
    }

    @Test fun `B a A libera omega primero y luego arranca captura`() = runBlocking {
        val gates = FakeGates(captureRunning = false, routeBProcessing = true, attachedOmega = 3)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(routeBProcessing = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertEquals(RouteSelection.ROUTE_A, result.selection)
        assertTrue(result.captureRunning)
        assertFalse(result.routeBProcessing)
        assertEquals(0, gates.attachedOmega)
        assertEquals(3, gates.lastDetachReport?.detachedSessions)
        assertEquals(true, gates.lastDetachReport?.verifiedLocalClean)
        // Orden: puerta OFF antes del detach (el watchdog no re-acopla).
        val gateOff = gates.calls.indexOf("setAttachEnabled(false)")
        val detach = gates.calls.indexOf("detachRouteBNow")
        assertTrue(gateOff >= 0 && detach > gateOff)
        assertTrue(gates.calls.contains("requestCaptureStart"))
        // Exclusividad: cero instancias omega con captura corriendo.
        assertFalse(result.captureRunning && gates.attachedOmega > 0)
    }

    @Test fun `B a A con captura ya corriendo no pide consentimiento de nuevo`() = runBlocking {
        val gates = FakeGates(captureRunning = true, routeBProcessing = true, attachedOmega = 1)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(captureRunning = true, routeBProcessing = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(result.captureRunning)
        assertFalse(gates.calls.contains("requestCaptureStart"))
    }

    @Test fun `AUTO no toca ninguna puerta`() = runBlocking {
        // Venir de Ruta B ACTIVE: pasar a AUTO solo reabre la puerta de
        // attach; no desmonta nada (ni captura ni omega).
        val gates = FakeGates(captureRunning = false, routeBProcessing = true, attachedOmega = 2)
        val fromB = RouteSelectorState(
            selection = RouteSelection.ROUTE_B,
            lifecycle = RouteLifecycle.ACTIVE,
            captureRunning = false,
            routeBProcessing = true
        )
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.AUTO, fromB, gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertFalse(result.captureRunning)
        assertTrue(result.routeBProcessing)
        assertEquals(2, gates.attachedOmega)
        assertFalse(gates.calls.contains("stopCapture"))
        assertFalse(gates.calls.contains("detachRouteBNow"))
        assertFalse(gates.calls.contains("requestCaptureStart"))
        assertTrue(gates.calls.contains("setAttachEnabled(true)"))
    }

    @Test fun `B armada sin musica es ACTIVE esperando sesion`() = runBlocking {
        val gates = FakeGates(captureRunning = false, attachedOmega = 0)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_B, activeAuto(), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(gates.attachEnabled)
        assertTrue(result.detail.contains("esperando sesión"))
    }

    @Test fun `B con beacon procesando es ACTIVE procesando`() = runBlocking {
        val gates = FakeGates(routeBProcessing = true, attachedOmega = 1)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_B, activeAuto(), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(result.routeBProcessing)
        assertTrue(result.detail.contains("procesando"))
    }

    // ── Fallos ───────────────────────────────────────────────────────────

    @Test fun `detach incompleto es ERROR y no arranca captura`() = runBlocking {
        val gates = FakeGates(routeBProcessing = true, attachedOmega = 2, detachClean = false)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(routeBProcessing = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ERROR, result.lifecycle)
        assertEquals("detach_incomplete", result.lastError)
        assertFalse(gates.attachEnabled)
        assertFalse(gates.calls.contains("requestCaptureStart"))
        assertFalse(result.captureRunning)
    }

    @Test fun `beacon rancio tras detach es ERROR`() = runBlocking {
        val gates = FakeGates(
            routeBProcessing = true, attachedOmega = 1,
            beaconStaysProcessingAfterDetach = true
        )
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(routeBProcessing = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ERROR, result.lifecycle)
        assertEquals("beacon_stale_after_detach", result.lastError)
        assertFalse(gates.calls.contains("requestCaptureStart"))
    }

    @Test fun `beacon que se aquieta con retardo si activa Ruta A`() = runBlocking {
        val gates = FakeGates(
            routeBProcessing = true, attachedOmega = 1,
            beaconQuietAfterObserves = 3
        )
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(routeBProcessing = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(result.captureRunning)
    }

    @Test fun `parada de captura que no se confirma es ERROR y no arma B`() = runBlocking {
        val gates = FakeGates(captureRunning = true, captureStopsOnRequest = false)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_B, activeAuto(captureRunning = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ERROR, result.lifecycle)
        assertEquals("capture_stop_timeout", result.lastError)
        // Fail-closed: la puerta se queda cerrada, sin solape A+B.
        assertFalse(gates.attachEnabled)
        assertTrue(gates.captureRunning)
    }

    @Test fun `consentimiento denegado es ERROR capture_not_started`() = runBlocking {
        val gates = FakeGates(attachedOmega = 0, captureStartsOnRequest = false)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(), gates, noSleep
        )
        assertEquals(RouteLifecycle.ERROR, result.lifecycle)
        assertEquals("capture_not_started", result.lastError)
        assertTrue(result.detail.contains("MediaProjection"))
        assertFalse(gates.attachEnabled)
    }

    // ── Reentrada / doble llamada ────────────────────────────────────────

    @Test fun `reaplicar la seleccion ACTIVE es no-op sin tocar puertas`() = runBlocking {
        val gates = FakeGates(captureRunning = true, attachedOmega = 0)
        val current = activeAuto(captureRunning = true).copy(selection = RouteSelection.ROUTE_A)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, current, gates, noSleep
        )
        assertEquals(current, result)
        assertTrue(gates.calls.isEmpty())
    }

    @Test fun `doble llamada secuencial gana la segunda`() = runBlocking {
        val gates = FakeGates(captureRunning = true, attachedOmega = 2, routeBProcessing = true)
        val afterB = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_B, activeAuto(captureRunning = true, routeBProcessing = true), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, afterB.lifecycle)
        assertFalse(afterB.captureRunning)
        val afterA = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, afterB, gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, afterA.lifecycle)
        assertEquals(RouteSelection.ROUTE_A, afterA.selection)
        assertTrue(afterA.captureRunning)
        assertEquals(0, gates.attachedOmega)
        assertFalse(afterA.captureRunning && gates.attachedOmega > 0)
    }

    @Test fun `reintento tras ERROR relee las puertas y se recupera`() = runBlocking {
        val gates = FakeGates(attachedOmega = 1, captureStartsOnRequest = false)
        val failed = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(), gates, noSleep
        )
        assertEquals(RouteLifecycle.ERROR, failed.lifecycle)
        gates.captureStartsOnRequest = true
        val retried = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, failed, gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, retried.lifecycle)
        assertNull(retried.lastError)
        assertTrue(retried.captureRunning)
    }

    // ── Daemon rancio / proceso recreado / cambio de sesión ─────────────

    @Test fun `daemon rancio no bloquea armar Ruta B`() = runBlocking {
        // routeBPresent=null: queryEffects no pudo enumerar (daemon/ROM
        // sin respuesta). El selector no consulta al daemon para armar
        // la B: el attach lo hace el watchdog al aparecer la sesión.
        val gates = FakeGates(routeBPresent = null)
        val result = RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_B, activeAuto(), gates, noSleep
        )
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(gates.attachEnabled)
    }

    @Test fun `restore Ruta A arma la puerta sin tocar la captura`() {
        val gates = FakeGates(captureRunning = false, attachedOmega = 0)
        val result = RouteSelectorEngine.restoreState(RouteSelection.ROUTE_A, gates)
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertEquals(RouteSelection.ROUTE_A, result.selection)
        assertFalse(gates.attachEnabled)
        assertFalse(gates.calls.contains("stopCapture"))
        assertFalse(gates.calls.contains("requestCaptureStart"))
        assertFalse(gates.calls.contains("detachRouteBNow"))
    }

    @Test fun `restore Ruta B abre la puerta sin tocar la captura`() {
        val gates = FakeGates(captureRunning = false, attachedOmega = 0)
        val result = RouteSelectorEngine.restoreState(RouteSelection.ROUTE_B, gates)
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(gates.attachEnabled)
        assertFalse(gates.calls.contains("stopCapture"))
        assertFalse(gates.calls.contains("requestCaptureStart"))
        assertFalse(gates.calls.contains("detachRouteBNow"))
    }

    @Test fun `restore AUTO abre la puerta y observa`() {
        val gates = FakeGates(captureRunning = true, routeBProcessing = true)
        val result = RouteSelectorEngine.restoreState(RouteSelection.AUTO, gates)
        assertEquals(RouteLifecycle.ACTIVE, result.lifecycle)
        assertTrue(gates.attachEnabled)
        assertTrue(result.captureRunning)
        assertTrue(result.routeBProcessing)
    }

    @Test fun `cambio de sesion solo se permite con la puerta abierta`() = runBlocking {
        val gates = FakeGates(attachedOmega = 1, routeBProcessing = true)
        // Con Ruta A, la puerta está cerrada: una sesión nueva no puede
        // acoplarse (el choke point es isRouteBAttachEnabled).
        RouteSelectorEngine.applySelection(
            RouteSelection.ROUTE_A, activeAuto(routeBProcessing = true), gates, noSleep
        )
        assertFalse(gates.isRouteBAttachEnabled())
        // Con AUTO, la puerta vuelve a abrirse.
        RouteSelectorEngine.applySelection(
            RouteSelection.AUTO,
            RouteSelectorState(
                selection = RouteSelection.ROUTE_A,
                lifecycle = RouteLifecycle.ACTIVE,
                captureRunning = true
            ),
            gates, noSleep
        )
        assertTrue(gates.isRouteBAttachEnabled())
    }

    @Test fun `estado inicial es OFF con AUTO`() {
        val initial = RouteSelectorState()
        assertEquals(RouteSelection.AUTO, initial.selection)
        assertEquals(RouteLifecycle.OFF, initial.lifecycle)
        assertFalse(initial.captureRunning)
        assertFalse(initial.routeBProcessing)
        assertNull(initial.lastError)
    }
}
