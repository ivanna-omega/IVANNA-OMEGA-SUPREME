package com.ivanna.omega.ui

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.runtime.livedata.observeAsState
import androidx.navigation.NavHostController
import com.ivanna.omega.audio.AdaptiveBackend
import com.ivanna.omega.audio.AntiDolbyController
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.audio.IvannaUnifiedPipeline
import com.ivanna.omega.audio.ProfilesLoader
import com.ivanna.omega.audio.VoiceProtectionManager
import com.ivanna.omega.audio.VolterraSwitch
import com.ivanna.omega.audio.toSnapshot
import com.ivanna.omega.core.IvannaNativeLib
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.neuromorphic.PiLstmBridge

/**
 * ControlTabScreen — FIX C (crítico):
 *
 * El tab CONTROL de [MainScaffold] llamaba a [IvannaControlPanel] con sólo 9
 * parámetros; los otros 19 callbacks (anti-Dolby, presets, auto/omega mode,
 * compresor, NHO, spatial, EVO, NPE, Phase Oracle) caían en su valor por
 * defecto `{}`, así que mover esos knobs no producía NINGÚN cambio de audio.
 *
 * Este composable concentra el cableado real —el mismo que ya existía en el
 * DashboardScreen legacy de MainActivity— para que el tab CONTROL controle de
 * verdad el motor. No se borra nada: MainScaffold simplemente delega aquí.
 */
@Composable
fun ControlTabScreen(
    outerNav : NavHostController,
    dsp      : MutableState<DSPState>,
    adaptiveBack : AdaptiveBackend,
    voiceMgr : VoiceProtectionManager,
    metrics  : OmegaMetrics = OmegaMetrics(),
    onOpenAdaptiveTab : () -> Unit = {},
    captureActive   : Boolean = false,
    onToggleCapture : () -> Unit = {},
    // F4b (v2.5.512, Lote 6) — Selector de ruta (hoisteado en MainActivity
    // desde RouteSelector.state; aquí solo se pasa al panel).
    routeSelection : com.ivanna.omega.audio.RouteSelection = com.ivanna.omega.audio.RouteSelection.AUTO,
    routeLifecycle : com.ivanna.omega.audio.RouteLifecycle = com.ivanna.omega.audio.RouteLifecycle.OFF,
    routeDetail : String = "",
    onSelectRoute : (com.ivanna.omega.audio.RouteSelection) -> Unit = {},
    onPausePlayback : () -> Unit = {},
    modifier : Modifier = Modifier
) {
    val context = LocalContext.current
    val paramStore = remember { ParameterStore(context) }
    // ── v2.5.473 §2.5: FUSIÓN manda — una sola instancia de FusedControls ──
    // CONTROL renderiza el mismo estado que FUSIÓN (mismo store, mismo
    // update con debounce 120 ms → safeSetFusedControls → saveFusedControls).
    // Antes cada pantalla cargaba su propio loadFusedControls() y dos
    // ediciones simultáneas podían pisarse.
    val fusedScope = rememberCoroutineScope()
    var fusedControls by remember { mutableStateOf(paramStore.loadFusedControls()) }
    var fusedPushJob by remember { mutableStateOf<kotlinx.coroutines.Job?>(null) }
    fun pushFused(next: com.ivanna.omega.audio.FusedControls) {
        fusedControls = next.clamp()
        fusedPushJob?.cancel()
        fusedPushJob = fusedScope.launch {
            kotlinx.coroutines.delay(120)
            com.ivanna.omega.audio.FusedControlsBridge.safeSetFusedControls(fusedControls)
            paramStore.saveFusedControls(fusedControls)
        }
    }
    // C2: el perfil activo se muestra; el picker único es "profiles".
    val currentProfileName = remember {
        val id = paramStore.getCurrentAudioProfileId() ?: "steve_miller"
        runCatching { ProfilesLoader.load(context).firstOrNull { it.id == id }?.name }.getOrNull() ?: id
    }


    // La pestaña CONTROL es la pantalla activa que dibuja AdaptiveEngineStatusCard.
    // No depender de que otra ruta (dashboard legado o AdaptiveEngineScreen) haya
    // iniciado el sondeo: sin este ciclo el panel conserva el snapshot inicial 0/OFFLINE.
    DisposableEffect(adaptiveBack, context) {
        // v2.5.530: el encabezado ya NO depende de routeState (la
        // píldora de ruta sale del resolver, vía metrics.activeRoute).
        // El monitor del pipeline sigue arrancando aquí porque la
        // telemetría la leen otros componentes (AdaptiveBackend,
        // IvannaBridgePlayer); start() es idempotente y no crea un
        // segundo poller.
        IvannaUnifiedPipeline.start(context.applicationContext)
        adaptiveBack.startTelemetry()
        onDispose { adaptiveBack.stopTelemetry() }
    }
    // ── Organismo (v2.5.506): interruptor maestro + indicador de estado ────
    // El controlador arranca solo al abrir la app (PersistedStateRestorer);
    // aquí solo se observa su estado y se cablean sus dos acciones.
    val organismState by com.ivanna.omega.organism.OrganismController.state.collectAsState()
    val voiceActive by voiceMgr.voiceProtectionActive.observeAsState(false)
    // FIX (persistencia): el bypass NPE arrancaba siempre en false aunque el
    // usuario lo hubiera activado y ParameterStore ya lo guardara
    // (KEY_NPE_BYPASS). Ahora se restaura desde prefs y se reaplica al motor
    // nativo — el estado del toggle sobrevive cierre de app y reboot.
    var npeBypassState by remember { mutableStateOf(paramStore.isNpeBypass()) }

    // ── Corrección acústica de sala (medición con el micrófono) ─────────────
    // Punto único de entrada compartido con la franja Wi-Fi: la misma medición,
    // el mismo permiso y la misma reversión, sin duplicar la lógica. El resto
    // de la pantalla sigue leyendo estos alias; las escrituras van por
    // roomLauncher.toggle/clear/launch.
    val roomLauncher = rememberRoomMeasureLauncher(onPausePlayback = onPausePlayback)
    val roomGains = roomLauncher.gains
    val roomEnabled = roomLauncher.enabled
    val roomBusy = roomLauncher.busy
    val roomProgress = roomLauncher.progress
    val roomStatus = roomLauncher.status
    val applyRoom: (FloatArray?, Boolean) -> Unit = { g, en -> roomLauncher.applyRoom(g, en) }
    // ── Formato IVANNA OMEGA (v2.5.473): cargador de .ivanna.json ─────────
    // El usuario elige el archivo con el selector del sistema (SAF, JSON);
    // se parsea fail-closed y se aplica por la misma vía que un perfil
    // (FusedControls + DSPState). Sin archivo, nada cambia.
    var omegaLabel by remember { mutableStateOf(paramStore.getOmegaFileLabel()) }
    var omegaStatus by remember { mutableStateOf("") }
    val omegaScope = rememberCoroutineScope()
    val omegaLauncher = androidx.activity.compose.rememberLauncherForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.GetContent()
    ) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        omegaScope.launch(kotlinx.coroutines.Dispatchers.IO) {
            val result = runCatching {
                val text = context.contentResolver.openInputStream(uri)
                    ?.bufferedReader()?.readText()
                    ?: throw IllegalStateException("No se pudo leer el archivo")
                com.ivanna.omega.audio.IvannaOmegaFileParser.parse(text).getOrThrow()
            }
            withContext(kotlinx.coroutines.Dispatchers.Main) {
                result.onSuccess { file ->
                    val ok = com.ivanna.omega.audio.IvannaOmegaApplier.apply(
                        context, file, dsp.value
                    ) { dsp.value = it }
                    if (ok) {
                        fusedControls = paramStore.loadFusedControls()
                        omegaLabel = file.displayLabel
                        omegaStatus = "Aplicado: ${file.displayLabel}"
                    } else {
                        omegaStatus = "No se pudo aplicar el archivo."
                    }
                }.onFailure { t ->
                    omegaStatus = "Archivo no válido: ${t.message}"
                }
            }
        }
    }
    // ── v2.5.473 §5: barrido Genezi ──────────────────────────────────────
    // Paréntesis neutro: pausa el reproductor, para el sensor, FUSIÓN
    // neutra, bypass DSPState y sala OFF; en `finally` se restaura TODO
    // (fused snapshot + push inmediato, DSPState, sala, sensor). La
    // captura del sistema se deja como está: reiniciarla exige el diálogo
    // de MediaProjection (gesto del usuario) y no toca el micrófono.
    var sweepBusy by remember { mutableStateOf(false) }
    var sweepProgress by remember { mutableStateOf(0f) }
    var sweepStatus by remember { mutableStateOf("") }
    var sweepPending by remember { mutableStateOf(false) }
    // FASE 5 (536): la validación magistral comparte el permiso de micrófono
    // del barrido, así que sus estados se declaran aquí también (antes del
    // micLauncher, por la misma regla léxica de Kotlin).
    var validationBusy by remember { mutableStateOf(false) }
    var validationProgress by remember { mutableStateOf(0f) }
    var validationStatus by remember { mutableStateOf("") }
    var validationPending by remember { mutableStateOf(false) }
    var startValidationRef: (() -> Unit)? by remember { mutableStateOf(null) }
    // Referencia diferida: micLauncher usa startSweep (declarado después)
    // vía este ref; micLauncher se declara ANTES de startSweep porque
    // startSweep lo usa directamente (Kotlin exige declaración léxica previa).
    // Solo para el barrido: la medición de sala usa su propio launcher
    // (roomLauncher) con su propio permiso.
    var startSweepRef: (() -> Unit)? by remember { mutableStateOf(null) }
    val micLauncher = androidx.activity.compose.rememberLauncherForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (granted) {
            if (sweepPending) { sweepPending = false; startSweepRef?.invoke() }
            if (validationPending) { validationPending = false; startValidationRef?.invoke() }
        }
        else {
            val msg = com.ivanna.omega.hardware.PermissionPolicy.micDeniedMessage(
                com.ivanna.omega.hardware.PermissionGate.stateFor(context, android.Manifest.permission.RECORD_AUDIO)
            )
            if (sweepPending) { sweepPending = false; sweepStatus = msg }
            if (validationPending) { validationPending = false; validationStatus = msg }
        }
    }
    val sweepScope = rememberCoroutineScope()
    val startSweep: () -> Unit = {
        if (!sweepBusy) sweepScope.launch {
            val micState = com.ivanna.omega.hardware.PermissionGate.stateFor(context, android.Manifest.permission.RECORD_AUDIO)
            if (micState != com.ivanna.omega.hardware.PermissionState.GRANTED) {
                sweepPending = true
                com.ivanna.omega.hardware.PermissionGate.markRequested(context, android.Manifest.permission.RECORD_AUDIO)
                micLauncher.launch(android.Manifest.permission.RECORD_AUDIO)
                return@launch
            }
            sweepBusy = true; sweepProgress = 0f
            sweepStatus = "Prepara: volumen del Genezi fijo, teléfono frente a las bocinas, sala en silencio."
            val prevFused = fusedControls
            val prevDsp = dsp.value
            val prevRoomGains = roomGains; val prevRoomEnabled = roomEnabled
            val sensorWasRunning = com.ivanna.omega.audio.RealAcousticSensor.isRunning
            try {
                onPausePlayback()
                com.ivanna.omega.audio.RealAcousticSensor.stop()
                com.ivanna.omega.audio.FusedControlsBridge.safeSetFusedNeutral()
                dsp.value = dsp.value.copy(bypass = true); dsp.value.pushToNative()
                applyRoom(null, false)
                when (val out = com.ivanna.omega.audio.GeneziSweepRecorder.run(context) { sweepProgress = it }) {
                    is com.ivanna.omega.audio.GeneziSweepRecorder.Outcome.Success -> {
                        sweepStatus = "Barrido listo: ${out.files.joinToString(", ")} · latencia lo ${out.latencyLoMs} ms / hi ${out.latencyHiMs} ms · pico ${"%.1f".format(java.util.Locale.ROOT, out.peakDbfs)} dBFS"
                    }
                    is com.ivanna.omega.audio.GeneziSweepRecorder.Outcome.Failure -> {
                        sweepStatus = "Barrido fallido: ${out.reason}"
                    }
                }
            } catch (t: Throwable) {
                android.util.Log.w("ControlTab", "barrido falló: ${t.message}")
                sweepStatus = "El barrido no se pudo completar. Revisa el DAC y el volumen, y repite en silencio."
            } finally {
                dsp.value = prevDsp; dsp.value.pushToNative()
                applyRoom(prevRoomGains, prevRoomEnabled)
                pushFused(prevFused)
                com.ivanna.omega.audio.FusedControlsBridge.safeSetFusedControls(prevFused)
                if (sensorWasRunning) com.ivanna.omega.audio.RealAcousticSensor.start(context)
                sweepBusy = false
            }
        }
    }
    startSweepRef = startSweep

    // ── FASE 5 (536): validación magistral stock-vs-magistral ────────────
    // Mismo paréntesis neutro que el barrido (pausa, sensor parado, estado
    // guardado y restaurado en finally). La sesión mide lo mismo dos veces:
    // STOCK (bypass bit-exacto + neutro + sala off) y MAGISTRAL (perfil del
    // usuario tal como suena). Dura varios minutos; la sala debe estar en
    // silencio y el volumen del Genezi fijo. Los estados viven arriba,
    // junto a los del barrido (antes del micLauncher).
    val validationScope = rememberCoroutineScope()
    val startValidation: () -> Unit = {
        if (!validationBusy && !sweepBusy) validationScope.launch {
            val micState = com.ivanna.omega.hardware.PermissionGate.stateFor(context, android.Manifest.permission.RECORD_AUDIO)
            if (micState != com.ivanna.omega.hardware.PermissionState.GRANTED) {
                validationPending = true
                com.ivanna.omega.hardware.PermissionGate.markRequested(context, android.Manifest.permission.RECORD_AUDIO)
                micLauncher.launch(android.Manifest.permission.RECORD_AUDIO)
                return@launch
            }
            validationBusy = true; validationProgress = 0f
            validationStatus = "Prepara: volumen del Genezi fijo, teléfono frente a las bocinas, sala en silencio. Dura varios minutos."
            val prevFused = fusedControls
            val prevDsp = dsp.value
            val prevRoomGains = roomGains; val prevRoomEnabled = roomEnabled
            val sensorWasRunning = com.ivanna.omega.audio.RealAcousticSensor.isRunning
            try {
                onPausePlayback()
                com.ivanna.omega.audio.RealAcousticSensor.stop()
                val applyMode: suspend (String) -> Unit = { mode ->
                    if (mode == "STOCK") {
                        com.ivanna.omega.audio.FusedControlsBridge.safeSetFusedNeutral()
                        dsp.value = dsp.value.copy(bypass = true); dsp.value.pushToNative()
                        applyRoom(null, false)
                    } else {
                        dsp.value = prevDsp; dsp.value.pushToNative()
                        applyRoom(prevRoomGains, prevRoomEnabled)
                        pushFused(prevFused)
                        com.ivanna.omega.audio.FusedControlsBridge.safeSetFusedControls(prevFused)
                    }
                }
                when (val out = com.ivanna.omega.audio.ValidationReport.runSession(
                    context, metrics, applyMode
                ) { validationProgress = it }) {
                    is com.ivanna.omega.audio.ValidationReport.Outcome.Success -> {
                        validationStatus = "Validación lista en Download (${out.file}): ${out.summary}"
                    }
                    is com.ivanna.omega.audio.ValidationReport.Outcome.Failure -> {
                        validationStatus = "La comprobación no se pudo completar: ${out.reason}"
                    }
                }
            } catch (t: Throwable) {
                validationStatus = "La comprobación no se pudo completar. Inténtalo otra vez en silencio."
            } finally {
                dsp.value = prevDsp; dsp.value.pushToNative()
                applyRoom(prevRoomGains, prevRoomEnabled)
                pushFused(prevFused)
                com.ivanna.omega.audio.FusedControlsBridge.safeSetFusedControls(prevFused)
                if (sensorWasRunning) com.ivanna.omega.audio.RealAcousticSensor.start(context)
                validationBusy = false
            }
        }
    }
    startValidationRef = startValidation

    LaunchedEffect(Unit) {
        if (npeBypassState && PiLstmBridge.isReady) {
            PiLstmBridge.setBypass(true)
        }
        VolterraSwitch.enabled = paramStore.isNpeManifoldEnabled()
    }

    // Refresco vivo del panel ENGINE (2 Hz) mientras CONTROL está en pantalla.
    LaunchedEffect(Unit) {
        kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.Default) {
            while (true) {
                runCatching { OmegaMetrics.refreshFromNative() }
                kotlinx.coroutines.delay(500)
            }
        }
    }

    // F4a (v2.5.512) — evidencia del daemon para el panel (GET_STATUS:
    // estado de sesión, generación, frames; SIN niveles). Bucle propio en
    // IO cada ~2 s, con throttle interno en OmegaMetrics: el socket tiene
    // timeout de hasta 3 s y NO puede ir en el refresco de 500 ms. Solo
    // consulta cuando el beacon confirma Ruta B. El refresco del panel NO
    // depende de que la captura esté encendida (F4c): ambos bucles corren
    // mientras la app muestra CONTROL, con independencia de la ruta y de
    // la captura.
    LaunchedEffect(Unit) {
        kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
            while (true) {
                runCatching {
                    OmegaMetrics.refreshRouteBEvidence(fetch = {
                        com.ivanna.omega.magisk.OmegaEngineBridge
                            .requestControlPlaneEvidence()?.let { ev ->
                                com.ivanna.omega.audio.RouteBSessionEvidence(
                                    snapshotGeneration = ev.snapshotGeneration,
                                    processedFrames = ev.processedFrames,
                                    effectState = ev.effectState,
                                    status = ev.status,
                                    sessionPackage = ev.discoveredSessionPackage,
                                    // 2.5.531: la sesión viva descubierta por
                                    // el daemon (sello del diagnóstico).
                                    discoveredSessionId = ev.discoveredSessionId
                                )
                            }
                    })
                }
                // 2.5.531 — fallback de niveles por espejo (GET_TELEMETRY)
                // + reconciliación del estado efectivo (GET_EFFECTIVE_STATE
                // o GET_STATUS extendido). Mismo bucle de ~2 s y mismo
                // throttle interno que refreshRouteBEvidence; si el daemon
                // no responde o no trae los campos, nada se toca (el espejo
                // conserva el último bueno y el efectivo conserva el perfil).
                runCatching {
                    OmegaMetrics.refreshRouteBMirrorLevels(fetch = {
                        com.ivanna.omega.magisk.OmegaEngineBridge
                            .requestCommand(org.json.JSONObject().apply { put("action", "GET_TELEMETRY") })
                            ?.let { com.ivanna.omega.audio.RouteMetricsResolver.parseMirrorLevelsJson(it) }
                            ?: runCatching {
                                com.ivanna.omega.magisk.MagiskBridge
                                    .sendCommand("GET_TELEMETRY")
                                    .let { com.ivanna.omega.audio.RouteMetricsResolver.parseMirrorLevelsText(it) }
                            }.getOrNull()
                    })
                }
                runCatching {
                    OmegaMetrics.refreshEffectiveState(fetch = {
                        com.ivanna.omega.magisk.OmegaEngineBridge
                            .requestCommand(org.json.JSONObject().apply { put("action", "GET_EFFECTIVE_STATE") })
                            ?: com.ivanna.omega.magisk.OmegaEngineBridge
                                .requestCommand(org.json.JSONObject().apply { put("action", "GET_STATUS") })
                    })
                }
                kotlinx.coroutines.delay(2000)
            }
        }
    }

    val adaptiveTelemetryRaw by adaptiveBack.telemetry.collectAsState()
    val adaptiveTelemetry = adaptiveTelemetryRaw.toSnapshot()

    val antiDolbyController = remember(context) {
        AntiDolbyController(context).also { ctrl ->
            ctrl.onDspUpdate = { exciter, width, eqGainDb ->
                dsp.value = dsp.value.copy(wet = exciter, stereoWidth = width)
                dsp.value.pushToNative()
                if (IvannaNativeLib.isLoaded)
                    IvannaNativeLib.guardedNative(Unit) { IvannaNativeLib.nativeSetEQParams(eqGainDb, eqGainDb, eqGainDb, dsp.value.master) }
            }
        }
    }

    LaunchedEffect(antiDolbyController) {
        kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.Default) {
            antiDolbyController.initialize()
            if (paramStore.isAntiDolbyEnabled()) {
                antiDolbyController.enableAntiDolby()
            }
        }
    }

    IvannaControlPanel(
        initialAuxFieldEnabled = paramStore.isAuxFieldEnabled(),
        roomGains = roomGains,
        roomEnabled = roomEnabled,
        roomBusy = roomBusy,
        roomProgress = roomProgress,
        roomStatus = roomStatus,
        onRoomMeasure = { roomLauncher.launch() },
        // REORG 524 (DUP-15): apagar la corrección medida pone también
        // las 10 bandas manuales a 0 (regla del dueño: en 0.0 dB en las
        // 10 bandas manda la medición guardada; si no, mandarían las
        // bandas y la medición quedaría tapada en silencio).
        onRoomToggle = { en ->
            roomLauncher.toggle(en)
            if (!en) pushFused(fusedControls.copy(listenerRoom = fusedControls.listenerRoom.copy(roomCorrDb = List(10) { 0.0f })))
        },
        onRoomClear = { roomLauncher.clear() },
        sweepBusy = sweepBusy,
        sweepProgress = sweepProgress,
        sweepStatus = sweepStatus,
        onGeneziSweep = startSweep,
        validationBusy = validationBusy,
        validationProgress = validationProgress,
        validationStatus = validationStatus,
        onValidationRun = startValidation,
        // ── Formato IVANNA OMEGA: archivo por canción ──────────────────
        omegaFileLabel = omegaLabel ?: "",
        omegaStatus = omegaStatus,
        onLoadOmegaFile = { omegaLauncher.launch("application/json") },
        initialAuxXoverHz = paramStore.getAuxXoverHz(),
        initialAuxCoherence = paramStore.getAuxCoherence(),
        // ── v2.5.473 §1.3 C1–C8: estado fusionado hoisteado ────────────────
        // REORG 524 (DUP-02/05): initialMasterDb / initialSpatialModeSpeakers
        // / onMasterChange / onSpatialModeChange retirados (dueños únicos:
        // volumen en ESCUCHA, salida en OPERADORES). La salida se lee aquí
        // como etiqueta del modo espacial vivo.
        spatialModeLabel = fusedControls.spatial.mode.label,
        initialFusedOrbe = fusedControls.spatial.amount,
        initialFusedHolos = fusedControls.field.amount,
        initialFusedPhi = fusedControls.field.phiAmount,
        initialFusedVolterra = fusedControls.transducer.correction > 0f,
        initialCaptureActive = captureActive,
        // F4b — selector de ruta junto al panel de métricas.
        routeSelection = routeSelection,
        routeLifecycle = routeLifecycle,
        routeDetail = routeDetail,
        onSelectRoute = onSelectRoute,
        fusedProfileName = currentProfileName,
        metrics              = metrics,
        adaptiveTelemetry    = adaptiveTelemetry,
        onToggleCapture = onToggleCapture,
        onOpenFusion = onOpenAdaptiveTab,
        // ── Organismo (v2.5.506): interruptor maestro + indicador ──────────
        organismState = organismState,
        onOrganismToggle = { en ->
            com.ivanna.omega.organism.OrganismController.setEnabled(context, en)
        },
        onOrganismSaveToken = { token ->
            com.ivanna.omega.organism.OrganismController.saveToken(token)
        },
        onOrganismClearQueue = {
            com.ivanna.omega.organism.OrganismController.clearQueue()
        },
        // C21/510: diagnóstico de un toque del token (sin enviar el token).
        onOrganismDiagnoseToken = {
            com.ivanna.omega.organism.OrganismController.runTokenDiagnosis()
        },
        // C22/510: borrado explícito del perfil estable (maestro en OFF).
        onOrganismDeleteStableProfile = {
            com.ivanna.omega.organism.OrganismController.deleteStableProfile()
        },
        onAuxFieldChange = { en, xo, co ->
            paramStore.setAuxField(en, xo, co)
            if (IvannaNativeLib.isLoaded)
                runCatching { IvannaNativeLib.nativeSetAuxField(en, xo.coerceIn(60f, 200f), co.coerceIn(0f, 1f)) }
        },
        // ── Navegación ──────────────────────────────────────────────────
        onOpenHiRes    = { outerNav.navigate("hires") },
        onOpenProfiles = { outerNav.navigate("profiles") },
        onOpenMagisk   = { outerNav.navigate("magisk") },
        modifier       = modifier
    )
}
