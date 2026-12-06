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
    val routeBLivenessConfirmed: Boolean = false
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
    val lastLevelsConfirmedMs: Long?
)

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
    val sessionPackage: String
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
        lastLevelsConfirmedMs = null
    )

    fun resolve(prev: RouteMetricsState, input: RouteMetricsInput): RouteMetricsState {
        val routeBConfirmed = input.routeBProcessing || input.routeBEnabledIdle
        // v2.5.530 (regla de huérfanas): Ruta A exige EVIDENCIA DE
        // PROCESAMIENTO, no solo motor encendido. `engineRunning` es el
        // worker ADE corriendo, NO bloques reales de Ruta A: con la app
        // abierta + YouTube Music en Ruta B, el motor está encendido y
        // antes eso fabricaba BOTH. Evidencia válida: captura activa, o
        // unified==1 (fresco por construcción: effectiveActiveRoute solo
        // devuelve 1 si `nativeProcess` corrió hace ≤2 s). Así app
        // abierta + YTM en B → ROUTE_B (no BOTH); A real + B real → BOTH.
        val routeAActive = input.capturing || input.unifiedActiveRoute == 1
        val dspActive = routeAActive || routeBConfirmed
        val activeRoute = when {
            routeAActive && routeBConfirmed -> ActiveRoute.BOTH
            routeBConfirmed -> ActiveRoute.ROUTE_B
            routeAActive -> ActiveRoute.ROUTE_A
            else -> ActiveRoute.NONE
        }

        // Atribución de los niveles: manda el [0] del unified status,
        // PERO solo si esa ruta está viva según su señal independiente.
        // El nativo es "último escritor gana" y g_activeRoute nunca se
        // resetea a 0: un unified==2 rancio de una sesión anterior NO
        // debe atribuir niveles a una Ruta B muerta. El beacon es la
        // autoridad de vida de B; captura o unified==1 fresco, de A
        // (v2.5.530: el motor encendido solo ya no es evidencia de A).
        val levelsSource = when (input.unifiedActiveRoute) {
            2 -> if (routeBConfirmed) LevelsSource.ROUTE_B else LevelsSource.NONE
            1 -> if (routeAActive) LevelsSource.ROUTE_A else LevelsSource.NONE
            else -> LevelsSource.NONE
        }

        if (levelsSource == LevelsSource.NONE) {
            // Sin fuente: NO se inventa un 0. Los últimos valores quedan
            // como último conocido (no se muestran como actuales: la
            // frescura UNAVAILABLE lo prohíbe al panel).
            return prev.copy(
                activeRoute = activeRoute,
                dspActive = dspActive,
                routeBConfirmed = routeBConfirmed,
                routeBProcessing = input.routeBProcessing,
                levelsSource = LevelsSource.NONE,
                levelsFreshness = MetricFreshness.UNAVAILABLE,
                levelsAgeMs = null
            )
        }

        val rms = input.rms
        val peak = input.peak
        val tupleChanged = rms != prev.rms || peak != prev.peak
        // Silencio real: (0, 0) con ruta viva es 0.0 de verdad (ver KDoc).
        val realSilence = rms == 0f && peak == 0f
        val livenessRescue = levelsSource == LevelsSource.ROUTE_B &&
            input.routeBLivenessConfirmed
        val confirmedNow = tupleChanged || realSilence || livenessRescue
        val lastConfirmed = if (confirmedNow) input.nowMs else prev.lastLevelsConfirmedMs
        val ageMs = lastConfirmed?.let { input.nowMs - it }
        val freshness = when {
            lastConfirmed == null -> MetricFreshness.UNAVAILABLE
            ageMs != null && ageMs <= STALE_AFTER_MS -> MetricFreshness.FRESH
            else -> MetricFreshness.STALE
        }
        return RouteMetricsState(
            activeRoute = activeRoute,
            dspActive = dspActive,
            routeBConfirmed = routeBConfirmed,
            routeBProcessing = input.routeBProcessing,
            levelsSource = levelsSource,
            levelsFreshness = freshness,
            levelsAgeMs = ageMs,
            rms = rms,
            peak = peak,
            lastLevelsConfirmedMs = lastConfirmed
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
}
