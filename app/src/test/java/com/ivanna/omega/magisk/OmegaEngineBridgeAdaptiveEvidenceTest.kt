// OmegaEngineBridgeAdaptiveEvidenceTest.kt
// ============================================================================
// PRUEBAS UNITARIAS — Evidencia adaptativa de Ruta B (BUG 513 #1, v2.5.513)
// © 2026 Luis Uriel Pimentel Pérez
//
// Cubre el parseo puro de la respuesta GET_PROCESSOR_EVIDENCE del daemon a
// AdaptiveEvidence (OmegaEngineBridge.parseAdaptiveEvidence) y la regla pura
// de "motor adaptativo corre" (OemViewModel.adaptiveRunningFromEvidence):
//  - enabled + apply_blocks llegan al modelo.
//  - solo el AVANCE del contador entre observaciones cuenta como "corre".
//  - primera observación solo fija la baseline (no confirma).
//  - congelado, disabled o evidencia nula = no corre (sin inventar).
//  - ok=false o claves ausentes (daemon viejo) -> null.
//  - reinicio del daemon (contador reseteado) no se lee como avance.
//
// Robolectric porque JSONObject es clase del framework Android (mismo patrón
// que RouteBDiscoveredSessionTest). La confirmación en vivo (telemetría OEM
// "Activo" en Ruta B con música sonando) es gate de Esse, no de este test.
// ============================================================================

package com.ivanna.omega.magisk

import com.ivanna.omega.ui.oem.OemViewModel
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [33])
class OmegaEngineBridgeAdaptiveEvidenceTest {

    private fun evidenceJson(
        enabled: Int? = 1,
        blocks: Long? = 1234L,
        ok: Boolean = true
    ): JSONObject {
        val json = JSONObject().apply {
            put("ok", ok)
            put("command", "GET_PROCESSOR_EVIDENCE")
            if (enabled != null) put("adaptive_enabled", enabled)
            if (blocks != null) put("adaptive_apply_blocks", blocks)
        }
        return json
    }

    @Test
    fun parse_fullEvidence_returnsEnabledAndBlocks() {
        val ev = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson())!!
        assertTrue(ev.adaptiveEnabled)
        assertEquals(1234L, ev.adaptiveApplyBlocks)
    }

    @Test
    fun parse_disabled_returnsEnabledFalse() {
        val ev = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(enabled = 0))!!
        assertFalse(ev.adaptiveEnabled)
        assertEquals(1234L, ev.adaptiveApplyBlocks)
    }

    @Test
    fun parse_okFalse_returnsNull() {
        assertNull(OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(ok = false)))
    }

    @Test
    fun parse_missingAdaptiveKeys_returnsNull() {
        // Daemon viejo sin claves adaptativas: sin inventar.
        assertNull(OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(enabled = null, blocks = null)))
        assertNull(OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(blocks = null)))
        assertNull(OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(enabled = null)))
    }

    @Test
    fun running_advancingBlocks_returnsTrueAndNewBaseline() {
        val ev = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(blocks = 1290L))!!
        val (running, baseline) = OemViewModel.adaptiveRunningFromEvidence(ev, 1234L)
        assertTrue(running)
        assertEquals(1290L, baseline)
    }

    @Test
    fun running_frozenBlocks_returnsFalse() {
        val ev = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(blocks = 1290L))!!
        val (running, baseline) = OemViewModel.adaptiveRunningFromEvidence(ev, 1290L)
        assertFalse(running)
        assertEquals(1290L, baseline)
    }

    @Test
    fun running_firstObservation_onlySetsBaseline() {
        val ev = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(blocks = 1234L))!!
        val (running, baseline) = OemViewModel.adaptiveRunningFromEvidence(ev, -1L)
        assertFalse(running)
        assertEquals(1234L, baseline)
    }

    @Test
    fun running_disabled_returnsFalseButUpdatesBaseline() {
        val ev = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(enabled = 0, blocks = 1290L))!!
        val (running, baseline) = OemViewModel.adaptiveRunningFromEvidence(ev, 1234L)
        assertFalse(running)
        assertEquals(1290L, baseline)
    }

    @Test
    fun running_nullEvidence_returnsFalseAndKeepsBaseline() {
        val (running, baseline) = OemViewModel.adaptiveRunningFromEvidence(null, 1234L)
        assertFalse(running)
        assertEquals(1234L, baseline)
    }

    @Test
    fun running_daemonRestart_resetBlocksIsNotAnAdvance() {
        // El daemon reinició: el contador vuelve a 5 (menor que la baseline
        // vieja 9000). No es avance; la siguiente observación sí puede serlo.
        val evReset = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(blocks = 5L))!!
        val (runningReset, baselineReset) = OemViewModel.adaptiveRunningFromEvidence(evReset, 9000L)
        assertFalse(runningReset)
        assertEquals(5L, baselineReset)
        val evNext = OmegaEngineBridge.parseAdaptiveEvidence(evidenceJson(blocks = 9L))!!
        val (runningNext, _) = OemViewModel.adaptiveRunningFromEvidence(evNext, baselineReset)
        assertTrue(runningNext)
    }
}
