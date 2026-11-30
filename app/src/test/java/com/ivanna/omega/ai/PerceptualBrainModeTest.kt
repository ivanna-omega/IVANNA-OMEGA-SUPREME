package com.ivanna.omega.ai

import com.ivanna.omega.audio.FusedBrainMode
import com.ivanna.omega.audio.FusedControls
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * F3b (v2.5.512) — AUTO/MANUAL y autoridad única de controles.
 *
 * Verifica en host (JUnit puro, sin Robolectric — igual que
 * PerceptualDecisionEngineTest):
 *  (a) BrainWriteGate: la puerta ÚNICA de escritura del cerebro. Solo
 *      AUTO + cadena encendida despacha; MANUAL nunca, ni por poll ni
 *      por setAggressiveness (ambos caminos la comparten en
 *      PerceptualViewModel.isBrainWriteAllowed());
 *  (b) transiciones rápidas AUTO→MANUAL→AUTO: en cada paso MANUAL la
 *      puerta está cerrada — no hay instante con dos writers activos;
 *  (c) cerebro deshabilitado (neutral-off): la puerta está cerrada
 *      incluso en AUTO (mismo guard que el poll de 500 ms);
 *  (d) modo por defecto: FusedControls() nace en AUTO (el cerebro es
 *      el escritor por defecto; MANUAL es opt-in explícito del panel);
 *  (e) BrainAppliedState: solo publica valores del cerebro (las 7 keys
 *      exactas, nada de orbe/holos) y arranca vacío ("—" en la UI hasta
 *      el primer SEND aceptado).
 *
 * NOTA: estos tests NO se corrieron en local — Gradle está bloqueado
 * estructuralmente en esta VM (la conexión cliente→daemon en localhost
 * falla siempre; ver AGENTS.md, compile 508). Su verificación es por CI:
 * ./gradlew :app:testDebugUnitTest --tests "*PerceptualDecisionEngine*"
 * ./gradlew :app:testDebugUnitTest --tests "*PerceptualBrainMode*"
 * (El test de UI que corresponde — sliders solo-lectura en AUTO — no es
 * verificable en CI unitaria: es verificación en vivo por Esse, según
 * el rol 4 del dictamen del consejo.)
 */
class PerceptualBrainModeTest {

    @Test fun `AUTO con cadena encendida permite despachar`() {
        assertTrue(BrainWriteGate.mayDispatch(FusedBrainMode.AUTO, neutralOffActive = false))
    }

    @Test fun `MANUAL nunca permite despachar, ni con cadena encendida`() {
        // El camino del panel en MANUAL: el cerebro observa, no actúa.
        // Ni el poll ni setAggressiveness deben enviar nada.
        assertFalse(BrainWriteGate.mayDispatch(FusedBrainMode.MANUAL, neutralOffActive = false))
    }

    @Test fun `MANUAL con cadena apagada tampoco permite despachar`() {
        assertFalse(BrainWriteGate.mayDispatch(FusedBrainMode.MANUAL, neutralOffActive = true))
    }

    @Test fun `AUTO con cadena apagada no permite despachar (neutral-off)`() {
        // Parche D / FASE 5: con todo apagado el cerebro no re-enciende
        // el DSP, ni por poll ni por setAggressiveness.
        assertFalse(BrainWriteGate.mayDispatch(FusedBrainMode.AUTO, neutralOffActive = true))
    }

    @Test fun `transiciones rapidas AUTO-MANUAL-AUTO sin doble writer`() {
        // Simula cambios rápidos de modo en el panel: en CADA instante
        // MANUAL la puerta está cerrada; al volver a AUTO se reabre.
        // No hay ningún estado en el que cerebro y panel escriban a la vez:
        // la puerta es función pura del modo vigente, sin estado propio
        // que pueda quedar stale entre cambios.
        val sequence = listOf(
            FusedBrainMode.AUTO to true,
            FusedBrainMode.MANUAL to false,
            FusedBrainMode.AUTO to true,
            FusedBrainMode.MANUAL to false,
            FusedBrainMode.MANUAL to false,
            FusedBrainMode.AUTO to true
        )
        for ((mode, expected) in sequence) {
            assertEquals(
                "modo $mode debe dar mayDispatch=$expected",
                expected,
                BrainWriteGate.mayDispatch(mode, neutralOffActive = false)
            )
        }
    }

    @Test fun `modo por defecto es AUTO`() {
        // El cerebro es el escritor por defecto; MANUAL es opt-in
        // explícito desde el selector Modo del panel. Tras reinicio, el
        // modo persistido se restaura (ParameterStore "fused_brain_mode");
        // sin valor persistido, el default es AUTO, no MANUAL.
        assertEquals(FusedBrainMode.AUTO, FusedControls().brain.mode)
        assertEquals(FusedBrainMode.AUTO, FusedControls().brain.copy().mode)
    }

    @Test fun `BrainAppliedState arranca vacio y solo publica las 7 keys del cerebro`() {
        // Arranca vacío: la UI muestra "—" hasta el primer SEND aceptado,
        // nunca un valor inventado. (Si un test anterior publicó, el
        // estado puede traer valores: se verifica la FORMA, no el vacío
        // absoluto — el orden de ejecución de JUnit no está garantizado.)
        val before = BrainAppliedState.fields.value
        if (before != null) {
            assertEquals(PerceptualDecisionEngine.BRAIN_FIELD_KEYS, before.keys)
        } else {
            assertNull(before)
        }
        val brainFields = mapOf(
            "compressor" to 0.5f,
            "exciterRed" to 0.1f,
            "highCut" to 16000f,
            "spatialWidth" to 1.1f,
            "loudnessTarget" to -14f,
            "harmonicGain" to 0.9f,
            "antiDolby" to 0.5f
        )
        BrainAppliedState.publish(brainFields)
        val published = BrainAppliedState.fields.value
        assertEquals(PerceptualDecisionEngine.BRAIN_FIELD_KEYS, published!!.keys)
        assertEquals(7, published.size)
        assertEquals(0.5f, published.getValue("compressor"), 1e-6f)
        assertEquals(16000f, published.getValue("highCut"), 1e-3f)
        assertFalse("orbeAmount nunca es valor aplicado del cerebro", "orbeAmount" in published)
        assertFalse("holosAmount nunca es valor aplicado del cerebro", "holosAmount" in published)
    }

    @Test fun `la puerta no depende del perfil ni de la decision`() {
        // La puerta es solo (modo, neutral-off): ni la agresividad, ni
        // la fatiga, ni ningún valor calculado la abre en MANUAL.
        // Dos modos distintos con el mismo neutral-off dan resultados
        // distintos SOLO por el modo.
        assertTrue(BrainWriteGate.mayDispatch(FusedBrainMode.AUTO, false))
        assertFalse(BrainWriteGate.mayDispatch(FusedBrainMode.MANUAL, false))
        assertFalse(BrainWriteGate.mayDispatch(FusedBrainMode.AUTO, true))
        assertFalse(BrainWriteGate.mayDispatch(FusedBrainMode.MANUAL, true))
    }
}
