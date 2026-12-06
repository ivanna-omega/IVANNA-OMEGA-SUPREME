package com.ivanna.omega.audio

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
    var routeBEvidenceFreshness: MetricFreshness = MetricFreshness.UNAVAILABLE,
    var routeBEvidenceAgeMs: Long? = null,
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

        /** Telemetría del motor predictivo; `valid=false` fuerza confianza/ganancia a 0 (sin dato). */
        fun updateSharedPredictive(valid: Boolean, confidence: Float, gainDb: Float, transient: Boolean) {
            val ok = valid && confidence.isFinite() && gainDb.isFinite()
            _shared.value = _shared.value.copy(
                predictiveValid = ok,
                predictiveConfidence = if (ok) confidence.coerceIn(0f, 1f) else 0f,
                predictiveGainDb = if (ok) gainDb else 0f,
                predictiveTransient = ok && transient
            )
        }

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
            correctionPpm: Double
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
                clockCorrectionPpm = if (valid) correctionPpm.toFloat().coerceIn(-500f, 500f) else 0f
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
                    routeBLivenessConfirmed = livenessConfirmed
                )
            )
            lastRouteMetricsState = resolved
            // Género / confianza reales del NPE (misma fuente que el HUD de CONTROL).
            val npeReady = com.ivanna.omega.neuromorphic.IvannaNpeEngine.isReady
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
                routeBEvidenceFreshness = MetricFreshness.FRESH,
                routeBEvidenceAgeMs = 0L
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
