package com.ivanna.omega.sonic

import android.content.Context
import android.util.Log
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.audio.IvannaOmegaApplier
import com.ivanna.omega.audio.IvannaOmegaCompressor
import com.ivanna.omega.audio.IvannaOmegaEngine
import com.ivanna.omega.audio.IvannaOmegaFile
import com.ivanna.omega.audio.IvannaOmegaFileParser
import com.ivanna.omega.audio.IvannaOmegaStructuralSplit
import com.ivanna.omega.audio.IvannaRetuneRule
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import org.json.JSONObject

/**
 * SonicProfileApplier — aplica al motor real el perfil derivado por SONIC.
 *
 * SOLO SE LLAMA POR ACCIÓN EXPLÍCITA DEL USUARIO (botón Aplicar en la UI).
 * El servidor SONIC NUNCA invoca esta función por sí solo: la propuesta del
 * servidor trae siempre `auto_apply == false` y la guarda (b) lo exige; si
 * el servidor algún día lo pusiera en `true`, la aplicación se rechaza.
 * No hay auto-aplicación, no hay sondeo que aplique, no hay llamada en
 * arranque: sin el toque del usuario, nada de esto corre.
 *
 * VÍA REAL (la misma que usa la app para un .ivanna.json cargado por el
 * usuario, [ControlTabScreen.kt:133-137](app/src/main/java/com/ivanna/omega/ui/ControlTabScreen.kt)):
 *   1. [IvannaOmegaFileParser.parse] — fail-closed (formato, versión,
 *      ganancia neta Matched-LUFS, valores finitos).
 *   1b. [IvannaRetuneRule.retune] — SOLO si el llamador trae el déficit
 *      de aire MEDIDO (`airDeficitDb`): el perfil fusionado se re-afina
 *      (topes + presence/LOW a neto 0 + exciter 0.0) ANTES de serializar
 *      y validar. Sin déficit medido no se re-afina. La regla vive aquí,
 *      en el pipeline de perfiles (v2.5.525, ítem 5); la carga de archivo
 *      manual (ControlTabScreen) no re-afina porque la app no mide el
 *      déficit ahí — la Fase B pasa por aquí con el déficit medido.
 *   2. [IvannaOmegaApplier.apply] — FusedControls + DSPState, `pushToNative()`,
 *      `FusedControlsBridge.safeSetFusedControls`, guardado y etiqueta.
 *   No se llama al motor directo por JNI ni se inventa una vía nueva.
 *
 * POR QUÉ NO LAS OTRAS VÍAS LEÍDAS:
 * - [com.ivanna.omega.organism.ProfileApplier.apply]/`applyAndCommit` es la
 *   vía MuseLink/Organismo: su validador exige el esquema completo del
 *   .ivanna.json (fingerprint ERB con `mean_coherence` /
 *   `spectral_error_rms_db` / `erb_bands_measured` / `detected_issues`,
 *   los 12 campos de `engine`, `derivation` con 5 claves). SONIC solo mide
 *   EQ 4 bandas + threshold y no puede fabricar esa huella; un perfil
 *   SONIC sería rechazado ahí por diseño, no por error.
 * - [com.ivanna.omega.audio.ProfileManager.applyProfile] es la vía legacy:
 *   solo toca gain/exciter/eqGain/width/ruta/antiDolby del AudioEngine;
 *   NO aplica el EQ por banda ni los FusedControls. La ruta completa del
 *   ProfileManager es `applyToDsp`, que es justo lo que
 *   [IvannaOmegaApplier.apply] ya hace por el camino del .ivanna.json.
 *
 * MERGE CON EL ESTADO VIGENTE: el `derived_profile` de SONIC es un parche
 * parcial (solo lo medido). Un .ivanna.json parcial aplicado tal cual
 * pisaría ORBE/HOLOS/Phi/Volterra/exciter/trim/compresor/split con los
 * defaults del data class. Por eso aquí se construye el archivo COMPLETO
 * rellenando todo lo NO medido con los [FusedControls] vigentes
 * ([ParameterStore.loadFusedControls], lo mismo que lee
 * [IvannaOmegaApplier.apply]) y solo se sustituyen el EQ 4 bandas y el
 * threshold del compresor por los valores SONIC. El archivo construido se
 * serializa y se vuelve a pasar por [IvannaOmegaFileParser.parse], así la
 * puerta fail-closed del parser (ganancia neta, finitos) valida también
 * el merge antes de tocar el motor.
 *
 * GUARDA fail-closed (todo debe cumplirse; si algo falla se lanza
 * [IllegalStateException] con el motivo y NO se aplica nada):
 *   (a) `result["profile_proposal"]["apply_eligible"] == true`;
 *   (b) `proposal["auto_apply"] == false` (y presente: sin el campo no se
 *       puede confirmar el contrato del servidor);
 *   (c) `result["measurement_status"] == "measured"`;
 *   (d) `derived_profile` presente, con `schema ==
 *       "ivanna.sonic.derived_profile.v1"` y `partial == true`, con
 *       provenance cuyo sha256 es igual (sin distinguir mayúsculas) al
 *       sha256 del trabajo, y con SOLO los campos que SONIC mide: `eq_db`
 *       (las 4 bandas con slot, nombres cortos del servidor: low, mid,
 *       high, presence), `compressor_threshold_dbfs`, `provenance` y
 *       `track` (etiqueta opcional, no se aplica al motor). Cualquier otro
 *       campo — orbe, holos, phi, volterra, exciter, trim, split, ratio,
 *       attack/release, bandas sin slot (sub, lowmid, highmid, air,
 *       ultra) — lo rechaza.
 *   Además: las 4 bandas son obligatorias, finitas y dentro del clamp
 *   SONIC ±2 dB; el threshold es finito y está en [-60, 0] dB; la suma
 *   del EQ (ganancia neta del parche) está en ±0.5 dB (regla Matched-LUFS;
 *   el parser la vuelve a exigir).
 *
 * Hilo: función síncrona (la vía de aplicación es síncrona). Lee
 * [ParameterStore] y empuja al DSP: llamarla desde `Dispatchers.IO`,
 * nunca desde el hilo principal — igual que el cargador de
 * ControlTabScreen. Tras un `true`, el llamador debe re-leer los
 * controles fusionados (`ParameterStore.loadFusedControls()`) como hace
 * ControlTabScreen, porque el motor ya cambió.
 */
object SonicProfileApplier {
    private const val TAG = "SonicProfileApplier"

    /** Clamp SONIC de la regla validada en 2112 (README ivanna-sonic). */
    private const val MAX_SONIC_EQ_DB = 2.0

    /** Confianza mínima de la propuesta (orden de Esse 2026-12-04, vía
     *  real SONIC): el servidor emite `profile_proposal.confidence`
     *  (0.0-1.0, soporte estadístico de la medición: min(1, duración/30s)).
     *  Menos de 0.85 (≙ < 25.5 s de audio) se rechaza fail-closed. Si el
     *  campo falta o no es finito, también se rechaza (sin confianza
     *  declarada no se aplica nada). */
    private const val MIN_SONIC_CONFIDENCE = 0.85

    /** Esquema del derived_profile que emite el servidor
     *  (`ivanna.sonic.derived_profile.v1`, analyzer.py). */
    private const val DERIVED_SCHEMA = "ivanna.sonic.derived_profile.v1"

    /** Bandas EQ con slot en el motor: nombre CORTO del servidor → nombre
     *  del slot del perfil. Mapeo por RANGO, no por nombre: el "high" del
     *  servidor es 2–4 kHz y el "presence" es 4–8 kHz. */
    private val SONIC_EQ_SLOTS = mapOf(
        "low" to "low_60_120",
        "mid" to "mid_500_1k",
        "high" to "high_2k_4k",
        "presence" to "presence_4k_8k"
    )

    /** Claves permitidas en la raíz de `derived_profile` (forma del servidor). */
    private val DERIVED_ALLOWED_KEYS = setOf(
        "schema", "partial", "eq_db", "compressor_threshold_dbfs", "provenance", "track"
    )

    private val json = Json { ignoreUnknownKeys = true }

    /** Parche SONIC ya validado por la guarda; solo lo medido. */
    private data class SonicPatch(
        val eqBandsDb: Map<String, Float>,
        val thresholdDb: Float,
        val track: String
    )

    /**
     * Aplica el perfil derivado del trabajo SONIC terminado.
     *
     * @param context contexto (para [ParameterStore] e
     *   [IvannaOmegaApplier.apply]); se usa `applicationContext` para la
     *   lectura del estado vigente.
     * @param job el JSONObject que devuelve
     *   [SonicAnalysisCoordinator.analyze] (el trabajo con `status ==
     *   "done"`; su `result` lleva `measurement_status`, `sha256` y
     *   `profile_proposal`).
     * @param currentDsp el [DSPState] vigente (el `dsp.value` de la UI).
     * @param onDspUpdated callback con el nuevo [DSPState] (asignar a
     *   `dsp.value`), igual que el cargador de ControlTabScreen.
     * @param airDeficitDb déficit de aire MEDIDO en dB (> 0 = falta
     *   aire), o null si no se mide (default: no se re-afina). Cuando
     *   se pasa, el perfil fusionado se re-afina con
     *   [IvannaRetuneRule.retune] antes de serializar y validar; la
     *   regla es fail-closed (déficit inválido → perfil sin cambios) y
     *   el diff se loguea. Nunca se inventa un déficit: sin medición
     *   no hay re-afinación.
     * @return true si el perfil quedó aplicado al motor; false si la
     *   aplicación falló a mitad (el motor queda como estaba en lo que
     *   [IvannaOmegaApplier.apply] pudo no tocar; ver su log).
     * @throws IllegalStateException si la guarda fail-closed no pasa:
     *   en ese caso NO se aplica nada.
     */
    fun applyDerivedProfile(
        context: Context,
        job: JSONObject,
        currentDsp: DSPState,
        onDspUpdated: (DSPState) -> Unit,
        airDeficitDb: Float? = null
    ): Boolean {
        val patch = validateGuard(job)
        val current = runCatching {
            ParameterStore(context.applicationContext).loadFusedControls()
        }.getOrNull() ?: FusedControls()
        val file = mergeWithCurrent(patch, current)
        // v2.5.525 (ítem 5) — LA REGLA VIVE AQUÍ: si el llamador trae el
        // déficit de aire MEDIDO, el perfil fusionado se re-afina antes
        // de serializar y validar (el parser vuelve a exigir Matched-LUFS
        // y finitos sobre el refinado). retune() es fail-closed: con un
        // déficit inválido devuelve el archivo sin cambios y se aplica
        // tal cual, con WARN. Sin déficit (null) no se re-afina.
        val toApply = if (airDeficitDb != null) {
            val refined = IvannaRetuneRule.retune(file, airDeficitDb)
            val diff = IvannaRetuneRule.describe(file, refined)
            if (diff.isEmpty()) {
                Log.w(TAG, "Re-afinación sin efecto para ${file.displayLabel} " +
                    "(déficit $airDeficitDb dB inválido o perfil ya refinado) — " +
                    "se aplica el perfil sin re-afinar")
            } else {
                Log.i(TAG, "Perfil re-afinado (déficit aire $airDeficitDb dB): " +
                    diff.joinToString("; "))
            }
            refined
        } else {
            file
        }
        val text = json.encodeToString(IvannaOmegaFile.serializer(), toApply)
        val parsed = IvannaOmegaFileParser.parse(text).getOrElse {
            throw IllegalStateException("El perfil SONIC fusionado no pasa el parser .ivanna.json: ${it.message}")
        }
        val ok = IvannaOmegaApplier.apply(context, parsed, currentDsp, onDspUpdated)
        if (ok) {
            Log.i(TAG, "Perfil SONIC aplicado: ${parsed.displayLabel} " +
                "(EQ ${patch.eqBandsDb} threshold ${patch.thresholdDb} dB)")
        } else {
            Log.e(TAG, "IvannaOmegaApplier.apply devolvió false para ${parsed.displayLabel}")
        }
        return ok
    }

    /**
     * Guarda fail-closed (a)–(e). Devuelve el parche validado o lanza
     * [IllegalStateException] sin haber tocado nada.
     */
    private fun validateGuard(job: JSONObject): SonicPatch {
        val result = job.optJSONObject("result") ?: job
        // (c) Solo datos medidos de verdad.
        val measurementStatus = result.optString("measurement_status", "")
        if (measurementStatus != "measured") {
            throw IllegalStateException(
                "SONIC: measurement_status es '$measurementStatus', no 'measured'; " +
                    "sin medición real no se deriva ni se aplica perfil"
            )
        }
        val proposal = result.optJSONObject("profile_proposal")
            ?: throw IllegalStateException("SONIC: el trabajo no trae profile_proposal")
        // (a) La propuesta debe ser aplicable.
        if (!proposal.optBoolean("apply_eligible", false)) {
            throw IllegalStateException(
                "SONIC: profile_proposal.apply_eligible no es true " +
                    "(status='${proposal.optString("status")}'); el servidor no avala aplicar"
            )
        }
        // (b) El servidor nunca auto-aplica: el campo debe estar presente y en false.
        if (!proposal.has("auto_apply") || proposal.optBoolean("auto_apply", true)) {
            throw IllegalStateException(
                "SONIC: profile_proposal.auto_apply no es false explícito; " +
                    "la app solo aplica por acción del usuario"
            )
        }
        // (e) Confianza (orden de Esse 2026-12-04, vía real SONIC): la
        // propuesta debe declarar confidence ≥ 0.85. Sin el campo, con
        // un valor no finito, o por debajo del umbral, se rechaza
        // fail-closed (un perfil de un clip corto no es fiable).
        validateConfidence(proposal)
        // (d) derived_profile: en la propuesta o, si el servidor lo pone
        // ahí, en el result. Se acepta objeto JSON o texto JSON.
        val derived = proposal.optJSONObject("derived_profile")
            ?: result.optJSONObject("derived_profile")
            ?: proposal.optString("derived_profile", "").takeIf { it.isNotBlank() }?.let { text ->
                runCatching { JSONObject(text) }.getOrNull()
            }
            ?: result.optString("derived_profile", "").takeIf { it.isNotBlank() }?.let { text ->
                runCatching { JSONObject(text) }.getOrNull()
            }
            ?: throw IllegalStateException("SONIC: no hay derived_profile en la propuesta ni en el result")
        // (d) El derivado debe ser el esquema del servidor, parcial.
        val schema = derived.optString("schema", "")
        if (schema != DERIVED_SCHEMA) {
            throw IllegalStateException(
                "SONIC: derived_profile.schema es '$schema', no '$DERIVED_SCHEMA'"
            )
        }
        if (!derived.optBoolean("partial", false)) {
            throw IllegalStateException(
                "SONIC: derived_profile.partial no es true; solo se admiten perfiles parciales medidos"
            )
        }
        // (d) Provenance: el sha256 del derivado debe ser el del trabajo.
        val jobSha = result.optString("sha256", "").trim()
        if (jobSha.isBlank()) {
            throw IllegalStateException("SONIC: el trabajo no trae sha256; no se puede verificar la provenance")
        }
        val provenanceSha = readProvenanceSha256(derived)
            ?: throw IllegalStateException("SONIC: derived_profile sin provenance.sha256")
        if (!provenanceSha.equals(jobSha, ignoreCase = true)) {
            throw IllegalStateException(
                "SONIC: provenance.sha256 '$provenanceSha' != sha256 del trabajo '$jobSha'; " +
                    "el perfil derivado no corresponde a este audio"
            )
        }
        // (d) Solo los campos que SONIC mide.
        val extraKeys = derived.keys().asSequence().toSet() - DERIVED_ALLOWED_KEYS
        if (extraKeys.isNotEmpty()) {
            throw IllegalStateException(
                "SONIC: derived_profile trae campos que SONIC no mide: $extraKeys; " +
                    "solo se admiten schema, partial, eq_db, compressor_threshold_dbfs, provenance y track"
            )
        }
        val track = derived.optString("track", "").takeIf { it.isNotBlank() }
            ?: job.optString("id", "").takeIf { it.isNotBlank() }
            ?: "SONIC"
        return SonicPatch(
            eqBandsDb = readSonicEq(derived),
            thresholdDb = readSonicThreshold(derived),
            track = track
        )
    }

    /** sha256 de `provenance` (objeto con `sha256`, string directo, o `sha256` en la raíz). */
    /**
     * Puerta de confianza (e), separada para test JVM puro (sin Android):
     * la propuesta debe declarar `confidence` ≥ [MIN_SONIC_CONFIDENCE].
     * Sin el campo, con un valor no finito, o por debajo del umbral, lanza
     * [IllegalStateException] (fail-closed). Es la contrapartida del
     * `derive_confidence` del servidor (min(1, duración/30s)).
     */
    internal fun validateConfidence(proposal: JSONObject) {
        if (!proposal.has("confidence")) {
            throw IllegalStateException(
                "SONIC: profile_proposal sin confidence; sin confianza declarada no se aplica nada"
            )
        }
        val confidence = runCatching { proposal.getDouble("confidence") }.getOrElse {
            throw IllegalStateException("SONIC: profile_proposal.confidence no es número (${it.message})")
        }
        if (!confidence.isFinite() || confidence < MIN_SONIC_CONFIDENCE) {
            throw IllegalStateException(
                "SONIC: profile_proposal.confidence = $confidence < $MIN_SONIC_CONFIDENCE; " +
                    "la medición no tiene soporte estadístico suficiente para aplicar"
            )
        }
    }

    private fun readProvenanceSha256(derived: JSONObject): String? {
        val prov = derived.opt("provenance")
        val fromObject = (prov as? JSONObject)?.optString("sha256", "")?.trim()?.takeIf { it.isNotBlank() }
        if (fromObject != null) return fromObject
        if (prov is String && prov.isNotBlank()) return prov.trim()
        return derived.optString("sha256", "").trim().takeIf { it.isNotBlank() }
    }

    /** Las 4 bandas EQ con slot: obligatorias, finitas, dentro de ±2 dB, neto ±0.5 dB.
     *  El servidor las emite en `eq_db` con nombres cortos (low/mid/high/presence);
     *  aquí se traducen a los nombres de slot del perfil (`eq_bands_db`). */
    private fun readSonicEq(derived: JSONObject): Map<String, Float> {
        val eq = derived.optJSONObject("eq_db")
            ?: throw IllegalStateException("SONIC: derived_profile sin eq_db")
        val extraBands = eq.keys().asSequence().toSet() - SONIC_EQ_SLOTS.keys
        if (extraBands.isNotEmpty()) {
            throw IllegalStateException(
                "SONIC: eq_db trae bandas sin slot en el motor: $extraBands; " +
                    "solo ${SONIC_EQ_SLOTS.keys.joinToString()}"
            )
        }
        val bands = SONIC_EQ_SLOTS.entries.associate { (short, slot) ->
            if (!eq.has(short)) {
                throw IllegalStateException("SONIC: eq_db sin la banda obligatoria '$short'")
            }
            val value = finiteDouble(eq, short, "eq_db.$short").also { v ->
                if (kotlin.math.abs(v) > MAX_SONIC_EQ_DB) {
                    throw IllegalStateException(
                        "SONIC: eq_db.$short = $v dB fuera del clamp SONIC ±$MAX_SONIC_EQ_DB dB"
                    )
                }
            }.toFloat()
            slot to value
        }
        val net = bands.values.sumOf { it.toDouble() }
        if (kotlin.math.abs(net) > IvannaOmegaFileParser.MAX_NET_GAIN_DB) {
            throw IllegalStateException(
                "SONIC: ganancia neta del EQ ${"%.2f".format(net)} dB viola Matched-LUFS " +
                    "(debe ser 0.0 dB ±${IvannaOmegaFileParser.MAX_NET_GAIN_DB})"
            )
        }
        return bands
    }

    /** `compressor_threshold_dbfs` del servidor: finito, en [-60, 0] dB. */
    private fun readSonicThreshold(derived: JSONObject): Float {
        if (!derived.has("compressor_threshold_dbfs")) {
            throw IllegalStateException("SONIC: derived_profile sin compressor_threshold_dbfs")
        }
        val threshold = finiteDouble(derived, "compressor_threshold_dbfs", "compressor_threshold_dbfs")
        if (threshold < -60.0 || threshold > 0.0) {
            throw IllegalStateException(
                "SONIC: compressor_threshold_dbfs = $threshold dB fuera de [-60, 0] dB"
            )
        }
        return threshold.toFloat()
    }

    /** Double finito; rechaza también los literales NaN/Infinity como string (límite de org.json). */
    private fun finiteDouble(obj: JSONObject, key: String, path: String): Double {
        val raw = obj.opt(key)
        if (raw is String && raw.trim() in setOf("NaN", "Infinity", "-Infinity", "+Infinity")) {
            throw IllegalStateException("SONIC: $path es el literal no-finito '$raw'")
        }
        val value = runCatching { obj.getDouble(key) }.getOrElse {
            throw IllegalStateException("SONIC: $path no es número (${it.message})")
        }
        if (!value.isFinite()) {
            throw IllegalStateException("SONIC: $path no es finito ($value)")
        }
        return value
    }

    /**
     * Construye el .ivanna.json COMPLETO: todo lo no medido se hereda de
     * los [FusedControls] vigentes (no de los defaults del data class, que
     * pisarían el motor); solo el EQ 4 bandas y el threshold son SONIC.
     * `net_gain_db` es la suma del EQ SONIC (el trim vigente es estado
     * heredado, no parte del parche; el parser exige |net| ≤ 0.5 dB).
     */
    private fun mergeWithCurrent(patch: SonicPatch, current: FusedControls): IvannaOmegaFile {
        val netGain = patch.eqBandsDb.values.sumOf { it.toDouble() }.toFloat()
        val engine = IvannaOmegaEngine(
            orbe_amount = current.spatial.amount,
            orbe_distance_m = current.spatial.distanceM,
            holos_amount = current.field.amount,
            phi_amount = current.field.phiAmount,
            volterra_enabled = current.transducer.correction > 0.0f,
            volterra_mix = current.transducer.correction,
            eq_bands_db = patch.eqBandsDb,
            compressor = IvannaOmegaCompressor(
                threshold_db = patch.thresholdDb,
                ratio = current.dynamics.compRatio,
                attack_ms = current.dynamics.compAttackMs,
                release_ms = current.dynamics.compReleaseMs
            ),
            exciter_amount = current.dynamics.exciter,
            trim_db = current.tonal.trimDb,
            net_gain_db = netGain,
            structural_split = IvannaOmegaStructuralSplit(
                transient_amount = current.split.transientAmount,
                tonal_amount = current.split.tonalAmount
            )
        )
        return IvannaOmegaFile(
            format = IvannaOmegaFileParser.EXPECTED_FORMAT,
            format_version = IvannaOmegaFileParser.EXPECTED_VERSION,
            track = patch.track,
            artist = "SONIC",
            source = "sonic",
            duration_s = 0.0,
            engine = engine
        )
    }
}
