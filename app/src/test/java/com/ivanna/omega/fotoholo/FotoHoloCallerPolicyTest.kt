package com.ivanna.omega.fotoholo

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Espejo de test_fotoholo_session_policy.cpp: los mismos vectores en
 * ambos lados. Si un lado cambia, el otro debe cambiar.
 */
class FotoHoloCallerPolicyTest {

    @Test fun `techo RSSI es 0,55 sin CSI`() {
        assertEquals(0.55, FotoHoloCallerPolicy.RSSI_CONFIDENCE_CEILING, 0.0)
        assertEquals(0.0, FotoHoloCallerPolicy.confidenceForMatchedAps(0), 1e-9)
        assertEquals(0.15, FotoHoloCallerPolicy.confidenceForMatchedAps(1), 1e-9)
        assertEquals(0.15, FotoHoloCallerPolicy.confidenceForMatchedAps(3), 1e-9)
        assertEquals(0.35, FotoHoloCallerPolicy.confidenceForMatchedAps(4), 1e-9)
        assertEquals(0.45, FotoHoloCallerPolicy.confidenceForMatchedAps(6), 1e-9)
        assertEquals(0.55, FotoHoloCallerPolicy.confidenceForMatchedAps(8), 1e-9)
        assertEquals(0.55, FotoHoloCallerPolicy.confidenceForMatchedAps(20), 1e-9)
        assertEquals(0.0, FotoHoloCallerPolicy.confidenceForMatchedAps(-2), 1e-9)
    }

    @Test fun `intervalo de escaneo 45 s y frescura del cacheado`() {
        assertEquals(45_000L, FotoHoloCallerPolicy.SCAN_INTERVAL_MS)
        assertTrue(FotoHoloCallerPolicy.cachedScanUsable(0))
        assertTrue(FotoHoloCallerPolicy.cachedScanUsable(120))
        assertFalse(FotoHoloCallerPolicy.cachedScanUsable(121))
        assertFalse(FotoHoloCallerPolicy.cachedScanUsable(-1))
        assertTrue(FotoHoloCallerPolicy.cachedScanFresh(60))
        assertFalse(FotoHoloCallerPolicy.cachedScanFresh(61))
    }

    @Test fun `re-medicion exige confianza y movimiento 0,25`() {
        assertTrue(FotoHoloCallerPolicy.sceneRequestsRemeasurement(0.55, 0.5, 10 * 60 * 1000L))
        assertFalse(FotoHoloCallerPolicy.sceneRequestsRemeasurement(0.24, 0.9, 10 * 60 * 1000L))
        assertFalse(FotoHoloCallerPolicy.sceneRequestsRemeasurement(0.9, 0.24, 10 * 60 * 1000L))
        // Sin calibración no bloquea: pide la medición inicial.
        assertTrue(FotoHoloCallerPolicy.sceneRequestsRemeasurement(0.55, 0.5, null))
        assertFalse(FotoHoloCallerPolicy.sceneRequestsRemeasurement(0.55, 0.5, 4 * 60 * 1000L))
        assertTrue(FotoHoloCallerPolicy.sceneRequestsRemeasurement(0.55, 0.5, 5 * 60 * 1000L))
    }

    private fun startDecision(
        optedIn: Boolean = true,
        fotoholoEnabled: Boolean = true,
        routeKind: FotoHoloRouteKind = FotoHoloRouteKind.SPEAKERS_20_PLUS,
        locationGranted: Boolean = true,
        locationEnabled: Boolean = true,
        serviceRunning: Boolean = false,
        nowMs: Long = 100_000L,
        lastStartAttemptMs: Long = 0L,
        userStoppedUntilMs: Long = 0L
    ) = FotoHoloCallerPolicy.shouldStartSession(
        optedIn, fotoholoEnabled, routeKind, locationGranted, locationEnabled,
        serviceRunning, nowMs, lastStartAttemptMs, userStoppedUntilMs
    )

    @Test fun `sala 2,0+ con todo en regla arranca el demonio`() {
        assertTrue(startDecision().start)
    }

    @Test fun `sin consentimiento Wi-Fi no arranca`() {
        assertFalse(startDecision(optedIn = false).start)
    }

    @Test fun `con FotoHolo apagado no arranca`() {
        assertFalse(startDecision(fotoholoEnabled = false).start)
    }

    @Test fun `fuera de sala 2,0+ no arranca (bluetooth, aux, desconocida)`() {
        assertFalse(startDecision(routeKind = FotoHoloRouteKind.OTHER).start)
    }

    @Test fun `sin permiso de ubicacion o sin ubicacion no arranca`() {
        assertFalse(startDecision(locationGranted = false).start)
        assertFalse(startDecision(locationEnabled = false).start)
    }

    @Test fun `si el demonio ya corre no se arranca otro`() {
        assertFalse(startDecision(serviceRunning = true).start)
    }

    @Test fun `detenido por el usuario no resucita antes de 30 min`() {
        assertFalse(startDecision(userStoppedUntilMs = 100_000L + 1L).start)
        assertTrue(startDecision(userStoppedUntilMs = 100_000L).start)
    }

    @Test fun `enfriamiento de 5 s entre intentos de arranque`() {
        assertFalse(startDecision(nowMs = 100_000L, lastStartAttemptMs = 96_000L).start)
        assertTrue(startDecision(nowMs = 100_000L, lastStartAttemptMs = 95_000L).start)
    }

    @Test fun `parada al salir de sala, revocar o apagar FotoHolo`() {
        assertTrue(
            FotoHoloCallerPolicy.shouldStopSession(true, true, FotoHoloRouteKind.OTHER)
        )
        assertTrue(
            FotoHoloCallerPolicy.shouldStopSession(false, true, FotoHoloRouteKind.SPEAKERS_20_PLUS)
        )
        assertTrue(
            FotoHoloCallerPolicy.shouldStopSession(true, false, FotoHoloRouteKind.SPEAKERS_20_PLUS)
        )
        assertFalse(
            FotoHoloCallerPolicy.shouldStopSession(true, true, FotoHoloRouteKind.SPEAKERS_20_PLUS)
        )
    }

    @Test fun `la puerta de ruta solo abre para USB y bocina`() {
        assertEquals(
            FotoHoloRouteKind.SPEAKERS_20_PLUS,
            FotoHoloCaller.routeKindFor(com.ivanna.omega.audio.OutputRoute.USB)
        )
        assertEquals(
            FotoHoloRouteKind.SPEAKERS_20_PLUS,
            FotoHoloCaller.routeKindFor(com.ivanna.omega.audio.OutputRoute.SPEAKER)
        )
        assertEquals(
            FotoHoloRouteKind.OTHER,
            FotoHoloCaller.routeKindFor(com.ivanna.omega.audio.OutputRoute.BLUETOOTH)
        )
        assertEquals(
            FotoHoloRouteKind.OTHER,
            FotoHoloCaller.routeKindFor(com.ivanna.omega.audio.OutputRoute.WIRED_AUX)
        )
        assertEquals(
            FotoHoloRouteKind.OTHER,
            FotoHoloCaller.routeKindFor(com.ivanna.omega.audio.OutputRoute.UNKNOWN)
        )
    }
}
