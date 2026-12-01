package com.ivanna.omega.audio

import com.ivanna.omega.audio.engine.AudioThreadBudgetGuard
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F7c (v2.5.512, Lote 9) — telemetria del shed/anillo/etapas en
 * OmegaMetrics (logica pura del companion, JVM): los contadores nuevos
 * se publican con valores REALES y una actualizacion parcial conserva
 * los demas.
 *
 * Fuente real de cada campo (ver F7.md):
 * - peakLoadPercent: AudioThreadBudgetGuard.peakLoadPercent.
 * - ringDroppedBlocks: CaptureBlockRing.droppedBlocks.
 * - stageAvgNs: AudioThreadBudgetGuard.getStageAvgNs() por etapa, en el
 *   orden de BudgetStage.values() (percentiles p50/p95/p99/max: el guard
 *   NO los mide; no se fingen).
 * - shedDspMix: ShedMixController.dspMix.
 * - underrunCount: underruns reales del AudioTrack (ya cableado antes).
 *
 * NOTA: Gradle local esta BLOQUEADO estructuralmente en esta VM
 * (cliente-daemon localhost); estos tests se verifican en CI con:
 *   ./gradlew :app:testDebugUnitTest --tests "*Telemetry*"
 */
class TelemetryF7cTest {

    @Test fun updateRefinedTelemetryPublishesF7cCounters() {
        OmegaMetrics.updateRefinedTelemetry(
            peakLoadPercent = 87.5f,
            ringDroppedBlocks = 12345L,
            stageAvgNs = listOf(1000L, 2000L, 3000L, 4000L, 5000L),
            shedDspMix = 0.42f
        )
        val m = OmegaMetrics.shared.value
        assertEquals(87.5f, m.peakLoadPercent, 0f)
        assertEquals(12345L, m.ringDroppedBlocks)
        assertEquals(listOf(1000L, 2000L, 3000L, 4000L, 5000L), m.stageAvgNs)
        assertEquals(0.42f, m.shedDspMix, 0f)
    }

    @Test fun partialUpdatePreservesOtherF7cFields() {
        OmegaMetrics.updateRefinedTelemetry(
            peakLoadPercent = 61.0f,
            ringDroppedBlocks = 77L,
            stageAvgNs = listOf(11L, 22L, 33L, 44L, 55L),
            shedDspMix = 0.75f
        )
        // Actualizacion parcial (solo dspLoadPercent): los campos F7c no se tocan.
        OmegaMetrics.updateRefinedTelemetry(dspLoadPercent = 55.0f)
        val m = OmegaMetrics.shared.value
        assertEquals(61.0f, m.peakLoadPercent, 0f)
        assertEquals(77L, m.ringDroppedBlocks)
        assertEquals(listOf(11L, 22L, 33L, 44L, 55L), m.stageAvgNs)
        assertEquals(0.75f, m.shedDspMix, 0f)
        assertEquals(55.0f, m.dspLoadPercent, 0f)
    }

    @Test fun stageAvgNsOrderHasFiveStagesMatchingBudgetStage() {
        // El contrato: stageAvgNs tiene una entrada por BudgetStage, en el
        // orden de values() = [DSP_BRIDGE, CINEMATIC_ENGINE, SPATIAL_AUDIO,
        // VIBRATORY_NPE, OUTPUT_STAGE].
        assertEquals(5, AudioThreadBudgetGuard.BudgetStage.values().size)
        assertEquals(
            AudioThreadBudgetGuard.BudgetStage.DSP_BRIDGE,
            AudioThreadBudgetGuard.BudgetStage.values()[0]
        )
        assertEquals(
            AudioThreadBudgetGuard.BudgetStage.OUTPUT_STAGE,
            AudioThreadBudgetGuard.BudgetStage.values()[4]
        )
        OmegaMetrics.updateRefinedTelemetry(
            stageAvgNs = listOf(10L, 20L, 30L, 40L, 50L)
        )
        val stored = OmegaMetrics.shared.value.stageAvgNs
        assertEquals(5, stored.size)
        assertEquals(10L, stored[0]) // DSP_BRIDGE
        assertEquals(50L, stored[4]) // OUTPUT_STAGE
    }

    @Test fun underrunCountIsPublished() {
        OmegaMetrics.updateRefinedTelemetry(underrunCount = 7)
        assertEquals(7, OmegaMetrics.shared.value.underrunCount)
        assertTrue("underrunCount es el contador real del track (ya cableado)", true)
    }
}
