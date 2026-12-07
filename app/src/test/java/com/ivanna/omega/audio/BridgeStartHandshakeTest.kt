package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Test
import org.junit.Before
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/**
 * 2.5.534 (Fase 1, puntos 3 y 6) — Handshake de arranque del puente.
 *
 * Cubre, sin .so y sin teléfono (Robolectric; el JNI no existe en
 * unit tests, así que refreshBridgeStatus() siempre dice «puente
 * muerto» y el reintento es el camino que se prueba):
 *  (a) noteGate guarda el motivo específico del fallo de la puerta
 *      (antes solo verificado/bloqueado, sin decir por qué);
 *  (b) los reintentos se agotan en MAX_RETRIES y no consumen más;
 *  (c) observar el puente vivo resetea el presupuesto de reintentos
 *      (si no, un agotamiento viejo dejaba sin reintentos para
 *      siempre al próximo fallo real).
 *
 * El objeto es global: cada test deja el estado limpio para el
 * siguiente con noteBridgeStatus(vivo) en @Before.
 */
@RunWith(RobolectricTestRunner::class)
class BridgeStartHandshakeTest {

    @Before
    fun resetState() {
        // Puente vivo observado: resetea reintentos y el aviso de
        // agotamiento; deja el snapshot en un estado conocido.
        BridgeStartHandshake.noteBridgeStatus(
            started = true, running = true,
            lastReadAgeMs = 100L, frames = 1L,
            startedAtMs = System.currentTimeMillis()
        )
        BridgeStartHandshake.registerRetry { false }
    }

    @Test
    fun noteGateGuardaElMotivoEspecifico() {
        BridgeStartHandshake.noteGate(
            verified = false, locked = true,
            reason = "hash de la .so no coincide"
        )
        val snap = BridgeStartHandshake.snapshot.value
        assertEquals(false, snap.gateVerified)
        assertEquals(true, snap.gateLocked)
        assertEquals("hash de la .so no coincide", snap.gateReason)
    }

    @Test
    fun noteGateSinMotivoUsaElGenerico() {
        BridgeStartHandshake.noteGate(verified = true, locked = false, reason = "")
        assertEquals("verificado", BridgeStartHandshake.snapshot.value.gateReason)
    }

    @Test
    fun reintentosSeAgotanEnMaxYSinConsumirMas() {
        repeat(BridgeStartHandshake.MAX_RETRIES + 3) {
            assertFalse(BridgeStartHandshake.checkAndRetryNow())
        }
        assertEquals(
            BridgeStartHandshake.MAX_RETRIES,
            BridgeStartHandshake.snapshot.value.retryAttempts
        )
        // Agotado: ni un intento más se consume.
        assertFalse(BridgeStartHandshake.checkAndRetryNow())
        assertEquals(
            BridgeStartHandshake.MAX_RETRIES,
            BridgeStartHandshake.snapshot.value.retryAttempts
        )
    }

    @Test
    fun puenteVivoReseteaElPresupuestoDeReintentos() {
        repeat(BridgeStartHandshake.MAX_RETRIES) {
            BridgeStartHandshake.checkAndRetryNow()
        }
        assertEquals(
            BridgeStartHandshake.MAX_RETRIES,
            BridgeStartHandshake.snapshot.value.retryAttempts
        )
        // Observar el puente vivo resetea el presupuesto...
        BridgeStartHandshake.noteBridgeStatus(
            started = true, running = true,
            lastReadAgeMs = 50L, frames = 9L,
            startedAtMs = System.currentTimeMillis()
        )
        assertEquals(0, BridgeStartHandshake.snapshot.value.retryAttempts)
        // ...y el próximo fallo vuelve a tener reintentos.
        assertFalse(BridgeStartHandshake.checkAndRetryNow())
        assertEquals(1, BridgeStartHandshake.snapshot.value.retryAttempts)
    }
}
