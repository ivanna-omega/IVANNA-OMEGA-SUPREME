// RouteBReattachGuardTest.kt
// ============================================================================
// PRUEBAS UNITARIAS — Re-attach de Ruta B: sesión viva, sesión fresca y
// guardas anti-loop (F5, v2.5.512, Lote 7).
// © 2026 Luis Uriel Pimentel Pérez
//
// Cubre la lógica pura del Lote 7 (ver RouteBReattachGuard.kt):
//   - RouteBAttachGuard: 1 attach por sesión por ciclo, tope global 2
//     attaches por ciclo de 3 s, corte duro (circuit breaker) por 3
//     fallos consecutivos con apertura de 60 s (topes del consejo Rol 3
//     + tope de 3 intentos / cooldown 60 s existentes del doctor).
//   - isLiveDiscoveredSession: la sesión descubierta debe ser la ACTUAL
//     y ACTIVA (sessionId/epoch vigentes, no rancia, gen monótona).
//   - isFreshDiscoveredSession: rotación por pista (Qobuz 1697→1969) =
//     reintento inmediato, sin heredar el backoff del ID anterior.
//   - isSessionRotated: el doctor dispara en la rotación por pista, no
//     solo en el huérfano congelado.
// El anclaje al FGS (rearmWatchdog en onResume), el worker de
// WorkManager y la creación real del efecto solo se pueden verificar en
// CI (JVM/Robolectric, sin Gradle local por el bloqueo estructural
// cliente-daemon localhost de esta VM) y en el teléfono; aquí se prueba
// la decisión, no el hardware. Lo ya cubierto en otros archivos NO se
// duplica: backoff 30 s (RouteBRecoveryTest), fallo binder -3/-38
// (RouteBRecoveryTest), sesión en pausa no es huérfana
// (RouteBOrphanRecoveryTest.pausedSessionDoesNotRecreate), sesión
// rancia (RouteBSessionDiscoveryTest).
// ============================================================================

package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RouteBReattachGuardTest {

    // ── Guarda anti-loop: 1 attach por sesión por ciclo ─────────────────────
    @Test fun firstAttachPerSessionPerCycleIsAllowed() {
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        assertTrue(guard.tryReserveAttach(1697, 1_000L))
        assertEquals(1, guard.reservedThisCycle)
    }

    @Test fun secondAttachToSameSessionSameCycleIsDenied() {
        // Reentrada: el camino descubierto y el reintento no pueden
        // acoplar dos veces la misma sesión en el mismo pase de 3 s.
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        assertTrue(guard.tryReserveAttach(1697, 1_000L))
        assertFalse(guard.tryReserveAttach(1697, 1_100L))
        assertEquals(1, guard.reservedThisCycle)
    }

    @Test fun nextCycleAllowsAttachToSameSessionAgain() {
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        assertTrue(guard.tryReserveAttach(1697, 1_000L))
        assertFalse(guard.tryReserveAttach(1697, 1_100L))
        guard.beginCycle(4_000L)
        assertTrue(guard.tryReserveAttach(1697, 4_000L))
    }

    // ── Guarda anti-loop: tope global 2 attaches por ciclo ──────────────────
    @Test fun globalCapIsTwoAttachesPerCycle() {
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        assertTrue(guard.tryReserveAttach(1697, 1_000L))
        assertTrue(guard.tryReserveAttach(1969, 1_000L))
        assertEquals(2, guard.reservedThisCycle)
        // Tercera sesión distinta en el mismo ciclo: denegada (tope global).
        assertFalse(guard.tryReserveAttach(225, 1_000L))
    }

    @Test fun globalCapResetsWithNewCycle() {
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        guard.tryReserveAttach(1697, 1_000L)
        guard.tryReserveAttach(1969, 1_000L)
        assertFalse(guard.tryReserveAttach(225, 1_000L))
        guard.beginCycle(4_000L)
        assertTrue(guard.tryReserveAttach(225, 4_000L))
    }

    @Test fun unusableSessionIdNeverReserves() {
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        assertFalse(guard.tryReserveAttach(0, 1_000L))
        assertFalse(guard.tryReserveAttach(-1, 1_000L))
        assertEquals(0, guard.reservedThisCycle)
    }

    // ── Circuit breaker: corte duro por 3 fallos consecutivos ────────────────
    @Test fun oneOrTwoFailuresDoNotOpenCircuit() {
        val guard = RouteBAttachGuard()
        assertFalse(guard.noteAttachFailure(1697, 1_000L))
        assertEquals(1, guard.consecutiveFailures(1697))
        assertFalse(guard.isCircuitOpen(1697, 1_000L))
        assertFalse(guard.noteAttachFailure(1697, 2_000L))
        assertEquals(2, guard.consecutiveFailures(1697))
        assertFalse(guard.isCircuitOpen(1697, 2_000L))
        // Con 2 fallos el attach sigue permitido (el backoff de 30 s ya
        // lo espacia; el circuito solo CORTA al tercer fallo).
        guard.beginCycle(3_000L)
        assertTrue(guard.tryReserveAttach(1697, 3_000L))
    }

    @Test fun thirdConsecutiveFailureOpensCircuitFor60s() {
        val guard = RouteBAttachGuard()
        guard.noteAttachFailure(1697, 1_000L)
        guard.noteAttachFailure(1697, 2_000L)
        assertTrue(guard.noteAttachFailure(1697, 3_000L))
        assertTrue(guard.isCircuitOpen(1697, 3_000L))
        // Circuito abierto: ni siquiera se puede reservar (sin binder).
        guard.beginCycle(4_000L)
        assertFalse(guard.tryReserveAttach(1697, 4_000L))
        // A los 59 s sigue abierto; a los 60 s se cierra y el conteo
        // se resetea (el próximo fallo vuelve a contar desde 1).
        assertTrue(guard.isCircuitOpen(1697, 3_000L + 59_000L))
        assertFalse(guard.isCircuitOpen(1697, 3_000L + 60_000L))
        assertEquals(0, guard.consecutiveFailures(1697))
        guard.beginCycle(3_000L + 60_000L)
        assertTrue(guard.tryReserveAttach(1697, 3_000L + 60_000L))
    }

    @Test fun circuitIsPerSessionNotGlobal() {
        // El corte duro es por sesión/paquete: que Qobuz falle 3 veces
        // no bloquea el attach a la sesión de Tidal.
        val guard = RouteBAttachGuard()
        repeat(3) { guard.noteAttachFailure(1697, 1_000L) }
        assertTrue(guard.isCircuitOpen(1697, 1_000L))
        assertFalse(guard.isCircuitOpen(1969, 1_000L))
        guard.beginCycle(2_000L)
        assertTrue(guard.tryReserveAttach(1969, 2_000L))
    }

    @Test fun successClearsFailuresAndCircuit() {
        val guard = RouteBAttachGuard()
        guard.noteAttachFailure(1697, 1_000L)
        guard.noteAttachFailure(1697, 2_000L)
        guard.noteAttachSuccess(1697)
        assertEquals(0, guard.consecutiveFailures(1697))
        assertFalse(guard.isCircuitOpen(1697, 2_000L))
        // Dos fallos más tras un éxito no abren el circuito (van 2, no 3).
        guard.noteAttachFailure(1697, 3_000L)
        assertFalse(guard.noteAttachFailure(1697, 4_000L))
        assertFalse(guard.isCircuitOpen(1697, 4_000L))
    }

    @Test fun clearSessionForgetsFailuresForFreshSession() {
        // Rotación por pista: la sesión nueva no hereda el circuito de
        // la anterior (aunque reutilice el ID, el manager la limpia al
        // descubrirla: ver isFreshDiscoveredSession).
        val guard = RouteBAttachGuard()
        repeat(3) { guard.noteAttachFailure(1969, 1_000L) }
        assertTrue(guard.isCircuitOpen(1969, 1_000L))
        guard.clearSession(1969)
        assertFalse(guard.isCircuitOpen(1969, 1_000L))
        assertEquals(0, guard.consecutiveFailures(1969))
    }

    @Test fun resetClearsEverythingForTeardown() {
        val guard = RouteBAttachGuard()
        guard.beginCycle(1_000L)
        guard.tryReserveAttach(1697, 1_000L)
        repeat(3) { guard.noteAttachFailure(1969, 1_000L) }
        guard.reset()
        assertEquals(0, guard.reservedThisCycle)
        assertFalse(guard.isCircuitOpen(1969, 1_000L))
        guard.beginCycle(2_000L)
        assertTrue(guard.tryReserveAttach(1697, 2_000L))
        assertTrue(guard.tryReserveAttach(1969, 2_000L))
    }

    // ── Sesión recién descubierta: rotación por pista (F5c) ─────────────────
    @Test fun changedSessionIdIsFresh() {
        // Qobuz rota por pista: 1697→1969. La nueva es fresca aunque la
        // vieja llevara 3 fallos (el manager limpia su estado al verla).
        assertTrue(isFreshDiscoveredSession(1969, 5L, 1697, 4L))
    }

    @Test fun sameSessionIdSameGenIsNotFresh() {
        // Misma sesión, mismo epoch: no es rotación; el backoff heredado
        // SÍ aplica (tope 30 s para fallos repetidos de la misma sesión).
        assertFalse(isFreshDiscoveredSession(1697, 4L, 1697, 4L))
    }

    @Test fun sameSessionIdNewGenIsFresh() {
        // Qobuz reutiliza el ID al reabrir el player: el epoch delata
        // la rotación aunque el sessionId sea el mismo.
        assertTrue(isFreshDiscoveredSession(1697, 5L, 1697, 4L))
    }

    @Test fun firstDiscoveryIsFresh() {
        // Primera sesión vista tras arrancar (sin línea base): fresca.
        assertTrue(isFreshDiscoveredSession(1697, 1L, 0, 0L))
    }

    @Test fun noSessionIsNeverFresh() {
        // Sesión 0 = música parada (ended): nunca es fresca ni se
        // re-acopla nada.
        assertFalse(isFreshDiscoveredSession(0, 0L, 1697, 4L))
        assertFalse(isFreshDiscoveredSession(-1, 0L, 0, 0L))
    }

    @Test fun oldDaemonWithoutGenUsesIdOnly() {
        // gen == 0 en ambos: daemon viejo sin el campo; la frescura la
        // decide solo el cambio de ID (mismo ID = no fresca).
        assertTrue(isFreshDiscoveredSession(1969, 0L, 1697, 0L))
        assertFalse(isFreshDiscoveredSession(1697, 0L, 1697, 0L))
    }

    // ── Sesión viva: validación antes de re-enganchar (F5b) ──────────────────
    @Test fun liveSessionPassesValidation() {
        assertTrue(
            isLiveDiscoveredSession(
                1969, 5L, 4L,
                "com.qobuz.music", "com.qobuz.music"
            )
        )
    }

    @Test fun endedSessionFailsValidation() {
        // discoveredId 0 = música parada: sin attach (fail-closed).
        assertFalse(isLiveDiscoveredSession(0, 0L, 4L, "", ""))
    }

    @Test fun anonymizedSessionFailsValidation() {
        assertFalse(isLiveDiscoveredSession(-1, 0L, 0L, "", ""))
    }

    @Test fun staleSessionFailsValidation() {
        // Daemon publica la sesión de la app de fondo (Qobuz en pausa)
        // mientras Tidal está en foreground: rancia, no se acopla.
        assertFalse(
            isLiveDiscoveredSession(
                1697, 5L, 4L,
                "com.qobuz.music", "com.aspiro.tidal"
            )
        )
    }

    @Test fun foregroundNonMusicDoesNotMakeSessionStale() {
        // Chrome en foreground y Qobuz sonando en segundo plano: la
        // descubierta (Qobuz) NO es rancia; el attach procede.
        assertTrue(
            isLiveDiscoveredSession(
                1697, 5L, 4L,
                "com.qobuz.music", "com.android.chrome"
            )
        )
    }

    @Test fun unknownPackagesDoNotBlock() {
        // "" = daemon viejo sin los campos de paquete: no se bloquea
        // (fail-open documentado, como antes del Lote 7).
        assertTrue(isLiveDiscoveredSession(1697, 5L, 4L, "", ""))
        assertTrue(isLiveDiscoveredSession(1697, 0L, 0L, "", ""))
    }

    @Test fun regressedGenerationIsRejectedThisCycle() {
        // Gen que retrocede (5→1): dato stale, p. ej. el daemon reinició
        // y su contador volvió a empezar. Se rechaza este ciclo.
        assertFalse(isLiveDiscoveredSession(1697, 1L, 5L, "com.qobuz.music", "com.qobuz.music"))
    }

    @Test fun daemonRestartOnlyDelaysOneCycle() {
        // Tras el rechazo, la generación nueva ya es la línea base y el
        // siguiente ciclo pasa (retraso máximo 3 s, nunca bloqueo).
        assertFalse(isLiveDiscoveredSession(1697, 1L, 5L, "com.qobuz.music", "com.qobuz.music"))
        assertTrue(isLiveDiscoveredSession(1697, 1L, 1L, "com.qobuz.music", "com.qobuz.music"))
        assertTrue(isLiveDiscoveredSession(1697, 2L, 1L, "com.qobuz.music", "com.qobuz.music"))
    }

    @Test fun oldDaemonWithoutGenPassesValidation() {
        // gen == 0: daemon viejo sin el campo; no se puede validar epoch
        // y se admite (no se inventa un epoch que no existe).
        assertTrue(isLiveDiscoveredSession(1697, 0L, 0L, "com.qobuz.music", "com.qobuz.music"))
    }

    // ── Rotación: el doctor la dispara (F5b) ─────────────────────────────────
    @Test fun rotationIsDetectedWhenAttachedDiffersFromDiscovered() {
        assertTrue(isSessionRotated(1697, 1969))
    }

    @Test fun sameSessionIsNotRotation() {
        assertFalse(isSessionRotated(1697, 1697))
    }

    @Test fun noAttachedOrNoDiscoveredIsNotRotation() {
        assertFalse(isSessionRotated(0, 1969))
        assertFalse(isSessionRotated(1697, 0))
        assertFalse(isSessionRotated(0, 0))
    }
}
