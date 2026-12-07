package com.ivanna.omega.fotoholo

import android.content.Context
import android.os.SystemClock
import android.util.Log
import com.ivanna.omega.audio.MetricFreshness
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.core.IvannaNativeLib
import com.ivanna.omega.audio.RouteArbiter
import com.ivanna.omega.spatial.IvannaSpatialEngine
import com.ivanna.omega.visualizer.IvannaVisualizerBark64Bridge
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch

/**
 * Estado de control observable.
 * - [appliedWidth]: último ancho cuyo setter JNI retornó sin excepción (comando, no medición).
 * - [dspWidth]: read-back nativo (nativeGetSpatialWidthDirect) = ancho que el motor entregó al
 *   StereoWidener tras la escala térmica. NaN si aún no se pudo leer. Tampoco es audio medido.
 */
data class FotoHoloTelemetry(
    val enabled: Boolean = false,
    val bypass: Boolean = false,
    val hasSignal: Boolean = false,
    val baseWidth: Float = 1f,
    /** Último ancho cuya llamada JNI retornó sin excepción; NO es read-back del DSP. */
    val appliedWidth: Float = 1f,
    val bands: FloatArray = FloatArray(FotoHoloMath.BANDS),
    val features: FotoHoloFeatures = FotoHoloFeatures.NONE,
    val nativeWriteError: String? = null,
    val nativeWriteAttempted: Boolean = false,
    val nativeCallReturned: Boolean = false,
    val dspWidth: Float = Float.NaN,
    /** Resultado real del envío del ancho a la Ruta B (demonio); ver [FotoHoloRouteB]. */
    val routeB: String = "sin enviar",
    /** Ruta elegida por SAFMUS: A (captura interna), B (efecto global) o NONE. */
    val activeRoute: String = "NONE",
    val safmusDecision: String = "Esperando evidencia de ruta",
    /** Monotonic time of the latest valid Bark sample; 0 means no valid sample yet. */
    val sampleTimestampMonotonicNs: Long = 0L,
    /** 531 — Intensidad que el motor tiene ahora (para que el slider de la
     * tarjeta no viva de un `remember` que se desincroniza). */
    val intensity: Float = 0.6f,
    /** 531 — true cuando [bands] es una muestra Bark FRESCA (espectro real
     * de 64 bandas: Ruta A por captura, Ruta B por el bus local del
     * efecto). false = las bandas son ceros, no música. */
    val barkFresh: Boolean = false,
    /** 531 — Nivel en vivo del modelo compartido (OmegaMetrics: puente
     * nativo o espejo del daemon; lo alimentan el puente y el fallback
     * por espejo). Es lo que hace latir la gráfica cuando no hay Bark. */
    val liveRms: Float = 0f,
    val livePeak: Float = 0f,
    /** 531 — true solo cuando el nivel en vivo es FRESCO (RouteMetrics). */
    val levelsFresh: Boolean = false,
    /** 531 — de dónde sale el nivel: ROUTE_A / ROUTE_B / NONE (+ " · espejo"). */
    val levelsSource: String = "NONE",
    val levelsViaMirror: Boolean = false,
    val levelsAgeMs: Long? = null,
    /** 531 — Últimas 64 muestras frescas de rms (la más vieja primero):
     * el anillo de pulso de la tarjeta. Solo se añaden muestras frescas;
     * sin datos en vivo el historial se congela, nunca se inventa. */
    val levelHistory: FloatArray = FloatArray(FotoHoloMath.BANDS),
) {
    /** true si el motor reporta un ancho finito y coherente con el último comando (puede ser menor por recorte térmico). */
    val readbackConfirmed: Boolean get() =
        dspWidth.isFinite() && dspWidth in 0f..1.5f &&
            appliedWidth.isFinite() && appliedWidth in 0f..1.5f &&
            nativeCallReturned && dspWidth <= appliedWidth + 0.01f
    val offset: Float get() = appliedWidth - baseWidth
}

/**
 * Orquesta el control de ancho existente. No crea una ruta de audio ni afirma holografía óptica.
 * El JNI actual expone nativeSetSpatialWidthDirect(Float): Unit, por lo que no hay confirmación
 * de aplicación real del DSP. La telemetría separa fallo de llamada de valor solicitado.
 */
object FotoHoloEngine {
    private const val TAG = "FotoHoloEngine"
    private const val PREFS = "ivanna_fotoholo"
    private const val TICK_MS = 50L
    private const val IDLE_MS = 250L

    @Volatile var enabled: Boolean = false; private set
    @Volatile var intensity: Float = 0.6f; private set
    @Volatile var bypass: Boolean = false; private set
    @Volatile var genezyProfileEnabled: Boolean = false; private set
    @Volatile var genezyLateralExtension: Boolean = true; private set
    /** Conteo de bocinas/modo declarado por el usuario (SpeakerLayoutPanel). STEREO_NO_SUB = sin efecto. */
    @Volatile var speakerLayout: SpeakerLayout = SpeakerLayout.STEREO_NO_SUB; private set

    // Intención de anchura acotada para Genezy y la disposición declarada por el usuario.
    // Ruta A aplica spatial_width -> StereoWidener; Ruta B entrega la desviación al propietario
    // espacial activo mediante FotoHoloRouteB (WFS/HOA/Mid-Side), sin escribir en dos rutas a la vez.
    // Los factores de Genezy y SpeakerLayoutPolicy se componen; no se suman como offsets absolutos.
    private fun declaredWidth(base: Float): Float {
        val genezy = (base * if (genezyProfileEnabled && genezyLateralExtension) 1.08f else 1f)
        return SpeakerLayoutPolicy.apply(genezy, speakerLayout).let { if (it.isFinite()) it.coerceIn(0f, 1.5f) else base }
    }

    @Volatile private var genezyPrefs: android.content.SharedPreferences? = null

    fun setGenezyProfile(context: Context, enabled: Boolean, lateralExtension: Boolean) {
        genezyProfileEnabled = enabled
        genezyLateralExtension = lateralExtension
        val p = context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        genezyPrefs = p
        p.edit().putBoolean("genezy_profile_enabled", enabled)
            .putBoolean("genezy_lateral_extension", lateralExtension).apply()
    }

    /** Declara cuántas bocinas y en qué modo (estéreo/surround), y si el subwoofer está activo. */
    fun setSpeakerLayout(context: Context, layout: SpeakerLayout) {
        speakerLayout = layout
        val p = context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        genezyPrefs = p
        p.edit()
            .putString("speaker_mode", layout.mode.name)
            .putInt("speaker_satellites", layout.satelliteCount)
            .putBoolean("speaker_subwoofer", layout.subwooferActive)
            .apply()
    }
    @Volatile private var viewers = 0
    @Volatile private var started = false

    private val _telemetry = MutableStateFlow(FotoHoloTelemetry())
    val telemetry: StateFlow<FotoHoloTelemetry> = _telemetry

    fun load(context: Context) {
        try {
            val p = context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            genezyPrefs = p
            // ACTIVACIÓN 518 (orden de Esse: FotoHolo ACTIVO): antes el
            // valor por defecto era OFF y nada lo encendía salvo el
            // interruptor manual de la tarjeta — con la 518 instalada el
            // motor publicaba SET_FOTOHOLO_STATE enabled=0 y la puerta
            // "FotoHolo apagado" de FotoHoloCallerPolicy bloqueaba además
            // el demonio de sensado. Activación única con marcador: la
            // primera carga tras esta versión enciende FotoHolo aunque
            // hubiera un `false` guardado de antes; un apagado EXPLÍCITO
            // posterior del usuario (interruptor de la tarjeta) se
            // respeta, porque el marcador ya está puesto y load() vuelve
            // a leer el valor guardado. El consentimiento Wi-Fi NO se
            // toca: el sensado sigue exigiendo opt-in + ubicación + ruta
            // sala 2.0+ (fail-closed); esto solo enciende el motor.
            if (!p.getBoolean("enabled_activated_518", false)) {
                enabled = true
                p.edit().putBoolean("enabled", true)
                    .putBoolean("enabled_activated_518", true).apply()
            } else {
                enabled = p.getBoolean("enabled", true)
            }
            intensity = p.getFloat("intensity", 0.6f).let { if (it.isFinite()) it.coerceIn(0f, 1f) else 0.6f }
            // 531 — el bypass antes vivía solo en memoria: al reiniciar la
            // app se perdía (y la foto por entorno no podía guardarlo).
            bypass = p.getBoolean("bypass", false)
            genezyProfileEnabled = p.getBoolean("genezy_profile_enabled", false)
            genezyLateralExtension = p.getBoolean("genezy_lateral_extension", true)
            val mode = runCatching { SpeakerMode.valueOf(p.getString("speaker_mode", null) ?: "STEREO") }
                .getOrDefault(SpeakerMode.STEREO)
            speakerLayout = SpeakerLayout(
                mode = mode,
                satelliteCount = p.getInt("speaker_satellites", 2),
                subwooferActive = p.getBoolean("speaker_subwoofer", false)
            )
        } catch (t: Throwable) {
            Log.w(TAG, "No se pudieron cargar preferencias; se usan valores seguros", t)
        }
    }

    fun setEnabled(context: Context, on: Boolean) {
        enabled = on
        save(context)
        FotoHoloRouteB.setFotoHoloState(enabled && !bypass, intensity)
        // 518: el interruptor también es el arranque/parada del demonio
        // de sensado. Antes solo se republicaba el estado DSP y el
        // demonio esperaba al próximo disparador (reinicio de app, cambio
        // de ruta o reconexión del daemon); al encender desde la tarjeta
        // el sensado no arrancaba hasta entonces. Re-evaluar aquí lo
        // arranca (o lo para al apagar) de inmediato, con las mismas
        // puertas de FotoHoloCallerPolicy (consentimiento, ubicación,
        // ruta sala 2.0+).
        runCatching { FotoHoloCaller.onAppStarted(context) }
    }
    fun setIntensity(context: Context, v: Float) {
        intensity = if (v.isFinite()) v.coerceIn(0f, 1f) else 0.6f
        save(context)
        FotoHoloRouteB.setFotoHoloState(enabled && !bypass, intensity)
    }
    /**
     * 531 — el bypass ahora se persiste (antes solo vivía en memoria y se
     * perdía al reiniciar la app y al cambiar de entorno). La firma gana
     * el contexto para poder guardar; el único llamador es la tarjeta.
     */
    fun setBypass(context: Context, on: Boolean) {
        bypass = on
        save(context)
        FotoHoloRouteB.setFotoHoloState(enabled && !bypass, intensity)
    }

    /**
     * 520 ítem 1 (P0) — re-sincronización del estado deseado.
     *
     * Re-deriva la intención de las prefs persistidas ([load]) y la
     * republica al daemon. El bypass es un override TEMPORAL en memoria
     * (no se persiste): publica `enabled && !bypass` con `enabled` leído
     * de prefs, así que un `off`/`bypass` publicado antes no queda
     * congelado en el daemon aunque la intención guardada siga en ON.
     * La llama el lazo periódicamente y [FotoHoloCaller] al reconectar.
     */
    fun resyncDesiredState(context: Context) {
        load(context.applicationContext)
        FotoHoloRouteB.setFotoHoloState(enabled && !bypass, intensity)
    }
    fun viewerAttached() { viewers++ }
    fun viewerDetached() { viewers = (viewers - 1).coerceAtLeast(0) }

    private fun save(context: Context) {
        try {
            context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .edit().putBoolean("enabled", enabled).putFloat("intensity", intensity)
                .putBoolean("bypass", bypass).apply()
        } catch (t: Throwable) {
            Log.w(TAG, "No se pudieron guardar preferencias", t)
        }
    }

    /** Lee el ancho efectivo del motor; NaN si la biblioteca/símbolo no está disponible. */
    private fun readDspWidth(): Float {
        if (!IvannaNativeLib.isLoaded) return Float.NaN
        return try {
            IvannaNativeLib.nativeGetSpatialWidthDirect()
        } catch (e: UnsatisfiedLinkError) {
            Log.e(TAG, "Símbolo JNI de lectura de ancho no disponible", e)
            Float.NaN
        }
    }

    /**
     * 531 — Muestra Bark de Ruta B (64 bandas del FotoHoloBarkMeter del
     * efecto, bus local ABI v23, offset 1152). [isFresh] usa la misma
     * convención que el frame LPC (≤2000 ms): un frame viejo no es un
     * espectro real, es un recuerdo — la tarjeta cae al pulso por nivel
     * en vez de dibujar bandas rancias.
     */
    private data class RouteBBarkSample(
        val bands: FloatArray, // 64, normalizadas [0,1]
        val ageMs: Float, // edad del frame al leerlo; -1 = nunca
        val sessionId: Int,
    ) {
        val isFresh: Boolean get() = ageMs >= 0f && ageMs <= 2_000f
    }

    /**
     * 531 — Enlace JNI del frame Bark de Ruta B. Símbolo nativo:
     * `Java_com_ivanna_omega_fotoholo_FotoHoloEngine_nativeRouteBBarkJni`
     * (método estático: jclass, no jobject). Lo implementa el puente JNI
     * (ivanna_omega_jni.cpp, audioRouteBridgeLoop lee el frame con
     * OmegaControlBus::readLocalBark y lo sirve en este getter, igual que
     * nativeRouteBPredictiveJni sirve el frame LPC). FloatArray[67]:
     * [0] válido 1/0, [1] edad ms (-1 = nunca), [2] sessionId,
     * [3..66] bandas[64] normalizadas [0,1]. null = sin lib / sin símbolo
     * (la 531 sin este enlace deja la tarjeta en pulso, nunca rota: el
     * UnsatisfiedLinkError se traga una sola vez y se recuerda).
     */
    @JvmStatic private external fun nativeRouteBBarkJni(): FloatArray?

    @Volatile private var routeBBarkJniMissing = false

    /** null = sin frame Bark fresco de Ruta B (o sin enlace JNI todavía). */
    private fun readRouteBBark(): RouteBBarkSample? {
        if (!IvannaNativeLib.isLoaded || routeBBarkJniMissing) return null
        val v = try {
            nativeRouteBBarkJni()
        } catch (e: UnsatisfiedLinkError) {
            // La librería no trae el símbolo (531 sin el enlace JNI):
            // no se reintenta en la vida del proceso; la tarjeta sigue
            // en pulso por nivel hasta reinstalar con el enlace.
            routeBBarkJniMissing = true
            Log.w(TAG, "Símbolo JNI de Bark Ruta B no disponible", e)
            return null
        } catch (e: Exception) {
            Log.w(TAG, "Falló la lectura JNI de Bark Ruta B", e)
            return null
        } ?: return null
        if (v.size < 67 || v[0] < 0.5f) return null
        val ageMs = v[1]
        if (!ageMs.isFinite() || ageMs < 0f || ageMs > 2_000f) return null
        val bands = FloatArray(FotoHoloMath.BANDS) { i ->
            v[3 + i].takeIf { it.isFinite() }?.coerceIn(0f, 1f) ?: 0f
        }
        // Sesión: mismo criterio que el frame LPC en OmegaMetrics (solo
        // se descarta el frame si AMBAS sesiones se conocen y difieren).
        val frameSession = v[2].toInt()
        val discovered = OmegaMetrics.shared.value.daemonSessionId
        if (discovered != 0 && frameSession != 0 && frameSession != discovered) return null
        return RouteBBarkSample(bands, ageMs, frameSession)
    }

    /** null = llamada JNI retornó; texto = fallo conocido. La confirmación del DSP viene de [readDspWidth]. */
    private fun writeWidth(width: Float): String? {
        if (!width.isFinite()) return "Ancho rechazado: valor no finito"
        if (!IvannaNativeLib.isLoaded) return "Biblioteca nativa no cargada; no se envió el ancho"
        return try {
            IvannaNativeLib.nativeSetSpatialWidthDirect(width.coerceIn(0f, 1.5f))
            null
        } catch (e: UnsatisfiedLinkError) {
            Log.e(TAG, "Símbolo JNI de ancho espacial no disponible", e)
            "Símbolo JNI de ancho espacial no disponible"
        } catch (e: Exception) {
            Log.e(TAG, "Falló la llamada JNI de ancho espacial", e)
            "Falló la llamada JNI: ${e.javaClass.simpleName}"
        } catch (e: LinkageError) {
            Log.e(TAG, "Error de enlace nativo al escribir ancho", e)
            "Error de enlace nativo: ${e.javaClass.simpleName}"
        }
    }

    /** Arranca una sola vez. La cancelación del scope se respeta y no se traga como error normal. */
    fun start(context: Context, scope: CoroutineScope) {
        if (started) return
        synchronized(this) {
            if (started) return
            started = true
        }
        load(context)
        FotoHoloRouteB.initialize(context)
        // Rehydrate the persistent FotoHolo state into the system-wide DSP after daemon reconnect.
        FotoHoloRouteB.setFotoHoloState(enabled && !bypass, intensity)
        val job = scope.launch(Dispatchers.Default) {
            try {
            val buf = FloatArray(FotoHoloMath.BANDS)
            var prev: FloatArray? = null
            // 531 — Historial de nivel en vivo para el anillo de pulso de
            // la tarjeta: últimas 64 muestras FRESCAS de rms del modelo
            // compartido (OmegaMetrics). Solo se añaden muestras frescas.
            val levelHistory = FloatArray(FotoHoloMath.BANDS)
            var levelHistoryCount = 0
            var current = Float.NaN
            var lastCommanded = Float.NaN
            var modulating = false
            var lastError: String? = null
            var lastAttempted = false
            var lastReturned = false
            var lastDspWidth = Float.NaN
            var systemWideRouteActive = false
            var nextRouteProbeMs = 0L
            var lastRouteBCommanded = Float.NaN
            var lastRouteBBase = Float.NaN
            var lastRouteBPushMs = 0L
            var lastStateRetryMs = 0L
            var lastStateResyncMs = 0L
            var routeARestorePending = true

            while (true) {
                try {
                    val nowMs = SystemClock.elapsedRealtime()
                    // 531 — Nivel en vivo del modelo compartido (puente
                    // nativo o espejo del daemon). Es la fuente del PULSO
                    // de la gráfica cuando no hay Bark de 64 bandas (en
                    // Ruta B el espectro lo da el bus local del efecto,
                    // readRouteBBark; el pulso queda de respaldo). Sin
                    // frescura no se añade nada al historial: un nivel
                    // rancio congelado no es música.
                    val metrics = OmegaMetrics.shared.value
                    val metricsFresh = metrics.levelsFreshness == MetricFreshness.FRESH
                    val metricsRms = metrics.rmsLevel.takeIf { it.isFinite() }
                        ?.coerceIn(0f, 1f) ?: 0f
                    val metricsPeak = metrics.peakLevel.takeIf { it.isFinite() }
                        ?.coerceIn(0f, 1f) ?: 0f
                    val metricsSource = metrics.levelsSource.name +
                        if (metrics.levelsViaMirror) " · espejo" else ""
                    if (metricsFresh) {
                        if (levelHistoryCount < FotoHoloMath.BANDS) {
                            levelHistory[levelHistoryCount++] = metricsRms
                        } else {
                            levelHistory.copyInto(levelHistory, 0, 1, FotoHoloMath.BANDS)
                            levelHistory[FotoHoloMath.BANDS - 1] = metricsRms
                        }
                    }
                    // AudioEffect.queryEffects hace Binder IPC: sondear en hilo de control,
                    // con caché de 1 s; nunca desde el callback de audio ni cada tick de 50 ms.
                    if (nowMs >= nextRouteProbeMs) {
                        // FIX (2026-11-09, cero procesamiento en ambas rutas):
                        // presencia (AudioEffect.queryEffects) NO es
                        // procesamiento. Un efecto registrado pero mudo (sin
                        // beacon, 0 frames) no debe bloquear Ruta A: se exige
                        // evidencia real de procesamiento (beacon
                        // ENABLED_IDLE/PROCESSING, misma política que
                        // RouteArbiter.systemWideEffectProcessing()). El
                        // sondeo es periódico (1 s), así que una Ruta B que
                        // arranque tarde recupera la exclusividad en el
                        // siguiente tick. CAMBIO AUDIBLE: con B muda, Ruta A
                        // vuelve a procesar en vez de quedarse en silencio.
                        systemWideRouteActive = RouteArbiter.systemWideEffectProcessing()
                        nextRouteProbeMs = nowMs + 1_000L
                    }
                    val wantsModulation = enabled && !bypass
                    // SAFMUS mantiene exclusividad: con Ruta B global activa, no muestrear ni
                    // modular mediante la ruta interna A en paralelo.
                    val shouldSample = (wantsModulation || viewers > 0) && !systemWideRouteActive
                    val rawBase = IvannaSpatialEngine.shared.widthFactor
                    val base = if (rawBase.isFinite()) rawBase.coerceIn(0f, 1.5f) else 1f

                    // Si B tomó la propiedad mientras A modulaba, no escribir sobre A durante
                    // la coexistencia. Al desaparecer B, restaurar primero el ancho base seguro.
                    if (routeARestorePending && !systemWideRouteActive) {
                        lastAttempted = true
                        lastError = writeWidth(base)
                        lastReturned = lastError == null
                        if (lastReturned) {
                            lastCommanded = base
                            lastDspWidth = runCatching { readDspWidth() }.getOrDefault(Float.NaN)
                            routeARestorePending = false
                            current = Float.NaN
                            modulating = false
                        }
                    }

                    // El estado FotoHolo (SET_FOTOHOLO_STATE) debe sanar con CUALQUIER ruta y también en
                    // reposo: si el daemon aún no estaba listo cuando se publicó (arranque de la app,
                    // reinicio del módulo) o el usuario apagó FotoHolo con el daemon caído, la rama
                    // inactiva hace `continue` y el fallo quedaba congelado. Va ANTES de ese `continue`.
                    if (nowMs - lastStateRetryMs >= 1_500L) {
                        lastStateRetryMs = nowMs
                        FotoHoloRouteB.retryStatePublishIfNeeded()
                    }

                    // 520 ítem 1 (P0): re-publicación PERIÓDICA del estado
                    // deseado (cada 30 s), re-derivado de prefs. Sin esto, un
                    // bypass/off publicado quedaba congelado en el daemon: el
                    // retry de arriba solo actúa si el publish FALLÓ, y el
                    // daemon reiniciado (o un estado publicado con bypass)
                    // nunca se re-sincronizaba sin reinicio de app ni toque
                    // manual. El coste es un SET_FOTOHOLO_STATE cada 30 s.
                    if (nowMs - lastStateResyncMs >= 30_000L) {
                        lastStateResyncMs = nowMs
                        runCatching { resyncDesiredState(context) }
                            .onFailure { Log.w(TAG, "resync FotoHolo falló", it) }
                    }

                    if (!shouldSample && !modulating && !systemWideRouteActive) {
                        _telemetry.value = _telemetry.value.copy(
                            enabled = enabled, bypass = bypass, hasSignal = false,
                            baseWidth = base, bands = FloatArray(FotoHoloMath.BANDS),
                            features = FotoHoloFeatures.NONE, sampleTimestampMonotonicNs = 0L,
                            nativeWriteError = lastError, nativeWriteAttempted = lastAttempted,
                            nativeCallReturned = lastReturned, dspWidth = lastDspWidth,
                            routeB = FotoHoloRouteB.status, activeRoute =
                            // 531 — sin ruta FotoHolo activa, la ruta es la
                            // que alimenta el nivel en vivo (si lo hay);
                            // sin nivel, NONE. Antes era siempre NONE,
                            // lo que mentía «sin ruta» con niveles frescos.
                            if (metricsFresh) metrics.activeRoute.name else "NONE",
                            safmusDecision = "Sin señal/ruta procesable; estado seguro conservado",
                            intensity = intensity, barkFresh = false,
                            liveRms = metricsRms, livePeak = metricsPeak,
                            levelsFresh = metricsFresh, levelsSource = metricsSource,
                            levelsViaMirror = metrics.levelsViaMirror,
                            levelsAgeMs = metrics.levelsAgeMs,
                            levelHistory = levelHistory.copyOf()
                        )
                        delay(IDLE_MS)
                        continue
                    }

                    val analyzerReady = shouldSample && IvannaVisualizerBark64Bridge.isReady
                    val sampleFresh = analyzerReady && IvannaVisualizerBark64Bridge.sampleInto(buf)
                    var features = if (sampleFresh) {
                        FotoHoloMath.features(buf, prev).also {
                            if (it.valid) {
                                if (prev == null) prev = FloatArray(FotoHoloMath.BANDS)
                                buf.copyInto(prev!!)
                            } else {
                                prev = null
                            }
                        }
                    } else {
                        // A frozen Bark buffer must never be re-labelled as a fresh sample.
                        buf.fill(0f)
                        prev = null
                        FotoHoloFeatures.NONE
                    }

                    // 531 — Fuente Bark de Ruta B: con el efecto global
                    // activo, la captura de Ruta A no muestrea
                    // (shouldSample=false por exclusividad SAFMUS) y el
                    // espectro llega por el bus local del efecto
                    // (readRouteBBark). Solo si Ruta A no dio muestra
                    // válida: nunca se pisa un espectro de captura con
                    // uno del efecto. Las bandas van a `buf` con la
                    // misma escala [0,1], así que FotoHoloMath.features
                    // las trata igual que las de captura (graves/agudos/
                    // flujo para la tarjeta). NO modula nada: en Ruta B
                    // SafmusRouteSupervisor decide allowSpectralAdaptation
                    // =false, así que `features.valid` solo alimenta la
                    // pantalla y `hasSignal`; el ancho lo mueve el
                    // efecto, no este lazo. La decisión de ruta se toma
                    // justo después y su primera rama (ROUTE_B) gana
                    // siempre que el efecto global está activo, así que
                    // un features válido de B no puede cambiarla: solo
                    // alimenta la pantalla.
                    var barkFromRouteB = false
                    var routeBBarkAgeMs = -1f
                    if (!features.valid && systemWideRouteActive &&
                        (wantsModulation || viewers > 0)
                    ) {
                        readRouteBBark()?.let { sample ->
                            if (sample.isFresh) {
                                sample.bands.copyInto(buf)
                                val rbFeatures = FotoHoloMath.features(buf, prev)
                                if (rbFeatures.valid) {
                                    if (prev == null) prev = FloatArray(FotoHoloMath.BANDS)
                                    buf.copyInto(prev!!)
                                    features = rbFeatures
                                    barkFromRouteB = true
                                    routeBBarkAgeMs = sample.ageMs
                                } else {
                                    prev = null
                                }
                            }
                        }
                    }

                    // No enviar cambios al DSP si no hay una trama Bark válida de la captura.
                    // Si la señal desaparece durante la modulación, el branch de restauración
                    // de abajo devuelve el ancho base y lo reintenta hasta que JNI responda.
                    val routeDecision = SafmusRouteSupervisor.decide(
                        systemWideEffectActive = systemWideRouteActive,
                        routeAHasValidSignal = features.valid,
                        enabled = enabled,
                        bypass = bypass,
                        // systemWideRouteActive ya es evidencia de procesamiento
                        // real (RouteArbiter.systemWideEffectProcessing), no
                        // mero registro: solo con ella B recibe la exclusividad.
                        routeBProcessingConfirmed = systemWideRouteActive
                    )
                    val shouldModulate = routeDecision.allowSpectralAdaptation && features.valid && !routeARestorePending
                    var displayedCommand = if (lastCommanded.isFinite()) lastCommanded else base
                    if (shouldModulate) {
                        val target = declaredWidth(FotoHoloMath.targetWidth(base, intensity, features))
                        current = FotoHoloMath.slew(if (current.isFinite()) current else base, target)
                        val needsWrite = !lastCommanded.isFinite() || FotoHoloMath.changed(current, lastCommanded) || lastError != null
                        if (needsWrite) {
                            lastAttempted = true
                            lastError = writeWidth(current)
                            lastReturned = lastError == null
                            if (lastReturned) { lastCommanded = current }
                        }
                        modulating = true
                        displayedCommand = if (lastCommanded.isFinite()) lastCommanded else base
                    } else if (modulating && systemWideRouteActive) {
                        // B tomó la ruta global: no escribir al motor A en paralelo. Restaurar A
                        // en cuanto B deje de estar activo.
                        routeARestorePending = true
                        modulating = false
                        current = Float.NaN
                        displayedCommand = base
                    } else if (modulating) {
                        // Restore is retried until the setter call returns without a known error.
                        lastAttempted = true
                        lastError = writeWidth(base)
                        lastReturned = lastError == null
                        if (lastReturned) {
                            lastCommanded = base
                            current = Float.NaN
                            modulating = false
                            displayedCommand = base
                        } else {
                            displayedCommand = if (lastCommanded.isFinite()) lastCommanded else base
                        }
                    } else {
                        displayedCommand = base
                    }

                    // Ruta B es la ruta global exclusiva. Solo se le manda el ancho base del
                    // usuario; la modulación basada en Bark de Ruta A se abstiene en este modo.
                    // Reintento limitado si no hay confirmación explícita de aplicación.
                    if (routeDecision.route == SafmusRouteSupervisor.Route.ROUTE_B) {
                        val routeBWidth = if (enabled && !bypass) declaredWidth(base) else base
                        val routeBChanged = !lastRouteBCommanded.isFinite() ||
                            !lastRouteBBase.isFinite() ||
                            FotoHoloMath.changed(routeBWidth, lastRouteBCommanded) ||
                            FotoHoloMath.changed(base, lastRouteBBase)
                        val routeBWriteDue = nowMs - lastRouteBPushMs >= 200L
                        val routeBCheckDue = nowMs - lastRouteBPushMs >= 1_500L
                        val routeBWaitingForConsumer =
                            FotoHoloRouteB.status == "aceptado; sin consumidor activo" ||
                                FotoHoloRouteB.status == "efecto habilitado; esperando bloque de audio" ||
                                FotoHoloRouteB.status == "publicado en Ruta B; sin consumidor DSP declarado"
                        if (routeBWriteDue && !routeBWaitingForConsumer && (routeBChanged ||
                            (routeBCheckDue && FotoHoloRouteB.shouldRetryCommand(FotoHoloRouteB.status)))) {
                            FotoHoloRouteB.push(routeBWidth, base)
                            lastRouteBCommanded = routeBWidth
                            lastRouteBBase = base
                            lastRouteBPushMs = nowMs
                        } else if (routeBCheckDue &&
                            !FotoHoloRouteB.isDeliveryConfirmed(FotoHoloRouteB.status)) {
                            // Poll the applied generation and current spatial owner; do not
                            // republish unchanged SETs while the DSP consumes the snapshot.
                            FotoHoloRouteB.refreshEvidence()
                            lastRouteBPushMs = nowMs
                        }
                    } else {
                        lastRouteBCommanded = Float.NaN
                        lastRouteBBase = Float.NaN
                    }

                    // Refrescar read-back en cada tick de control tras una escritura
                    // aceptada. El recorte térmico puede cambiar sin que cambie el
                    // comando; conservar el último valor haría que la UI mostrara una
                    // confirmación vieja como si describiera el estado actual.
                    if (routeDecision.route == SafmusRouteSupervisor.Route.ROUTE_B) {
                        // El read-back de A no describe el estado global de B.
                        lastDspWidth = Float.NaN
                    } else if (lastReturned && routeDecision.route == SafmusRouteSupervisor.Route.ROUTE_A) {
                        lastDspWidth = runCatching { readDspWidth() }.getOrDefault(Float.NaN)
                    }

                    _telemetry.value = FotoHoloTelemetry(
                        enabled = enabled, bypass = bypass, hasSignal = features.valid,
                        baseWidth = base, appliedWidth = displayedCommand,
                        bands = buf.copyOf(), features = features,
                        nativeWriteError = lastError, nativeWriteAttempted = lastAttempted,
                        nativeCallReturned = lastReturned, dspWidth = lastDspWidth, routeB = FotoHoloRouteB.status,
                        activeRoute = routeDecision.route.name, safmusDecision = routeDecision.reason,
                        sampleTimestampMonotonicNs = when {
                            shouldSample -> IvannaVisualizerBark64Bridge.lastSampleTimestampMonotonicNs
                            // 531 — Ruta B: la edad del frame la da el
                            // getter JNI; el instante es "ahora menos
                            // edad" (elapsedRealtime es BOOTTIME y el
                            // efecto estampa MONOTONIC: difieren solo por
                            // suspensiones, despreciable a ≤2000 ms).
                            barkFromRouteB -> SystemClock.elapsedRealtimeNanos() -
                                (routeBBarkAgeMs * 1_000_000f).toLong()
                            else -> 0L
                        },
                        intensity = intensity, barkFresh = features.valid,
                        liveRms = metricsRms, livePeak = metricsPeak,
                        levelsFresh = metricsFresh, levelsSource = metricsSource,
                        levelsViaMirror = metrics.levelsViaMirror,
                        levelsAgeMs = metrics.levelsAgeMs,
                        levelHistory = levelHistory.copyOf(),
                    )
                    delay(TICK_MS)
                } catch (cancel: CancellationException) {
                    throw cancel
                } catch (t: Throwable) {
                    lastError = "Error del lazo: ${t.javaClass.simpleName}"
                    lastReturned = false
                    Log.e(TAG, "Fallo recuperable en lazo de Fotoholo", t)
                    _telemetry.value = _telemetry.value.copy(
                        enabled = enabled, bypass = bypass, hasSignal = false,
                        bands = FloatArray(FotoHoloMath.BANDS), features = FotoHoloFeatures.NONE,
                        sampleTimestampMonotonicNs = 0L,
                        nativeWriteError = lastError, nativeCallReturned = false
                    )
                    delay(IDLE_MS)
                }
            }
            } finally {
                // No dejar el ancho adaptativo pegado si el scope propietario se cancela.
                // Restaurar desde un hilo de control, nunca desde el callback de audio.
                val rawBase = IvannaSpatialEngine.shared.widthFactor
                val safeBase = if (rawBase.isFinite()) rawBase.coerceIn(0f, 1.5f) else 1f
                // Route B owns the global output. If ownership is UNKNOWN, do not touch Route A.
                val routeBOwnsOutput = RouteArbiter.systemWideEffectPresence() ?: true
                if (routeBOwnsOutput) {
                    Log.d(TAG, "Cancelación: Ruta B activa o propiedad desconocida; se omite escritura local")
                } else {
                    val restoreError = writeWidth(safeBase)
                    if (restoreError != null) {
                        Log.w(TAG, "No se pudo restaurar el ancho al cancelar: $restoreError")
                    }
                }
                // Permitir que una futura llamada a start() vuelva a levantar el lazo.
                synchronized(this@FotoHoloEngine) { started = false }
            }
        }
        // Also handles cancellation before the coroutine body starts executing.
        job.invokeOnCompletion {
            synchronized(FotoHoloEngine) { started = false }
        }
    }
}
