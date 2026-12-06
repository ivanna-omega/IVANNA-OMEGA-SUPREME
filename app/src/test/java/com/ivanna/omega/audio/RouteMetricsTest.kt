package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F4a — Métricas de la ruta activa (v2.5.512, Lote 5).
 *
 * Cubre la lógica PURA de [RouteMetricsResolver] en host, sin Android ni
 * JNI ni socket. `refreshFromNative()` solo lee las fuentes y delega
 * aquí, así que estos tests demuestran el comportamiento del panel.
 *
 * Comando CI (Rol 4): `./gradlew :app:testDebugUnitTest --tests "*RouteMetrics*"`
 * (el comando del consejo, `--tests "*OmegaMetrics*"`, no casa con
 * ninguna clase de test: la lógica vive en RouteMetricsResolver).
 *
 * Gradle local está BLOQUEADO estructuralmente en esta VM (conexión
 * cliente→daemon localhost; ver PLAN-DEFINITIVO §1): estos tests NO se
 * corrieron en local con Gradle. Verificación local sustitutiva:
 * compilación + ejecución con el compilador Kotlin 2.4.21 standalone
 * (el mismo de la CI) + JUnit 4.13.2 de la caché de Gradle (ver ficha
 * F4a). Verificación oficial: CI.
 */
class RouteMetricsTest {

    private fun input(
        engineRunning: Boolean = false,
        capturing: Boolean = false,
        routeBProcessing: Boolean = false,
        routeBEnabledIdle: Boolean = false,
        unifiedActiveRoute: Int? = null,
        rms: Float? = null,
        peak: Float? = null,
        nowMs: Long = 1_000L,
        routeBLivenessConfirmed: Boolean = false
    ) = RouteMetricsInput(
        engineRunning = engineRunning,
        capturing = capturing,
        routeBProcessing = routeBProcessing,
        routeBEnabledIdle = routeBEnabledIdle,
        unifiedActiveRoute = unifiedActiveRoute,
        rms = rms,
        peak = peak,
        nowMs = nowMs,
        routeBLivenessConfirmed = routeBLivenessConfirmed
    )

    @Test fun noSignalsMeansDspInactiveAndLevelsUnavailable() {
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(), input()
        )
        assertFalse(s.dspActive)
        assertEquals(ActiveRoute.NONE, s.activeRoute)
        assertFalse(s.routeBConfirmed)
        assertEquals(LevelsSource.NONE, s.levelsSource)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
        assertNull(s.levelsAgeMs)
        // NUNCA se finge un 0: sin fuente no hay niveles.
        assertNull(s.rms)
        assertNull(s.peak)
    }

    @Test fun beaconValidWithoutCaptureMeansRouteBActive() {
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.0234f, peak = 0.0657f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        assertTrue(s.routeBConfirmed)
        assertTrue(s.routeBProcessing)
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(0.0234f, s.rms!!, 0f)
        assertEquals(0.0657f, s.peak!!, 0f)
    }

    @Test fun beaconIdleWithoutCaptureMeansRouteBWaitingWithRealSilence() {
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBEnabledIdle = true, unifiedActiveRoute = 2, rms = 0f, peak = 0f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        assertTrue(s.routeBConfirmed)
        assertFalse(s.routeBProcessing)
        // (0, 0) con la ruta viva es silencio real, no dato ausente:
        // FRESH con valor 0.0, no UNAVAILABLE.
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(0f, s.rms!!, 0f)
    }

    @Test fun captureActiveMeansRouteAWithCaptureLevels() {
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(capturing = true, unifiedActiveRoute = 1, rms = 0.1f, peak = 0.4f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_A, s.activeRoute)
        assertFalse(s.routeBConfirmed)
        assertEquals(LevelsSource.ROUTE_A, s.levelsSource)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
    }

    @Test fun engineRunningAloneMeansNoRoute() {
        // v2.5.530 (regla de huérfanas): el motor encendido SOLO ya NO
        // es evidencia de Ruta A. Antes este test consagraba lo
        // contrario (engineRunning=true → ROUTE_A): con la app abierta
        // + YouTube Music en Ruta B, el motor está encendido y eso
        // fabricaba un "A + B (solapadas)" fantasma. Sin captura, sin
        // beacon y sin unified fresco → NONE, DSP inactivo, sin niveles.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(engineRunning = true, unifiedActiveRoute = null, rms = 0.05f, peak = 0.2f)
        )
        assertFalse(s.dspActive)
        assertEquals(ActiveRoute.NONE, s.activeRoute)
        assertFalse(s.routeBConfirmed)
        assertEquals(LevelsSource.NONE, s.levelsSource)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
        assertNull(s.rms)
        assertNull(s.peak)
    }

    @Test fun engineRunningWithStaleUnifiedZeroMeansNoRoute() {
        // Motor encendido + unified==0 (NONE) + niveles en la entrada:
        // sin beacon ni captura ni unified fresco → NONE, NO ROUTE_A,
        // y los niveles NO se atribuyen a nadie (no se finge un 0).
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(engineRunning = true, unifiedActiveRoute = 0, rms = 0.05f, peak = 0.2f)
        )
        assertFalse(s.dspActive)
        assertEquals(ActiveRoute.NONE, s.activeRoute)
        assertEquals(LevelsSource.NONE, s.levelsSource)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
        assertNull(s.rms)
    }

    @Test fun freshUnifiedRouteAWithoutCaptureMeansRouteA() {
        // unified==1 ES evidencia de Ruta A aunque no haya captura: es
        // fresco por construcción (effectiveActiveRoute solo devuelve 1
        // si nativeProcess corrió hace ≤2 s). El motor encendido solo
        // acompaña, no decide.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(engineRunning = true, unifiedActiveRoute = 1, rms = 0.05f, peak = 0.2f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_A, s.activeRoute)
        assertEquals(LevelsSource.ROUTE_A, s.levelsSource)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
    }

    @Test fun orphanEngineRunningWithLiveRouteBIsRouteBNotBoth() {
        // v2.5.530 — el caso vivo del 2026-12-06: app abierta (motor
        // encendido) + YouTube Music sonando por Ruta B (beacon
        // PROCESSING, unified==2, niveles vivos). La instancia huérfana
        // no es Ruta A: el resultado es ROUTE_B, NUNCA BOTH.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(engineRunning = true, capturing = false, routeBProcessing = true,
                unifiedActiveRoute = 2, rms = 0.0234f, peak = 0.0657f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        assertTrue(s.routeBConfirmed)
        assertTrue(s.routeBProcessing)
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(0.0234f, s.rms!!, 0f)
        assertEquals(0.0657f, s.peak!!, 0f)
    }

    @Test fun beaconPlusCaptureIsBothWithLastPublisherAsLevelsSource() {
        val prev = RouteMetricsResolver.initial()
        // El puente de Ruta B publicó último: los niveles son del efecto.
        val b = RouteMetricsResolver.resolve(
            prev,
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f)
        )
        assertEquals(ActiveRoute.BOTH, b.activeRoute)
        assertTrue(b.dspActive)
        assertEquals(LevelsSource.ROUTE_B, b.levelsSource)
        // La captura publicó última: los niveles son de Ruta A.
        val a = RouteMetricsResolver.resolve(
            b,
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 1,
                rms = 0.04f, peak = 0.08f, nowMs = 1_500L)
        )
        assertEquals(ActiveRoute.BOTH, a.activeRoute)
        assertEquals(LevelsSource.ROUTE_A, a.levelsSource)
    }

    @Test fun routeBActiveButUnifiedZeroMeansLevelsUnavailableNotZero() {
        // Beacon válido pero el unified aún no atribuye ruta (el puente
        // no publicó): DSP activo por B, niveles SIN DATOS (no se finge 0).
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 0, rms = 0f, peak = 0f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        assertEquals(LevelsSource.NONE, s.levelsSource)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
        assertNull(s.rms)
    }

    @Test fun staleNativeRouteAttributionIsNotTrustedWithoutBeacon() {
        // g_activeRoute nunca se resetea a 0 en el nativo: un unified==2
        // rancio de una sesión anterior, sin beacon, NO atribuye niveles
        // a Ruta B ni activa el DSP.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(unifiedActiveRoute = 2, rms = 0.09f, peak = 0.3f)
        )
        assertFalse(s.dspActive)
        assertEquals(ActiveRoute.NONE, s.activeRoute)
        assertEquals(LevelsSource.NONE, s.levelsSource)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
        assertNull(s.rms)
    }

    @Test fun frozenTupleWhileProcessingBecomesStaleWithAgeNeverZero() {
        var s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.0234f, peak = 0.0657f, nowMs = 1_000L)
        )
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        // Misma tupla 4 s después: aún fresca (umbral 5 s).
        s = RouteMetricsResolver.resolve(
            s,
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.0234f, peak = 0.0657f, nowMs = 5_000L)
        )
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        // Misma tupla 6 s después de la última confirmación: STALE, con
        // edad, y los últimos valores se CONSERVAN (no se ponen a 0).
        s = RouteMetricsResolver.resolve(
            s,
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.0234f, peak = 0.0657f, nowMs = 7_000L)
        )
        assertEquals(MetricFreshness.STALE, s.levelsFreshness)
        assertEquals(6_000L, s.levelsAgeMs)
        assertEquals(0.0234f, s.rms!!, 0f)
        assertEquals(0.0657f, s.peak!!, 0f)
        // Y un cambio revalida: vuelve a FRESH.
        s = RouteMetricsResolver.resolve(
            s,
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.0250f, peak = 0.0700f, nowMs = 7_500L)
        )
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(0L, s.levelsAgeMs)
    }

    @Test fun daemonFramesAdvancingRescuesFrozenTupleFromStale() {
        var s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.05f, peak = 0.2f, nowMs = 1_000L)
        )
        // Tupla congelada 60 s, pero la evidencia del daemon vio frames
        // avanzar: el efecto sigue procesando (tono estacionario) → FRESH.
        s = RouteMetricsResolver.resolve(
            s,
            input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.05f, peak = 0.2f,
                nowMs = 61_000L, routeBLivenessConfirmed = true)
        )
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(0L, s.levelsAgeMs)
    }

    @Test fun routeTransitions() {
        var s = RouteMetricsResolver.initial()
        assertEquals(ActiveRoute.UNKNOWN, s.activeRoute)
        s = RouteMetricsResolver.resolve(
            s, input(routeBProcessing = true, unifiedActiveRoute = 2, rms = 0.02f, peak = 0.06f, nowMs = 1_000L))
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        s = RouteMetricsResolver.resolve(
            s, input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.02f, peak = 0.06f, nowMs = 2_000L))
        assertEquals(ActiveRoute.BOTH, s.activeRoute)
        s = RouteMetricsResolver.resolve(
            s, input(capturing = true, unifiedActiveRoute = 1, rms = 0.03f, peak = 0.07f, nowMs = 3_000L))
        assertEquals(ActiveRoute.ROUTE_A, s.activeRoute)
        assertFalse(s.routeBConfirmed)
        s = RouteMetricsResolver.resolve(s, input(nowMs = 4_000L))
        assertEquals(ActiveRoute.NONE, s.activeRoute)
        assertFalse(s.dspActive)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
    }

    @Test fun daemonEvidenceFreshness() {
        // Nunca obtenida: UNAVAILABLE (sin edad fingida).
        assertEquals(
            MetricFreshness.UNAVAILABLE,
            RouteMetricsResolver.classifyEvidenceFreshness(10_000L, null)
        )
        assertNull(RouteMetricsResolver.evidenceAgeMs(10_000L, null))
        // 1 s de edad: FRESH.
        assertEquals(
            MetricFreshness.FRESH,
            RouteMetricsResolver.classifyEvidenceFreshness(10_000L, 9_000L)
        )
        assertEquals(1_000L, RouteMetricsResolver.evidenceAgeMs(10_000L, 9_000L))
        // 30 s de edad: STALE con su edad.
        assertEquals(
            MetricFreshness.STALE,
            RouteMetricsResolver.classifyEvidenceFreshness(40_000L, 10_000L)
        )
        assertEquals(30_000L, RouteMetricsResolver.evidenceAgeMs(40_000L, 10_000L))
    }

    @Test fun staleThresholdIsFiveSeconds() {
        assertEquals(5_000L, RouteMetricsResolver.STALE_AFTER_MS)
        assertEquals(2_000L, RouteMetricsResolver.EVIDENCE_MIN_INTERVAL_MS)
    }
}
