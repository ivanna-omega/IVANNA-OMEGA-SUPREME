package com.ivanna.omega.audio

/**
 * F4a — Métricas de la ruta activa (v2.5.512, Lote 5).
 *
 * Lógica PURA (sin Android, sin JNI, sin socket): resuelve qué ruta está
 * activa, de dónde salen RMS/peak y si esos niveles están frescos,
 * desactualizados o ausentes. La testean los unit tests JVM
 * (`RouteMetricsTest`); [OmegaMetrics.refreshFromNative] solo lee las
 * fuentes y delega aquí.
 *
 * ── Fuentes verificadas en código (NO inventadas) ─────────────────────
 * 1. Beacon Ruta B: `RouteArbiter.systemWideEffectProcessing()`
 *    (`RouteArbiter.kt:99`) — ENABLED_IDLE o PROCESSING del beacon que el
 *    propio efecto mantiene (`DSPBridge.effectState()`). Un efecto
 *    REGISTRADO pero mudo NO es procesamiento real: solo el beacon
 *    confirma Ruta B.
 * 2. Telemetría con atribución de ruta:
 *    `IvannaNativeLib.nativeGetUnifiedPipelineStatus()` (FloatArray[8]:
 *    [0]=activeRoute 0=NONE 1=RouteA 2=RouteB, [1]=rms, [2]=peak, …;
 *    JNI `ivanna_omega_jni.cpp` ~6860). [1]/[2] son `g_lastRawRms` /
 *    `g_lastRawPeak`, escritos por `nativeProcess` (Ruta A) Y por
 *    `audioRouteBridgeLoop` (Ruta B, cada 30 ms, leyendo el bus LOCAL del
 *    efecto `/data/adb/ivanna_omega/omega_effect_ctrl_local` — NO el
 *    snapshot del daemon). El último escritor gana en el nativo; [0] dice
 *    CUÁL fue. Fallback: `nativeGetAdaptiveTelemetry()` ([0]=rms,
 *    [1]=peak, mismos átomos, sin atribución de ruta).
 * 3. Evidencia del daemon (estado de sesión, SIN niveles):
 *    `OmegaEngineBridge.requestControlPlaneEvidence()` (GET_STATUS) da
 *    generación del snapshot, frames procesados, effectState, status y
 *    sesión descubierta — pero NO RMS/peak. Los niveles de Ruta B NO
 *    salen del socket del daemon.
 *
 * ── Corrección a la premisa del plan ───────────────────────────────────
 * El plan citaba "RMS @420 y peak @424 en el snapshot". Es FALSO contra
 * `omega_control_bus.h` (struct `OmegaDspSnapshot`, sizeof 856, ABI v18):
 * raw_rms está en el offset 412 y raw_peak en 416 (verificado por conteo
 * de campos; el propio header lo confirma: "effect_frames sigue en 440,
 * raw_rms en 412"). En 420 vive `supreme_declipped_peaks` (uint32,
 * contador) y en 424 `supreme_tape_mag` (float): leer 420/424 como
 * RMS/peak fabricaría métricas basura. Además el snapshot del daemon trae
 * raw_rms/raw_peak en 0 SIEMPRE salvo espejo
 * (`omega_snapshot_telemetry.h`, `effect_telemetry_mirror.h`: el daemon
 * solo COPIA la telemetría del bus local del efecto, con edad máxima
 * 2000 ms). Por eso la app NO lee el archivo del snapshot directamente:
 * usa el puente nativo (punto 2) + GET_STATUS (punto 3). NINGÚN valor se
 * lee de 420/424 en este lote.
 *
 * ── Semántica stale/unavailable (regla obligatoria del plan) ───────────
 * - NUNCA se usa 0 como placeholder de dato ausente.
 * - UNAVAILABLE: no hay fuente viva para los niveles (ninguna ruta
 *   activa, o la ruta activa aún no publicó niveles). rms/peak quedan en
 *   null (sin dato), nunca en 0.0.
 * - STALE: la ruta está viva pero la tupla (rms, peak) lleva congelada
 *   más de [STALE_AFTER_MS] sin confirmación. Se muestra
 *   "Desactualizado · hace Xs" con los ÚLTIMOS valores conocidos, nunca
 *   como 0.
 * - FRESH: la tupla cambió (o se confirmó) dentro de [STALE_AFTER_MS].
 * - Excepción documentada (silencio real, no stale): tupla (0, 0) con la
 *   ruta viva es silencio, no dato congelado: un efecto en espera
 *   (ENABLED_IDLE) o una captura sin señal publican 0.0 de verdad, y el
 *   puente nativo además NO republica ceros repetidos
 *   (`audioRouteBridgeLoop`: sin señal y sin cambio no publica). Sin esta
 *   excepción todo silencio se marcaría desactualizado.
 * - Falso positivo conocido: un tono estacionario puro (RMS/peak
 *   constantes >5 s con PROCESSING) se marca STALE. Solo afecta a la
 *   etiqueta de frescura de los niveles — la ruta y dspActive no se ven
 *   afectados — y la evidencia del daemon (frames avanzando) lo rescata
 *   cuando está disponible (`routeBLivenessConfirmed`).
 * ── Reutilización (principio 512: un solo modelo por concepto) ────────
 * `ActiveRoute` NO se redefine aquí: es el enum compartido de
 * `IvannaUnifiedPipeline.kt` (NONE/ROUTE_A/ROUTE_B + UNKNOWN/BOTH
 * añadidos por F4a). El pipeline nativo nunca emite BOTH ni UNKNOWN;
 * solo el resolver de este archivo los produce (beacon + captura +
 * motor). v2.5.530: la píldora "RUTA A/B" del encabezado
 * (IvannaOmniComponents.OmniHeroHeader) YA se alimenta de la salida de
 * este resolver (`OmegaMetrics.shared.activeRoute`), no del
 * PipelineState crudo: con la app abierta + YouTube Music en Ruta B el
 * encabezado dice RUTA B, no "A + B (solapadas)" ni "SIN AUDIO".
 */
/** De qué ruta salen los RMS/peak que muestra el panel. */
enum class LevelsSource {
    NONE,
    ROUTE_A,
    ROUTE_B
}

enum class MetricFreshness {
    FRESH,
    STALE,
    UNAVAILABLE
}

/** Señales de entrada de un tick de refresco (todo ya leído fuera). */
data class RouteMetricsInput(
    /**
     * Motor adaptativo (worker ADE) corriendo. v2.5.530: YA NO cuenta
     * solo como evidencia de Ruta A — el motor puede estar encendido
     * con la app abierta mientras suena YouTube Music por Ruta B, y
     * antes eso fabricaba un "A + B (solapadas)" fantasma. Se conserva
     * como entrada informativa (diagnóstico); la evidencia de Ruta A
     * es [capturing] o [unifiedActiveRoute] == 1.
     */
    val engineRunning: Boolean,
    val capturing: Boolean,
    /** Beacon PROCESSING (efecto insertado y procesando bloques). */
    val routeBProcessing: Boolean,
    /** Beacon ENABLED_IDLE (efecto insertado y habilitado, sin bloques). */
    val routeBEnabledIdle: Boolean,
    /** [0] de nativeGetUnifiedPipelineStatus: 0/1/2, null = ilegible. */
    val unifiedActiveRoute: Int?,
    /** [1] del unified status (o [0] de la telemetría como fallback). */
    val rms: Float?,
    /** [2] del unified status (o [1] de la telemetría como fallback). */
    val peak: Float?,
    /** Reloj monotónico (SystemClock.elapsedRealtime), en ms. */
    val nowMs: Long,
    /**
     * Confirmación externa de vida de Ruta B: la evidencia del daemon
     * (GET_STATUS) vio `processedFrames` avanzar desde la lectura
     * anterior. Rescata de STALE una tupla congelada cuando el efecto
     * sigue procesando (p. ej. tono estacionario).
     */
    val routeBLivenessConfirmed: Boolean = false,
    /**
     * v2.5.531 — Foco de audio (BOTH): la ruta cuyo reproductor tiene
     * el foco de audio. Ruta A = el puente propio suena (su AudioTrack
     * tiene el foco); Ruta B = suena una app externa con el foco
     * (isMusicActive y el puente parado). Si ninguna lo tiene, manda
     * el último publicador (comportamiento 530). El foco NO re-empuja
     * estado ni reinicia el modelo LPC de la otra ruta: cada ruta
     * conserva su tupla y su edad (ver [RouteMetricsState]).
     */
    val routeAFocused: Boolean = false,
    val routeBFocused: Boolean = false,
    /**
     * v2.5.531 — Fallback por espejo (GET_TELEMETRY, espejo del daemon
     * ≤2000 ms): niveles de Ruta B cuando el puente nativo no publica
     * unified fresco. Solo se usan si el beacon confirma Ruta B; la
     * edad es la del espejo, no la de la lectura. null = sin espejo.
     */
    val mirrorRms: Float? = null,
    val mirrorPeak: Float? = null,
    /** Edad del espejo en ms (cuánto lleva esa muestra); null = sin espejo. */
    val mirrorAgeMs: Long? = null,
    /** Sesión que sella el espejo (telemetry_session_id); null = sin espejo. */
    val mirrorSessionId: Int? = null
)

/** Estado resuelto de un tick (lo que publica el panel). */
data class RouteMetricsState(
    val activeRoute: ActiveRoute,
    val dspActive: Boolean,
    /** Beacon válido (ENABLED_IDLE o PROCESSING): Ruta B confirmada. */
    val routeBConfirmed: Boolean,
    /** Beacon PROCESSING (hay bloques DSP reales en Ruta B). */
    val routeBProcessing: Boolean,
    val levelsSource: LevelsSource,
    val levelsFreshness: MetricFreshness,
    /** Edad del último nivel confirmado, en ms; null = sin dato. */
    val levelsAgeMs: Long?,
    /** Últimos niveles conocidos; null = nunca se publicó ninguno. */
    val rms: Float?,
    val peak: Float?,
    /** nowMs del último nivel confirmado (interno; para el siguiente tick). */
    val lastLevelsConfirmedMs: Long?,
    /**
     * v2.5.531 — true cuando los niveles mostrados vienen del espejo
     * del daemon (GET_TELEMETRY), no del puente nativo. La pantalla
     * lo marca «vía espejo» para no confundir un espejo con el puente
     * vivo. false = puente nativo (unified) o sin fuente.
     */
    val levelsViaMirror: Boolean = false,
    /**
     * v2.5.531 — Última tupla conocida POR RUTA (BOTH por foco): cada
     * ruta conserva su modelo y su edad; el cambio de foco solo elige
     * cuál se muestra, nunca borra la otra. null = esa ruta aún no
     * publicó niveles en esta sesión.
     */
    val lastRouteARms: Float? = null,
    val lastRouteAPeak: Float? = null,
    val lastRouteBRms: Float? = null,
    val lastRouteBPeak: Float? = null,
    /** nowMs de la última confirmación de cada ruta (frescura por ruta). */
    val lastRouteAConfirmedMs: Long? = null,
    val lastRouteBConfirmedMs: Long? = null
)

/**
 * v2.5.531 — Niveles de Ruta B por el espejo del daemon (fallback
 * GET_TELEMETRY). El espejo copia el bus local del efecto (ya sellado
 * por sesión y con puerta de señal 530); un cero huérfano no se cuela
 * por ningún camino. `ageMs` es la edad de la muestra del espejo.
 */
data class RouteBMirrorLevels(
    val rms: Float,
    val peak: Float,
    /** Edad de la muestra del espejo en ms (0 = recién copiada). */
    val ageMs: Long,
    /** Sesión que sella el espejo (telemetry_session_id, 0 = sin sello). */
    val sessionId: Int = 0,
    /** Generación del snapshot del daemon que trae el espejo. */
    val generation: Long = 0L
) {
    /** El espejo solo vale fresco (≤2000 ms, lo que garantiza el daemon). */
    val isFresh: Boolean get() = ageMs in 0..RouteMetricsResolver.MIRROR_MAX_AGE_MS
}

/**
 * v2.5.531 — Regla de presentación del beacon (H4): conserva el último
 * valor hardware VÁLIDO + su edad («hace Xs») cuando se pierde el lock,
 * en vez de parpadear entre valor y «no válido». Puro y testeable: la
 * pantalla solo lee [BeaconHoldState]; el ritmo de 2 s es el refresco
 * de la pantalla, no el beacon.
 */
data class BeaconHoldState(
    val rateHz: Float? = null,
    val driftPpm: Float? = null,
    /** elapsedRealtime (ms) de la última medición válida; null = nunca. */
    val validAtMs: Long? = null
) {
    /** Edad del último valor válido en ms; null = nunca hubo uno. */
    fun ageMs(nowMs: Long): Long? = validAtMs?.let { nowMs - it }
}

object BeaconHold {
    /**
     * Actualiza el último válido: solo una medición plausible (válida y
     * dentro de ±2000 ppm, el chequeo de artefacto de la 518) renueva
     * el valor; una medición no válida conserva el anterior con su edad
     * creciente. Nunca se inventa un valor ni se borra el último bueno.
     */
    fun update(
        prev: BeaconHoldState,
        valid: Boolean,
        rateHz: Float,
        driftPpm: Float,
        nowMs: Long
    ): BeaconHoldState {
        val plausible = valid && rateHz.isFinite() && driftPpm.isFinite() &&
            kotlin.math.abs(driftPpm) <= 2000f && rateHz in 8_000f..768_000f
        return if (plausible) BeaconHoldState(rateHz, driftPpm, nowMs) else prev
    }
}

/**
 * Evidencia del daemon para el panel (estado de sesión, SIN niveles).
 * La construye quien llama al socket y la entrega ya parseada, para que
 * este módulo no dependa del puente Magisk (sin ciclo audio→magisk).
 *
 * Nombre propio (RouteBSessionEvidence, NO RouteBEvidence): la clase
 * `RouteBEvidence` ya existe en `RouteBDoctor.kt` (evidencia del doctor,
 * con beacon/sesión/log) y redefinirla aquí rompía la compilación
 * (Redeclaration + todos los usos ambiguos). Cada evidencia, su clase.
 */
data class RouteBSessionEvidence(
    val snapshotGeneration: Long,
    val processedFrames: Long,
    val effectState: Int,
    val status: String,
    val sessionPackage: String,
    /** v2.5.531 — sesión viva descubierta por el daemon (0 = ninguna). */
    val discoveredSessionId: Int = 0
)

object RouteMetricsResolver {

    /**
     * Umbral de frescura: el panel refresca a 2 Hz, el puente nativo
     * publica cada 30 ms y el espejo del daemon cada ~1 s. 5 s son 10
     * ciclos de refresco perdidos: si la tupla no se confirmó en ese
     * tiempo con la ruta viva, el dato está desactualizado.
     */
    const val STALE_AFTER_MS = 5_000L

    /** Intervalo mínimo entre consultas GET_STATUS al daemon (socket). */
    const val EVIDENCE_MIN_INTERVAL_MS = 2_000L

    /** Edad máxima del espejo para valer como fresco (lo que garantiza el daemon). */
    const val MIRROR_MAX_AGE_MS = 2_000L

    fun initial(): RouteMetricsState = RouteMetricsState(
        activeRoute = ActiveRoute.UNKNOWN,
        dspActive = false,
        routeBConfirmed = false,
        routeBProcessing = false,
        levelsSource = LevelsSource.NONE,
        levelsFreshness = MetricFreshness.UNAVAILABLE,
        levelsAgeMs = null,
        rms = null,
        peak = null,
        lastLevelsConfirmedMs = null,
        levelsViaMirror = false
    )

    fun resolve(prev: RouteMetricsState, input: RouteMetricsInput): RouteMetricsState {
        val routeBConfirmed = input.routeBProcessing || input.routeBEnabledIdle
        // v2.5.530 (regla de huérfanas): Ruta A exige EVIDENCIA DE
        // PROCESAMIENTO, no solo motor encendido. `engineRunning` es el
        // worker ADE corriendo, NO bloques reales de Ruta A: con la app
        // abierta + YouTube Music en Ruta B, el motor está encendido y
        // antes eso fabricaba BOTH. Evidencia válida: captura activa, o
        // unified==1 (fresco por construcción: effectiveActiveRoute solo
        // devuelve 1 si `nativeProcess` corrió hace ≤2 s — y desde la
        // 531 TAMBIÉN si la captura publicó hace ≤2 s: la captura ES
        // Ruta A, fuente 3; V-4).
        val routeAActive = input.capturing || input.unifiedActiveRoute == 1
        val dspActive = routeAActive || routeBConfirmed
        val activeRoute = when {
            routeAActive && routeBConfirmed -> ActiveRoute.BOTH
            routeBConfirmed -> ActiveRoute.ROUTE_B
            routeAActive -> ActiveRoute.ROUTE_A
            else -> ActiveRoute.NONE
        }

        // ── Tuplas POR RUTA (v2.5.531, BOTH por foco) ──────────────────
        // El unified es "último escritor gana": cada tick actualiza SOLO
        // la tupla de la ruta que publicó. La otra conserva su última
        // tupla y su edad: el cambio de foco elige cuál se muestra, nunca
        // borra la otra ni reinicia su modelo.
        val unifiedA = input.unifiedActiveRoute == 1 && routeAActive
        val unifiedB = input.unifiedActiveRoute == 2 && routeBConfirmed
        val rms = input.rms
        val peak = input.peak
        val realSilence = rms == 0f && peak == 0f
        var routeARms = prev.lastRouteARms
        var routeAPeak = prev.lastRouteAPeak
        var confirmedA = prev.lastRouteAConfirmedMs
        if (unifiedA && rms != null && peak != null) {
            val changed = rms != prev.lastRouteARms || peak != prev.lastRouteAPeak
            if (changed || realSilence) confirmedA = input.nowMs
            routeARms = rms
            routeAPeak = peak
        }
        // ── Espejo (v2.5.531): solo si el beacon confirma Ruta B y el
        // unified NO atribuyó B este tick (el puente nativo manda cuando
        // publica). El espejo trae su propia edad: la confirmación se
        // fecha cuando se tomó la muestra, no cuando se leyó.
        val mirrorFresh = routeBConfirmed && input.mirrorRms != null &&
            input.mirrorPeak != null && input.mirrorAgeMs != null &&
            input.mirrorAgeMs in 0..MIRROR_MAX_AGE_MS &&
            input.mirrorRms.isFinite() && input.mirrorPeak.isFinite()
        val mirrorUsed = mirrorFresh && !unifiedB
        var routeBRms = prev.lastRouteBRms
        var routeBPeak = prev.lastRouteBPeak
        var confirmedB = prev.lastRouteBConfirmedMs
        var viaMirror = false
        if (unifiedB && rms != null && peak != null) {
            val changed = rms != prev.lastRouteBRms || peak != prev.lastRouteBPeak
            val livenessRescue = input.routeBLivenessConfirmed
            if (changed || realSilence || livenessRescue) confirmedB = input.nowMs
            routeBRms = rms
            routeBPeak = peak
        } else if (mirrorUsed) {
            val mRms = input.mirrorRms!!
            val mPeak = input.mirrorPeak!!
            val sampleAt = input.nowMs - (input.mirrorAgeMs ?: 0L)
            val changed = mRms != prev.lastRouteBRms || mPeak != prev.lastRouteBPeak
            val mirrorSilence = mRms == 0f && mPeak == 0f
            if (changed || mirrorSilence || prev.lastRouteBRms == null) {
                confirmedB = sampleAt
            }
            if (input.routeBLivenessConfirmed) confirmedB = input.nowMs
            routeBRms = mRms
            routeBPeak = mPeak
            viaMirror = true
        } else if (unifiedB) {
            // unified==2 con niveles nulos: sin tupla nueva, se conserva
            // la anterior (su edad crece hasta STALE; nunca se finge 0).
        }

        // ── Elección de la ruta mostrada ────────────────────────────────
        // BOTH: manda el foco de audio; si ninguna lo tiene, el último
        // publicador (unified); si tampoco hay publicador, la tupla con
        // confirmación más reciente. Una sola ruta: esa. Sin tupla en la
        // ruta elegida → NONE (sin datos, nunca 0).
        val hasA = routeAActive && routeARms != null && routeAPeak != null
        val hasB = routeBConfirmed && routeBRms != null && routeBPeak != null
        val chosen: LevelsSource? = when (activeRoute) {
            ActiveRoute.BOTH -> {
                val focus = when {
                    input.routeAFocused && !input.routeBFocused -> LevelsSource.ROUTE_A
                    input.routeBFocused && !input.routeAFocused -> LevelsSource.ROUTE_B
                    else -> null
                }
                when {
                    focus == LevelsSource.ROUTE_A && hasA -> LevelsSource.ROUTE_A
                    focus == LevelsSource.ROUTE_B && hasB -> LevelsSource.ROUTE_B
                    unifiedA && hasA -> LevelsSource.ROUTE_A
                    unifiedB && hasB -> LevelsSource.ROUTE_B
                    hasA && hasB -> if ((confirmedA ?: 0L) >= (confirmedB ?: 0L))
                        LevelsSource.ROUTE_A else LevelsSource.ROUTE_B
                    hasA -> LevelsSource.ROUTE_A
                    hasB -> LevelsSource.ROUTE_B
                    else -> null
                }
            }
            ActiveRoute.ROUTE_A -> if (hasA) LevelsSource.ROUTE_A else null
            ActiveRoute.ROUTE_B -> if (hasB) LevelsSource.ROUTE_B else null
            else -> null
        }
        if (chosen == null) {
            // Sin fuente: NO se inventa un 0. Las tuplas por ruta se
            // conservan (el foco puede volver); la frescura UNAVAILABLE
            // prohíbe mostrarlas como actuales.
            return prev.copy(
                activeRoute = activeRoute,
                dspActive = dspActive,
                routeBConfirmed = routeBConfirmed,
                routeBProcessing = input.routeBProcessing,
                levelsSource = LevelsSource.NONE,
                levelsFreshness = MetricFreshness.UNAVAILABLE,
                levelsAgeMs = null,
                levelsViaMirror = false,
                lastRouteARms = routeARms,
                lastRouteAPeak = routeAPeak,
                lastRouteBRms = routeBRms,
                lastRouteBPeak = routeBPeak,
                lastRouteAConfirmedMs = confirmedA,
                lastRouteBConfirmedMs = confirmedB
            )
        }
        val chosenRms = if (chosen == LevelsSource.ROUTE_A) routeARms else routeBRms
        val chosenPeak = if (chosen == LevelsSource.ROUTE_A) routeAPeak else routeBPeak
        val chosenConfirmed = if (chosen == LevelsSource.ROUTE_A) confirmedA else confirmedB
        val ageMs = chosenConfirmed?.let { input.nowMs - it }
        val freshness = when {
            chosenConfirmed == null -> MetricFreshness.UNAVAILABLE
            ageMs != null && ageMs <= STALE_AFTER_MS -> MetricFreshness.FRESH
            else -> MetricFreshness.STALE
        }
        // El espejo solo marca la muestra si la ruta mostrada es B Y la
        // tupla de B vino del espejo este tick (o la última confirmación
        // de B fue por espejo: si el unified no ha vuelto a publicar B,
        // la tupla vigente sigue siendo la del espejo).
        val shownViaMirror = chosen == LevelsSource.ROUTE_B &&
            (viaMirror || (prev.levelsViaMirror && !unifiedB))
        return RouteMetricsState(
            activeRoute = activeRoute,
            dspActive = dspActive,
            routeBConfirmed = routeBConfirmed,
            routeBProcessing = input.routeBProcessing,
            levelsSource = chosen,
            levelsFreshness = freshness,
            levelsAgeMs = ageMs,
            rms = chosenRms,
            peak = chosenPeak,
            lastLevelsConfirmedMs = chosenConfirmed,
            levelsViaMirror = shownViaMirror,
            lastRouteARms = routeARms,
            lastRouteAPeak = routeAPeak,
            lastRouteBRms = routeBRms,
            lastRouteBPeak = routeBPeak,
            lastRouteAConfirmedMs = confirmedA,
            lastRouteBConfirmedMs = confirmedB
        )
    }

    /**
     * Frescura de la evidencia del daemon (GET_STATUS) según su edad.
     * null (nunca se obtuvo) = UNAVAILABLE; nunca se finge una edad.
     */
    fun classifyEvidenceFreshness(nowMs: Long, evidenceAtMs: Long?): MetricFreshness =
        when (evidenceAtMs) {
            null -> MetricFreshness.UNAVAILABLE
            else -> if (nowMs - evidenceAtMs <= STALE_AFTER_MS) MetricFreshness.FRESH
            else MetricFreshness.STALE
        }

    fun evidenceAgeMs(nowMs: Long, evidenceAtMs: Long?): Long? =
        evidenceAtMs?.let { nowMs - it }

    /**
     * v2.5.531 — Parseo tolerante del reply GET_TELEMETRY del daemon
     * (lo consume OmegaMetrics.refreshRouteBMirrorLevels). El daemon
     * 531 extiende el reply con los campos del espejo; un daemon viejo
     * (solo frames/samplerate) da null = sin espejo, nunca un 0 fingido.
     * Acepta JSON (claves mirror_rms/mirrorRms/rms y mirror_age_ms/
     * mirrorAgeMs/age_ms) y texto `clave=valor` (formato histórico de
     * OmegaDaemon.parseField). Valores no finitos o fuera de rango
     * (rms/peak 0..2) se rechazan; la edad negativa se rechaza.
     */
    fun parseMirrorLevelsJson(json: org.json.JSONObject): RouteBMirrorLevels? {
        if (!json.optBoolean("ok", true)) return null
        fun num(vararg keys: String): Double? {
            for (k in keys) if (json.has(k)) {
                val v = json.optDouble(k, Double.NaN)
                if (v.isFinite()) return v
            }
            return null
        }
        val rms = num("mirror_rms", "mirrorRms", "rms")?.toFloat() ?: return null
        val peak = num("mirror_peak", "mirrorPeak", "peak")?.toFloat() ?: return null
        if (rms !in 0f..2f || peak !in 0f..2f) return null
        val age = num("mirror_age_ms", "mirrorAgeMs", "mirror_age", "age_ms", "ageMs")
            ?.toLong() ?: 0L
        if (age < 0L) return null
        val session = num("telemetry_session_id", "mirror_session_id", "session_id", "sessionId")
            ?.toInt() ?: 0
        val gen = num("generation", "snapshot_generation", "mirror_generation")?.toLong() ?: 0L
        return RouteBMirrorLevels(rms, peak, age, session, gen)
    }

    /** Variante texto (`rms=0.03 peak=0.07 mirror_age_ms=120 ...`). */
    fun parseMirrorLevelsText(raw: String): RouteBMirrorLevels? {
        if (raw.isBlank()) return null
        fun field(key: String): Float? {
            val re = Regex("""(?:"?$key"?\s*[:=]\s*)(-?\d+(?:\.\d+)?)""", RegexOption.IGNORE_CASE)
            return re.find(raw)?.groupValues?.get(1)?.toFloatOrNull()?.takeIf { it.isFinite() }
        }
        val rms = field("mirror_rms") ?: field("rms") ?: return null
        val peak = field("mirror_peak") ?: field("peak") ?: return null
        if (rms !in 0f..2f || peak !in 0f..2f) return null
        val age = (field("mirror_age_ms") ?: field("age_ms") ?: 0f).toLong().coerceAtLeast(0L)
        val session = (field("telemetry_session_id") ?: field("session_id") ?: 0f).toInt()
        val gen = (field("generation") ?: 0f).toLong()
        return RouteBMirrorLevels(rms, peak, age, session, gen)
    }
}
