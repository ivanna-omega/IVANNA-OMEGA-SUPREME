package com.ivanna.omega.audio

/** v2.5.531 — De qué ruta sale el modelo LPC que muestra la tarjeta. */
enum class PredictiveSource { NONE, ROUTE_A, ROUTE_B }

/** v2.5.531 — Último modelo LPC verificado de una ruta (su edad se conserva al cambiar de foco). */
data class PredictiveModel(
    val valid: Boolean = false,
    val confidence: Float = 0f,
    val gainDb: Float = 0f,
    val transient: Boolean = false,
    /** elapsedRealtime (ms) de la verificación; 0 = nunca verificado. */
    val verifiedAtMs: Long = 0L
)

data class OmegaMetrics(
    var rmsLevel: Float = 0f,
    var peakLevel: Float = 0f,
    var clipCount: Int = 0,
    var cpuPercent: Float = 0f,
    var latencyMs: Float = 0f,  // 0 = sin medición; el bus mmap / updateSharedLevels publica el valor real por bloque
    // v2.5.530: true solo cuando una fuente REAL publicó la latencia
    // (PlaybackCaptureService vía updateRefinedTelemetry, o
    // updateSharedLatency). Sin ella la tarjeta ENGINE dice
    // "no disponible", nunca 0.0ms fingido.
    var latencyAvailable: Boolean = false,
    // FIX (UI mostraba 96 kHz aún con hardware a 48 kHz): el default estaba
    // hardcodeado a 96000 y OmegaMetrics sólo se actualiza dentro de
    // IvannaBridgePlayer.pollOmegaMetrics(), que sólo corre reproduciendo por
    // el bridge. En captura del sistema o standby nadie sobreescribe el
    // default → EngineStatusCard imprime "${sampleRate / 1000}kHz" = 96kHz
    // falso. El SR real del dispositivo se obtiene en MainActivity.onCreate
    // (PROPERTY_OUTPUT_SAMPLE_RATE con fallback 48000). Bajar a 48000 alinea
    // el default con el fallback real; MainActivity actualiza el valor
    // efectivo si el hardware reporta otro.
    var sampleRate: Int = 48000,
    // Reloj del reproductor propio: solo válido cuando AudioTrack entrega timestamps fiables.
    var clockTimestampAvailable: Boolean = false,
    var clockServoLocked: Boolean = false,
    var clockMeasuredRateHz: Float = 0f,
    var clockMeasuredDriftPpm: Float = 0f,
    var clockCorrectionPpm: Float = 0f,
    // 2.5.531 (suavizado ASRC): la APLICADA nativa (con rampa máx 1 ppm/s),
    // distinta del objetivo del PLL (clockCorrectionPpm) mientras la rampa
    // va alcanzándolo; sin ASRC nativo es igual al objetivo.
    var clockCorrectionAppliedPpm: Float = 0f,
    var yamnetCategory: String = "—",
    var yamnetConfidence: Float = 0f,
    var dspActive: Boolean = false,
    // F4a (v2.5.512, Lote 5) — ruta activa y frescura de los niveles.
    // La resolución vive en RouteMetricsResolver (puro, testeable); aquí
    // solo se guardan sus salidas. rmsLevel/peakLevel son el ÚLTIMO valor
    // conocido y SOLO son actuales cuando levelsFreshness == FRESH: con
    // STALE se muestran como desactualizados (con su edad) y con
    // UNAVAILABLE no se muestran (nunca se finge un 0).
    var activeRoute: ActiveRoute = ActiveRoute.UNKNOWN,
    var routeBConfirmed: Boolean = false,
    var routeBProcessing: Boolean = false,
    var levelsSource: LevelsSource = LevelsSource.NONE,
    var levelsFreshness: MetricFreshness = MetricFreshness.UNAVAILABLE,
    var levelsAgeMs: Long? = null,
    // v2.5.531 — true cuando los niveles mostrados vienen del espejo
    // del daemon (GET_TELEMETRY), no del puente nativo. La pantalla lo
    // marca «vía espejo». mirrorAgeMs = edad de la muestra del espejo.
    var levelsViaMirror: Boolean = false,
    var mirrorAgeMs: Long? = null,
    // v2.5.531 — Fuente del modelo LPC que muestra la tarjeta
    // (predictiveSource) + su edad. Cada ruta conserva su modelo y su
    // edad; al cambiar de vía el modelo se marca «sin modelo» hasta que
    // el analizador de la nueva vía verifique su primer pronóstico
    // (arranque en frío honesto, confidence=0 hasta verificar).
    var predictiveSource: PredictiveSource = PredictiveSource.NONE,
    var predictiveAgeMs: Long? = null,
    // F4a — estado de sesión del daemon (GET_STATUS, SIN niveles: esa
    // respuesta no trae RMS/peak). routeBEvidenceAgeMs/freshness se
    // recalculan en cada refresco desde el instante de la última
    // evidencia; null = nunca se obtuvo evidencia (no se finge edad).
    var daemonReachable: Boolean = false,
    var daemonSnapshotGeneration: Long = 0,
    var daemonProcessedFrames: Long = 0,
    var daemonEffectState: Int = -1,
    var daemonStatus: String = "—",
    var daemonSessionPackage: String = "",
    /** v2.5.531 — sesión viva descubierta por el daemon (0 = ninguna). */
    var daemonSessionId: Int = 0,
    var routeBEvidenceFreshness: MetricFreshness = MetricFreshness.UNAVAILABLE,
    var routeBEvidenceAgeMs: Long? = null,
    // v2.5.531 — Estado EFECTIVO reconciliado con el daemon
    // (GET_EFFECTIVE_STATE o GET_STATUS extendido): lo que el motor
    // corre DE VERDAD, no lo que dice el perfil. null = el daemon aún
    // no lo publicó (daemon viejo) o no hay daemon: la pantalla muestra
    // el perfil SIN insignia, nunca un efectivo inventado.
    // effectiveOrigin: "perfil" | "por socket" | "por el cerebro".
    // effectiveDiffersFromProfile: efectivo ≠ último push del panel.
    var effectiveOrbeAmount: Float? = null,
    var effectiveHolosAmount: Float? = null,
    var effectiveOrigin: String = "—",
    var effectiveDiffersFromProfile: Boolean = false,
    var effectiveProfileGeneration: Long = 0L,
    var hrtfActive: Boolean = false,
    var spatialWidth: Float = 0f,
    var audioRoute: String = "—",  // 4D: ruta de salida detectada por AudioRoutingManager
    var jitterMs: Float = 0f,
    var underrunCount: Int = 0,
    var dspLoadPercent: Float = 0f,
    // v2.5.530: true solo cuando PlaybackCaptureService publicó la carga
    // DSP real (AudioThreadBudgetGuard vía updateRefinedTelemetry). Sin
    // ella la tarjeta ENGINE dice "no disponible", nunca 0% fingido.
    // OJO: cpuPercent NUNCA se publica en el flujo compartido (siempre
    // 0f), así que no es fuente válida.
    var dspLoadAvailable: Boolean = false,
    var bufferHealthPercent: Float = 100f,
    var activeCodec: String = "—",
    var budgetBypasses: Int = 0,
    // F7c (v2.5.512, Lote 9) — contadores del shed/anillo y coste por etapa.
    // TODOS con fuente REAL (ningun stub, ningun 0 fingido):
    // - peakLoadPercent: pico del % de carga DSP
    //   (AudioThreadBudgetGuard.peakLoadPercent). OJO: el campo existia solo
    //   en el guard; OmegaMetrics NUNCA lo publicaba (el Lote 5 expuso
    //   budgetBypasses y dspLoadPercent, no este).
    // - ringDroppedBlocks: bloques descartados por CaptureBlockRing.offer()
    //   al llenarse el anillo (16 slots); contador del productor, en vivo.
    // - stageAvgNs: media movil (1/8) del coste por etapa en ns, en el orden
    //   de BudgetStage.values() = [DSP_BRIDGE, CINEMATIC_ENGINE,
    //   SPATIAL_AUDIO, VIBRATORY_NPE, OUTPUT_STAGE]. La etapa que se dispara
    //   a 132 ms se identifica AQUI, no por hipotesis.
    // - shedDspMix: mezcla actual del shed F7a (1 = DSP completo, 0 = shed).
    // - underrunCount (ya existente): underruns REALES del AudioTrack
    //   (AdaptiveLatencyController los espeja desde track.underrunCount con
    //   baseline de arranque); ya se publicaba desde publishHaasTelemetry.
    // Percentiles p50/p95/p99/max: el guard NO los mide (solo ultimo valor
    // y media movil por etapa); NO se inventan ni se fingen con la media.
    var peakLoadPercent: Float = 0f,
    var ringDroppedBlocks: Long = 0,
    var stageAvgNs: List<Long> = listOf(0L, 0L, 0L, 0L, 0L),
    var shedDspMix: Float = 1f,
    var antiPopEvents: Int = 0,
    var resyncCount: Int = 0,
    // Motor predictivo (observador de solo lectura): válido solo cuando hay modelo fiable.
    var predictiveValid: Boolean = false,
    var predictiveConfidence: Float = 0f,
    var predictiveGainDb: Float = 0f,
    var predictiveTransient: Boolean = false
) {
    companion object {
        // FIX (audit): puente global observable.
        // Antes OmegaMetrics vivía en dos sitios:
        //   - IvannaBridgePlayer._omegaMetrics (solo se rellena reproduciendo)
        //   - default hardcoded (96 kHz falso, telemetría vacía)
        // Ahora hay un StateFlow compartido que MainActivity / AudioPipeline /
        // NpeEngine actualizan aunque no haya bridge activo. IvannaBridgePlayer
        // sigue publicando su propio flow local para no romper el resto.
        private val _shared = kotlinx.coroutines.flow.MutableStateFlow(OmegaMetrics())
        val shared: kotlinx.coroutines.flow.StateFlow<OmegaMetrics> = _shared

        fun updateSampleRate(sr: Int) {
            if (sr <= 0) return
            _shared.value = _shared.value.copy(sampleRate = sr)
        }

        /**
         * Telemetría del motor predictivo; `valid=false` fuerza confianza/ganancia a 0 (sin dato).
         *
         * v2.5.531 — [source] dice de qué ruta sale el modelo (ROUTE_A:
         * analizador de la app, alimentado por el puente/captura;
         * ROUTE_B: analizador dentro del efecto, leído del bus local).
         * Cada ruta conserva SU modelo y SU edad: el modelo se guarda
         * por ruta y solo se MUESTRA el de la ruta con niveles vivos
         * (lo decide [refreshFromNative]); un modelo de A nunca se
         * presenta como si fuera de B. El cambio de foco dentro de BOTH
         * no resetea nada; el cambio de vía (la ruta deja de estar viva)
         * marca «sin modelo» hasta que el analizador de la nueva vía
         * verifique su primer pronóstico (arranque en frío).
         */
        fun updateSharedPredictive(
            valid: Boolean,
            confidence: Float,
            gainDb: Float,
            transient: Boolean,
            source: PredictiveSource = PredictiveSource.ROUTE_A
        ) {
            val ok = valid && confidence.isFinite() && gainDb.isFinite()
            val nowMs = android.os.SystemClock.elapsedRealtime()
            val model = PredictiveModel(
                valid = ok,
                confidence = if (ok) confidence.coerceIn(0f, 1f) else 0f,
                gainDb = if (ok) gainDb else 0f,
                transient = ok && transient,
                verifiedAtMs = if (ok) nowMs else 0L
            )
            when (source) {
                PredictiveSource.ROUTE_A -> lastRouteAPredictive = model
                PredictiveSource.ROUTE_B -> lastRouteBPredictive = model
                PredictiveSource.NONE -> { /* sin ruta: no hay modelo que guardar */ }
            }
            // Publicación inmediata SOLO si esta ruta es la que hoy
            // alimenta la pantalla (o si aún no hay modelo publicado):
            // el tick de refreshFromNative re-decide en cada refresco
            // con la ruta viva, así que aquí no se pisa el modelo de la
            // otra ruta con un dato rancio.
            val cur = _shared.value
            val displaySource = when (cur.levelsSource) {
                LevelsSource.ROUTE_A -> PredictiveSource.ROUTE_A
                LevelsSource.ROUTE_B -> PredictiveSource.ROUTE_B
                LevelsSource.NONE -> cur.predictiveSource
            }
            if (source == displaySource || cur.predictiveSource == PredictiveSource.NONE) {
                _shared.value = cur.copy(
                    predictiveValid = ok,
                    predictiveConfidence = if (ok) confidence.coerceIn(0f, 1f) else 0f,
                    predictiveGainDb = if (ok) gainDb else 0f,
                    predictiveTransient = ok && transient,
                    predictiveSource = if (ok) source else cur.predictiveSource,
                    predictiveAgeMs = if (ok) 0L else cur.predictiveAgeMs
                )
            }
        }

        /** Último modelo LPC verificado por ruta (conserva edad al cambiar de foco/vía). */
        private var lastRouteAPredictive = PredictiveModel()
        private var lastRouteBPredictive = PredictiveModel()

        /**
         * v2.5.531 — El panel anota lo último que EMPUJÓ (valores ya
         * gateados, los que realmente salieron al daemon). La
         * reconciliación con el estado efectivo ([refreshEffectiveState])
         * compara contra esto: si el daemon corre otro valor, la
         * pantalla muestra el efectivo con su insignia de origen.
         */
        fun notePanelState(orbeAmount: Float, holosAmount: Float) {
            val cur = _shared.value
            lastPanelOrbe = orbeAmount
            lastPanelHolos = holosAmount
            // Re-evaluar la insignia con el efectivo ya conocido.
            val effOrbe = cur.effectiveOrbeAmount
            val effHolos = cur.effectiveHolosAmount
            if (effOrbe != null && effHolos != null) {
                val differs = kotlin.math.abs(effOrbe - orbeAmount) > 0.001f ||
                    kotlin.math.abs(effHolos - holosAmount) > 0.001f
                if (differs != cur.effectiveDiffersFromProfile) {
                    _shared.value = cur.copy(effectiveDiffersFromProfile = differs)
                }
            }
        }

        private var lastPanelOrbe: Float? = null
        private var lastPanelHolos: Float? = null

        fun updateSharedYamnet(category: String, confidence: Float) {
            _shared.value = _shared.value.copy(
                yamnetCategory = category,
                yamnetConfidence = confidence.coerceIn(0f, 1f)
            )
        }

        var peakQueueMsShared: Float = 0f
        var resyncCountShared: Int = 0
        fun updateSharedLatency(queueMs: Float, peakMs: Float, resyncs: Int) {
            peakQueueMsShared = peakMs
            resyncCountShared = resyncs
            _shared.value = _shared.value.copy(
                latencyMs = queueMs.coerceAtLeast(0f),
                // v2.5.530: esta es una fuente real de latencia (Ruta A).
                latencyAvailable = true,
                resyncCount = resyncs
            )
        }

        fun updateRefinedTelemetry(
            latencyMs: Float? = null,
            peakLatencyMs: Float? = null,
            jitterMs: Float? = null,
            underrunCount: Int? = null,
            dspLoadPercent: Float? = null,
            bufferHealthPercent: Float? = null,
            activeCodec: String? = null,
            audioRoute: String? = null,
            budgetBypasses: Int? = null,
            antiPopEvents: Int? = null,
            resyncCount: Int? = null,
            // F7c (v2.5.512, Lote 9): pico de carga DSP, drops del anillo,
            // coste medio por etapa y mezcla del shed (todos con fuente real).
            peakLoadPercent: Float? = null,
            ringDroppedBlocks: Long? = null,
            stageAvgNs: List<Long>? = null,
            shedDspMix: Float? = null
        ) {
            if (peakLatencyMs != null) peakQueueMsShared = peakLatencyMs
            if (resyncCount != null) resyncCountShared = resyncCount
            val cur = _shared.value
            _shared.value = cur.copy(
                latencyMs           = latencyMs           ?: cur.latencyMs,
                // v2.5.530: un valor publicado aquí es una medición real
                // (PlaybackCaptureService: latencia medida del controlador
                // + carga DSP del guard). Sin publicación, la bandera se
                // queda como estaba: nunca se finge disponibilidad.
                latencyAvailable  = if (latencyMs != null) true else cur.latencyAvailable,
                dspLoadAvailable  = if (dspLoadPercent != null) true else cur.dspLoadAvailable,
                jitterMs            = jitterMs            ?: cur.jitterMs,
                underrunCount       = underrunCount       ?: cur.underrunCount,
                dspLoadPercent      = dspLoadPercent      ?: cur.dspLoadPercent,
                peakLoadPercent     = peakLoadPercent     ?: cur.peakLoadPercent,
                ringDroppedBlocks   = ringDroppedBlocks   ?: cur.ringDroppedBlocks,
                stageAvgNs          = stageAvgNs          ?: cur.stageAvgNs,
                shedDspMix          = shedDspMix          ?: cur.shedDspMix,
                bufferHealthPercent = bufferHealthPercent ?: cur.bufferHealthPercent,
                activeCodec         = activeCodec         ?: cur.activeCodec,
                audioRoute          = audioRoute          ?: cur.audioRoute,
                budgetBypasses      = budgetBypasses      ?: cur.budgetBypasses,
                antiPopEvents       = antiPopEvents       ?: cur.antiPopEvents,
                resyncCount         = resyncCount         ?: cur.resyncCount
            )
        }

        /** Publica solo mediciones del AudioTrack propio; no representa el reloj físico del DAC. */
        fun updateClockServoTelemetry(
            timestampAvailable: Boolean,
            locked: Boolean,
            measuredRateHz: Double,
            measuredDriftPpm: Double,
            correctionPpm: Double,
            // 2.5.531: la aplicada nativa (rampa 1 ppm/s); por defecto es el
            // objetivo (sin ASRC nativo, el remuestreador lleva el objetivo
            // directo y ambas coinciden).
            correctionAppliedPpm: Double = correctionPpm
        ) {
            val valid = timestampAvailable && locked && measuredRateHz.isFinite() &&
                measuredRateHz in 8_000.0..768_000.0 && measuredDriftPpm.isFinite() &&
                correctionPpm.isFinite()
            val cur = _shared.value
            _shared.value = cur.copy(
                clockTimestampAvailable = timestampAvailable,
                clockServoLocked = valid,
                clockMeasuredRateHz = if (valid) measuredRateHz.toFloat() else 0f,
                clockMeasuredDriftPpm = if (valid) measuredDriftPpm.toFloat() else 0f,
                clockCorrectionPpm = if (valid) correctionPpm.toFloat().coerceIn(-500f, 500f) else 0f,
                clockCorrectionAppliedPpm = if (valid) correctionAppliedPpm.toFloat().coerceIn(-500f, 500f) else 0f
            )
        }

        /**
         * Refresco desde el motor nativo, independiente de captura/reproductor.
         * Lo llama [com.ivanna.omega.ui.ControlTabScreen] mientras la pestaña
         * CONTROL está visible, para que ENGINE no dependa de que el bridge
         * esté reproduciendo.
         *
         * F4a (v2.5.512): dspActive incluye el beacon de Ruta B
         * (`RouteArbiter.systemWideEffectProcessing()`); la ruta activa y la
         * fuente de RMS/peak salen de `nativeGetUnifiedPipelineStatus()`
         * ([0]=ruta, [1]=rms, [2]=peak) con fallback a la telemetría sin
         * atribuir. Cuando la ruta activa es la B, RMS/peak son los medidos
         * por el efecto (puente nativo, bus local del efecto); cuando es la
         * A, los del motor in-process. Sin fuente viva los niveles quedan
         * UNAVAILABLE (nunca 0 fingido); congelados >5 s con la ruta viva,
         * STALE con su edad. La evidencia del daemon (GET_STATUS) NO se
         * consulta aquí: es un socket con timeout de hasta 3 s y no puede
         * ir en el refresco de 500 ms — la trae [refreshRouteBEvidence],
         * con throttle, desde su propio bucle en IO.
         */
        // Estado interno F4a (no va al StateFlow: solo alimenta al resolver).
        private var lastRouteMetricsState: RouteMetricsState = RouteMetricsResolver.initial()
        private var lastEvidenceAttemptMs: Long = Long.MIN_VALUE
        private var lastEvidenceAtMs: Long? = null
        private var prevEvidenceFramesForLiveness: Long? = null
        // v2.5.531 — espejo del daemon (último leído + cuándo se leyó).
        private var lastMirrorLevels: RouteBMirrorLevels? = null
        private var lastMirrorAtMs: Long? = null
        private var lastMirrorAttemptMs: Long = Long.MIN_VALUE
        // v2.5.531 — LPC: ruta mostrada + instante del último cambio de vía.
        private var lastPredictiveDisplaySource: PredictiveSource = PredictiveSource.NONE
        private var lastPredictiveRouteSwitchMs: Long = 0L

        fun refreshFromNative() {
            val lib = com.ivanna.omega.core.IvannaNativeLib
            if (!lib.isLoaded) return
            val running = runCatching { lib.nativeIsAdaptiveEngineRunning() }.getOrDefault(false)
            val capturing = com.ivanna.omega.audio.PlaybackCaptureService.isCapturing.value
            val hrtf = runCatching { lib.nativeGetSpatialState().contains("HRTF_ON") }.getOrDefault(false)
            val tele = runCatching { lib.nativeGetAdaptiveTelemetry() }.getOrNull()
            // F4a — beacon Ruta B (dos lecturas del mismo beacon, cada una
            // con su papel): RouteArbiter es la autoridad de "B procesa"
            // para dspActive; DSPBridge.effectState distingue PROCESSING
            // (bloques reales) de ENABLED_IDLE (insertado, en espera).
            val routeBProcessingBeacon = runCatching {
                com.ivanna.omega.audio.RouteArbiter.systemWideEffectProcessing()
            }.getOrDefault(false)
            val effectState = runCatching {
                com.ivanna.omega.dsp.DSPBridge.effectState()
            }.getOrNull()
            val routeBProcessing = effectState ==
                com.ivanna.omega.dsp.DSPBridge.EffectState.PROCESSING
            val routeBIdle = effectState ==
                com.ivanna.omega.dsp.DSPBridge.EffectState.ENABLED_IDLE
            // F4a — telemetría con atribución de ruta (unified) + fallback
            // sin atribuir (telemetría). [1]/[2] del unified son los mismos
            // átomos que [0]/[1] de tele (g_lastRawRms/g_lastRawPeak).
            val unified = runCatching { lib.nativeGetUnifiedPipelineStatus() }.getOrNull()
            val unifiedRoute = unified?.getOrNull(0)?.toInt()
            val rms = unified?.getOrNull(1) ?: tele?.getOrNull(0)
            val peak = unified?.getOrNull(2) ?: tele?.getOrNull(1)
            val nowMs = android.os.SystemClock.elapsedRealtime()
            // v2.5.531 — Foco de audio (BOTH): el puente propio suena =
            // foco A; si no, y hay música con Ruta B confirmada = foco B.
            // isMusicActive es de todo el sistema: con el puente sonando
            // también es true, así que el puente manda (foco A primero).
            val bridgePlaying = runCatching {
                com.ivanna.omega.audio.IvannaBridgePlayer.isBridgePlayingNow()
            }.getOrDefault(false)
            val routeAFocused = bridgePlaying
            val routeBFocused = !bridgePlaying && (routeBProcessingBeacon || routeBProcessing || routeBIdle) &&
                runCatching {
                    val ctx = com.ivanna.omega.core.IVANNAApplication.instance.applicationContext
                    val am = ctx.getSystemService(android.content.Context.AUDIO_SERVICE)
                        as? android.media.AudioManager
                    am?.isMusicActive == true
                }.getOrDefault(false)
            // v2.5.531 — Espejo del daemon (último leído por
            // refreshRouteBMirrorLevels, mismo throttle de 2 s que la
            // evidencia). Su edad es la de la muestra, no la de la
            // lectura: si el espejo lleva >2 s sin renovarse, no vale.
            val mirror = lastMirrorLevels
            val mirrorAgeAtRead = lastMirrorAtMs?.let { nowMs - it }?.plus(mirror?.ageMs ?: 0L)
            val mirrorFresh = mirror != null && mirrorAgeAtRead != null &&
                mirrorAgeAtRead <= RouteMetricsResolver.MIRROR_MAX_AGE_MS
            // F4a — vida de Ruta B por evidencia del daemon: los frames
            // procesados avanzaron desde la evidencia anterior.
            val evidenceFrames = _shared.value.daemonProcessedFrames
            val livenessConfirmed = prevEvidenceFramesForLiveness != null &&
                evidenceFrames > (prevEvidenceFramesForLiveness ?: 0L)
            prevEvidenceFramesForLiveness = evidenceFrames
            val resolved = RouteMetricsResolver.resolve(
                lastRouteMetricsState,
                RouteMetricsInput(
                    engineRunning = running,
                    capturing = capturing,
                    routeBProcessing = routeBProcessingBeacon || routeBProcessing,
                    routeBEnabledIdle = routeBIdle,
                    unifiedActiveRoute = unifiedRoute,
                    rms = rms?.takeIf { it.isFinite() },
                    peak = peak?.takeIf { it.isFinite() },
                    nowMs = nowMs,
                    routeBLivenessConfirmed = livenessConfirmed,
                    routeAFocused = routeAFocused,
                    routeBFocused = routeBFocused,
                    mirrorRms = if (mirrorFresh) mirror?.rms else null,
                    mirrorPeak = if (mirrorFresh) mirror?.peak else null,
                    mirrorAgeMs = if (mirrorFresh) mirrorAgeAtRead else null,
                    mirrorSessionId = mirror?.sessionId
                )
            )
            lastRouteMetricsState = resolved
            // 2.5.531 (LPC Ruta B, criterio de Esse): el modelo de Ruta B
            // viene del efecto — frame LPC del bus local (ABI v23) leído
            // por el puente JNI. Sin frame fresco, el modelo de B se
            // invalida en este mismo tick: la tarjeta dice el motivo real
            // en vez de mostrar un modelo viejo como fiable. La sesión se
            // coteja como el espejo del daemon: solo se descarta el frame
            // si AMBAS sesiones se conocen y difieren.
            runCatching {
                AudioEngine.routeBPredictiveStatic()?.let { v ->
                    if (v.size >= 6) {
                        val frameSession = v[5].toInt()
                        val discovered = _shared.value.daemonSessionId
                        val mismatch = discovered != 0 && frameSession != 0 &&
                            frameSession != discovered
                        if (!mismatch) {
                            updateSharedPredictive(
                                v[0] >= 0.5f, v[1], v[2], v[3] >= 0.5f,
                                PredictiveSource.ROUTE_B
                            )
                        }
                    }
                }
            }
            // v2.5.531 — LPC por ruta (arranque en frío honesto): el
            // modelo mostrado es el de la ruta que alimenta los niveles.
            // Al cambiar de vía, el modelo de la nueva vía solo vale si
            // su analizador verificó DESPUÉS del cambio (verifiedAtMs >=
            // el instante del cambio); si no, «sin modelo» aunque la ruta
            // anterior tuviera uno verificado. Dentro de BOTH el cambio
            // de foco NO resetea: cada ruta conserva su modelo y su edad.
            val displaySource = when (resolved.levelsSource) {
                LevelsSource.ROUTE_A -> PredictiveSource.ROUTE_A
                LevelsSource.ROUTE_B -> PredictiveSource.ROUTE_B
                LevelsSource.NONE -> PredictiveSource.NONE
            }
            if (displaySource != lastPredictiveDisplaySource) {
                lastPredictiveRouteSwitchMs = nowMs
                lastPredictiveDisplaySource = displaySource
            }
            val displayModel = when (displaySource) {
                PredictiveSource.ROUTE_A -> lastRouteAPredictive
                PredictiveSource.ROUTE_B -> lastRouteBPredictive
                PredictiveSource.NONE -> PredictiveModel()
            }
            val modelLive = displayModel.valid &&
                displayModel.verifiedAtMs >= lastPredictiveRouteSwitchMs &&
                displaySource != PredictiveSource.NONE
            // Género / confianza reales del NPE (misma fuente que el HUD de CONTROL).
            // v2.5.531 — puerta por levelsSource: el NPE vive en la app y
            // lo alimenta la Ruta A (puente/captura). En Ruta B sola el
            // género sería rancio de otra sesión: «Sin clasificación
            // todavía». En BOTH la Ruta A sigue viva y el género vale.
            val routeAFeedLive = resolved.activeRoute == ActiveRoute.ROUTE_A ||
                resolved.activeRoute == ActiveRoute.BOTH
            val npeReady = routeAFeedLive &&
                com.ivanna.omega.neuromorphic.IvannaNpeEngine.isReady
            val genre = if (npeReady) runCatching { com.ivanna.omega.neuromorphic.IvannaNpeEngine.getDetectedGenre() }.getOrNull() else null
            val conf = if (npeReady) runCatching { com.ivanna.omega.neuromorphic.IvannaNpeEngine.getSynthClassify().getOrNull(1) }.getOrNull() else null
            val cur = _shared.value
            _shared.value = cur.copy(
                yamnetCategory   = genre?.takeIf { it.isNotBlank() } ?: "\u2014",
                yamnetConfidence = if (genre.isNullOrBlank() || genre == "\u2014") 0f else (conf ?: 0f).coerceIn(0f, 1f),
                dspActive      = resolved.dspActive,
                hrtfActive     = hrtf,
                // F4a: RMS/peak SOLO cuando hay fuente viva; sin fuente se
                // conserva el último conocido SIN presentarlo como actual
                // (levelsFreshness == UNAVAILABLE lo prohíbe al panel).
                rmsLevel       = if (resolved.levelsSource != LevelsSource.NONE) {
                    resolved.rms ?: cur.rmsLevel
                } else cur.rmsLevel,
                peakLevel      = if (resolved.levelsSource != LevelsSource.NONE) {
                    resolved.peak ?: cur.peakLevel
                } else cur.peakLevel,
                // OJO: tele[3] es target_gain (0..2), NO carga de CPU. La carga DSP real la
                // publica PlaybackCaptureService (AudioThreadBudgetGuard); aquí no se toca.
                spatialWidth   = unified?.getOrNull(6) ?: tele?.getOrNull(6) ?: cur.spatialWidth,
                activeRoute    = resolved.activeRoute,
                routeBConfirmed = resolved.routeBConfirmed,
                routeBProcessing = resolved.routeBProcessing,
                levelsSource   = resolved.levelsSource,
                levelsFreshness = resolved.levelsFreshness,
                levelsAgeMs    = resolved.levelsAgeMs,
                levelsViaMirror = resolved.levelsViaMirror,
                mirrorAgeMs = if (resolved.levelsViaMirror) mirrorAgeAtRead else cur.mirrorAgeMs,
                // v2.5.531 — modelo LPC de la ruta que alimenta la pantalla.
                predictiveValid = modelLive,
                predictiveConfidence = if (modelLive) displayModel.confidence else 0f,
                predictiveGainDb = if (modelLive) displayModel.gainDb else 0f,
                predictiveTransient = modelLive && displayModel.transient,
                predictiveSource = displaySource,
                predictiveAgeMs = if (modelLive) nowMs - displayModel.verifiedAtMs else null,
                // La edad de la evidencia del daemon crece entre fetches:
                // se recalcula en cada refresco, no solo al recibirla.
                routeBEvidenceFreshness = RouteMetricsResolver.classifyEvidenceFreshness(
                    nowMs, lastEvidenceAtMs
                ),
                routeBEvidenceAgeMs = RouteMetricsResolver.evidenceAgeMs(nowMs, lastEvidenceAtMs)
            )
        }

        /**
         * F4a — Evidencia del daemon para el panel (GET_STATUS: estado de
         * sesión, generación, frames, effectState; SIN niveles).
         *
         * El `fetch` lo inyecta el llamador (ControlTabScreen, con
         * `OmegaEngineBridge.requestControlPlaneEvidence()` mapeado a
         * [RouteBSessionEvidence]) para que este módulo no dependa del puente
         * Magisk. Pensado para un bucle propio en Dispatchers.IO cada ~2 s:
         * NUNCA dentro de [refreshFromNative] (socket con timeout de 3 s).
         * Throttle interno: como mucho 1 intento cada
         * [RouteMetricsResolver.EVIDENCE_MIN_INTERVAL_MS]. Solo consulta
         * cuando el beacon confirma Ruta B; si el fetch falla o devuelve
         * null, la evidencia anterior se conserva y su edad crece hasta
         * STALE (nunca se borra el último dato conocido ni se finge uno).
         */
        fun refreshRouteBEvidence(fetch: () -> RouteBSessionEvidence?) {
            val nowMs = android.os.SystemClock.elapsedRealtime()
            if (lastEvidenceAttemptMs != Long.MIN_VALUE &&
                nowMs - lastEvidenceAttemptMs < RouteMetricsResolver.EVIDENCE_MIN_INTERVAL_MS
            ) return
            lastEvidenceAttemptMs = nowMs
            if (!_shared.value.routeBConfirmed) return
            val evidence = runCatching { fetch() }.getOrNull() ?: return
            lastEvidenceAtMs = nowMs
            val cur = _shared.value
            _shared.value = cur.copy(
                daemonReachable = true,
                daemonSnapshotGeneration = evidence.snapshotGeneration,
                daemonProcessedFrames = evidence.processedFrames,
                daemonEffectState = evidence.effectState,
                daemonStatus = evidence.status,
                daemonSessionPackage = evidence.sessionPackage,
                daemonSessionId = evidence.discoveredSessionId,
                routeBEvidenceFreshness = MetricFreshness.FRESH,
                routeBEvidenceAgeMs = 0L
            )
        }

        /**
         * v2.5.531 — Fallback de niveles por espejo (GET_TELEMETRY).
         *
         * Si el puente nativo está caído (H1), los niveles NO dependen
         * de él: el daemon ya refleja la telemetría del bus en el
         * snapshot (espejo, ≤2000 ms) y el `fetch` del llamador la trae
         * por socket. Mismo throttle de 2 s que [refreshRouteBEvidence]
         * y misma condición (solo con Ruta B confirmada por beacon). Un
         * fetch nulo o un espejo rancio NO borra el último bueno: su
         * edad crece y el resolver lo marca STALE; si TAMPOCO hay
         * daemon, la pantalla dice «sin datos» (nunca 0).
         */
        fun refreshRouteBMirrorLevels(fetch: () -> RouteBMirrorLevels?) {
            val nowMs = android.os.SystemClock.elapsedRealtime()
            if (lastMirrorAttemptMs != Long.MIN_VALUE &&
                nowMs - lastMirrorAttemptMs < RouteMetricsResolver.EVIDENCE_MIN_INTERVAL_MS
            ) return
            lastMirrorAttemptMs = nowMs
            if (!_shared.value.routeBConfirmed) return
            val mirror = runCatching { fetch() }.getOrNull() ?: return
            if (!mirror.isFresh) return
            lastMirrorLevels = mirror
            lastMirrorAtMs = nowMs
            val cur = _shared.value
            _shared.value = cur.copy(mirrorAgeMs = mirror.ageMs)
        }

        /**
         * v2.5.531 — Reconciliación con el estado EFECTIVO del daemon.
         *
         * El `fetch` del llamador trae el reply de GET_EFFECTIVE_STATE
         * (o de GET_STATUS extendido, si el daemon 531 publica ahí los
         * campos efectivos): valores fusionados vigentes + origen por
         * campo + generación de perfil. Claves toleradas (snake o camel):
         * orbe_amount/orbeAmount, holos_amount/holosAmount,
         * orbe_origin/holos_origin/origin, profile_generation/
         * profileGeneration. Un daemon viejo (sin estos campos) da null
         * y NO toca el efectivo anterior: la pantalla muestra el perfil
         * sin insignia, nunca un efectivo inventado. La insignia («por
         * socket» / «por el cerebro») solo se muestra cuando el efectivo
         * difiere de lo último que empujó el panel (ver notePanelState).
         */
        fun refreshEffectiveState(fetch: () -> org.json.JSONObject?) {
            val json = runCatching { fetch() }.getOrNull() ?: return
            if (!json.optBoolean("ok", true)) return
            fun num(vararg keys: String): Double? {
                for (k in keys) if (json.has(k)) {
                    val v = json.optDouble(k, Double.NaN)
                    if (v.isFinite()) return v
                }
                return null
            }
            val orbe = num("orbe_amount", "orbeAmount")?.toFloat() ?: return
            val holos = num("holos_amount", "holosAmount")?.toFloat() ?: return
            if (orbe !in 0f..1f || holos !in 0f..1f) return
            val originRaw = json.optString("orbe_origin", "")
                .ifBlank { json.optString("origin", "") }
                .ifBlank { json.optString("holos_origin", "") }
            val origin = when (originRaw.lowercase()) {
                "socket", "por socket", "external" -> "por socket"
                "brain", "cerebro", "por el cerebro" -> "por el cerebro"
                "profile", "perfil", "panel" -> "perfil"
                else -> "perfil"
            }
            val generation = num("profile_generation", "profileGeneration")?.toLong() ?: 0L
            val cur = _shared.value
            val differs = (lastPanelOrbe != null && lastPanelHolos != null) &&
                (kotlin.math.abs(orbe - lastPanelOrbe!!) > 0.001f ||
                    kotlin.math.abs(holos - lastPanelHolos!!) > 0.001f)
            _shared.value = cur.copy(
                effectiveOrbeAmount = orbe,
                effectiveHolosAmount = holos,
                effectiveOrigin = origin,
                effectiveDiffersFromProfile = differs,
                effectiveProfileGeneration = generation
            )
        }

        fun updateSharedLevels(
            rms: Float? = null,
            peak: Float? = null,
            clips: Int? = null,
            hrtfActive: Boolean? = null,
            spatialWidth: Float? = null,
            dspActive: Boolean? = null,
        ) {
            val cur = _shared.value
            _shared.value = cur.copy(
                rmsLevel     = rms          ?: cur.rmsLevel,
                peakLevel    = peak         ?: cur.peakLevel,
                clipCount    = clips        ?: cur.clipCount,
                hrtfActive   = hrtfActive   ?: cur.hrtfActive,
                spatialWidth = spatialWidth ?: cur.spatialWidth,
                dspActive    = dspActive    ?: cur.dspActive,
            )
        }
    }
}
