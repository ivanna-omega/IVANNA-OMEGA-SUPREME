package com.ivanna.omega.audio

import android.content.Context
import android.util.Log
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import kotlinx.serialization.KSerializer
import kotlinx.serialization.Serializable
import kotlinx.serialization.descriptors.PrimitiveKind
import kotlinx.serialization.descriptors.PrimitiveSerialDescriptor
import kotlinx.serialization.descriptors.SerialDescriptor
import kotlinx.serialization.encoding.Decoder
import kotlinx.serialization.encoding.Encoder
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive

/**
 * IvannaOmegaFile.kt — Cargador del formato IVANNA OMEGA (v2.5.473, feature).
 *
 * Un archivo IVANNA OMEGA es un JSON por canción: la rola se descarga, se
 * desmenuza (espectro, transitorios/tonales, sonoridad) y se convierte en
 * un archivo con su perfil; el motor lo lee y aplica el procesamiento de
 * esa rola. La rola queda etiquetada como "IVANNA OMEGA" igual que una
 * rola dice "Dolby Atmos" — formato propio, archivo propio, motor propio.
 *
 * Ejemplo real: `voodoo_child.ivanna.json` (Jimi Hendrix, Voodoo Child).
 *
 * Estructura:
 *   format: "IVANNA OMEGA" (exacto), format_version: "1.0" | "2.0"
 *   track, artist, source, duration_s
 *   fingerprint: huella medida (loudness/spectrum/transient_tonal/stereo)
 *     — informativa, no se aplica al DSP.
 *   engine: lo que sí se aplica al motor (orbe/holos/phi/volterra, EQ por
 *     banda, compresor, exciter, trim, structural_split).
 *   derivation: por qué cada ajuste (informativa).
 *
 * Reglas duras:
 *  - Fail-closed: si format != "IVANNA OMEGA" o format_version ∉ {"1.0", "2.0"},
 *    el parseo FALLA y no se aplica nada parcial. Lo mismo si el JSON
 *    está roto o si net_gain_db viola la Regla de Oro Matched-LUFS
 *    (|net| > 0.5 dB).
 *  - El parser y el mapeo son PUROS (sin Android): se unit-testean en JVM
 *    sin Robolectric. Solo [IvannaOmegaApplier] toca Context/DSP.
 *  - El mapeo conserva el estado vigente en todo lo que el archivo NO
 *    define (modo de salida, WFS, upmix, XTC, parallax, sala, cerebro…),
 *    igual que [ProfileManager.applyToDsp].
 *  - Sin uso, el cargador no cambia nada: no hay comportamiento nuevo en
 *    arranque ni en el perfil de arranque (BOOT_PROFILE sigue COMPLETO).
 *
 * Límites honestos (campos del archivo SIN slot en FusedControls/DSPState
 * hoy, se parsean y se guardan pero NO se aplican):
 *  - eq_bands_db: solo viajan las 4 bandas con slot (low/mid/high/
 *    presence); las otras 6 (sub, lowmid, highmid, air, ultra) quedan en
 *    la huella para uso futuro.
 *  - bed + objects[] (v2.0, 525): diseño espacial descriptivo, se valida
 *    la forma y se ignora en el DSP; el motor 2.5.525 no tiene slot por
 *    objeto; la cama y los objetos suenan a través del campo global
 *    ORBE/HOLOS (los montos orbe_amount/holos_amount del engine son lo
 *    que realmente suena). Un 1.0 también puede traerlos (2112).
 *
 * Resueltos en v2.5.522 (FORMATO .ivanna, ítems 11-12 de la auditoría 521):
 *  - structural_split.transient_amount/tonal_amount: el operador Split
 *    estructural YA existe en el DSP (fused/fused_split.hpp, HPSS por
 *    STFT) y viaja por FusedControls.split (Ruta A) y por el snapshot
 *    ABI v20 (Ruta B).
 *  - compressor.attack_ms/release_ms: DynamicsControls YA tiene slot
 *    (compAttackMs/compReleaseMs, defaults 5/100 ms = sonido de la 521).
 */

// ── Esquema del archivo ─────────────────────────────────────────────────────

@Serializable
data class IvannaOmegaCompressor(
    val threshold_db: Float = -12.0f,
    val ratio: Float = 2.0f,
    val attack_ms: Float = 10.0f,
    val release_ms: Float = 120.0f,
)

@Serializable
data class IvannaOmegaStructuralSplit(
    // v2.5.522: default 0.0 = sin split (fail-closed, diseño
    // STRUCTURAL_SPLIT_DISENO §4: default OFF; el bypass es bit-exacto).
    // Antes era 0.55: un archivo sin sección split habría encendido el
    // HPSS y cambiado el sonido respecto a la 521.
    val transient_amount: Float = 0.0f,
    val tonal_amount: Float = 1.0f,
    val transient_energy_ratio: Float = 0.0f,
    val tonal_energy_ratio: Float = 1.0f,
)

@Serializable
data class IvannaOmegaEngine(
    val orbe_amount: Float = 1.0f,
    val orbe_distance_m: Float = 0.35f,
    val holos_amount: Float = 1.0f,   // ATREVIDA 502 (directiva Esse 2026-11-24)
    val phi_amount: Float = 0.5f,
    val volterra_enabled: Boolean = true,
    val volterra_mix: Float = 0.55f,
    val eq_bands_db: Map<String, Float> = emptyMap(),
    val compressor: IvannaOmegaCompressor = IvannaOmegaCompressor(),
    // v2.5.525 (SONIC, ítem 4 exciter): CONGELADO en 0.0. El exciter
    // fusionado está verificado MUERTO en música (test host
    // test_exciter_fused_path: nulo 0.3-vs-0.0 de −67.65 dB, delta de
    // banda >3 kHz de −0.003 dB; el cableado está vivo — tono puro 4 kHz
    // da armónicos a −41.5 dBc — pero la regresión de fundamental se
    // come el residuo en banda ancha). El campo se sigue parseando y
    // validando (un archivo que lo declare carga igual), pero el mapeo
    // a FusedControls lo fija en 0.0 (ver toFusedControls) y el default
    // es 0.0. Motor intacto (HarmonicExciter + slot JNI vivos para un
    // futuro arreglo con pruebas psicoacústicas de IMD).
    val exciter_amount: Float = 0.0f,
    val trim_db: Float = 0.0f,
    val net_gain_db: Float = 0.0f,
    val structural_split: IvannaOmegaStructuralSplit = IvannaOmegaStructuralSplit(),
    // v2.5.523 (orden de Esse 2026-12-04, re-afinación 2112): los tres
    // valores que el perfil re-afinado necesita y que NO tenían camino
    // en formato 1.0 ni en la app 522. Defaults = sonido 522 (un archivo
    // viejo sin estos campos suena EXACTO como antes).
    // room_wet: wet de sala (0.22 = v1; 0.08 = re-afinado Fase A).
    val room_wet: Float = 0.22f,
    // brain_adaptation: adaptación NEURO·Ω (1.0 = v1; 0.3 = re-afinado).
    val brain_adaptation: Float = 1.0f,
    // tomega_enabled: interruptor TΩ (true = sonido 522; false = renders
    // de archivo casi transparentes, floor Fase A).
    val tomega_enabled: Boolean = true,
)

/**
 * `source` acepta string u objeto de metadatos: los 41 objetos v2.0
 * reales traen `source` como objeto ({provider, file, track_id, ...}) y
 * el campo se declaraba String — kotlinx tiraba JsonDecodingException en
 * TODOS los archivos reales (test realTomSawyerFileLoads). Un objeto se
 * reduce a su `file` si lo trae, si no a "". Al serializar sale siempre
 * string (el round-trip mergeWithCurrent → parse sigue válido).
 */
internal object SourceAsStringSerializer : KSerializer<String> {
    override val descriptor: SerialDescriptor =
        PrimitiveSerialDescriptor("IvannaOmegaFile.source", PrimitiveKind.STRING)

    override fun deserialize(decoder: Decoder): String {
        val element = decoder.decodeSerializableValue(JsonElement.serializer())
        return when (element) {
            is JsonPrimitive -> if (element.isString) element.content else ""
            is JsonObject -> (element["file"] as? JsonPrimitive)?.content ?: ""
            else -> ""
        }
    }

    override fun serialize(encoder: Encoder, value: String) {
        encoder.encodeString(value)
    }
}

@Serializable
data class IvannaOmegaFile(
    val format: String,
    val format_version: String,
    val track: String = "",
    val artist: String = "",
    @Serializable(with = SourceAsStringSerializer::class)
    val source: String = "",
    val duration_s: Double = 0.0,
    val fingerprint: JsonObject? = null,
    val engine: IvannaOmegaEngine = IvannaOmegaEngine(),
    val derivation: JsonObject? = null,
    // v2.0 (523): cama + objetos espaciales. SOLO diseño descriptivo:
    // el motor no tiene slot DSP por objeto; se validan y se ignoran
    // (ver validateSpatialItem). Un 1.0 también puede traerlos
    // (2112 reemitido): se validan igual si están presentes.
    val bed: JsonObject? = null,
    val objects: List<JsonObject>? = null,
) {
    /** Etiqueta para la UI: "Voodoo Child (Slight Return) — Jimi Hendrix". */
    val displayLabel: String
        get() = if (artist.isNotBlank()) "$track — $artist" else track
}

// ── Parser (puro, fail-closed) ──────────────────────────────────────────────

object IvannaOmegaFileParser {
    private const val TAG = "IvannaOmegaFile"
    const val EXPECTED_FORMAT = "IVANNA OMEGA"
    // Versión que emiten los perfiles derivados (SONIC): esquema 1.0
    // (engine sin objetos). Se conserva porque SonicProfileApplier la
    // usa al construir el perfil derivado.
    const val EXPECTED_VERSION = "1.0"
    /** Versiones aceptadas al cargar: 1.0 (engine) y 2.0 (engine + diseño espacial descriptivo). */
    val SUPPORTED_VERSIONS = setOf("1.0", "2.0")
    /** Tope de objetos espaciales por archivo (anti-GC/memoria): los reales usan 5. */
    const val MAX_SPATIAL_OBJECTS = 32

    /** Regla de Oro Matched-LUFS: ningún procesador entra con ganancia neta ≠ 0.0 dB. */
    const val MAX_NET_GAIN_DB = 0.5f

    private val json = Json {
        ignoreUnknownKeys = true
        coerceInputValues = true
        isLenient = false
    }

    /**
     * Parsea el texto de un .ivanna.json. Devuelve failure (sin aplicar
     * nada) si el JSON está roto, si no es formato IVANNA OMEGA, si la
     * versión no es la soportada, o si la ganancia neta viola Matched-LUFS.
     */
    fun parse(text: String): Result<IvannaOmegaFile> = runCatching {
        val file = json.decodeFromString<IvannaOmegaFile>(text)
        require(file.format == EXPECTED_FORMAT) {
            "Formato no es IVANNA OMEGA (viene '${file.format}')"
        }
        require(file.format_version in SUPPORTED_VERSIONS) {
            "Versión no soportada: '${file.format_version}' (se esperaban ${SUPPORTED_VERSIONS.sorted()})"
        }
        require(file.track.isNotBlank()) { "El archivo no trae rola (track vacío)" }
        val net = file.engine.net_gain_db
        require(net.isFinite() && kotlin.math.abs(net) <= MAX_NET_GAIN_DB) {
            "Ganancia neta $net dB viola Matched-LUFS (debe ser 0.0 dB)"
        }
        // Todos los números del engine deben ser finitos: un NaN/Infinity
        // en el JSON llegaría tal cual al DSP nativo y al daemon.
        val e = file.engine
        val nums = listOf(
            e.orbe_amount, e.orbe_distance_m, e.holos_amount, e.phi_amount,
            e.volterra_mix, e.exciter_amount, e.trim_db,
            e.compressor.threshold_db, e.compressor.ratio,
            e.compressor.attack_ms, e.compressor.release_ms,
            e.structural_split.transient_amount, e.structural_split.tonal_amount,
            e.room_wet, e.brain_adaptation, // v2.5.523: nuevos campos finitos.
        ) + e.eq_bands_db.values
        require(nums.all { it.isFinite() }) { "El engine trae valores no finitos (NaN/Infinity)" }
        // v2.0 (523): la cama y los objetos son diseño descriptivo — se
        // validan si están presentes (también en 1.0: el 2112 los trae)
        // y NUNCA se asignan a DSP. Un objeto malformado rechaza el
        // archivo entero (fail-closed), igual que un engine malformado.
        file.bed?.let { validateSpatialItem(it, "bed") }
        file.objects?.let { objs ->
            require(objs.size <= MAX_SPATIAL_OBJECTS) {
                "objects[] trae ${objs.size} objetos (tope $MAX_SPATIAL_OBJECTS)"
            }
            objs.forEachIndexed { i, obj -> validateSpatialItem(obj, "objects[$i]") }
        }
        if (file.format_version == "2.0" || file.objects != null || file.bed != null) {
            Log.w(TAG, "Perfil ${file.format_version} cargado: ${file.displayLabel} — " +
                "${file.objects?.size ?: 0} objetos + cama son SOLO diseño descriptivo; " +
                "el motor 2.5.525 no tiene slot DSP por objeto " +
                "(suenan por el campo global ORBE/HOLOS)")
        }
        Log.i(TAG, "Parse OK: ${file.displayLabel}")
        file
    }.onFailure { Log.e(TAG, "Parse fallido: ${it.message}") }

    /**
     * Valida UN ítem espacial (cama u objeto): forma y rangos, sin asignar
     * nada a DSP. Reglas fijadas por los 31 archivos reales (155 objetos +
     * 31 camas, verificados 2026-12-04 contra estas reglas, 0 errores):
     * el azimut es número o rango [min, max] (las guitarras y los sintes
     * usan rango en TODOS los archivos); el resto son números finitos en
     * rango. Cualquier violación rechaza el archivo.
     */
    private fun validateSpatialItem(item: JsonObject, path: String) {
        // v2.5.525 (fix CI 525, job 145191019102): `contentOrNull` NO
        // existe en kotlinx-serialization-json 1.11.0 (la versión fijada
        // por resolutionStrategy en app/build.gradle.kts) — sin subir la
        // librería. El equivalente exacto de su semántica (null solo para
        // JsonNull, content en lo demás) es takeIf + content.
        val id = (item["id"] as? JsonPrimitive)?.takeIf { it !is JsonNull }?.content
        require(!id.isNullOrBlank()) { "$path.id debe ser string no vacío" }
        val pos = item["position_3d"] as? JsonObject
            ?: throw IllegalArgumentException("$path.position_3d debe ser un objeto")
        val az = pos["azimuth_deg"]
            ?: throw IllegalArgumentException("$path.position_3d.azimuth_deg falta")
        when {
            az is JsonPrimitive && !az.isString -> {
                val v = az.content.toDoubleOrNull()
                    ?: throw IllegalArgumentException("$path azimut no numérico")
                require(v.isFinite() && v in -180.0..180.0) {
                    "$path azimut $v fuera de [-180, 180]"
                }
            }
            az is JsonArray -> {
                require(az.size == 2) { "$path azimut rango debe tener exactamente [min, max]" }
                val lo = (az[0] as? JsonPrimitive)?.content?.toDoubleOrNull()
                    ?: throw IllegalArgumentException("$path azimut rango no numérico")
                val hi = (az[1] as? JsonPrimitive)?.content?.toDoubleOrNull()
                    ?: throw IllegalArgumentException("$path azimut rango no numérico")
                require(lo.isFinite() && hi.isFinite()) {
                    "$path azimut rango no finito"
                }
                require(lo in -180.0..180.0 && hi in -180.0..180.0 && lo <= hi) {
                    "$path azimut rango [$lo, $hi] inválido"
                }
            }
            else -> throw IllegalArgumentException("$path azimut debe ser número o [min, max]")
        }
        val el: Double? = (pos["elevation_deg"] as? JsonPrimitive)?.content?.toDoubleOrNull()
        require(el != null && el.isFinite() && el in -90.0..90.0) {
            "$path elevación fuera de [-90, 90]"
        }
        val d: Double? = (pos["distance_m"] as? JsonPrimitive)?.content?.toDoubleOrNull()
        require(d != null && d.isFinite() && d > 0.0 && d <= 2.0) {
            "$path distancia fuera de (0, 2.0] m"
        }
        val spread: Double? = (item["spread_deg"] as? JsonPrimitive)?.content?.toDoubleOrNull()
        require(spread != null && spread.isFinite() && spread in 0.0..360.0) {
            "$path spread fuera de [0, 360]"
        }
        // v2.5.525 (fix CI 525, job 145271797940): el fix ee990d00 solo
        // cubrió :221 y :263; el mismo `doubleOrNull` inexistente seguía
        // en az/lo/hi/el/d/spread y la línea de gain llevaba `?.content.`
        // sin `?` (String? no admite llamada directa). Mismo patrón en
        // todos los sitios: `?.content?.toDoubleOrNull()`; lo/hi SIN
        // `Double?` explicito (el Elvis lanza y el tipo se infiere
        // `Double` no-nulo; con `Double?` :247/:250 no compilaban).
        // v2.5.525 (fix CI 525, job 145191019102): el compilador 2.4.21
        // resolvía `gain` como Any en esta línea (`isFinite` sin
        // resolver, `contains` con mismatch Any vs Double) aunque el
        // patrón es idéntico al de elevation/distance/spread, que sí
        // compilan. Tipo explícito Double? + comparaciones explícitas
        // en vez de `in` sobre el rango, y `content.toDoubleOrNull()`
        // en vez de `doubleOrNull` (ese accesor lo implementa así:
        // mismo parseo, mismos archivos aceptados/rechazados).
        val gainDb: Double? = (item["gain_db"] as? JsonPrimitive)?.content?.toDoubleOrNull()
        require(gainDb != null && gainDb.isFinite() && gainDb >= -12.0 && gainDb <= 12.0) {
            "$path gain_db fuera de [-12, 12]"
        }
        // gain_status / position_status / name / derived_from / render:
        // texto libre informativo; no se valida su contenido (valores
        // futuros no deben romper el parseo). La ganancia y la posición
        // NO se aplican: gain_status es "unsupported" en los 31 reales.
    }
}

// ── Mapeo engine → FusedControls / DSPState (puro) ──────────────────────────

/** Banda EQ del archivo → slot tonal con el que viaja (las otras 6 quedan en la huella). */
private fun IvannaOmegaEngine.eqBand(name: String): Float? =
    eq_bands_db[name]?.takeIf { it.isFinite() }

/**
 * Aplica el engine del archivo sobre el [FusedControls] vigente.
 * Lo que el archivo NO define se conserva del estado vigente (mismo
 * criterio que ProfileManager.applyToDsp). El resultado pasa por .clamp().
 */
fun IvannaOmegaFile.toFusedControls(current: FusedControls): FusedControls {
    val e = engine
    return FusedControls(
        spatial = current.spatial.copy(
            amount = e.orbe_amount,
            distanceM = e.orbe_distance_m,
        ),
        field = current.field.copy(
            amount = e.holos_amount,
            phiAmount = e.phi_amount,
        ),
        listenerRoom = current.listenerRoom.copy(
            // v2.5.523: room_wet YA tiene slot (slot 23 JNI) y slider
            // "Wet RIR" en la app; el archivo ahora lo define.
            roomWet = e.room_wet,
        ),
        transducer = current.transducer.copy(
            correction = if (e.volterra_enabled) e.volterra_mix else 0.0f,
        ),
        tonal = current.tonal.copy(
            trimDb = e.trim_db,
            lowDb = e.eqBand("low_60_120") ?: current.tonal.lowDb,
            midDb = e.eqBand("mid_500_1k") ?: current.tonal.midDb,
            highDb = e.eqBand("high_2k_4k") ?: current.tonal.highDb,
            presenceDb = e.eqBand("presence_4k_8k") ?: current.tonal.presenceDb,
        ),
        dynamics = current.dynamics.copy(
            compThresholdDb = e.compressor.threshold_db,
            compRatio = e.compressor.ratio,
            // v2.5.522: attack/release YA tienen slot (defaults 5/100 ms).
            compAttackMs = e.compressor.attack_ms,
            compReleaseMs = e.compressor.release_ms,
            // v2.5.525 (SONIC, ítem 4 exciter): CONGELADO en 0.0 — el
            // campo del archivo se parsea pero NO se aplica (ver
            // exciter_amount). El motor (HarmonicExciter vía
            // FusedDynamics) queda intacto y con su slot vivo.
            exciter = 0.0f,
        ),
        // v2.5.522: el split estructural YA existe en el DSP (HPSS).
        split = current.split.copy(
            transientAmount = e.structural_split.transient_amount,
            tonalAmount = e.structural_split.tonal_amount,
        ),
        brain = current.brain.copy(
            // v2.5.523: brain_adaptation YA tiene slot (slot 43 JNI) y
            // slider "Adaptación" en la app; el archivo ahora lo define.
            adaptation = e.brain_adaptation,
        ),
        // v2.5.523: interruptor TΩ (slot 68 JNI).
        tOmegaEnabled = e.tomega_enabled,
    ).clamp()
}

/**
 * Aplica el engine del archivo sobre el [DSPState] vigente (misma vía que
 * applyToDsp: el DSPState se actualiza y se empuja con pushToNative).
 * master se conserva: el trim del archivo va al tonal fusionado, no a una
 * ganancia oculta en DSPState.
 */
fun IvannaOmegaFile.toDspState(current: DSPState): DSPState {
    val e = engine
    return current.copy(
        // NOTA 525 (ítem 4 exciter): este `wet` es el wet LEGACY de
        // DSPState (motor viejo, vía pushToNative), NO el exciter
        // fusionado (dynamics.exciter). El congelado en 0.0 cubre solo
        // el exciter fusionado (medido muerto); el legacy no se midió
        // y no se toca — su comportamiento queda como estaba.
        wet = e.exciter_amount,
        low = e.eqBand("low_60_120") ?: current.low,
        mid = e.eqBand("mid_500_1k") ?: current.mid,
        high = e.eqBand("high_2k_4k") ?: current.high,
        presence = e.eqBand("presence_4k_8k") ?: current.presence,
        compThreshold = e.compressor.threshold_db,
        compRatio = e.compressor.ratio,
    )
}

// ── Aplicador (Android: Context + DSP, misma vía que applyToDsp) ────────────

/**
 * Aplica un archivo IVANNA OMEGA ya parseado al motor:
 *   FusedControls → safeSetFusedControls (Ruta A + daemon Ruta B) + save
 *   DSPState → onDspUpdated + pushToNative
 *   Etiqueta del archivo → ParameterStore (la UI la muestra en CONTROL).
 *
 * Fail-closed: si algo falla, devuelve false y loguea; no se deja un
 * estado a medias sin avisar (el fused y el DSPState se construyen
 * primero, puros, y solo después se aplican).
 */
object IvannaOmegaApplier {
    private const val TAG = "IvannaOmegaApplier"

    fun apply(
        context: Context,
        file: IvannaOmegaFile,
        currentDsp: DSPState,
        onDspUpdated: (DSPState) -> Unit,
    ): Boolean {
        return try {
            val store = ParameterStore(context)
            val currentFused = runCatching { store.loadFusedControls() }.getOrNull()
                ?: FusedControls()
            // Construcción pura primero (sin efectos secundarios).
            val newFused = file.toFusedControls(currentFused)
            val newDsp = file.toDspState(currentDsp)
            // Aplicación: misma vía que ProfileManager.applyToDsp.
            onDspUpdated(newDsp)
            runCatching { newDsp.pushToNative() }
                .onFailure { Log.e(TAG, "pushToNative: $it") }
            // v2.5.531 (§3.2.3): aplicar un archivo .ivanna ES aplicar un
            // perfil: sube la generación (profileApplied = true) para que
            // el daemon sepa que cambió el perfil. También cubre a
            // SonicProfileApplier, que aplica por esta vía.
            FusedControlsBridge.safeSetFusedControls(newFused, profileApplied = true)
            store.saveFusedControls(newFused)
            store.setOmegaFileLabel(file.displayLabel)
            Log.i(TAG, "Aplicado archivo IVANNA OMEGA: ${file.displayLabel}")
            true
        } catch (t: Throwable) {
            Log.e(TAG, "No se pudo aplicar el archivo: ${t.message}", t)
            false
        }
    }
}

