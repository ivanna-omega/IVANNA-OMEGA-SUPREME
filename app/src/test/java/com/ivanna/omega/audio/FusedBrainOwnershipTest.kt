package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

// Robolectric: buildFusedPerceptualFields vive en FusedControlsBridge y
// el test usa el mismo patrón que FusedControlsBridgeTest (org.json +
// bridge). Mismo criterio que el test F3a de payload mínimo.
@RunWith(RobolectricTestRunner::class)
class FusedBrainOwnershipTest {

    private fun distinctiveControls(mode: FusedBrainMode): FusedControls = FusedControls(
        spatial = SpatialControls(amount = 1.0f, width = 1.5f, mode = FusedSpatialMode.SPEAKERS),
        field = FieldControls(amount = 0.5f),
        dynamics = DynamicsControls(
            punch = 0.7f, width = 1.2f, safety = 1.0f,
            compThresholdDb = -12.0f, compRatio = 4.0f, exciter = 0.4f, voice = 0.0f
        ),
        brain = BrainControls(mode = mode, adaptation = 0.8f)
    )

    @Test fun `en AUTO el mapa del panel omite las 3 keys del cerebro`() {
        // F3b: en AUTO el cerebro es el único escritor de sus 7 campos.
        // El panel NO escribe spatialWidth/compressor/harmonicGain: el
        // daemon las conserva por merge (ausente = vigente).
        val fields = FusedControlsBridge.buildFusedPerceptualFields(
            distinctiveControls(FusedBrainMode.AUTO)
        )
        assertFalse(fields.containsKey("spatialWidth"))
        assertFalse(fields.containsKey("compressor"))
        assertFalse(fields.containsKey("harmonicGain"))
        // Ni rastro de los otros 4 campos del cerebro en el mapa del panel.
        assertFalse(fields.containsKey("exciterRed"))
        assertFalse(fields.containsKey("highCut"))
        assertFalse(fields.containsKey("loudnessTarget"))
        assertFalse(fields.containsKey("antiDolby"))
    }

    @Test fun `en AUTO el panel sigue escribiendo todo lo demas`() {
        // La puerta solo quita las 3 keys del cerebro: ORBE/HOLOS, EQ,
        // conservación y el resto del mapa viajan igual en AUTO.
        val fields = FusedControlsBridge.buildFusedPerceptualFields(
            distinctiveControls(FusedBrainMode.AUTO)
        )
        assertEquals(1.0f, fields["orbeAmount"]!!, 0.0f)
        assertEquals(1.5f, fields["orbeSpread"]!!, 0.0f)
        assertEquals(0.5f, fields["holosAmount"]!!, 0.0f)
        assertEquals(0.5f, fields["consvAmount"]!!, 0.0f) // gemelo SPEAKERS (default 0.5)
        assertTrue(fields.isNotEmpty())
    }

    @Test fun `en MANUAL el mapa incluye las 3 keys del cerebro con los valores del panel`() {
        // MANUAL: el panel es el único escritor. Los valores son los del
        // panel (width 1.2, umbral -12 dB, exciter 0.4) — el cerebro no
        // despacha y no los pisa.
        val fields = FusedControlsBridge.buildFusedPerceptualFields(
            distinctiveControls(FusedBrainMode.MANUAL)
        )
        assertEquals(1.2f, fields["spatialWidth"]!!, 0.0f)
        assertEquals(-12.0f, fields["compressor"]!!, 0.0f)
        assertEquals(0.4f, fields["harmonicGain"]!!, 0.0f)
    }

    @Test fun `cambios rapidos de modo dan siempre el mapa del modo vigente`() {
        // AUTO→MANUAL→AUTO→MANUAL sin valores stale: cada mapa trae (o
        // no trae) las 3 keys según el modo QUE LO GENERÓ, nunca según
        // el modo anterior. No hay doble writer ni keys colgadas.
        val base = distinctiveControls(FusedBrainMode.AUTO)
        val modes = listOf(
            FusedBrainMode.AUTO to false,
            FusedBrainMode.MANUAL to true,
            FusedBrainMode.AUTO to false,
            FusedBrainMode.MANUAL to true,
            FusedBrainMode.MANUAL to true,
            FusedBrainMode.AUTO to false
        )
        for ((mode, expectPresent) in modes) {
            val fields = FusedControlsBridge.buildFusedPerceptualFields(
                base.copy(brain = BrainControls(mode = mode, adaptation = 0.8f))
            )
            assertEquals(
                "modo $mode: spatialWidth presente=$expectPresent",
                expectPresent, fields.containsKey("spatialWidth")
            )
            assertEquals(
                "modo $mode: compressor presente=$expectPresent",
                expectPresent, fields.containsKey("compressor")
            )
            assertEquals(
                "modo $mode: harmonicGain presente=$expectPresent",
                expectPresent, fields.containsKey("harmonicGain")
            )
            // ORBE/HOLOS presentes en AMBOS modos (F3b no los toca).
            assertTrue("orbeAmount siempre viaja", fields.containsKey("orbeAmount"))
            assertTrue("holosAmount siempre viaja", fields.containsKey("holosAmount"))
        }
    }

    @Test fun `neutro (MANUAL implicito) incluye las 3 keys`() {
        // setNeutral() pone brain.mode = MANUAL: el neutro es un acto del
        // panel y sus 3 keys viajan (width 1.0, exciter 0.0; el umbral
        // del compresor conserva su valor por diseño de setNeutral).
        val fields = FusedControlsBridge.buildFusedPerceptualFields(FusedControls().setNeutral())
        assertEquals(FusedBrainMode.MANUAL, FusedControls().setNeutral().brain.mode)
        assertEquals(1.0f, fields["spatialWidth"]!!, 0.0f)
        assertEquals(0.0f, fields["harmonicGain"]!!, 0.0f)
        assertTrue(fields.containsKey("compressor"))
    }

    @Test fun `las 3 keys solapadas son subconjunto de los 7 campos del cerebro`() {
        // Garantía de contrato: el panel solo puede solapar con keys que
        // el cerebro reconoce como suyas (F3a BRAIN_FIELD_KEYS). Si el
        // cerebro cambia sus keys, este test obliga a revisar el solape.
        val brainKeys = com.ivanna.omega.ai.PerceptualDecisionEngine.BRAIN_FIELD_KEYS
        assertTrue(brainKeys.containsAll(FusedControlsBridge.PANEL_BRAIN_OVERLAP_KEYS))
        assertEquals(3, FusedControlsBridge.PANEL_BRAIN_OVERLAP_KEYS.size)
        assertNull(FusedControlsBridge.buildFusedPerceptualFields(FusedControls())["outputMode"])
    }
}
