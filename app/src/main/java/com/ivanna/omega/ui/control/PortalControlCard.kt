package com.ivanna.omega.ui.control

import android.content.Context
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.dsp.DSPBridge
import com.ivanna.omega.magisk.OmegaEngineBridge
import com.ivanna.omega.ui.Slider
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import org.json.JSONObject

/**
 * PHA-6 V2 · PORTAL HCR — Tarjeta CONTROL (v2.5.520, EXPERIMENTAL).
 *
 * Los 32 controles del spec §7, cada uno con su especificación EN LA UI y en
 * lenguaje público: PARA QUÉ es, CÓMO se usa, QUÉ NIVEL se recomienda y A QUÉ
 * CALIBRADO aplica (N0–N4: en qué nivel está activo, en cuál bloqueado y por
 * qué). Nada de controles sin explicación ni valores recomendados sin justificar
 * (orden de Esse 2026-12-03 06:53 CST).
 *
 * ARRANQUE (orden de Esse, M2): ACTIVO para 2.0, modo FOCUS, mezcla HCR 35.
 * El spec dice OFF por defecto; LA ORDEN MANDA.
 *
 * HONESTIDAD DE CABLEADO (Frente 11):
 * - Estado completo V2 (32 controles) guardado en SharedPreferences
 *   "ivanna_portal_hcr_v1" — nada se pierde aunque el nativo aún no lo lea.
 * - Empuje nativo COMPLETO V2 (frente 12, migración JNI): DSPBridge
 *   setHcrEnabled / setHcrMode / setHcrControls con los 28 escalares de
 *   HcrControlsV2 (spec §9.6; los 4 restantes los fija el nativo:
 *   schemaVersion, transducerGuard=1, preferenceLearning=0,
 *   profileGeneration). El puente v1.0 (setPortal*) queda como LEGACY y
 *   ya no lo llama esta tarjeta; no se borra (regla de no borrar código).
 *   Layout 0–6 de la UI llega al nativo con clamp 0–2 (DSPBridge) y el
 *   motor solo renderiza Auto/2.0 en la 520: cualquier otro layout cae
 *   a referencia (HCR OFF), sin rechazar el resto de controles.
 * - Telemetría V2 (frente 12): la fila de estado lee getHcrTelemetry()
 *   (23 floats, orden de HcrTelemetryV2). ξ medio/mínimo, reserva, distorsión,
 *   latencia (callback media), p95/p99, perfil N0–N4, tier, xruns y hcrActive
 *   son reales. CPU no tiene fuente en HCR V2 y se muestra "—"; rango
 *   temporal, β_R y temperatura siguen en "—". No se inventa ningún número.
 * - ORBIT está gated: exige perfil N2 + confianza de trayectoria ≥ 0.65 (M7).
 *   La confianza de trayectoria aún no la reporta ninguna telemetría, así que
 *   en esta build ORBIT siempre muestra el motivo del bloqueo.
 * - LIVE_ARRAY no se muestra en móvil 2.0 (spec §7.03).
 * - La calibración (31) aún no tiene JNI: el botón explica el estado y se
 *   puede cancelar; no finge medir. El reseteo de perfil (32) es real y
 *   local: borra solo "ivanna_portal_hcr_v1" y restaura los defaults N0.
 *
 * Reglas duras de UI de IVANNA: todo Slider usa el wrapper SAFMUS (nunca
 * Material3 Slider directo); un solo control por efecto, sin duplicados.
 */
data class HcrUiState(
    val enabled: Boolean = true, // 01 — ACTIVO 2.0 (orden de Esse)
    val layout: Int = 1, // 02 — 0 AUTO, 1 2.0, 2 2.1, 3 5.1, 4 7.1, 5 7.1.4, 6 ARRAY
    val mode: Int = 1, // 03 — 0 REFERENCE, 1 FOCUS, 2 HALO, 3 ORBIT, 4 IMPACT, 5 CINEMA
    val focus: Float = 65f, // 04
    val zoneWidth: Float = 35f, // 05
    val temporalApertureMs: Float = 60f, // 06 — N0 bloqueado en 60
    val temporalMix: Float = 35f, // 07 — 35 en N0 activo (M2)
    val reachabilityThreshold: Float = 0.65f, // 08
    val boundaryMemory: Float = 0f, // 09 — N2+
    val wavefrontCurvature: Float = 0f, // 10 — N3+
    val curvatureWeight: Float = 20f, // 11 — N3+
    val energyFlow: Float = 0f, // 12 — N3+ con sensor
    val flowDirection: Float = 50f, // 13 — N3+
    val phaseTransport: Float = 80f, // 14 — N0 activo
    val causalOrder: Float = 90f, // 15 — N0 activo
    val depth: Float = 35f, // 16
    val halo: Float = 0f, // 17 — N1+
    val centerLock: Float = 85f, // 18
    val impact: Float = 50f, // 19
    val bassArticulation: Float = 55f, // 20
    val roomCorrection: Float = 0f, // 21 — N2+
    val maxBoostDb: Float = 0f, // 22 — N2+ con headroom
    val maxCutDb: Float = 6f, // 23
    val crossoverHz: Float = 80f, // 25 — N1+ (Genezi)
    val perceptualTransition: Float = 0f, // 26 — BLOQUEADO en la 520
    val transitionHysteresis: Float = 50f, // 27 — solo con 26
    val reserveMargin: Float = 70f, // 30
    val bassManagement: Int = 0, // 24 — 0 AUTO, 1 OFF, 2 MANUAL
    val preferenceLearning: Boolean = false, // 28 — BLOQUEADO OFF en la 520
    val transducerGuard: Boolean = true // 29 — SIEMPRE ON, no desactivable
)

/** Telemetría del portal en lectura (índices del FloatArray v1.0 de DSPBridge). */
data class HcrTelemetryUi(
    val xiMean: Float = 0f, // ξ medio (0..1); 0 sin plan
    val xiMin: Float = 0f, // ξ mínimo por banda/horizonte
    val reserveDbMin: Float = 0f, // reserva mínima por altavoz (dB)
    val distortion: Float = 0f, // distorsión prevista/medida
    val latencyMs: Float = 0f, // callback media (ms) — HCR V2 [14]
    val cpu: Float = Float.NaN, // sin fuente en HCR V2: se muestra "—"
    val profileLevel: Int = 0, // N0..N4 reportado por el motor
    val profileId: String = "", // id del perfil cargado ("hcr-aprox-..." = APROX, no medido)
    val thermalTier: Int = 0,
    val xruns: Float = 0f,
    val p95Ms: Float = 0f, // HCR V2 [15]
    val p99Ms: Float = 0f, // HCR V2 [16]
    val hcrActive: Boolean = false // HCR V2 [22]: renderiza de verdad
)

private const val HCR_PREFS = "ivanna_portal_hcr_v1"

/** Confianza de trayectoria para el gate de ORBIT (M7): la telemetría HCR
 *  V2 (23 floats) NO trae confianza de trayectoria, así que se trata como
 *  0 y ORBIT queda gated con su motivo visible. Falta una fuente para esa
 *  confianza (seguimiento de trayectoria medido); no se inventa. */
private const val TRAJECTORY_CONFIDENCE_UNKNOWN = 0f
private const val ORBIT_MIN_PROFILE_LEVEL = 2
private const val ORBIT_MIN_TRAJECTORY_CONFIDENCE = 0.65f

private fun orbitAllowed(profileLevel: Int): Boolean =
    profileLevel >= ORBIT_MIN_PROFILE_LEVEL &&
        TRAJECTORY_CONFIDENCE_UNKNOWN >= ORBIT_MIN_TRAJECTORY_CONFIDENCE

private fun loadHcrState(context: Context): HcrUiState {
    val p = context.getSharedPreferences(HCR_PREFS, Context.MODE_PRIVATE)
    return HcrUiState(
        enabled = p.getBoolean("portal_enabled", true),
        layout = p.getInt("portal_layout", 1),
        mode = p.getInt("portal_mode", 1),
        focus = p.getFloat("portal_focus", 65f),
        zoneWidth = p.getFloat("portal_zone_width", 35f),
        temporalApertureMs = p.getFloat("portal_temporal_aperture_ms", 60f),
        temporalMix = p.getFloat("portal_temporal_aperture_mix", 35f),
        reachabilityThreshold = p.getFloat("portal_reachability_threshold", 0.65f),
        boundaryMemory = p.getFloat("portal_boundary_memory", 0f),
        wavefrontCurvature = p.getFloat("portal_wavefront_curvature", 0f),
        curvatureWeight = p.getFloat("portal_curvature_weight", 20f),
        energyFlow = p.getFloat("portal_energy_flow", 0f),
        flowDirection = p.getFloat("portal_flow_direction", 50f),
        phaseTransport = p.getFloat("portal_phase_transport", 80f),
        causalOrder = p.getFloat("portal_causal_order", 90f),
        depth = p.getFloat("portal_depth", 35f),
        halo = p.getFloat("portal_halo", 0f),
        centerLock = p.getFloat("portal_center_lock", 85f),
        impact = p.getFloat("portal_impact", 50f),
        bassArticulation = p.getFloat("portal_bass_articulation", 55f),
        roomCorrection = p.getFloat("portal_room_correction", 0f),
        maxBoostDb = p.getFloat("portal_max_boost_db", 0f),
        maxCutDb = p.getFloat("portal_max_cut_db", 6f),
        crossoverHz = p.getFloat("portal_crossover_hz", 80f),
        perceptualTransition = p.getFloat("portal_perceptual_transition", 0f),
        transitionHysteresis = p.getFloat("portal_transition_hysteresis", 50f),
        reserveMargin = p.getFloat("portal_reserve_margin", 70f),
        bassManagement = p.getInt("portal_bass_management", 0),
        preferenceLearning = p.getBoolean("portal_preference_learning", false),
        transducerGuard = p.getBoolean("portal_transducer_guard", true)
    )
}

private fun saveHcrState(context: Context, s: HcrUiState) {
    context.getSharedPreferences(HCR_PREFS, Context.MODE_PRIVATE).edit().apply {
        putBoolean("portal_enabled", s.enabled)
        putInt("portal_layout", s.layout)
        putInt("portal_mode", s.mode)
        putFloat("portal_focus", s.focus)
        putFloat("portal_zone_width", s.zoneWidth)
        putFloat("portal_temporal_aperture_ms", s.temporalApertureMs)
        putFloat("portal_temporal_aperture_mix", s.temporalMix)
        putFloat("portal_reachability_threshold", s.reachabilityThreshold)
        putFloat("portal_boundary_memory", s.boundaryMemory)
        putFloat("portal_wavefront_curvature", s.wavefrontCurvature)
        putFloat("portal_curvature_weight", s.curvatureWeight)
        putFloat("portal_energy_flow", s.energyFlow)
        putFloat("portal_flow_direction", s.flowDirection)
        putFloat("portal_phase_transport", s.phaseTransport)
        putFloat("portal_causal_order", s.causalOrder)
        putFloat("portal_depth", s.depth)
        putFloat("portal_halo", s.halo)
        putFloat("portal_center_lock", s.centerLock)
        putFloat("portal_impact", s.impact)
        putFloat("portal_bass_articulation", s.bassArticulation)
        putFloat("portal_room_correction", s.roomCorrection)
        putFloat("portal_max_boost_db", s.maxBoostDb)
        putFloat("portal_max_cut_db", s.maxCutDb)
        putFloat("portal_crossover_hz", s.crossoverHz)
        putFloat("portal_perceptual_transition", s.perceptualTransition)
        putFloat("portal_transition_hysteresis", s.transitionHysteresis)
        putFloat("portal_reserve_margin", s.reserveMargin)
        putInt("portal_bass_management", s.bassManagement)
        putBoolean("portal_preference_learning", s.preferenceLearning)
        putBoolean("portal_transducer_guard", s.transducerGuard)
        apply()
    }
}

/** Espejo en UI del sanitize() nativo (PortalHcrTypes.hpp): fail-closed.
 *  Nunca sube un límite: fuerza lo bloqueado a su valor seguro según el
 *  perfil reportado por el motor, ORBIT sin gate cae a FOCUS, la transición
 *  perceptual queda en 0, el aprendizaje en OFF y la protección en ON.
 *  2.5.528 ítem 1: con perfil APROX N2 y autorización (aproxCurvatureAllowed,
 *  que por defecto sigue a isAprox: la orden de Esse 2026-12-05 autoriza la
 *  curvatura/flujo ESTIMADOS), 10/12 sobreviven con el TOPE APROX (50, no
 *  0..100 libres — mismo tope que el sanitize nativo). Sin autorización,
 *  el gate N3 sigue intacto (nivel < 3 ⇒ 0). Los huérfanos 11/13
 *  (curvatureWeight 20, flowDirection 50) nunca se fuerzan a 0: son
 *  moduladores neutros del efecto una vez cableado el consumo. */
private const val APROX_CURVATURE_CAP = 50f
private const val APROX_ENERGY_FLOW_CAP = 50f

private fun sanitizeHcrState(s: HcrUiState, profileLevel: Int, isAprox: Boolean = false, aproxCurvatureAllowed: Boolean = isAprox): HcrUiState {
    var out = s.copy(
        perceptualTransition = 0f, // 26 — BLOQUEADO en la 520 hasta A/B
        preferenceLearning = false, // 28 — BLOQUEADO OFF en la 520
        transducerGuard = true // 29 — SIEMPRE ON, no desactivable
    )
    if (profileLevel == 0) out = out.copy(temporalApertureMs = 60f) // 06 N0
    if (profileLevel < 3) {
        // 10/12 — 2.5.528 ítem 1: APROX N2 autorizado ⇒ sobreviven como
        // ESTIMADOS con tope 50; sin autorización ⇒ 0 (gate N3 intacto).
        if (isAprox && aproxCurvatureAllowed) {
            out = out.copy(
                wavefrontCurvature = out.wavefrontCurvature.coerceIn(0f, APROX_CURVATURE_CAP),
                energyFlow = out.energyFlow.coerceIn(0f, APROX_ENERGY_FLOW_CAP)
            )
        } else {
            out = out.copy(wavefrontCurvature = 0f, energyFlow = 0f)
        }
    }
    if (profileLevel < 2) out = out.copy(roomCorrection = 0f, maxBoostDb = 0f) // 21/22
    if (isAprox) out = out.copy(maxBoostDb = 0f) // 22 APROX (2.5.523): solo corte, nunca refuerzo
    if (profileLevel < 1) out = out.copy(halo = 0f) // 17 N1+
    if (out.mode == 3 && !orbitAllowed(profileLevel)) out = out.copy(mode = 1) // ORBIT → FOCUS
    return out
}

/** LEGACY (frente 12): mapeo de modo V2 → modo v1.0 del puente anterior.
 *  Sin uso tras la migración a setHcr* (el modo V2 viaja directo, 0–6).
 *  Se conserva por la regla de no borrar código. ORBIT e IMPACT no
 *  existían en la v1.0: se empujaban como FOCUS. CINEMA sí existía (3). */
private fun hcrModeToV1(mode: Int): Int = when (mode) {
    0 -> 0 // REFERENCE
    1 -> 1 // FOCUS
    2 -> 2 // HALO
    5 -> 3 // CINEMA
    else -> 1 // ORBIT / IMPACT → FOCUS (sin equivalente v1.0)
}

/** Empuje COMPLETO V2 por DSPBridge.setHcr* (frente 12, migración JNI):
 *  los 28 escalares de HcrControlsV2 en orden de campos; el estado V2
 *  completo ya está guardado en SharedPreferences. El puente v1.0
 *  (setPortal*) queda como LEGACY y ya no se llama aquí.
 *  Relevo Ruta B (v2.5.522): tras el push JNI (Ruta A en proceso), el
 *  mismo estado completo se envía al daemon por el socket autenticado
 *  (OmegaEngineBridge.sendHcrControls -> SET_HCR_CONTROLS, con el JSON
 *  de buildHcrControlsJson incl. profileLevel): el daemon (root) lo
 *  publica al bus omega_hcr_snapshot y ese es el productor de Ruta B —
 *  la app no puede publicar directo al SHM (/data/adb no escribible por
 *  UID app). Best-effort: si el daemon no responde, la Ruta A sigue
 *  sonando y el próximo push reintenta; nunca se bloquea la UI. Este es
 *  el ÚNICO punto de empuje HCR (los 2 call sites pasan por aquí); un
 *  futuro llamador directo de DSPBridge.setHcr* debe relevar igual.
 *  2.5.528 ítem 1: el JSON lleva además aproxProfile +
 *  aproxCurvatureAllowed (el daemon no conoce el perfil cargado). */
private fun pushHcrToNative(s: HcrUiState, profileLevel: Int = 0, isAprox: Boolean = false) {
    DSPBridge.setHcrEnabled(s.enabled)
    DSPBridge.setHcrMode(s.mode)
    DSPBridge.setHcrControls(
        enabled = s.enabled,
        layout = s.layout,
        mode = s.mode,
        focus = s.focus,
        zoneWidth = s.zoneWidth,
        temporalApertureMs = s.temporalApertureMs,
        temporalMix = s.temporalMix,
        reachabilityThreshold = s.reachabilityThreshold,
        boundaryMemory = s.boundaryMemory,
        wavefrontCurvature = s.wavefrontCurvature,
        curvatureWeight = s.curvatureWeight,
        energyFlow = s.energyFlow,
        flowDirection = s.flowDirection,
        phaseTransport = s.phaseTransport,
        causalOrder = s.causalOrder,
        depth = s.depth,
        halo = s.halo,
        centerLock = s.centerLock,
        impact = s.impact,
        bassArticulation = s.bassArticulation,
        roomCorrection = s.roomCorrection,
        maxBoostDb = s.maxBoostDb,
        maxCutDb = s.maxCutDb,
        crossoverHz = s.crossoverHz,
        perceptualTransition = s.perceptualTransition,
        transitionHysteresis = s.transitionHysteresis,
        reserveMargin = s.reserveMargin,
        bassManagement = s.bassManagement
    )
    runCatching {
        OmegaEngineBridge.sendHcrControls(buildHcrControlsJson(s, profileLevel, isAprox))
    }
}

/**
 * JSON de controles HCR para SET_HCR_CONTROLS (relevo Ruta B, 522).
 * Claves camelCase = nombres de campo de HcrControlsV2 (las parsea el
 * daemon en daemon_command_responder.h::parseHcrControls). Los 28
 * escalares que viajan por JNI + profileLevel (0..4, el que reporta el
 * motor por telemetría; 0 al entrar) y trajectoryConfidence (0: la
 * tarjeta misma la trata como desconocida, sin fuente medida — no se
 * inventa). preferenceLearning/transducerGuard/profileGeneration NO se
 * envían: el daemon los fija por contrato (guard=1, learning=0).
 * 2.5.528 ítem 1: además aproxProfile + aproxCurvatureAllowed (1/0):
 * sin ellos el daemon re-bloquearía 10/12 a 0 aunque la app los hubiera
 * dejado pasar (el daemon no conoce el perfil cargado por la app).
 */
private fun buildHcrControlsJson(s: HcrUiState, profileLevel: Int, isAprox: Boolean = false): JSONObject =
    JSONObject().apply {
        put("enabled", if (s.enabled) 1 else 0)
        put("layout", s.layout)
        put("mode", s.mode)
        put("focus", s.focus.toDouble())
        put("zoneWidth", s.zoneWidth.toDouble())
        put("temporalApertureMs", s.temporalApertureMs.toDouble())
        put("temporalMix", s.temporalMix.toDouble())
        put("reachabilityThreshold", s.reachabilityThreshold.toDouble())
        put("boundaryMemory", s.boundaryMemory.toDouble())
        put("wavefrontCurvature", s.wavefrontCurvature.toDouble())
        put("curvatureWeight", s.curvatureWeight.toDouble())
        put("energyFlow", s.energyFlow.toDouble())
        put("flowDirection", s.flowDirection.toDouble())
        put("phaseTransport", s.phaseTransport.toDouble())
        put("causalOrder", s.causalOrder.toDouble())
        put("depth", s.depth.toDouble())
        put("halo", s.halo.toDouble())
        put("centerLock", s.centerLock.toDouble())
        put("impact", s.impact.toDouble())
        put("bassArticulation", s.bassArticulation.toDouble())
        put("roomCorrection", s.roomCorrection.toDouble())
        put("maxBoostDb", s.maxBoostDb.toDouble())
        put("maxCutDb", s.maxCutDb.toDouble())
        put("crossoverHz", s.crossoverHz.toDouble())
        put("perceptualTransition", s.perceptualTransition.toDouble())
        put("transitionHysteresis", s.transitionHysteresis.toDouble())
        put("reserveMargin", s.reserveMargin.toDouble())
        put("bassManagement", s.bassManagement)
        put("profileLevel", profileLevel.coerceIn(0, 4))
        put("trajectoryConfidence", TRAJECTORY_CONFIDENCE_UNKNOWN.toDouble())
        put("aproxProfile", if (isAprox) 1 else 0)
        put("aproxCurvatureAllowed", if (isAprox) 1 else 0)
    }

/** Especificación en lenguaje público de un control deslizante: PARA QUÉ es,
 *  CÓMO se usa, QUÉ NIVEL se recomienda y A QUÉ CALIBRADO aplica. */
private data class HcrSliderSpec(
    val id: String,
    val title: String,
    val get: (HcrUiState) -> Float,
    val set: (HcrUiState, Float) -> HcrUiState,
    val range: ClosedFloatingPointRange<Float>,
    val format: String,
    val unit: String,
    val what: String,
    val how: String,
    val recommended: String,
    val calibration: String,
    val enabled: (Int) -> Boolean = { true },
    val lockedReason: (Int) -> String? = { null }
)

private val HCR_SLIDERS: List<HcrSliderSpec> = listOf(
    HcrSliderSpec(
        id = "04", title = "Enfoque en tu asiento",
        get = { it.focus }, set = { s, v -> s.copy(focus = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Decide cuánto pesa tu asiento principal frente al resto de la zona de escucha.",
        how = "Súbelo si escuchas solo desde el punto central; bájalo si varias personas escuchan repartidas por la sala.",
        recommended = "65.",
        calibration = "N0+: activo desde el primer día; en N0 usa solo lo disponible, sin sala medida."
    ),
    HcrSliderSpec(
        id = "05", title = "Anchura de zona",
        get = { it.zoneWidth }, set = { s, v -> s.copy(zoneWidth = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Reparte los pesos entre los puntos de la zona de escucha. No es un control de volumen ni de graves.",
        how = "35 reparte el peso sin concentrarlo todo en un solo punto.",
        recommended = "35.",
        calibration = "N0+: activo; gana precisión a medida que sube el perfil."
    ),
    HcrSliderSpec(
        id = "06", title = "Horizonte de análisis (ms)",
        get = { it.temporalApertureMs }, set = { s, v -> s.copy(temporalApertureMs = v) },
        range = 20f..200f, format = "%.0f", unit = " ms",
        what = "Durante cuánto tiempo el sistema mira la memoria de la sala para decidir. No añade retardo al sonido.",
        how = "No se toca en esta versión: está fijo en 60 ms.",
        recommended = "60 ms.",
        calibration = "N0 BLOQUEADO en 60 ms: sin perfil no hay horizonte medido. Se desbloquea con calibración N2+.",
        enabled = { profileLevel -> profileLevel >= 1 },
        lockedReason = { "Bloqueado en 60 ms en N0: sin perfil no hay horizonte medido." }
    ),
    HcrSliderSpec(
        id = "07", title = "Mezcla HCR",
        get = { it.temporalMix }, set = { s, v -> s.copy(temporalMix = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Cuánto del sonido pasa por el procesado nuevo HCR frente a la ruta original.",
        how = "35 mezcla un tercio del efecto nuevo; 0 es la ruta original; 100 es HCR pleno.",
        recommended = "35 en N0 activo.",
        calibration = "N0 ACTIVO en 35 (orden de Esse). Si la apertura útil ξ cae, la mezcla baja sola hacia referencia."
    ),
    HcrSliderSpec(
        id = "08", title = "Umbral de alcance",
        get = { it.reachabilityThreshold }, set = { s, v -> s.copy(reachabilityThreshold = v) },
        range = 0f..1f, format = "%.2f", unit = "",
        what = "El mínimo de apertura útil (ξ) que se exige para mantener el modo dinámico. Si cae por debajo, el sistema vuelve solo hacia la referencia.",
        how = "No lo bajes de 0.65 sin medir: es el seguro contra escenas que el sistema no puede sostener.",
        recommended = "0.65.",
        calibration = "N0+: activo."
    ),
    HcrSliderSpec(
        id = "09", title = "Memoria de la sala",
        get = { it.boundaryMemory }, set = { s, v -> s.copy(boundaryMemory = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Aprovecha las reflexiones y modos estables de tu sala que ya se midieron. Nunca inventa una cola de reverberación.",
        how = "En 0 está apagado. Solo sube tras medir la sala.",
        recommended = "0 hasta N2.",
        calibration = "N2+: bloqueado en 0 sin trayectorias medidas; sin medición no hay memoria fiable.",
        enabled = { profileLevel -> profileLevel >= 2 },
        lockedReason = { "Bloqueado en 0: sin trayectorias medidas no hay memoria fiable (N2+)." }
    ),
    HcrSliderSpec(
        id = "10", title = "Curvatura del frente",
        get = { it.wavefrontCurvature }, set = { s, v -> s.copy(wavefrontCurvature = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Ajusta la forma (curvatura) del frente de sonido para la profundidad. No es volumen ni ecualización.",
        how = "En 0 está apagado. Con APROX, el efecto es estimado (modelo de sala, sin malla medida) y con tope 50.",
        recommended = "0 hasta N3; con APROX, tope 50.",
        calibration = "APROX (estimado, sin malla/sensor medidos): curvatura estimada del modelo image-source, con tope 50. N3 real exige Barrido.",
        enabled = { profileLevel -> profileLevel >= 3 },
        lockedReason = { "Bloqueado en 0: exige malla espacial medida (N3+)." }
    ),
    HcrSliderSpec(
        id = "11", title = "Peso de curvatura",
        get = { it.curvatureWeight }, set = { s, v -> s.copy(curvatureWeight = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Cuánto pesa el objetivo de curvatura dentro del cálculo, cuando la curvatura está disponible.",
        how = "Solo tiene efecto con la curvatura activa. Con APROX modula la curvatura estimada; 20 es neutro.",
        recommended = "20 (neutro) con APROX.",
        calibration = "APROX (estimado, sin malla/sensor medidos): pesa la curvatura estimada; sin efecto si la curvatura está en 0.",
        enabled = { profileLevel -> profileLevel >= 3 },
        lockedReason = { "Sin efecto antes de N3: la curvatura aún no está medida." }
    ),
    HcrSliderSpec(
        id = "12", title = "Flujo de energía",
        get = { it.energyFlow }, set = { s, v -> s.copy(energyFlow = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Controla hacia dónde fluye la energía del sonido, no solo cuánta presión llega.",
        how = "En 0 está apagado. Con APROX, el flujo es estimado (sin sensor de intensidad) y con tope 50.",
        recommended = "0 sin sensor; con APROX, tope 50.",
        calibration = "APROX (estimado, sin malla/sensor medidos): flujo estimado del modelo image-source, con tope 50. N3 real exige sensor de intensidad.",
        enabled = { profileLevel -> profileLevel >= 3 },
        lockedReason = { "Bloqueado en 0: sin sensor de intensidad no se mide el flujo (N3+)." }
    ),
    HcrSliderSpec(
        id = "13", title = "Dirección del flujo",
        get = { it.flowDirection }, set = { s, v -> s.copy(flowDirection = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "El peso de la dirección del flujo de energía cuando ese flujo se mide con fiabilidad.",
        how = "50 es neutro: no tira el flujo hacia ningún lado. Con APROX modula el flujo estimado.",
        recommended = "50 (neutro).",
        calibration = "APROX (estimado, sin malla/sensor medidos): dirección del flujo estimado; sin efecto si el flujo está en 0.",
        enabled = { profileLevel -> profileLevel >= 3 },
        lockedReason = { "Sin efecto antes de N3: no hay flujo medido fiable." }
    ),
    HcrSliderSpec(
        id = "14", title = "Transporte de fase",
        get = { it.phaseTransport }, set = { s, v -> s.copy(phaseTransport = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Mantiene la fase y los retardos continuos cuando el sistema cambia de plan, para que no haya saltos ni chasquidos.",
        how = "Déjalo en 80 salvo que notes la imagen inestable.",
        recommended = "80.",
        calibration = "N0 ACTIVO: forma parte del plan N0."
    ),
    HcrSliderSpec(
        id = "15", title = "Orden causal",
        get = { it.causalOrder }, set = { s, v -> s.copy(causalOrder = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Protege que el sonido directo llegue primero y que las reflexiones mantengan su orden natural.",
        how = "90 protege el orden sin endurecer el sonido.",
        recommended = "90.",
        calibration = "N0 ACTIVO: forma parte del plan N0."
    ),
    HcrSliderSpec(
        id = "16", title = "Profundidad",
        get = { it.depth }, set = { s, v -> s.copy(depth = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Cuánto pesa la profundidad: curvatura, relación directo/reflejado, rutas tempranas y evolución de la imagen.",
        how = "35 es el punto de partida; súbelo poco a poco y escucha.",
        recommended = "35.",
        calibration = "N0+: en N0 solo con lo disponible, sin sala medida."
    ),
    HcrSliderSpec(
        id = "17", title = "Halo ambiental",
        get = { it.halo }, set = { s, v -> s.copy(halo = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Añade envolvencia solo desde la parte ambiental real de la grabación. Nunca vacía el centro ni mueve la voz.",
        how = "En 0 está apagado.",
        recommended = "0 hasta N1.",
        calibration = "N1+: bloqueado en 0 en N0; necesita topología conocida.",
        enabled = { profileLevel -> profileLevel >= 1 },
        lockedReason = { "Bloqueado en 0 en N0: necesita topología conocida (N1+)." }
    ),
    HcrSliderSpec(
        id = "18", title = "Bloqueo del centro",
        get = { it.centerLock }, set = { s, v -> s.copy(centerLock = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Protege lo que debe quedarse en el centro: voz, diálogo y bombo.",
        how = "85 mantiene el centro firme; bájalo solo si el centro suena estrecho.",
        recommended = "85.",
        calibration = "N0+: activo."
    ),
    HcrSliderSpec(
        id = "19", title = "Impacto",
        get = { it.impact }, set = { s, v -> s.copy(impact = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Prioriza el ataque y la articulación de los transitorios sin subir el volumen general ni el techo.",
        how = "50 es equilibrado.",
        recommended = "50.",
        calibration = "N0+: activo."
    ),
    HcrSliderSpec(
        id = "20", title = "Articulación de graves",
        get = { it.bassArticulation }, set = { s, v -> s.copy(bassArticulation = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Articula los graves con control modal y reserva de excursión. No es un refuerzo de graves.",
        how = "55 es el punto de partida.",
        recommended = "55.",
        calibration = "N0+; la parte de subwoofer es N1 (Genezi)."
    ),
    HcrSliderSpec(
        id = "21", title = "Corrección de sala",
        get = { it.roomCorrection }, set = { s, v -> s.copy(roomCorrection = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Corrige la sala solo con lo medido y de forma suave. No inventa corrección.",
        how = "En 0 está apagado.",
        recommended = "0 hasta N2.",
        calibration = "N2+: bloqueado en 0 sin respuesta medida de la sala.",
        enabled = { profileLevel -> profileLevel >= 2 },
        lockedReason = { "Bloqueado en 0: sin respuesta medida no hay corrección (N2+)." }
    ),
    HcrSliderSpec(
        id = "22", title = "Refuerzo máximo (dB)",
        get = { it.maxBoostDb }, set = { s, v -> s.copy(maxBoostDb = v) },
        range = 0f..3f, format = "%.1f", unit = " dB",
        what = "El máximo refuerzo permitido, en decibelios. Sin margen medido no hay refuerzo.",
        how = "En 0 no hay refuerzo: es lo seguro sin medir.",
        recommended = "0 dB hasta N2.",
        calibration = "N2+ con headroom medido.",
        enabled = { profileLevel -> profileLevel >= 2 },
        lockedReason = { "Bloqueado en 0 dB: sin headroom medido no hay refuerzo (N2+)." }
    ),
    HcrSliderSpec(
        id = "23", title = "Corte máximo (dB)",
        get = { it.maxCutDb }, set = { s, v -> s.copy(maxCutDb = v) },
        range = 0f..12f, format = "%.0f", unit = " dB",
        what = "El máximo corte permitido, en decibelios, para domar picos de la sala.",
        how = "6 dB es el tope recomendado sin medir; los cortes profundos exigen validación.",
        recommended = "6 dB.",
        calibration = "N0+; cortes profundos (más de 6 dB) solo validados en N2+ multizona."
    ),
    HcrSliderSpec(
        id = "25", title = "Cruce de graves (Hz)",
        get = { it.crossoverHz }, set = { s, v -> s.copy(crossoverHz = v) },
        range = 40f..160f, format = "%.0f", unit = " Hz",
        what = "La frecuencia donde los graves pasan a manos del subwoofer.",
        how = "80 Hz es solo el punto de partida, no un valor universal: se ajusta con medición.",
        recommended = "80 Hz.",
        calibration = "N1+ (Genezi): en N0 se usa 80 Hz como partida.",
        enabled = { profileLevel -> profileLevel >= 1 },
        lockedReason = { "Fijo en 80 Hz en N0: el cruce medido llega con la topología N1 (Genezi)." }
    ),
    HcrSliderSpec(
        id = "26", title = "Transición Focus ↔ Halo",
        get = { it.perceptualTransition }, set = { s, v -> s.copy(perceptualTransition = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "El cambio suave entre presentación enfocada (Focus) y envolvente (Halo).",
        how = "Apagado en esta versión.",
        recommended = "0.",
        calibration = "BLOQUEADO en la 520 hasta tener pruebas A/B que lo validen.",
        enabled = { false },
        lockedReason = { "Bloqueado en la 520: falta la validación A/B." }
    ),
    HcrSliderSpec(
        id = "27", title = "Histéresis de transición",
        get = { it.transitionHysteresis }, set = { s, v -> s.copy(transitionHysteresis = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Evita que el sistema salte entre Focus y Halo por cambios pequeños: es el freno de la transición.",
        how = "Solo tiene sentido con la transición activa (control 26).",
        recommended = "50.",
        calibration = "Solo con el control 26; bloqueado mientras el 26 esté bloqueado.",
        enabled = { false },
        lockedReason = { "Bloqueado: depende de la transición (26), bloqueada en la 520." }
    ),
    HcrSliderSpec(
        id = "30", title = "Margen de reserva",
        get = { it.reserveMargin }, set = { s, v -> s.copy(reserveMargin = v) },
        range = 0f..100f, format = "%.0f", unit = "",
        what = "Cuánto margen limpio se guarda para que los altavoces no se fuercen. No es volumen.",
        how = "70 guarda un margen amplio y seguro.",
        recommended = "70.",
        calibration = "N0+: activo."
    )
)

/**
 * PortalControlCard — portal HCR (P5).
 *
 * REORG 524: los candados de nivel (N0→N3) ya se muestran en cada slider
 * bloqueado con su motivo; lo que faltaba era el botón que desbloquea:
 * [MEDIR AHORA] abre el barrido/medición de sala (el dueño es CONTROL
 * CLÁSICO, que recibe `onOpenMeasure`). Sin callback, el botón no se
 * muestra: el candado nunca finge estar activo ni esconde el camino.
 */
@Composable
fun PortalControlCard(
    modifier: Modifier = Modifier,
    onOpenMeasure: (() -> Unit)? = null
) {
    val context = LocalContext.current
    var state by remember { mutableStateOf(loadHcrState(context)) }
    var telemetry by remember { mutableStateOf(HcrTelemetryUi()) }
    // 2.5.523 C8: detector de reinicio del daemon (generación HCR). No es
    // estado de UI: solo lo lee el bucle de telemetría.
    var lastHcrGen by remember { mutableStateOf(-1L) }
    var hcrStatusTick by remember { mutableStateOf(0) }
    var showCalibrationInfo by remember { mutableStateOf(false) }
    var showResetConfirm by remember { mutableStateOf(false) }

    // Lee telemetría HCR + id del perfil cargado (una sola lectura).
    fun readTelemetry(): HcrTelemetryUi = runCatching {
        val a = DSPBridge.getHcrTelemetry() // 23 floats, orden HcrTelemetryV2
        HcrTelemetryUi(
            xiMean = a.getOrElse(0) { 0f },
            xiMin = a.getOrElse(1) { 0f },
            reserveDbMin = a.getOrElse(11) { 0f },
            distortion = a.getOrElse(12) { 0f },
            latencyMs = a.getOrElse(14) { 0f },
            cpu = Float.NaN, // sin fuente en HCR V2
            profileLevel = a.getOrElse(18) { 0f }.toInt().coerceIn(0, 4),
            profileId = DSPBridge.getHcrProfileId(),
            thermalTier = a.getOrElse(19) { 0f }.toInt(),
            xruns = a.getOrElse(20) { 0f },
            p95Ms = a.getOrElse(15) { 0f },
            p99Ms = a.getOrElse(16) { 0f },
            hcrActive = (a.getOrElse(22) { 0f } != 0f)
        )
    }.getOrDefault(HcrTelemetryUi())

    // Re-empuja el estado guardado al entrar + telemetría cada 500 ms.
    // 2.5.523 C5: al entrar, auto-carga del perfil instalado (N2 APROX si
    // está, fallback N1 si no; idempotente en JNI). Sin esa carga la UI
    // seguiría en N1 y los sliders N2 seguirían bloqueados. El empuje
    // inicial usa el nivel real tras la carga, nunca 0 (el 0 degradaba
    // al daemon a nivel 0 cada vez que se abría la tarjeta).
    LaunchedEffect(Unit) {
        val loadedLevel = DSPBridge.autoLoadHcrProfile().coerceIn(0, 4)
        telemetry = readTelemetry()
        val entryLevel = if (loadedLevel >= 0) loadedLevel else telemetry.profileLevel
        runCatching {
            pushHcrToNative(
                sanitizeHcrState(
                    state, entryLevel,
                    telemetry.profileId.startsWith("hcr-aprox-")
                ),
                entryLevel,
                telemetry.profileId.startsWith("hcr-aprox-")
            )
        }
        while (true) {
            delay(500)
            telemetry = readTelemetry()
            // 2.5.523 C8 (HCR prendido sí o sí): el daemon guarda su estado
            // HCR solo en memoria; tras reiniciar, hcrGen vuelve a 0 y el
            // bus publica neutro OFF. Detectarlo por la generación (cada
            // ~5 s, en IO para no bloquear la UI) y re-empujar el perfil
            // cargado sin tocar la UI. Throttle: solo en la transición
            // (gen cae o es 0 con perfil cargado); si el daemon no
            // responde, nada (la próxima comprobación reintenta).
            if (++hcrStatusTick % 10 == 0) {
                val hcrStatus = withContext(Dispatchers.IO) {
                    runCatching { OmegaEngineBridge.getHcrStatus() }.getOrNull()
                }
                val gen = hcrStatus?.optLong("generation", -1L) ?: -1L
                if (gen >= 0L && (gen == 0L || (lastHcrGen > 0L && gen < lastHcrGen))) {
                    val lvl = DSPBridge.autoLoadHcrProfile().coerceIn(0, 4)
                    if (lvl >= 0) {
                        runCatching {
                            pushHcrToNative(
                                sanitizeHcrState(
                                    state, lvl,
                                    telemetry.profileId.startsWith("hcr-aprox-")
                                ),
                                lvl,
                                telemetry.profileId.startsWith("hcr-aprox-")
                            )
                        }
                    }
                }
                if (gen >= 0L) lastHcrGen = gen
            }
        }
    }

    fun apply(next: HcrUiState) {
        val safe = sanitizeHcrState(
            next, telemetry.profileLevel,
            telemetry.profileId.startsWith("hcr-aprox-")
        )
        state = safe
        saveHcrState(context, safe)
        runCatching { pushHcrToNative(safe, telemetry.profileLevel, telemetry.profileId.startsWith("hcr-aprox-")) }
    }

    val profileLevel = telemetry.profileLevel
    val isAprox = telemetry.profileId.startsWith("hcr-aprox-")
    val orbitBlockedReason =
        "ORBIT bloqueado: exige perfil N2 (ahora N$profileLevel) y confianza de trayectoria ≥ 0.65 (aún sin medir)."

    Card(
        modifier = modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceVariant
        )
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "PHA-6 · PORTAL HCR",
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold
                )
                Switch(
                    checked = state.enabled,
                    onCheckedChange = { on -> apply(state.copy(enabled = on)) }
                )
            }
            Text(
                text = "EXPERIMENTAL — 2.5.520",
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.Bold,
                color = MaterialTheme.colorScheme.primary
            )
            Text(
                text = if (state.enabled)
                    "ACTIVO · 2.0 · FOCUS · mezcla HCR 35 (plan N0)"
                else
                    "OFF · BYPASS BIT-EXACTO (ruta legacy)",
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.primary
            )
            // 2.5.523 C6: etiqueta del perfil cargado. El APROX es sintético
            // (modelo de sala + datasheets), NO medido — que el usuario lo
            // vea sin ambigüedad; el Barrido real sigue pendiente.
            // 2.5.528 ítem 1: con APROX N2 la curvatura/flujo son estimados,
            // NO medidos — la etiqueta lo dice explícito.
            Text(
                text = if (telemetry.profileId.startsWith("hcr-aprox-"))
                    "Perfil: APROX N2 — curvatura/flujo estimados, NO medidos (Barrido pendiente)"
                else
                    "Perfil: ${telemetry.profileId.ifBlank { "genezi-n1" }}",
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.Bold,
                color = MaterialTheme.colorScheme.primary
            )
            Spacer(modifier = Modifier.height(8.dp))

            // ── 01 · Interruptor maestro (spec en UI) ──────────────────────
            HcrSpecText(
                what = "El interruptor maestro del portal: enciende el procesado HCR o vuelve a la ruta original.",
                how = "Actívalo para probar el portal; apágalo y el sonido vuelve exactamente a la ruta original.",
                recommended = "ACTIVO en 2.0 (orden de Esse).",
                calibration = "N0 activo."
            )
            Spacer(modifier = Modifier.height(8.dp))

            // ── Fila de estado en lectura, cada 500 ms ─────────────────────
            Text(
                text = "ξ medio ${"%.2f".format(telemetry.xiMean)} · " +
                    "ξ mín ${"%.2f".format(telemetry.xiMin)} · " +
                    "Perfil N$profileLevel" + (if (isAprox) " (APROX)" else "") + " · " +
                    "Reserva mín ${"%.1f".format(telemetry.reserveDbMin)} dB · " +
                    "Distorsión ${"%.3f".format(telemetry.distortion)}",
                style = MaterialTheme.typography.bodySmall
            )
            Text(
                text = "Latencia ${"%.1f".format(telemetry.latencyMs)} ms · " +
                    "CPU — · " +
                    "Tier térmico ${telemetry.thermalTier} · " +
                    "Xruns ${"%.0f".format(telemetry.xruns)} · " +
                    "HCR ${if (telemetry.hcrActive) "RENDERIZANDO" else "EN ESPERA"}",
                style = MaterialTheme.typography.bodySmall
            )
            Text(
                text = "Rango temporal — · β_R — · " +
                    "p95 ${"%.1f".format(telemetry.p95Ms)} ms · " +
                    "p99 ${"%.1f".format(telemetry.p99Ms)} ms · " +
                    "Temperatura —.",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Text(
                text = "Topología Genezi precargada como N1 (sala 4,0 × 7,0 m; bocinas a 2,60 m; escucha a 3,00 m). " +
                    "El nivel que ves arriba es el que reporta el motor.",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            // REORG 524 (P5): el botón que desbloquea. Medir sube el nivel
            // del perfil (N0→N3) y abre los sliders hoy bloqueados.
            if (onOpenMeasure != null) {
                Spacer(modifier = Modifier.height(8.dp))
                OutlinedButton(onClick = onOpenMeasure, modifier = Modifier.fillMaxWidth()) {
                    Text("MEDIR AHORA · subir de nivel (N0→N3)", fontWeight = FontWeight.Bold)
                }
            }
            Spacer(modifier = Modifier.height(8.dp))

            // ── 02 · Sistema de salida ─────────────────────────────────────
            Text(text = "02 · Sistema de salida", style = MaterialTheme.typography.labelLarge)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                HcrChip("AUTO", 0, state.layout, true) { apply(state.copy(layout = 0)) }
                HcrChip("2.0", 1, state.layout, true) { apply(state.copy(layout = 1)) }
                HcrChip("2.1", 2, state.layout, true) { apply(state.copy(layout = 2)) }
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                HcrChip("5.1", 3, state.layout, true) { apply(state.copy(layout = 3)) }
                HcrChip("7.1", 4, state.layout, true) { apply(state.copy(layout = 4)) }
                HcrChip("7.1.4", 5, state.layout, true) { apply(state.copy(layout = 5)) }
                HcrChip("ARRAY", 6, state.layout, profileLevel >= 3) { apply(state.copy(layout = 6)) }
            }
            HcrSpecText(
                what = "Qué sistema de altavoces tienes conectado. AUTO solo declara lo que el sistema entrega de verdad.",
                how = "Elige tu sistema; en 2.0 deja 2.0. Los modos multicanal exigen que el sistema entregue esos canales de verdad.",
                recommended = "2.0 (Genezi).",
                calibration = "N0+; ARRAY exige N3+ (perfil de array medido)."
            )
            if (profileLevel < 3) {
                Text(
                    text = "ARRAY bloqueado: exige perfil N3+.",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Spacer(modifier = Modifier.height(8.dp))

            // ── 03 · Modo de campo (LIVE_ARRAY oculto en móvil 2.0) ────────
            Text(text = "03 · Modo de campo", style = MaterialTheme.typography.labelLarge)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                HcrChip("REFERENCE", 0, state.mode, true) { apply(state.copy(mode = 0)) }
                HcrChip("FOCUS", 1, state.mode, true) { apply(state.copy(mode = 1)) }
                HcrChip("HALO", 2, state.mode, true) { apply(state.copy(mode = 2)) }
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                HcrChip("ORBIT", 3, state.mode, orbitAllowed(profileLevel)) {
                    apply(state.copy(mode = 3))
                }
                HcrChip("IMPACT", 4, state.mode, true) { apply(state.copy(mode = 4)) }
                HcrChip("CINEMA", 5, state.mode, true) { apply(state.copy(mode = 5)) }
            }
            HcrSpecText(
                what = "El carácter del campo: referencia fiel, asiento principal, envolvencia, movimiento, pegada o cine.",
                how = "FOCUS es el modo de prueba de la 520. ORBIT mueve objetos y es el modo con más riesgo: está bloqueado hasta medir.",
                recommended = "FOCUS.",
                calibration = "N0+; ORBIT gated (N2 + confianza de trayectoria ≥ 0.65); LIVE_ARRAY oculto en móvil 2.0."
            )
            Text(
                text = when (state.mode) {
                    1 -> "FOCUS: optimiza el asiento principal, centro y localización."
                    2 -> "HALO: envolvencia desde la componente ambiental permitida, sin vaciar el centro."
                    3 -> "ORBIT: mueve objetos con trayectoria medida (gated)."
                    4 -> "IMPACT: ataque y articulación sin subir el volumen general."
                    5 -> "CINEMA: respeta los canales y objetos del sistema real."
                    else -> "REFERENCE: corrección mínima, máxima fidelidad a la entrada."
                },
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            if (!orbitAllowed(profileLevel)) {
                Text(
                    text = orbitBlockedReason,
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Spacer(modifier = Modifier.height(8.dp))

            // ── 04–30 · Controles deslizantes (spec completa cada uno) ─────
            for (spec in HCR_SLIDERS) {
                HcrSlider(spec, state, profileLevel, isAprox) { apply(spec.set(state, it)) }
                Spacer(modifier = Modifier.height(4.dp))
            }
            Spacer(modifier = Modifier.height(4.dp))

            // ── 24 · Gestión de graves ─────────────────────────────────────
            Text(text = "24 · Gestión de graves", style = MaterialTheme.typography.labelLarge)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                HcrChip("AUTO", 0, state.bassManagement, true) {
                    apply(state.copy(bassManagement = 0))
                }
                HcrChip("OFF", 1, state.bassManagement, true) {
                    apply(state.copy(bassManagement = 1))
                }
                HcrChip("MANUAL", 2, state.bassManagement, true) {
                    apply(state.copy(bassManagement = 2))
                }
            }
            HcrSpecText(
                what = "Quién manda en el cruce de graves y en el subwoofer: un solo dueño, sin dos controles peleando.",
                how = "AUTO deja que el sistema decida si hay subwoofer real. MANUAL solo si sabes qué cruce quieres.",
                recommended = "AUTO si hay subwoofer real (2.1).",
                calibration = "N0+."
            )
            Spacer(modifier = Modifier.height(8.dp))

            // ── 28 · Aprendizaje de preferencia (bloqueado OFF) ────────────
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(text = "28 · Aprender de tus gustos", style = MaterialTheme.typography.labelLarge)
                Switch(checked = false, onCheckedChange = null, enabled = false)
            }
            HcrSpecText(
                what = "Aprender de tus comparaciones A/B para afinar el portal.",
                how = "Apagado en esta versión: solo aprende de comparaciones explícitas y reversibles.",
                recommended = "OFF.",
                calibration = "BLOQUEADO en la 520."
            )
            Spacer(modifier = Modifier.height(8.dp))

            // ── 29 · Protección del transductor (siempre ON) ───────────────
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(text = "29 · Protección de altavoces", style = MaterialTheme.typography.labelLarge)
                Switch(checked = true, onCheckedChange = null, enabled = false)
            }
            HcrSpecText(
                what = "La protección de tus altavoces: reserva de excursión, potencia, distorsión y temperatura.",
                how = "Siempre encendido; no se puede apagar.",
                recommended = "ON, siempre.",
                calibration = "SIEMPRE ACTIVO, no desactivable."
            )
            Spacer(modifier = Modifier.height(8.dp))

            // ── 31 · Calibración (botón con cancelación) ───────────────────
            Text(text = "31 · Calibración de sala", style = MaterialTheme.typography.labelLarge)
            HcrSpecText(
                what = "Mide tu sala y tus altavoces para subir de nivel de perfil (N0 → N2+).",
                how = "Necesita que estés presente y 5–9 puntos de medición con barridos moderados.",
                recommended = "Cuando tengas 15 minutos tranquilos.",
                // 2.5.523: con perfil APROX la línea dice APROX, nunca "medido".
                calibration = if (isAprox) "APROX (sintético, no medido): perfil N2 por modelo de sala + datasheets; el Barrido real sigue pendiente." else "N0+; N2+ exige barridos."
            )
            if (!showCalibrationInfo) {
                Button(onClick = { showCalibrationInfo = true }) {
                    Text("INICIAR CALIBRACIÓN")
                }
            } else {
                Text(
                    text = "La calibración HCR (barridos por altavoz) aún no está cableada: llega con el frente 10. " +
                        "Cuando esté lista pedirá que estés presente y te guiará por 5–9 puntos.",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                OutlinedButton(onClick = { showCalibrationInfo = false }) {
                    Text("CANCELAR")
                }
            }
            Spacer(modifier = Modifier.height(8.dp))

            // ── 32 · Reset de perfil (solo local, no toca el audio) ─────────
            Text(text = "32 · Borrar perfil guardado", style = MaterialTheme.typography.labelLarge)
            HcrSpecText(
                what = "Borra solo el perfil guardado en este teléfono.",
                how = "No toca la ruta de audio ni el sonido: solo olvida la medición guardada.",
                recommended = "Solo si la sala o el equipo cambió.",
                calibration = "N0+."
            )
            if (!showResetConfirm) {
                OutlinedButton(onClick = { showResetConfirm = true }) {
                    Text("BORRAR PERFIL LOCAL")
                }
            } else {
                Text(
                    text = "¿Borrar el perfil HCR guardado y volver a los valores N0 (ACTIVO 2.0, FOCUS, mezcla 35)? " +
                        "El sonido no cambia: solo se olvida la medición guardada.",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = {
                        context.getSharedPreferences(HCR_PREFS, Context.MODE_PRIVATE)
                            .edit().clear().apply()
                        showResetConfirm = false
                        apply(HcrUiState())
                    }) { Text("SÍ, BORRAR") }
                    OutlinedButton(onClick = { showResetConfirm = false }) {
                        Text("CANCELAR")
                    }
                }
            }
        }
    }
}

@Composable
private fun HcrChip(label: String, value: Int, selected: Int, enabled: Boolean, onClick: () -> Unit) {
    if (selected == value) {
        Button(onClick = onClick, enabled = enabled) { Text(label) }
    } else {
        OutlinedButton(onClick = onClick, enabled = enabled) { Text(label) }
    }
}

/** Bloque de especificación en lenguaje público: PARA QUÉ / CÓMO / NIVEL / CALIBRADO. */
@Composable
private fun HcrSpecText(what: String, how: String, recommended: String, calibration: String) {
    Column(modifier = Modifier.fillMaxWidth()) {
        Text(
            text = "Para qué: $what",
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
        Text(
            text = "Cómo se usa: $how",
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
        Text(
            text = "Nivel recomendado: $recommended",
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
        Text(
            text = "Calibrado: $calibration",
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
    }
}

@Composable
private fun HcrSlider(
    spec: HcrSliderSpec,
    state: HcrUiState,
    profileLevel: Int,
    isAprox: Boolean = false,
    onChange: (Float) -> Unit
) {
    val value = spec.get(state)
    // 2.5.523: con perfil APROX el 22 (refuerzo máximo) queda bloqueado en
    // 0 dB — corrección solo de corte; el resto de sliders N2 sí se liberan.
    // 2.5.528 ítem 1: con perfil APROX los 10–13 se DESBLOQUEAN como
    // ESTIMADOS (sin malla medida ni sensor; tope 50 por sanitize). El
    // `enabled` del spec solo conoce el nivel, así que el desbloqueo APROX
    // vive aquí, con el mismo patrón que aproxLocked. Sin APROX, el gate
    // N3 del spec sigue intacto.
    val aproxLocked = isAprox && spec.id == "22"
    val aproxCurvatureUnlocked =
        isAprox && (spec.id == "10" || spec.id == "11" || spec.id == "12" || spec.id == "13")
    val enabled = (spec.enabled(profileLevel) || aproxCurvatureUnlocked) && !aproxLocked
    val lockedReason = if (aproxLocked) {
        "Bloqueado en 0 dB: perfil APROX (sintético, sin medición) — corrección solo de corte."
    } else if (enabled) null else spec.lockedReason(profileLevel)
    Column(modifier = Modifier.fillMaxWidth()) {
        Text(
            text = "${spec.id} · ${spec.title} (${spec.format.format(value)}${spec.unit})",
            style = MaterialTheme.typography.bodySmall
        )
        Slider(
            value = value,
            onValueChange = onChange,
            valueRange = spec.range,
            enabled = enabled,
            modifier = Modifier.fillMaxWidth()
        )
        HcrSpecText(
            what = spec.what,
            how = spec.how,
            recommended = spec.recommended,
            calibration = spec.calibration
        )
        if (lockedReason != null) {
            Text(
                text = lockedReason,
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}
