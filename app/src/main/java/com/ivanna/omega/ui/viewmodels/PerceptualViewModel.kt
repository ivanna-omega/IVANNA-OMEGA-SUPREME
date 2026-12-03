package com.ivanna.omega.ui.viewmodels

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.ivanna.omega.ai.AudioFeaturesInput
import com.ivanna.omega.ai.BrainAppliedState
import com.ivanna.omega.ai.BrainWriteGate
import com.ivanna.omega.ai.DSPDecision
import com.ivanna.omega.ai.PerceptualBrainEngine
import com.ivanna.omega.ai.PerceptualDecisionEngine
import com.ivanna.omega.ai.UserProfile
import com.ivanna.omega.ai.UserProfileManager
import com.ivanna.omega.audio.FusedBrainMode
import com.ivanna.omega.audio.MasterStateController
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.core.IvannaNativeLib
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.sqrt

class PerceptualViewModel(application: Application) : AndroidViewModel(application) {

    private val profileManager = UserProfileManager(application)
    val perceptualEngine = PerceptualBrainEngine()
    val decisionEngine   = PerceptualDecisionEngine()

    private val _userProfile = MutableStateFlow(profileManager.loadProfile())
    val userProfile: StateFlow<UserProfile> = _userProfile.asStateFlow()

    data class UiState(
        // Rolling history — máximo 60 muestras (@ 500 ms = último minuto).
        // ANTES: hardcodeado a listOf(0.2f) y listOf(0.5f) — nunca se actualizaba.
        // AHORA: alimentado por el snapshot real de PerceptualBrainEngine.
        val fatigueHistory   : List<Float> = emptyList(),
        val immersionHistory : List<Float> = emptyList(),
        // ANTES: siempre 0 — no conectado.
        // AHORA: snapshot.confidence * 100 (YAMNet + PerceptualBrain).
        val neuralConfidencePercent : Int = 0,
        // ANTES: siempre false.
        // AHORA: OmegaMetrics.shared.dspActive || IvannaNativeLib.isLoaded.
        val isBridgeConnected : Boolean = false,
        // IPC real con el daemon del módulo Magisk (socket), distinto de "motor nativo cargado".
        val isMagiskConnected : Boolean = false
    )

    private val _uiState    = MutableStateFlow(UiState())
    val uiState: StateFlow<UiState> = _uiState.asStateFlow()

    private val _dspDecision = MutableStateFlow(DSPDecision())
    val dspDecision: StateFlow<DSPDecision> = _dspDecision.asStateFlow()

    // F3b (v2.5.512) — Modo AUTO/MANUAL del cerebro, UNA sola fuente:
    // FusedControls.brain.mode, persistido en ParameterStore
    // ("fused_brain_mode", default AUTO). Se carga en init (para que el
    // primer dispatch tras reinicio ya respete el modo persistido) y se
    // refresca en cada tick del poll (el panel guarda el modo en el mismo
    // store; el cambio llega aquí en ≤500 ms sin reinicio ni callback).
    // La UI puede observarlo; el único escritor del modo es el panel
    // (FusedOperatorsScreen, selector Modo) — este ViewModel NUNCA lo escribe.
    private val _brainMode = MutableStateFlow(
        runCatching {
            com.ivanna.omega.core.ParameterStore(application.applicationContext)
                .loadFusedControls().brain.mode
        }.getOrDefault(FusedBrainMode.AUTO)
    )
    val brainMode: StateFlow<FusedBrainMode> = _brainMode.asStateFlow()

    // F3b — Últimos 7 campos del cerebro efectivamente aplicados
    // (BrainAppliedState: solo se publica tras un SEND aceptado por el
    // daemon). La UI los muestra en AUTO; null = aún sin dispatch.
    val brainAppliedFields: StateFlow<Map<String, Float>?> = BrainAppliedState.fields

    /**
     * F3b — LA puerta de escritura del cerebro. Un solo `if` para los
     * DOS caminos de dispatch (poll y setAggressiveness): el cerebro
     * escribe solo en AUTO y con la cadena encendida. En MANUAL
     * devuelve false y el llamador observa sin despachar.
     * Guard de apagado unificado en MasterStateController (envuelve
     * EffectsOffTransition.isNeutralOffActive() + flag de evaluación);
     * el poll usaba EffectsOffTransition directo — mismo estado, una
     * sola lectura a partir de ahora.
     */
    fun isBrainWriteAllowed(): Boolean =
        BrainWriteGate.mayDispatch(_brainMode.value, MasterStateController.isNeutralOffActive())

    companion object {
        private const val HISTORY_MAX = 60          // 60 muestras × 500 ms = 1 min
        private const val POLL_MS     = 500L
    }

    init {
        decisionEngine.updateProfile(_userProfile.value)

        // 1. Colectar decisiones del PerceptualDecisionEngine
        viewModelScope.launch {
            perceptualEngine.snapshot.collect { snapshot ->
                // Latencia REAL de la decisión (antes: 0.8 + (1-confianza)*0.5, inventada).
                val t0 = System.nanoTime()
                val decision = decisionEngine.evaluate(snapshot)
                val measuredMs = (System.nanoTime() - t0) / 1_000_000f
                val measured = decision.copy(executionLatencyMs = measuredMs)
                _dspDecision.value = measured
                // 0038+0040 Parche D: con todo apagado (neutral-off), el poll
                // de 500 ms NO re-envía decisiones al daemon: un loop no debe
                // re-encender ni re-colorear el DSP 500 ms después de apagarlo.
                // v2.5.473 §2.4: puerta AUTO — en modo MANUAL el cerebro
                // observa (la decisión se calcula y se muestra) pero NO actúa
                // sobre el DSP. Default AUTO = comportamiento previo.
                // Unificación 2.5.509 (paso 6): se pasa lo fusionado que ya
                // se cargó (evita una segunda lectura de prefs por tick).
                // F3a (v2.5.512): el `fused` cargado aquí YA NO se pasa al
                // engine — dispatchDecision envía SOLO los 7 campos del
                // cerebro y no lee el panel. La carga se conserva SOLO para
                // la puerta AUTO de abajo (brain.mode == AUTO).
                // F3b (v2.5.512): la carga refresca ADEMÁS el modo cacheado
                // (_brainMode), que es lo que leen isBrainWriteAllowed() y
                // setAggressiveness — una sola fuente, un solo guard.
                // El modo se lee fresco por tick: un cambio en el panel
                // llega aquí en ≤500 ms y detiene el writer previo ANTES de
                // que el panel tome posesión (el panel empuja el cambio de
                // modo SIN debounce; ver FusedOperatorsScreen.update).
                val fused = runCatching {
                    com.ivanna.omega.core.ParameterStore(application.applicationContext)
                        .loadFusedControls()
                }.getOrNull()
                val modeNow = fused?.brain?.mode ?: FusedBrainMode.AUTO
                _brainMode.value = modeNow
                if (BrainWriteGate.mayDispatch(modeNow, MasterStateController.isNeutralOffActive())) {
                    decisionEngine.dispatchDecision(measured)
                }
            }
        }

        // 2. Arrancar el motor perceptual y alimentarlo con telemetría real
        perceptualEngine.start()
        viewModelScope.launch(Dispatchers.IO) {
            while (true) {
                tick()
                delay(POLL_MS)
            }
        }
    }

    private fun tick() {
        // Fuente primaria: nativeGetAdaptiveTelemetry()
        // layout: [0]=rms [1]=peak [2]=grDb [3]=targetGain [4]=compAmount
        //         [5]=exciterRed [6]=spatialWidth [7]=safetyMargin
        //         [8]=voiceProtect [9]=applied
        val t = if (IvannaNativeLib.isLoaded)
            runCatching { IvannaNativeLib.nativeGetAdaptiveTelemetry() }.getOrNull()
        else null

        // Fuente secundaria: nativeGetAudioCharacteristics()
        // layout: [0]=rms [1]=peak [2]=percussiveness [3]=tonality
        //         [4]=reverb [5]=dynRange [6]=centroid [7]=spread
        val ac = if (IvannaNativeLib.isLoaded)
            runCatching { IvannaNativeLib.nativeGetAudioCharacteristics() }.getOrNull()
        else null

        // Construir AudioFeaturesInput desde datos reales
        val rmsLin    = t?.getOrElse(0) { 0f } ?: 0f
        val centroid  = ac?.getOrElse(6) { 2500f } ?: 2500f
        val spread    = ac?.getOrElse(7) { 800f }  ?: 800f
        val percuss   = ac?.getOrElse(2) { 0.3f }  ?: 0.3f
        val dynRange  = ac?.getOrElse(5) { 12f }   ?: 12f
        // crest factor estimado desde dynRange (lineal → dB proxy)
        val crestEst  = (dynRange * 1.5f).coerceIn(3f, 30f)

        if (rmsLin > 0f || ac != null) {
            perceptualEngine.processAudioFeatures(
                AudioFeaturesInput(
                    rms              = rmsLin,
                    lufs             = if (rmsLin > 1e-5f)
                        (20f * log10(max(rmsLin, 1e-5f)) - 3f).coerceIn(-60f, 0f) else -60f,
                    spectralCentroid = centroid.coerceIn(20f, 20000f),
                    spectralFlux     = spread / 10000f,
                    crestFactor      = crestEst,
                    transientDensity = percuss.coerceIn(0f, 1f)
                )
            )
        }

        // Actualizar UiState con snapshot real
        val snap = perceptualEngine.snapshot.value
        val confidencePct = (snap.confidence * 100f).toInt().coerceIn(0, 100)

        val metrics = OmegaMetrics.shared.value
        val bridgeOk = metrics.dspActive || IvannaNativeLib.isLoaded

        _uiState.value = _uiState.value.let { cur ->
            // FIX 518-I1: no contaminar el historial con ceros antes de que
            // haya señal — el snapshot default (dataAvailable=false) pegaba
            // un salto en la curva al arrancar la música.
            val newFat  = if (snap.dataAvailable) (cur.fatigueHistory   + snap.fatigue  ).takeLast(HISTORY_MAX) else cur.fatigueHistory
            val newImm  = if (snap.dataAvailable) (cur.immersionHistory + snap.immersion).takeLast(HISTORY_MAX) else cur.immersionHistory
            cur.copy(
                fatigueHistory         = newFat,
                immersionHistory       = newImm,
                neuralConfidencePercent = confidencePct,
                isBridgeConnected      = bridgeOk,
                isMagiskConnected      = com.ivanna.omega.magisk.OmegaEngineBridge.isConnected
            )
        }
    }

    fun updateAggressiveness(aggressiveness: Float) {
        val updated = _userProfile.value.copy(aggressiveness = aggressiveness)
        _userProfile.value = updated
        profileManager.saveProfile(updated)
        decisionEngine.updateProfile(updated)
    }

    fun resetToNeutral() {
        val neutral = UserProfile()
        _userProfile.value = neutral
        profileManager.saveProfile(neutral)
        decisionEngine.updateProfile(neutral)
    }

    private var saveJob: kotlinx.coroutines.Job? = null

    /** Slider del Cortex: actualiza perfil + motor de decisión al instante y persiste con debounce. */
    fun setAggressiveness(value: Float) {
        val v = value.coerceIn(0f, 1f)
        val updated = _userProfile.value.copy(aggressiveness = v)
        _userProfile.value = updated
        decisionEngine.updateProfile(updated)
        saveJob?.cancel()
        saveJob = viewModelScope.launch(Dispatchers.IO) {
            delay(200L)
            profileManager.saveProfile(updated)
        }
        // Re-evalúa YA con el último snapshot para que el cambio se refleje sin esperar el próximo ciclo.
        val snap = perceptualEngine.snapshot.value
        val t0 = System.nanoTime()
        val d = decisionEngine.evaluate(snap)
        _dspDecision.value = d.copy(executionLatencyMs = (System.nanoTime() - t0) / 1_000_000f)
        // FASE 5 — Maestro: mismo guard que el poll de 500 ms (líneas
        // 76-78). setAggressiveness despachaba SIN guard: mover el slider
        // del Cortex con todo apagado re-encendía el DSP por esta vía.
        // F3b (v2.5.512): el guard es AHORA isBrainWriteAllowed() — la
        // puerta ÚNICA del cerebro (BrainWriteGate): en MANUAL
        // setAggressiveness actualiza perfil + decisión visible pero NO
        // despacha. El cerebro observa, no actúa.
        if (isBrainWriteAllowed()) {
            decisionEngine.dispatchDecision(_dspDecision.value)
        }
    }

    fun resetToNeutralProfile() {
        resetToNeutral()
        setAggressiveness(_userProfile.value.aggressiveness)
    }

    override fun onCleared() {
        perceptualEngine.release()
        super.onCleared()
    }
}
