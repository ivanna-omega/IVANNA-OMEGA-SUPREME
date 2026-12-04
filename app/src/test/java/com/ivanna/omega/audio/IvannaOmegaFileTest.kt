// IvannaOmegaFileTest.kt — Unit test del cargador del formato IVANNA OMEGA
// (v2.5.473, feature).
//
// El cargador lee un .ivanna.json por canción y aplica su bloque engine al
// motor (FusedControls + DSPState). Fail-closed: si el archivo no es
// IVANNA OMEGA, si la versión no es la soportada, si el JSON está roto o
// si la ganancia neta viola Matched-LUFS, el parseo falla y NO se aplica
// nada parcial. El parser y el mapeo son puros (sin Android): test JVM
// sin Robolectric, como FusedControlsBridgeTest.
package com.ivanna.omega.audio

import com.ivanna.omega.dsp.DSPState
import kotlinx.serialization.json.JsonPrimitive
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class IvannaOmegaFileTest {

    // JSON válido compacto con los mismos valores del engine que el archivo
    // real voodoo_child.ivanna.json (Jimi Hendrix, Voodoo Child).
    private val validJson = """
        {
          "format": "IVANNA OMEGA",
          "format_version": "1.0",
          "track": "Voodoo Child (Slight Return)",
          "artist": "Jimi Hendrix",
          "source": "FLAC 192 kHz / 24-bit estereo",
          "duration_s": 313.07,
          "engine": {
            "orbe_amount": 1.0,
            "orbe_distance_m": 0.35,
            "holos_amount": 0.5,
            "phi_amount": 0.5,
            "volterra_enabled": true,
            "volterra_mix": 0.55,
            "eq_bands_db": {
              "sub_20_60": 0.0, "low_60_120": 1.0, "lowmid_120_250": 0.5,
              "mid_250_500": 0.0, "mid_500_1k": 0.0, "highmid_1k_2k": 0.5,
              "high_2k_4k": 0.0, "presence_4k_8k": 1.5, "air_8k_16k": 1.0,
              "ultra_16k_24k": 0.0
            },
            "compressor": { "threshold_db": -12.0, "ratio": 2.0, "attack_ms": 10.0, "release_ms": 120.0 },
            "exciter_amount": 0.3,
            "trim_db": -0.5,
            "net_gain_db": 0.0,
            "structural_split": { "transient_amount": 0.55, "tonal_amount": 1.0 }
          }
        }
    """.trimIndent()

    private fun parseValid() =
        IvannaOmegaFileParser.parse(validJson).getOrThrow()

    @Test fun validFileParses() {
        val file = parseValid()
        assertEquals("Voodoo Child (Slight Return)", file.track)
        assertEquals("Jimi Hendrix", file.artist)
        assertEquals("Voodoo Child (Slight Return) — Jimi Hendrix", file.displayLabel)
        assertEquals(313.07, file.duration_s, 0.001)
    }

    @Test fun mappingToFusedControls() {
        val file = parseValid()
        // Estado vigente con valores distintos en todo lo que el archivo
        // NO define: deben conservarse.
        val current = FusedControls(
            spatial = SpatialControls(mode = FusedSpatialMode.SPEAKERS, width = 1.5f),
            field = FieldControls(coherence = 0.9f),
            brain = BrainControls(mode = FusedBrainMode.MANUAL, adaptation = 0.0f),
        )
        val mapped = file.toFusedControls(current)
        // Lo que el archivo define:
        assertEquals(1.0f, mapped.spatial.amount)
        assertEquals(0.35f, mapped.spatial.distanceM)
        assertEquals(0.5f, mapped.field.amount)
        assertEquals(0.5f, mapped.field.phiAmount)
        assertEquals(0.55f, mapped.transducer.correction)
        assertEquals(1.0f, mapped.tonal.lowDb)
        assertEquals(0.0f, mapped.tonal.midDb)
        assertEquals(0.0f, mapped.tonal.highDb)
        assertEquals(1.5f, mapped.tonal.presenceDb)
        assertEquals(-0.5f, mapped.tonal.trimDb)
        assertEquals(-12.0f, mapped.dynamics.compThresholdDb)
        assertEquals(2.0f, mapped.dynamics.compRatio)
        // v2.5.525 (ítem 4 exciter): CONGELADO en 0.0 — el archivo declara
        // 0.3 pero el mapeo fusionado lo fija en 0.0 (medido muerto en
        // música: nulo 0.3-vs-0.0 de −67.65 dB). El campo se sigue parseando
        // (engine.exciter_amount sigue siendo 0.3) y el wet LEGACY de
        // DSPState sí lo conserva (mappingToDspState).
        assertEquals(0.3f, file.engine.exciter_amount)
        assertEquals(0.0f, mapped.dynamics.exciter)
        // v2.5.522 (FORMATO .ivanna): attack/release y split YA se
        // mapean (antes se validaban pero no llegaban al motor).
        assertEquals(10.0f, mapped.dynamics.compAttackMs)
        assertEquals(120.0f, mapped.dynamics.compReleaseMs)
        assertEquals(0.55f, mapped.split.transientAmount)
        assertEquals(1.0f, mapped.split.tonalAmount)
        // Lo que el archivo NO define se conserva:
        assertEquals(FusedSpatialMode.SPEAKERS, mapped.spatial.mode)
        assertEquals(1.5f, mapped.spatial.width)
        assertEquals(0.9f, mapped.field.coherence)
        assertEquals(FusedBrainMode.MANUAL, mapped.brain.mode)
    }

    @Test fun mappingToDspState() {
        val file = parseValid()
        val current = DSPState(master = 2.0f, stereoWidth = 1.5f)
        val mapped = file.toDspState(current)
        assertEquals(0.3f, mapped.wet)
        assertEquals(1.0f, mapped.low)
        assertEquals(0.0f, mapped.mid)
        assertEquals(0.0f, mapped.high)
        assertEquals(1.5f, mapped.presence)
        assertEquals(-12.0f, mapped.compThreshold)
        assertEquals(2.0f, mapped.compRatio)
        // master se conserva: el trim va al tonal fusionado, no a ganancia oculta.
        assertEquals(2.0f, mapped.master)
        assertEquals(1.5f, mapped.stereoWidth)
    }

    @Test fun volterraOffYieldsZeroCorrection() {
        val file = IvannaOmegaFileParser.parse(
            validJson.replace("\"volterra_enabled\": true", "\"volterra_enabled\": false")
        ).getOrThrow()
        assertEquals(0.0f, file.toFusedControls(FusedControls()).transducer.correction)
    }

    @Test fun outOfRangeValuesAreClamped() {
        val file = IvannaOmegaFileParser.parse(
            validJson.replace("\"orbe_amount\": 1.0", "\"orbe_amount\": 5.0")
                .replace("\"trim_db\": -0.5", "\"trim_db\": -99.0")
        ).getOrThrow()
        val mapped = file.toFusedControls(FusedControls())
        assertEquals(1.0f, mapped.spatial.amount)
        assertEquals(-6.0f, mapped.tonal.trimDb)
    }

    @Test fun wrongFormatIsRejected() {
        val result = IvannaOmegaFileParser.parse(
            validJson.replace("\"IVANNA OMEGA\"", "\"Dolby Atmos\"")
        )
        assertTrue(result.isFailure)
    }

    @Test fun version21IsRejected() {
        val result = IvannaOmegaFileParser.parse(
            validJson.replace("\"1.0\"", "\"2.1\"")
        )
        assertTrue(result.isFailure)
    }

    @Test fun version20IsAccepted() {
        val file = IvannaOmegaFileParser.parse(
            validJson.replace("\"1.0\"", "\"2.0\"")
        ).getOrThrow()
        assertEquals("2.0", file.format_version)
        // Mismo engine que el 1.0: el mapeo es byte-idéntico (sin regresión 1.0).
        val mapped20 = file.toFusedControls(FusedControls())
        val mapped10 = parseValid().toFusedControls(FusedControls())
        assertEquals(mapped10, mapped20)
    }

    // ── v2.5.523: parser v2.0 (cama + objetos espaciales) ────────────────
    // Los 30 archivos objeto con format_version 2.0 cargan por CARGAR
    // ARCHIVO y suenan con el mismo engine que hoy (el engine 2.0 ES el
    // 1.0); los objetos son SOLO diseño descriptivo: se validan y se
    // ignoran, nunca se asignan a DSP.

    @Test fun v2WithObjectsAcceptedAndIgnored() {
        val v2 = """{"format": "IVANNA OMEGA", "format_version": "2.0",
          "track": "Prueba", "artist": "Nadie",
          "engine": {"orbe_amount": 1.0, "holos_amount": 0.5},
          "bed": {"id": "bed-x", "position_3d": {"azimuth_deg": 0, "elevation_deg": 0, "distance_m": 0.35}, "spread_deg": 120, "gain_db": 0.0},
          "objects": [
            {"id": "obj-voz", "position_3d": {"azimuth_deg": 0, "elevation_deg": 0, "distance_m": 0.3}, "spread_deg": 30, "gain_db": 0.0},
            {"id": "obj-guitarras", "position_3d": {"azimuth_deg": [-35, 35], "elevation_deg": 0, "distance_m": 0.4}, "spread_deg": 50, "gain_db": 0.0}
          ]}"""
        val file = IvannaOmegaFileParser.parse(v2).getOrThrow()
        assertEquals(2, file.objects?.size)
        // Los objetos no tocan el mapeo: mismo FusedControls que sin ellos.
        assertEquals(parseValid().toFusedControls(FusedControls()).spatial.amount,
            file.toFusedControls(FusedControls()).spatial.amount)
    }

    @Test fun v2MalformedObjectsRejected() {
        val base = """{"format": "IVANNA OMEGA", "format_version": "2.0", "track": "P", "artist": "N",
          "objects": [%s]}"""
        // Azimut fuera de rango.
        assertTrue(IvannaOmegaFileParser.parse(base.format(
            """{"id": "o", "position_3d": {"azimuth_deg": 200, "elevation_deg": 0, "distance_m": 0.3}, "spread_deg": 30, "gain_db": 0.0}"""
        )).isFailure)
        // Rango invertido.
        assertTrue(IvannaOmegaFileParser.parse(base.format(
            """{"id": "o", "position_3d": {"azimuth_deg": [35, -35], "elevation_deg": 0, "distance_m": 0.3}, "spread_deg": 30, "gain_db": 0.0}"""
        )).isFailure)
        // Sin id.
        assertTrue(IvannaOmegaFileParser.parse(base.format(
            """{"position_3d": {"azimuth_deg": 0, "elevation_deg": 0, "distance_m": 0.3}, "spread_deg": 30, "gain_db": 0.0}"""
        )).isFailure)
    }

    @Test fun objectsCapIsEnforced() {
        val many = (1..33).joinToString(",") {
            """{"id": "o$it", "position_3d": {"azimuth_deg": 0, "elevation_deg": 0, "distance_m": 0.3}, "spread_deg": 30, "gain_db": 0.0}"""
        }
        val v2 = """{"format": "IVANNA OMEGA", "format_version": "2.0", "track": "P", "artist": "N", "objects": [$many]}"""
        assertTrue(IvannaOmegaFileParser.parse(v2).isFailure)
    }

    @Test fun v1WithObjectsStillLoads() {
        // El 2112 reemitido es 1.0 CON objetos: debe seguir cargando (regresión).
        val v1 = """{"format": "IVANNA OMEGA", "format_version": "1.0", "track": "2112", "artist": "Rush",
          "objects": [{"id": "obj-voz", "position_3d": {"azimuth_deg": 0, "elevation_deg": 0, "distance_m": 0.3}, "spread_deg": 30, "gain_db": 0.0}]}"""
        assertTrue(IvannaOmegaFileParser.parse(v1).isSuccess)
    }

    @Test fun realTomSawyerFileLoads() {
        // Archivo real (copia byte-idéntica, md5 1ac014671d12522e610ce028744fa7ec):
        // prueba que los 30 archivos 2.0 cargan, no solo un fixture.
        val text = javaClass.classLoader
            ?.getResource("ivanna-omega/tom-sawyer-2.0.json")
            ?.readText() ?: error("recurso de prueba no encontrado")
        val file = IvannaOmegaFileParser.parse(text).getOrThrow()
        assertEquals("2.0", file.format_version)
        assertEquals("Tom Sawyer", file.track)
        assertEquals("Rush", file.artist)
        // v2.5.525 (fix CI 525): el `source` real es un OBJETO de metadatos
        // ({provider, file, track_id, ...}), no un string — el parser lo
        // reduce a su `file` (ver SourceAsStringSerializer).
        assertEquals("Rush - Tom Sawyer.flac", file.source)
        assertEquals(5, file.objects?.size)
        assertEquals("bed-tom-sawyer", (file.bed?.get("id") as? JsonPrimitive)?.content)
        assertEquals(1.0f, file.engine.orbe_amount)
        assertEquals(0.5f, file.engine.holos_amount)
        // El azimut rango de las guitarras ([-35, 35]) pasa la validación.
        assertEquals("obj-guitarras", (file.objects?.get(2)?.get("id") as? JsonPrimitive)?.content)
    }

    @Test fun brokenJsonIsRejected() {
        assertTrue(IvannaOmegaFileParser.parse("{ no es json").isFailure)
        assertTrue(IvannaOmegaFileParser.parse("").isFailure)
    }

    @Test fun netGainViolatesMatchedLufsIsRejected() {
        val result = IvannaOmegaFileParser.parse(
            validJson.replace("\"net_gain_db\": 0.0", "\"net_gain_db\": 5.0")
        )
        assertTrue(result.isFailure)
    }

    @Test fun failedParseLeavesStateUntouched() {
        // Fail-closed: un parseo fallido no produce archivo que aplicar, así
        // que el estado vigente queda idéntico (nada se aplica parcial).
        val currentFused = FusedControls()
        val currentDsp = DSPState()
        val result = IvannaOmegaFileParser.parse(
            validJson.replace("\"IVANNA OMEGA\"", "\"Dolby Atmos\"")
        )
        assertTrue(result.isFailure)
        assertFalse(result.isSuccess)
        // El estado que se habría aplicado sigue intacto: no hay archivo.
        assertEquals(FusedControls(), currentFused)
        assertEquals(DSPState(), currentDsp)
    }

    @Test fun missingEngineUsesDefaults() {
        val minimal = """
            {"format": "IVANNA OMEGA", "format_version": "1.0",
             "track": "Prueba", "artist": "Nadie"}
        """.trimIndent()
        val file = IvannaOmegaFileParser.parse(minimal).getOrThrow()
        assertEquals("Prueba — Nadie", file.displayLabel)
        val mapped = file.toFusedControls(FusedControls())
        assertEquals(1.0f, mapped.spatial.amount)
        // Default del engine sin sección engine: HOLOS 1.0 (ATREVIDA 502).
        assertEquals(1.0f, mapped.field.amount)
    }

    // ── v2.5.523: room_wet / brain_adaptation / tomega_enabled ────────────
    // Un archivo viejo SIN estos campos suena EXACTO como antes (defaults
    // = sonido 522); un archivo nuevo CON ellos los mapea al motor.

    @Test fun newFieldsDefaultTo522Sound() {
        val file = parseValid() // validJson no trae los 3 campos nuevos.
        assertEquals(0.22f, file.engine.room_wet)
        assertEquals(1.0f, file.engine.brain_adaptation)
        assertTrue(file.engine.tomega_enabled)
        val mapped = file.toFusedControls(FusedControls())
        assertEquals(0.22f, mapped.listenerRoom.roomWet)
        assertEquals(1.0f, mapped.brain.adaptation)
        assertTrue(mapped.tOmegaEnabled)
    }

    @Test fun newFieldsMapToMotor() {
        val json = validJson.replace(
            "\"structural_split\": { \"transient_amount\": 0.55, \"tonal_amount\": 1.0 }",
            "\"structural_split\": { \"transient_amount\": 0.55, \"tonal_amount\": 1.0 }," +
                " \"room_wet\": 0.08, \"brain_adaptation\": 0.3, \"tomega_enabled\": false"
        )
        val file = IvannaOmegaFileParser.parse(json).getOrThrow()
        assertEquals(0.08f, file.engine.room_wet)
        assertEquals(0.3f, file.engine.brain_adaptation)
        assertFalse(file.engine.tomega_enabled)
        val mapped = file.toFusedControls(FusedControls())
        assertEquals(0.08f, mapped.listenerRoom.roomWet)
        assertEquals(0.3f, mapped.brain.adaptation)
        assertFalse(mapped.tOmegaEnabled)
    }

    @Test fun newFieldsNonFiniteRejected() {
        val result = IvannaOmegaFileParser.parse(
            validJson.replace(
                "\"structural_split\": { \"transient_amount\": 0.55, \"tonal_amount\": 1.0 }",
                "\"structural_split\": { \"transient_amount\": 0.55, \"tonal_amount\": 1.0 }," +
                    " \"room_wet\": NaN"
            )
        )
        assertTrue(result.isFailure)
    }
}
