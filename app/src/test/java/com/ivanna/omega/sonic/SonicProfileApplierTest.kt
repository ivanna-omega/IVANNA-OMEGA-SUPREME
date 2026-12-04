// SonicProfileApplierTest.kt — Unit test de la puerta de confianza SONIC.
// (v2.5.523, orden de Esse 2026-12-04, vía real SONIC).
//
// La propuesta del servidor declara `profile_proposal.confidence`
// (0.0-1.0, soporte estadístico: min(1, duración/30s)). La puerta (e)
// del applier exige confidence ≥ 0.85 (≙ ≥ 25.5 s de audio); sin el campo,
// con un valor no finito, o por debajo del umbral, se rechaza fail-closed.
//
// ROBOLECTRIC OBLIGATORIO: validateConfidence lee org.json.JSONObject, que
// en los unit tests JVM sin Robolectric es el stub del android.jar
// (isReturnDefaultValues = true: el put no guarda nada, has devuelve
// false, getDouble devuelve 0.0) — con el stub, validateConfidence tira
// IllegalStateException PARA CUALQUIER entrada y los tests de "pasa"
// fallan mientras los de "rechaza" pasan por la razón equivocada
// (CI 525, job 145371823366). Mismo patrón que FusedControlsBridgeTest,
// RouteBDoctorTest y PerceptualStateDedupJsonTest.
package com.ivanna.omega.sonic

import org.json.JSONObject
import org.junit.Assert.assertThrows
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

@RunWith(RobolectricTestRunner::class)
class SonicProfileApplierTest {

    private fun proposalWithConfidence(confidence: Double?): JSONObject {
        val proposal = JSONObject()
        if (confidence != null) {
            // Un NaN/Infinity NUMÉRICO no cabe en un JSONObject real (AOSP
            // lo rechaza en put): en producción llega como string (Gson lo
            // stringifica, igual que en finiteDouble). Se pone como string
            // para ejercitar el isFinite de validateConfidence.
            if (confidence.isFinite()) proposal.put("confidence", confidence)
            else proposal.put("confidence", confidence.toString())
        }
        return proposal
    }

    @Test
    fun confidence_full_track_passes() {
        // 2112 real: 1239.95 s → confidence 1.0.
        SonicProfileApplier.validateConfidence(proposalWithConfidence(1.0))
    }

    @Test
    fun confidence_at_threshold_passes() {
        // 25.5 s exactos → 0.85 (umbral inclusive).
        SonicProfileApplier.validateConfidence(proposalWithConfidence(0.85))
    }

    @Test
    fun confidence_below_threshold_rejected() {
        // 10 s → 0.3333; 25 s → 0.8333; ambos bajo 0.85.
        assertThrows(IllegalStateException::class.java) {
            SonicProfileApplier.validateConfidence(proposalWithConfidence(10.0 / 30.0))
        }
        assertThrows(IllegalStateException::class.java) {
            SonicProfileApplier.validateConfidence(proposalWithConfidence(25.0 / 30.0))
        }
        // Justo por debajo del umbral.
        assertThrows(IllegalStateException::class.java) {
            SonicProfileApplier.validateConfidence(proposalWithConfidence(0.8499))
        }
    }

    @Test
    fun confidence_missing_rejected() {
        // Sin el campo: fail-closed (sin confianza declarada no se aplica).
        assertThrows(IllegalStateException::class.java) {
            SonicProfileApplier.validateConfidence(proposalWithConfidence(null))
        }
    }

    @Test
    fun confidence_non_finite_rejected() {
        // NaN e Infinity no son confianza válida.
        assertThrows(IllegalStateException::class.java) {
            SonicProfileApplier.validateConfidence(proposalWithConfidence(Double.NaN))
        }
        assertThrows(IllegalStateException::class.java) {
            SonicProfileApplier.validateConfidence(proposalWithConfidence(Double.POSITIVE_INFINITY))
        }
    }
}
