// DSPStatePushDedupTest.kt
// ============================================================================
// PRUEBAS UNITARIAS — F6: dedup de pushToNative por snapshot + epoch
// (v2.5.512, Lote 8).
// © 2026 Luis Uriel Pimentel Pérez
//
// Cubre la lógica del Lote 8 (ver DSPState.kt, companion F6):
//   - Snapshot idéntico (segundo push sin cambio) NO re-empuja: es el
//     caso de la (re)creación de la Activity — OmegaApp LaunchedEffect
//     (Unit) + los dos LaunchedEffect(Unit) del Dashboard que re-aplican
//     el perfil guardado — y de cualquier otro caller redundante.
//   - Cambio real de parámetros (slider, perfil, bypass) SÍ empuja.
//   - force = true empuja aunque el snapshot sea idéntico (restore
//     inicial, (re)arranque de ruta).
//   - invalidatePushCache (epoch) obliga a re-empujar el mismo snapshot
//     (re-init del motor nativo vía DSPBridge.init).
//   - republishLastPushed re-empuja el último snapshot tras reinicio del
//     daemon; sin empuje previo es no-op (false).
//   - El flag neutro (LIMPIO_OFF) es parte de la clave: el mismo DSPState
//     con neutro distinto SÍ empuja (la emisión cambia a neutro).
//   - Proceso nuevo: resetPushDedupForTests() modela la muerte del
//     proceso (statics del companion a cero) — el primer empuje pasa.
//
// Lo que aquí NO se puede verificar (sin Gradle local por el bloqueo
// estructural cliente-daemon localhost de esta VM; verificación por CI):
//   - La recreación REAL de la Activity (Compose/rotación) y el
//     re-empuje suprimido en el hilo de composición: el dedup vive en
//     pushToNative(), que es exactamente lo que esos LaunchedEffect
//     llaman, así que el test de unidad cubre el gate; la composición
//     es el mismo call-site.
//   - El re-empuje real al daemon tras su reinicio (keepalive de
//     OmegaEngineBridge): el cableado es republishLastPushed() y aquí se
//     prueba esa función; el socket vivo solo existe en el teléfono.
//   - Que el JNI no se invoque de más: en JVM no hay libivanna_omega
//     (loaded = false); el contador executedPushCount es el observable
//     del gate, no del JNI.
// Los contadores son de proceso y se resetean en @Before/@After: los
// statics del companion se comparten entre clases de test en la misma
// JVM, igual que MasterStateController (se restaura a ACTIVO).
// ============================================================================

package com.ivanna.omega.dsp

import com.ivanna.omega.audio.MasterState
import com.ivanna.omega.audio.MasterStateController
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [33])
class DSPStatePushDedupTest {

    @Before
    fun setUp() {
        DSPState.resetPushDedupForTests()
        MasterStateController.submitState(MasterState.ACTIVO, "test-setup")
    }

    @After
    fun tearDown() {
        MasterStateController.submitState(MasterState.ACTIVO, "test-teardown")
        DSPState.resetPushDedupForTests()
    }

    // ── Dedup básico: recreación sin cambio ──────────────────────────────────

    @Test
    fun `primer empuje en proceso nuevo siempre pasa`() {
        val state = DSPState()
        state.pushToNative()
        assertEquals(1L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
    }

    @Test
    fun `snapshot identico segundo push es suprimido (recreacion de Activity)`() {
        val state = DSPState()
        state.pushToNative()
        // La (re)creación vuelve a llamar pushToNative con el mismo estado
        // (DSPStatePrefs.load devuelve los mismos valores): sin cambio.
        state.pushToNative()
        state.pushToNative()
        assertEquals(1L, DSPState.executedPushCount)
        assertEquals(2L, DSPState.dedupSkippedCount)
    }

    @Test
    fun `dos instancias iguales del mismo snapshot deduplican`() {
        DSPState().pushToNative()
        DSPState().pushToNative()
        assertEquals(1L, DSPState.executedPushCount)
        assertEquals(1L, DSPState.dedupSkippedCount)
    }

    // ── Cambio real del usuario: siempre empuja ──────────────────────────────

    @Test
    fun `cambio real de parametro empuja`() {
        val state = DSPState()
        state.pushToNative()
        state.copy(wet = 0.5f).pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
    }

    @Test
    fun `bypass es parte de la clave y su cambio empuja`() {
        val state = DSPState()
        state.pushToNative()
        state.copy(bypass = true).pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
        // Volver a bypass=false también es un cambio real.
        state.copy(bypass = false).pushToNative()
        assertEquals(3L, DSPState.executedPushCount)
    }

    @Test
    fun `estado neutral-bypass empuja y deduplica en neutro`() {
        val state = DSPState(bypass = true)
        state.pushToNative()
        state.pushToNative()
        assertEquals(1L, DSPState.executedPushCount)
        assertEquals(1L, DSPState.dedupSkippedCount)
    }

    // ── El neutro (LIMPIO_OFF) es parte de la clave ──────────────────────────

    @Test
    fun `mismo snapshot con neutro distinto si empuja`() {
        val state = DSPState()
        state.pushToNative()
        // La emisión cambia a neutro aunque el DSPState sea el mismo.
        MasterStateController.submitState(MasterState.LIMPIO_OFF, "test")
        state.pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
        // Y en neutro vuelve a deduplicar.
        state.pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(1L, DSPState.dedupSkippedCount)
        // Al volver a ACTIVO, el mismo snapshot vuelve a empujar.
        MasterStateController.submitState(MasterState.ACTIVO, "test")
        state.pushToNative()
        assertEquals(3L, DSPState.executedPushCount)
    }

    // ── Force-sync ───────────────────────────────────────────────────────────

    @Test
    fun `force empuja el mismo snapshot (restore y reattach)`() {
        val state = DSPState()
        state.pushToNative()
        state.pushToNative(force = true)
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
        // Tras el forzado, el dedup normal vuelve a aplicar.
        state.pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(1L, DSPState.dedupSkippedCount)
    }

    @Test
    fun `invalidatePushCache obliga a re-empujar el mismo snapshot`() {
        val state = DSPState()
        state.pushToNative()
        val epochBefore = DSPState.currentPushEpoch
        DSPState.invalidatePushCache("test")
        assertTrue(DSPState.currentPushEpoch > epochBefore)
        state.pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
    }

    @Test
    fun `re-init del motor nativo invalida el dedup`() {
        val state = DSPState()
        state.pushToNative()
        // DSPBridge.init() es el epoch del motor nativo: su store parte de
        // cero y el próximo push debe re-emitir aunque nada haya cambiado.
        DSPBridge.init(48000)
        state.pushToNative()
        assertEquals(2L, DSPState.executedPushCount)
    }

    // ── Republicación tras reinicio del daemon ───────────────────────────────

    @Test
    fun `republish sin empuje previo es no-op`() {
        assertFalse(DSPState.republishLastPushed("test"))
        assertEquals(0L, DSPState.executedPushCount)
    }

    @Test
    fun `republish re-empuja el ultimo snapshot aunque sea identico`() {
        val state = DSPState()
        state.pushToNative()
        assertTrue(DSPState.republishLastPushed("daemon-reconnect"))
        assertEquals(2L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
        // Cada republish fuerza: el daemon reiniciado dos veces recibe dos.
        assertTrue(DSPState.republishLastPushed("daemon-reconnect"))
        assertEquals(3L, DSPState.executedPushCount)
    }

    @Test
    fun `republish usa el ultimo snapshot empujado, no el primero`() {
        val first = DSPState()
        first.pushToNative()
        val second = first.copy(wet = 0.6f)
        second.pushToNative()
        // El republish re-emite el último snapshot (el segundo), no el primero.
        assertTrue(DSPState.republishLastPushed("daemon-reconnect"))
        assertEquals(3L, DSPState.executedPushCount)
        // Tras el republish, el snapshot registrado sigue siendo el segundo:
        // empujarlo de nuevo se suprime. (Esta comprobación va ANTES de
        // empujar el primero: un push ejecutado actualiza el registrado.)
        second.pushToNative()
        assertEquals(3L, DSPState.executedPushCount)
        assertEquals(1L, DSPState.dedupSkippedCount)
        // Un push del primero (distinto del registrado) sí empuja, y al
        // hacerlo el registrado pasa a ser el primero: el segundo vuelve
        // a ser un cambio y empuja de nuevo.
        first.pushToNative()
        assertEquals(4L, DSPState.executedPushCount)
        second.pushToNative()
        assertEquals(5L, DSPState.executedPushCount)
        assertEquals(1L, DSPState.dedupSkippedCount)
    }

    // ── Proceso nuevo ────────────────────────────────────────────────────────

    @Test
    fun `proceso nuevo empuja el mismo snapshot (statics a cero)`() {
        val state = DSPState()
        state.pushToNative()
        // resetPushDedupForTests modela la muerte del proceso: los statics
        // del companion mueren con él y el primer empuje del proceso nuevo
        // pasa aunque el snapshot sea idéntico al del proceso anterior.
        DSPState.resetPushDedupForTests()
        assertEquals(0L, DSPState.executedPushCount)
        state.pushToNative()
        assertEquals(1L, DSPState.executedPushCount)
        assertEquals(0L, DSPState.dedupSkippedCount)
    }
}
