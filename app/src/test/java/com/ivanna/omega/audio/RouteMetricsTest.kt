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
        routeBLivenessConfirmed: Boolean = false,
        routeAFocused: Boolean = false,
        routeBFocused: Boolean = false,
        mirrorRms: Float? = null,
        mirrorPeak: Float? = null,
        mirrorAgeMs: Long? = null,
        mirrorSessionId: Int? = null
    ) = RouteMetricsInput(
        engineRunning = engineRunning,
        capturing = capturing,
        routeBProcessing = routeBProcessing,
        routeBEnabledIdle = routeBEnabledIdle,
        unifiedActiveRoute = unifiedActiveRoute,
        rms = rms,
        peak = peak,
        nowMs = nowMs,
        routeBLivenessConfirmed = routeBLivenessConfirmed,
        routeAFocused = routeAFocused,
        routeBFocused = routeBFocused,
        mirrorRms = mirrorRms,
        mirrorPeak = mirrorPeak,
        mirrorAgeMs = mirrorAgeMs,
        mirrorSessionId = mirrorSessionId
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

    // ── v2.5.531 — BOTH por foco, espejo, captura = Ruta A (V-4), beacon ──

    @Test fun bothByFocusShowsFocusedRouteAndKeepsOtherTuple() {
        // T1: la captura publica última (unified==1) → BOTH mostrando A.
        var s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 1,
                rms = 0.04f, peak = 0.08f, nowMs = 1_000L)
        )
        assertEquals(ActiveRoute.BOTH, s.activeRoute)
        assertEquals(LevelsSource.ROUTE_A, s.levelsSource)
        assertEquals(0.04f, s.rms!!, 0f)
        // T2: el puente de Ruta B publica último → BOTH mostrando B, pero
        // la tupla de A se conserva (el cambio de publicador no la borra).
        s = RouteMetricsResolver.resolve(
            s,
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f, nowMs = 1_500L)
        )
        assertEquals(ActiveRoute.BOTH, s.activeRoute)
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertEquals(0.03f, s.rms!!, 0f)
        assertEquals(0.04f, s.lastRouteARms!!, 0f)
        // T3: foco en A → se muestra la tupla de A (1 s de edad, FRESH)
        // aunque el unified siga publicando B. El foco no re-empuja nada
        // ni reinicia el modelo de la otra ruta: la tupla de B sigue ahí.
        s = RouteMetricsResolver.resolve(
            s,
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f, nowMs = 2_000L, routeAFocused = true)
        )
        assertEquals(ActiveRoute.BOTH, s.activeRoute)
        assertEquals(LevelsSource.ROUTE_A, s.levelsSource)
        assertEquals(0.04f, s.rms!!, 0f)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(1_000L, s.levelsAgeMs)
        assertEquals(0.03f, s.lastRouteBRms!!, 0f)
        // T4: foco en B → vuelve a mostrarse B.
        s = RouteMetricsResolver.resolve(
            s,
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f, nowMs = 2_500L, routeBFocused = true)
        )
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertEquals(0.03f, s.rms!!, 0f)
        // T5: sin foco → manda el último publicador (B).
        s = RouteMetricsResolver.resolve(
            s,
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f, nowMs = 3_000L)
        )
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
    }

    @Test fun bothFocusOnRouteWithoutTupleFallsBackToOtherRoute() {
        // Foco en A pero A aún no tiene tupla: no se muestra «sin datos»
        // teniendo B viva — cae a B (el foco solo elige entre tuplas).
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(capturing = true, routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f, nowMs = 1_000L, routeAFocused = true)
        )
        assertEquals(ActiveRoute.BOTH, s.activeRoute)
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertEquals(0.03f, s.rms!!, 0f)
    }

    @Test fun mirrorFallbackShowsRouteBWhenUnifiedIsSilent() {
        // Beacon válido + unified 0 (el puente nativo no publica) + espejo
        // fresco (500 ms): Ruta B con niveles del espejo, marcados.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 0,
                mirrorRms = 0.05f, mirrorPeak = 0.12f, mirrorAgeMs = 500L,
                mirrorSessionId = 545, nowMs = 1_000L)
        )
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        assertTrue(s.routeBConfirmed)
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertTrue(s.levelsViaMirror)
        assertEquals(0.05f, s.rms!!, 0f)
        assertEquals(0.12f, s.peak!!, 0f)
        // La edad es la de la muestra del espejo (500 ms), no la lectura.
        assertEquals(500L, s.levelsAgeMs)
    }

    @Test fun staleMirrorMeansNoLevelsNeverZero() {
        // Espejo de 2500 ms (>2000): no vale; sin unified, sin datos.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 0,
                mirrorRms = 0.05f, mirrorPeak = 0.12f, mirrorAgeMs = 2_500L,
                nowMs = 1_000L)
        )
        assertEquals(ActiveRoute.ROUTE_B, s.activeRoute)
        assertEquals(LevelsSource.NONE, s.levelsSource)
        assertEquals(MetricFreshness.UNAVAILABLE, s.levelsFreshness)
        assertFalse(s.levelsViaMirror)
        assertNull(s.rms)
    }

    @Test fun mirrorDoesNotOverrideFreshUnified() {
        // El puente nativo publica B fresco: manda él, no el espejo.
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(routeBProcessing = true, unifiedActiveRoute = 2,
                rms = 0.03f, peak = 0.07f,
                mirrorRms = 0.05f, mirrorPeak = 0.12f, mirrorAgeMs = 100L,
                nowMs = 1_000L)
        )
        assertEquals(LevelsSource.ROUTE_B, s.levelsSource)
        assertFalse(s.levelsViaMirror)
        assertEquals(0.03f, s.rms!!, 0f)
    }

    @Test fun mirrorLevelsFreshnessBoundaries() {
        assertTrue(RouteBMirrorLevels(0.05f, 0.12f, 0L).isFresh)
        assertTrue(RouteBMirrorLevels(0.05f, 0.12f, 2_000L).isFresh)
        assertFalse(RouteBMirrorLevels(0.05f, 0.12f, 2_001L).isFresh)
        assertFalse(RouteBMirrorLevels(0.05f, 0.12f, -1L).isFresh)
        assertEquals(2_000L, RouteMetricsResolver.MIRROR_MAX_AGE_MS)
    }

    @Test fun captureIsRouteAWhenUnifiedSaysOne() {
        // V-4 (lado Kotlin): la captura ES Ruta A. El JNI mapea la
        // fuente 3 (captura) a 1 en effectiveActiveRoute, así que el
        // unified que ve Kotlin es 1: captura + unified==1 → ROUTE_A
        // con niveles de la captura, sin beacon y sin motor encendido.
        // (El arreglo del JNI no se puede probar en unit test JVM; se
        // verificó leyendo effectiveActiveRoute en ivanna_omega_jni.cpp.)
        val s = RouteMetricsResolver.resolve(
            RouteMetricsResolver.initial(),
            input(capturing = true, unifiedActiveRoute = 1, rms = 0.1f, peak = 0.4f)
        )
        assertTrue(s.dspActive)
        assertEquals(ActiveRoute.ROUTE_A, s.activeRoute)
        assertFalse(s.routeBConfirmed)
        assertEquals(LevelsSource.ROUTE_A, s.levelsSource)
        assertEquals(MetricFreshness.FRESH, s.levelsFreshness)
        assertEquals(0.1f, s.rms!!, 0f)
    }

    @Test fun beaconHoldKeepsLastValidAndAgeGrows() {
        // Primera medición válida: renueva.
        var hold = BeaconHold.update(
            BeaconHoldState(), valid = true, rateHz = 48_000f, driftPpm = 12.5f, nowMs = 1_000L
        )
        assertEquals(48_000f, hold.rateHz!!, 0f)
        assertEquals(12.5f, hold.driftPpm!!, 0f)
        assertEquals(1_000L, hold.validAtMs)
        assertEquals(4_000L, hold.ageMs(5_000L))
        // Lock perdido: el valor se conserva y la edad crece.
        hold = BeaconHold.update(
            hold, valid = false, rateHz = 0f, driftPpm = 0f, nowMs = 9_000L
        )
        assertEquals(48_000f, hold.rateHz!!, 0f)
        assertEquals(12.5f, hold.driftPpm!!, 0f)
        assertEquals(1_000L, hold.validAtMs)
        assertEquals(8_000L, hold.ageMs(9_000L))
        // Deriva imposible (>±2000 ppm, artefacto de ventana corta):
        // NO renueva, aunque venga marcada como válida.
        hold = BeaconHold.update(
            hold, valid = true, rateHz = 48_000f, driftPpm = 2_500f, nowMs = 10_000L
        )
        assertEquals(12.5f, hold.driftPpm!!, 0f)
        assertEquals(1_000L, hold.validAtMs)
        // Tasa fuera de rango (8 kHz–768 kHz): tampoco renueva.
        hold = BeaconHold.update(
            hold, valid = true, rateHz = 100f, driftPpm = 10f, nowMs = 11_000L
        )
        assertEquals(48_000f, hold.rateHz!!, 0f)
        assertEquals(1_000L, hold.validAtMs)
        // Valor no finito: tampoco renueva.
        hold = BeaconHold.update(
            hold, valid = true, rateHz = Float.NaN, driftPpm = 10f, nowMs = 12_000L
        )
        assertEquals(1_000L, hold.validAtMs)
        // Una medición válida nueva sí renueva (el lock volvió).
        hold = BeaconHold.update(
            hold, valid = true, rateHz = 47_999f, driftPpm = -3.0f, nowMs = 13_000L
        )
        assertEquals(47_999f, hold.rateHz!!, 0f)
        assertEquals(13_000L, hold.validAtMs)
        assertEquals(0L, hold.ageMs(13_000L))
    }

    @Test fun beaconHoldEmptyHasNoAge() {
        val hold = BeaconHoldState()
        assertNull(hold.rateHz)
        assertNull(hold.ageMs(5_000L))
    }
}
