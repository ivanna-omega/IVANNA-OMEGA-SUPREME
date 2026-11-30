package com.ivanna.omega.ai

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F3a (v2.5.512) — Contrato de payload mínimo del cerebro + topes AUTO.
 *
 * Verifica en host (JUnit puro, sin Robolectric — igual que
 * SpatialModeHysteresisTest):
 *  (a) el payload de dispatchDecision — construido por buildBrainFields() —
 *      contiene SOLO los 7 campos DSP propios del cerebro, nunca
 *      orbeAmount/holosAmount ni ningún otro campo fused;
 *  (b) los topes AUTO del consejo (DICTAMEN-CONSEJO-512.md, Rol 2) se
 *      cumplen incluso con fatiga/inmersión extremas, tanto en evaluate()
 *      (cálculo) como en buildBrainFields() (frontera de envío, donde el
 *      filtrado SAF podría salirse: SAFCore.project() admite highCut
 *      2000 Hz y spatialWidth 2.0);
 *  (c) el mapa del cerebro no depende del panel fused: buildBrainFields()
 *      no recibe ningún FusedControls (garantía en tiempo de compilación)
 *      y su salida es función solo de (decisión, safState).
 *
 * NOTA: estos tests NO se corrieron en local — Gradle está bloqueado
 * estructuralmente en esta VM (la conexión cliente→daemon en localhost
 * falla siempre; ver AGENTS.md, compile 508). Su verificación es por CI:
 * ./gradlew :app:testDebugUnitTest --tests "*PerceptualDecisionEngine*"
 */
class PerceptualDecisionEngineTest {

    /** Keys fused que NUNCA deben aparecer en el payload del cerebro. */
    private val fusedOnlyKeys = listOf(
        "orbeAmount", "orbeDistanceM", "orbeSpread", "orbeHeadTracking",
        "parallaxAmount", "upmixingEnabled", "upmixingImmersivity",
        "holosAmount", "holosHarmonics", "holosWarmth", "holosDynamics",
        "holosGamma", "holosRoomRt60",
        "hyperAmount", "hyperPreset", "hyperXtcEnabled", "volterraEnabled",
        "holosEqLow", "holosEqMid", "holosEqHigh", "holosEqPresence",
        "orbeHeadRadiusM",
        "consvAmount", "consvEnergyCap", "consvPhaseCoherence", "consvInertia"
    )

    private val engine = PerceptualDecisionEngine()

    private fun assertWithinCouncilTopes(fields: Map<String, Float>) {
        assertTrue("highCut < 12000", fields.getValue("highCut") >= 12000f)
        assertTrue("highCut > 20000", fields.getValue("highCut") <= 20000f)
        assertTrue("loudnessTarget < -18", fields.getValue("loudnessTarget") >= -18f)
        assertTrue("loudnessTarget > -10", fields.getValue("loudnessTarget") <= -10f)
        assertTrue("spatialWidth < 0.75", fields.getValue("spatialWidth") >= 0.75f)
        assertTrue("spatialWidth > 1.4", fields.getValue("spatialWidth") <= 1.4f)
        assertTrue("harmonicGain < 0.6", fields.getValue("harmonicGain") >= 0.6f)
        assertTrue("harmonicGain > 1.2", fields.getValue("harmonicGain") <= 1.2f)
        assertTrue("compressor < 0.1", fields.getValue("compressor") >= 0.1f)
        assertTrue("compressor > 0.95", fields.getValue("compressor") <= 0.95f)
        assertTrue("exciterRed < 0", fields.getValue("exciterRed") >= 0f)
        assertTrue("exciterRed > 0.85", fields.getValue("exciterRed") <= 0.85f)
        assertTrue("antiDolby < 0.1", fields.getValue("antiDolby") >= 0.1f)
        assertTrue("antiDolby > 1.0", fields.getValue("antiDolby") <= 1.0f)
    }

    @Test fun `payload del cerebro contiene exactamente sus 7 campos`() {
        val fields = engine.buildBrainFields(
            DSPDecision(),
            doubleArrayOf(0.5, 0.0, 16000.0, 1.0)
        )
        assertEquals(PerceptualDecisionEngine.BRAIN_FIELD_KEYS, fields.keys)
        assertEquals(7, fields.size)
    }

    @Test fun `payload del cerebro nunca incluye orbe-holos ni campos fused`() {
        val fields = engine.buildBrainFields(
            DSPDecision(),
            doubleArrayOf(0.5, 0.0, 16000.0, 1.0)
        )
        for (key in fusedOnlyKeys) {
            assertTrue("el payload del cerebro no debe traer $key", key !in fields)
        }
        assertTrue("orbeAmount prohibido", "orbeAmount" !in fields)
        assertTrue("holosAmount prohibido", "holosAmount" !in fields)
    }

    @Test fun `valores por defecto pasan por el mapa sin salirse de topes`() {
        val fields = engine.buildBrainFields(
            DSPDecision(),
            doubleArrayOf(0.5, 0.0, 16000.0, 1.0)
        )
        assertEquals(0.5f, fields.getValue("compressor"), 1e-3f)
        assertEquals(0.0f, fields.getValue("exciterRed"), 1e-3f)
        assertEquals(16000f, fields.getValue("highCut"), 1e-3f)
        assertEquals(1.0f, fields.getValue("spatialWidth"), 1e-3f)
        assertEquals(-14f, fields.getValue("loudnessTarget"), 1e-3f)
        // harmonicGain 0 y antiDolby 0 (defaults de DSPDecision) suben al mínimo del tope.
        assertEquals(0.6f, fields.getValue("harmonicGain"), 1e-3f)
        assertEquals(0.1f, fields.getValue("antiDolby"), 1e-3f)
    }

    @Test fun `topes en frontera de envio con SAF y decision en extremos altos`() {
        // safState en los extremos que SAFCore.project() admite
        // (highCut 2000 Hz, spatialWidth 2.0) + decisión fuera de topes.
        val fields = engine.buildBrainFields(
            DSPDecision(loudnessTarget = -24f, harmonicGain = 1.5f, antiDolbyIntensity = 1.0f),
            doubleArrayOf(1.0, 1.0, 2000.0, 2.0)
        )
        assertEquals(0.95f, fields.getValue("compressor"), 1e-3f)
        assertEquals(0.85f, fields.getValue("exciterRed"), 1e-3f)
        assertEquals(12000f, fields.getValue("highCut"), 1e-3f)
        assertEquals(1.4f, fields.getValue("spatialWidth"), 1e-3f)
        assertEquals(-18f, fields.getValue("loudnessTarget"), 1e-3f)
        assertEquals(1.2f, fields.getValue("harmonicGain"), 1e-3f)
        assertEquals(1.0f, fields.getValue("antiDolby"), 1e-3f)
        assertWithinCouncilTopes(fields)
    }

    @Test fun `topes en frontera de envio con SAF y decision en extremos bajos`() {
        val fields = engine.buildBrainFields(
            DSPDecision(loudnessTarget = -8f, harmonicGain = 0.2f, antiDolbyIntensity = 0.0f),
            doubleArrayOf(0.0, 0.0, 25000.0, 0.5)
        )
        assertEquals(0.1f, fields.getValue("compressor"), 1e-3f)
        assertEquals(0.0f, fields.getValue("exciterRed"), 1e-3f)
        assertEquals(20000f, fields.getValue("highCut"), 1e-3f)
        assertEquals(0.75f, fields.getValue("spatialWidth"), 1e-3f)
        assertEquals(-10f, fields.getValue("loudnessTarget"), 1e-3f)
        assertEquals(0.6f, fields.getValue("harmonicGain"), 1e-3f)
        assertEquals(0.1f, fields.getValue("antiDolby"), 1e-3f)
        assertWithinCouncilTopes(fields)
    }

    @Test fun `evaluate con fatiga e inmersion extremas respeta los topes`() {
        // Perfil agresivo al máximo + snapshot extremo (fatiga 1, inmersión 1,
        // contenido ruidoso a 0 LUFS, sin confianza). fatigueSensitivity 3.0
        // es irreal como perfil de usuario pero fuerza highCut por debajo
        // de 12000 antes del clamp (20000 - 1.8*5000 = 11000).
        engine.updateProfile(
            UserProfile(
                aggressiveness = 1.0f,
                fatigueSensitivity = 3.0f,
                spatialPreference = 2.0f,
                treblePreferenceDb = 10f,
                preferredLoudnessTarget = -24f
            )
        )
        val d = engine.evaluate(
            PerceptualSnapshot(
                fatigue = 1f, immersion = 1f,
                iso226LoudnessDb = 0f, maskingEfficiency = 1f,
                dynamicRangeDb = 0f, convNextConfidence = 0f,
                contentMusic = 1f, contentBass = 1f, contentSpeech = 0f
            )
        )
        assertEquals(12000f, d.eqHighCut, 1e-3f)
        assertEquals(-18f, d.loudnessTarget, 1e-3f)
        assertEquals(0.6f, d.harmonicGain, 1e-3f)
        assertEquals(0.95f, d.compressorAmount, 1e-3f)
        assertEquals(1.0f, d.antiDolbyIntensity, 1e-3f)
        assertTrue("spatialWidth en topes", d.spatialWidth in 0.75f..1.4f)
        assertTrue("exciterRed en topes", d.exciterReduction in 0f..0.85f)
    }

    @Test fun `evaluate con perfil conservador y contenido silencioso respeta los topes`() {
        engine.updateProfile(
            UserProfile(
                aggressiveness = 0f,
                fatigueSensitivity = 0f,
                spatialPreference = 0.5f,
                treblePreferenceDb = -10f,
                preferredLoudnessTarget = -8f
            )
        )
        val d = engine.evaluate(
            PerceptualSnapshot(
                fatigue = 0f, immersion = 0f,
                iso226LoudnessDb = -70f, maskingEfficiency = 0f,
                dynamicRangeDb = 24f, convNextConfidence = 1f
            )
        )
        assertEquals(20000f, d.eqHighCut, 1e-3f)
        assertEquals(-10f, d.loudnessTarget, 1e-3f)
        assertEquals(0.75f, d.spatialWidth, 1e-3f)
        assertEquals(0.6f, d.harmonicGain, 1e-3f)
        assertEquals(0.25f, d.compressorAmount, 1e-3f)
        assertTrue("exciterRed en topes", d.exciterReduction in 0f..0.85f)
        assertTrue("antiDolby en topes", d.antiDolbyIntensity in 0.1f..1.0f)
    }

    @Test fun `mapa del cerebro es funcion solo de decision y safState`() {
        // (c): no hay entrada del panel fused — la firma de buildBrainFields
        // no acepta FusedControls. Misma entrada => mismo mapa, siempre.
        val decision = DSPDecision(
            compressorAmount = 0.4f, exciterReduction = 0.2f,
            eqHighCut = 15000f, spatialWidth = 1.1f,
            loudnessTarget = -14f, harmonicGain = 0.9f, antiDolbyIntensity = 0.5f
        )
        val saf = doubleArrayOf(0.4, 0.2, 15000.0, 1.1)
        assertEquals(engine.buildBrainFields(decision, saf), engine.buildBrainFields(decision, saf))
        // Un cambio en el panel fused no puede alterar estos campos porque
        // el panel no es entrada de esta función: el mapa solo tiene las
        // 7 keys del cerebro, sin rastro de fused.
        val fields = engine.buildBrainFields(decision, saf)
        assertEquals(PerceptualDecisionEngine.BRAIN_FIELD_KEYS, fields.keys)
        for (key in fusedOnlyKeys) {
            assertTrue(key !in fields)
        }
    }
}
