package com.ivanna.omega.sensing

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.result.ManagedActivityResultLauncher
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.LifecycleOwner
import androidx.compose.ui.platform.LocalLifecycleOwner
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.fotoholo.FotoHoloCaller
import com.ivanna.omega.fotoholo.FotoHoloSensingService
import com.ivanna.omega.hardware.PermissionGate
import com.ivanna.omega.hardware.PermissionState
import com.ivanna.omega.ui.rememberRoomMeasureLauncher
import com.ivanna.omega.ui.RoomMeasureLauncher
import kotlinx.coroutines.delay

/**
 * Estado compartido de la franja FotoHolo Wi-Fi (518, Opción A).
 *
 * Antes, todo este estado vivía en `remember` dentro de
 * WifiSensingAutoStart y la franja era un pie fijo hermano del contenido
 * (siempre visible, fuera de todo scroll). Ahora el holder lo sostiene el
 * wrapper (que sigue vivo en la raíz y mantiene la sesión, el espejo del
 * demonio y los permisos) y FotoHoloWifiStrip() lo lee desde Salud del
 * Sistema, dentro de su scroll: hace scroll y desaparece con el resto.
 *
 * La sesión (WifiScanSession) se crea aquí, no en el wrapper: es un objeto
 * plano con su callback a applyUpdate. Los launchers (permiso de ubicación,
 * medición de sala) sí necesitan composición: los crea el wrapper y los
 * asigna a estos campos antes de exponer el estado.
 */
class WifiStripState(private val context: Context) {
    val prefs = context.getSharedPreferences("acoustic_consent_v1", Context.MODE_PRIVATE)
    val paramStore = ParameterStore(context)
    var status by mutableStateOf("Medición Wi-Fi inactiva.")
    var active by mutableStateOf(false)
    var optedIn by mutableStateOf(prefs.getBoolean("wifi_sensing_opt_in", false))
    var observations by mutableStateOf(0)
    var networkRows by mutableStateOf<List<WifiObservation>>(emptyList())
    var signalSummary by mutableStateOf("Sin datos de señal")
    var userStopped by mutableStateOf(false)
    var askedPermission by mutableStateOf(false)
    // Ventana plegada por defecto; se despliega sola al llegar las primeras
    // redes reales tras conceder el permiso (ver callback de la sesión).
    var expanded by mutableStateOf(false)
    // Adaptador universal: la fuente que este equipo/router entrega y la
    // decisión de la política sobre cada escena. La decisión es lo que le da
    // EFECTO EN EL SONIDO al Wi-Fi: cuando pide re-medición, la sala se vuelve
    // a medir (RoomProbe real) y la corrección aplicada cambia el sonido.
    // Nada de DSP directo por radio: el Wi-Fi solo dispara la medición.
    var wifiSource by mutableStateOf(WifiSensingUniversalAdapter.Source.NONE)
    var sourceReady by mutableStateOf(false)
    var adaptationDecision by mutableStateOf<WifiAcousticAdaptationPolicy.Decision?>(null)
    var autoCountdown by mutableStateOf<Int?>(null)
    var autoDismissedUntilMs by mutableStateOf(0L)
    val autoMeasureCountdownS = 15
    val autoMeasureDismissMs = 30 * 60 * 1000L
    // Sesión propia en primer plano (el demonio, si corre, la sustituye
    // en modo espejo; ver WifiSensingAutoStart).
    val session = WifiScanSession(context) { update -> applyUpdate(update) }
    // Launchers con composición: los asigna el wrapper (remember*).
    lateinit var roomLauncher: RoomMeasureLauncher
    var locationPermissionLauncher: ManagedActivityResultLauncher<String, Boolean>? = null
    var lifecycleOwner: LifecycleOwner? = null

    // Aplica una actualización de sondeo (de la sesión propia o del demonio)
    // a los campos visibles de la franja. Una sola vía: la franja nunca
    // muestra dos sesiones a la vez.
    fun applyUpdate(update: WifiSurveyUpdate) {
        status = update.message
        active = update.sessionRunning
        observations = update.observations.size
        if (update.observations.isNotEmpty()) {
            // Al llegar las primeras redes reales, la ventana se
            // despliega sola para mostrarlas; si el usuario la pliega,
            // no se le vuelve a abrir encima mientras haya datos.
            val wasEmpty = networkRows.isEmpty()
            networkRows = update.observations.sortedByDescending { it.rssiDbm }.take(12)
            if (wasEmpty) expanded = true
        }
        val scene = update.sceneFeatures
        signalSummary = when (scene.level) {
            UniversalWifiSensingAdapter.DataLevel.NO_WIFI -> "Sin señal Wi-Fi nueva"
            UniversalWifiSensingAdapter.DataLevel.WIFI_METADATA_ONLY -> "RSSI · cambio=${scene.movementIndicator?.let { "%.2f".format(it) } ?: "sin referencia"} · confianza=${"%.0f".format(scene.confidence * 100)}% (tope RSSI 55%, sin CSI)"
            UniversalWifiSensingAdapter.DataLevel.CSI_VERIFIED -> "CSI verificado · proveedor CSI activo"
        }
        // Adaptador universal: qué fuente entrega este equipo/router y qué
        // decide la política sobre esta escena. La fuente se evalúa una
        // vez por sesión (la capacidad del hardware no cambia en vivo).
        if (!sourceReady) {
            wifiSource = WifiSensingUniversalAdapter.selectSource(context)
            sourceReady = true
        }
        val calibrationAvailable = paramStore.isRoomCorrectionEnabled()
        val calibrationAgeMs = paramStore.getRoomCorrectionMeasuredAt()?.let { measuredAt ->
            (System.currentTimeMillis() - measuredAt).takeIf { it >= 0L }
        }
        adaptationDecision = WifiSensingUniversalAdapter.evaluate(
            update.sceneFeatures, calibrationAvailable, calibrationAgeMs
        )
    }

    // El llamador decide si el demonio toma el sensado; si no, la sesión
    // propia en primer plano. Devuelve true si algo sostiene el sensado
    // (demonio o sesión propia); false solo si nada pudo arrancar. La
    // decisión se captura ANTES de pedir el arranque: startForegroundService
    // es asíncrono y justo después isRunning aún es false, así que mirar
    // isRunning después del pedido crearía una segunda sesión.
    fun startSensingViaCallerOrOwn(): Boolean {
        val demonioTakesOver = FotoHoloCaller.wouldStartDemonio(context)
        FotoHoloCaller.onAppStarted(context)
        if (FotoHoloSensingService.isRunning || demonioTakesOver) return true
        val ok = session.start(consentGranted = true)
        active = ok
        return ok
    }
}

/** Estado del strip para el árbol bajo WifiSensingAutoStart; null fuera de él. */
val LocalWifiStripState = compositionLocalOf<WifiStripState?> { null }


/**
 * Starts a consented Wi-Fi survey automatically when the app enters foreground.
 * It never starts when opt-in is false, and pauses on backgrounding. The visible
 * status strip doubles as an immediate stop/revoke control.
 */
@Composable
fun WifiSensingAutoStart(content: @Composable () -> Unit) {
    val context = LocalContext.current
    val lifecycleOwner = LocalLifecycleOwner.current
    // 518, Opción A: el estado visible vive en el holder compartido
    // (WifiStripState); la franja (FotoHoloWifiStrip) lo lee desde Salud
    // del Sistema, dentro de su scroll. El wrapper solo sostiene la lógica
    // de sensado (sesión, espejo del demonio, permisos, auto-medición) y
    // renderiza content() — sin pie fijo.
    val stripState = remember(context) { WifiStripState(context) }
    stripState.lifecycleOwner = lifecycleOwner
    // Bug #6 residual (513, H7): la auto-medicion corria sin
    // onPausePlayback y el banner promete "(pausa la música)": con música
    // sonando la puerta de 12 dB falla como NoisyBackground. Se pausa vía
    // la instancia activa del BridgePlayer (nulo = sin reproductor propio:
    // no-op; la medición informa el motivo en vez de fallar muda).
    stripState.roomLauncher = rememberRoomMeasureLauncher(onPausePlayback = {
        runCatching { com.ivanna.omega.audio.IvannaBridgePlayer.activeInstance?.pause() }
    })
    // Modo espejo (518, Vía 2): si el demonio FotoHolo ya sostiene la
    // sesión en segundo plano, la franja observa su flujo en vez de abrir
    // una segunda sesión (dos sesiones duplicarían escaneos y pisarían el
    // historial compartido de referencias RSSI).
    val serviceUpdate by FotoHoloSensingService.state.collectAsState()
    LaunchedEffect(serviceUpdate) {
        val update = serviceUpdate ?: return@LaunchedEffect
        stripState.applyUpdate(update)
    }

    stripState.locationPermissionLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (granted && stripState.optedIn && lifecycleOwner.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
            if (!stripState.startSensingViaCallerOrOwn()) stripState.status = "Permiso concedido, pero el escaneo no pudo iniciarse. Comprueba Ubicación y Wi-Fi."
        } else {
            stripState.active = false
            stripState.status = if (granted) "Permiso concedido; activa la medición Wi-Fi desde la aplicación."
                else "Permiso de ubicación denegado; el escaneo Android no se iniciará ni se eludirá con root."
        }
    }

    DisposableEffect(lifecycleOwner, stripState.session, stripState.prefs) {
        fun syncAndStart() {
            stripState.optedIn = stripState.prefs.getBoolean("wifi_sensing_opt_in", false)
            // Modo espejo (518): el demonio sostiene la sesión; no abrir otra.
            if (FotoHoloSensingService.isRunning) return
            if (stripState.optedIn && !stripState.userStopped) {
                val hasLocation = ContextCompat.checkSelfPermission(
                    context, Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED
                if (!hasLocation && !stripState.askedPermission) {
                    // Con el consentimiento ya dado, se pide el permiso de ubicación una vez (Android
                    // lo exige para listar redes Wi-Fi) en lugar de esperar a que se toque un botón oculto.
                    stripState.askedPermission = true
                    stripState.active = false
                    stripState.status = "Solicitando el permiso de ubicación que Android exige para escanear Wi-Fi."
                    stripState.locationPermissionLauncher?.launch(Manifest.permission.ACCESS_FINE_LOCATION)
                } else {
                    stripState.startSensingViaCallerOrOwn()
                }
            } else {
                stripState.session.stop()
                stripState.active = false
                stripState.status = if (stripState.userStopped) "Medición detenida por el usuario."
                    else "Medición Wi-Fi inactiva: consentimiento no habilitado."
            }
        }
        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_RESUME -> syncAndStart()
                Lifecycle.Event.ON_PAUSE -> {
                    // Modo espejo (518): si el demonio sostiene la sesión,
                    // salir de primer plano NO la para (ese es su trabajo).
                    // Sin el guard, stripState.session.stop() limpiaría además el
                    // historial compartido de referencias RSSI del demonio.
                    if (!FotoHoloSensingService.isRunning) {
                        stripState.session.stop()
                        stripState.active = false
                        stripState.status = "Medición pausada al salir de primer plano."
                    }
                }
                else -> Unit
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        if (lifecycleOwner.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
            syncAndStart()
        }
        val listener = android.content.SharedPreferences.OnSharedPreferenceChangeListener { _, key ->
            if (key == "wifi_sensing_opt_in") {
                val consentEnabled = stripState.prefs.getBoolean("wifi_sensing_opt_in", false)
                stripState.optedIn = consentEnabled
                if (consentEnabled) {
                    // Un consentimiento nuevo explícito debe poder reactivar la sesión
                    // en el mismo ciclo de vida; stripState.userStopped solo bloquea hasta esta acción.
                    stripState.userStopped = false
                    if (lifecycleOwner.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
                        if (!stripState.startSensingViaCallerOrOwn()) stripState.status = "Consentimiento guardado; el sondeo no pudo iniciarse."
                    }
                } else {
                    stripState.session.stop()
                    stripState.active = false
                    stripState.status = "Consentimiento Wi-Fi revocado; medición detenida."
                }
            }
        }
        stripState.prefs.registerOnSharedPreferenceChangeListener(listener)
        onDispose {
            stripState.prefs.unregisterOnSharedPreferenceChangeListener(listener)
            lifecycleOwner.lifecycle.removeObserver(observer)
            if (!FotoHoloSensingService.isRunning) stripState.session.stop()
        }
    }

    // Cuenta atrás para la medición automática: cuando el adaptador pide
    // re-medición y el micrófono ya está concedido, la sala se mide sola en
    // 15 s para que el sonido cambie (efecto real, medido por RoomProbe).
    // El usuario puede cancelarla o medir ya. Sin micrófono concedido no hay
    // auto-medición: se muestra el botón y el permiso se pide al pulsarlo.
    LaunchedEffect(stripState.adaptationDecision, stripState.autoCountdown, stripState.roomLauncher.busy) {
        val decision = stripState.adaptationDecision
        if (decision?.action != WifiAcousticAdaptationPolicy.Action.REQUEST_ACOUSTIC_REMEASUREMENT) {
            stripState.autoCountdown = null
            return@LaunchedEffect
        }
        if (stripState.roomLauncher.busy) return@LaunchedEffect
        val countdown = stripState.autoCountdown
        if (countdown == null) {
            val micGranted = PermissionGate.stateFor(context, Manifest.permission.RECORD_AUDIO) ==
                PermissionState.GRANTED
            if (!micGranted) return@LaunchedEffect
            if (System.currentTimeMillis() < stripState.autoDismissedUntilMs) return@LaunchedEffect
            stripState.autoCountdown = stripState.autoMeasureCountdownS
            return@LaunchedEffect
        }
        if (countdown <= 0) {
            stripState.autoCountdown = null
            stripState.roomLauncher.launch()
            return@LaunchedEffect
        }
        delay(1000)
        stripState.autoCountdown = countdown - 1
    }

    // 518, Opción A: la franja ya NO vive aquí como pie fijo — es
    // FotoHoloWifiStrip(), último ítem del scroll de Salud del Sistema
    // (hace scroll y desaparece). El wrapper solo expone el estado.
    CompositionLocalProvider(LocalWifiStripState provides stripState) {
        content()
    }
}

/**
 * Franja FotoHolo Wi-Fi (518, Opción A): el mismo contenido que antes era
 * pie fijo global, ahora como último ítem dentro del scroll de Salud del
 * Sistema — hace scroll con el resto y desaparece al bajar. Un solo hogar
 * (regla 517: sin duplicados); el sensado sigue viviendo en el wrapper
 * (WifiSensingAutoStart) y en el demonio FotoHoloSensingService.
 */
@Composable
fun FotoHoloWifiStrip() {
    val stripState = LocalWifiStripState.current ?: return
    val st = stripState
    val context = LocalContext.current
    val lifecycleOwner = st.lifecycleOwner ?: return
    val serviceUpdate by FotoHoloSensingService.state.collectAsState()
    val mirrorActive = serviceUpdate?.sessionRunning == true

    Surface(
        modifier = Modifier.fillMaxWidth(),
        color = Color(0xFF0B1220),
        contentColor = Color(0xFFDDE6F0),
        tonalElevation = 0.dp
    ) {
        Column(Modifier.padding(horizontal = 12.dp, vertical = 8.dp)) {
            Text(
                when {
                    mirrorActive -> "FotoHolo Wi-Fi · demonio en segundo plano · ${st.observations} observaciones"
                    st.active -> "FotoHolo Wi-Fi · sesión en primer plano · ${st.observations} observaciones"
                    else -> "FotoHolo Wi-Fi · inactiva"
                },
                style = MaterialTheme.typography.labelMedium
            )
            Text(st.status, style = MaterialTheme.typography.bodySmall)
            Text(st.signalSummary, style = MaterialTheme.typography.bodySmall)
            // Fuente real de este equipo/router (adaptador universal) y efecto
            // en el sonido: si el entorno cambió, la sala se vuelve a medir
            // y la corrección nueva cambia el sonido. Sin medición no hay
            // efecto; por eso aquí se pide y se ejecuta, no solo se informa.
            Text(
                "Fuente Wi-Fi: ${WifiSensingUniversalAdapter.describeSource(st.wifiSource)}",
                style = MaterialTheme.typography.bodySmall
            )
            if (st.adaptationDecision?.action == WifiAcousticAdaptationPolicy.Action.REQUEST_ACOUSTIC_REMEASUREMENT) {
                Text(st.adaptationDecision?.reason.orEmpty(), style = MaterialTheme.typography.bodySmall)
                if (st.autoCountdown != null) {
                    Text(
                        "La sala cambió: midiendo en ${st.autoCountdown} s (pausa la música).",
                        style = MaterialTheme.typography.bodySmall
                    )
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OutlinedButton(
                        onClick = { st.autoCountdown = null; st.roomLauncher.launch() },
                        enabled = !st.roomLauncher.busy
                    ) { Text("Medir ahora") }
                    if (st.autoCountdown != null) {
                        androidx.compose.material3.TextButton(
                            onClick = {
                                st.autoCountdown = null
                                st.autoDismissedUntilMs = System.currentTimeMillis() + st.autoMeasureDismissMs
                            }
                        ) { Text("Cancelar") }
                    }
                }
            }
            if (st.roomLauncher.busy) {
                Text(
                    "Midiendo sala… ${(st.roomLauncher.progress * 100).toInt()}%",
                    style = MaterialTheme.typography.bodySmall
                )
            }
            if (st.roomLauncher.status.isNotBlank()) {
                Text(st.roomLauncher.status, style = MaterialTheme.typography.labelSmall)
            }
            // Visualización real del sondeo: cada barra representa una red observada y su RSSI.
            // No presenta RSSI como CSI ni dibuja una reconstrucción espacial ficticia.
            if (st.expanded) Canvas(
                modifier = Modifier.fillMaxWidth().height(76.dp)
            ) {
                val left = 8f
                val top = 8f
                val bottom = size.height - 8f
                val chartWidth = (size.width - 16f).coerceAtLeast(1f)
                for (step in 0..4) {
                    val y = top + (bottom - top) * step / 4f
                    drawLine(
                        color = Color(0x337F8C9A),
                        start = androidx.compose.ui.geometry.Offset(left, y),
                        end = androidx.compose.ui.geometry.Offset(size.width - 8f, y),
                        strokeWidth = 1f
                    )
                }
                val rows = st.networkRows
                if (rows.isNotEmpty()) {
                    val slot = chartWidth / rows.size
                    rows.forEachIndexed { index, network ->
                        val normalized = ((network.rssiDbm + 100f) / 70f).coerceIn(0f, 1f)
                        val barHeight = (bottom - top) * normalized
                        val x = left + index * slot + slot * 0.16f
                        val width = (slot * 0.68f).coerceAtLeast(2f)
                        val barColor = when {
                            network.rssiDbm >= -55 -> Color(0xFF37C987)
                            network.rssiDbm >= -70 -> Color(0xFFFFC857)
                            else -> Color(0xFFFF7A7A)
                        }
                        drawRect(
                            color = barColor,
                            topLeft = androidx.compose.ui.geometry.Offset(x, bottom - barHeight),
                            size = androidx.compose.ui.geometry.Size(width, barHeight)
                        )
                    }
                } else {
                    drawCircle(
                        color = Color(0x667F8C9A),
                        radius = 4f,
                        center = androidx.compose.ui.geometry.Offset(size.width / 2f, size.height / 2f),
                        style = Stroke(width = 2f)
                    )
                }
            }
            if (st.expanded) if (st.networkRows.isNotEmpty()) {
                // Scroll real de la ventana: todas las redes observadas
                // (hasta 12), no solo 5 en 2 líneas. Altura acotada para
                // que la franja no se coma la pantalla; el scroll es
                // propio de la franja, no anidado en el contenido.
                Column(
                    Modifier
                        .fillMaxWidth()
                        .heightIn(max = 120.dp)
                        .verticalScroll(rememberScrollState())
                ) {
                    st.networkRows.forEach { network ->
                        Text(
                            "${network.ssid.ifBlank { "<red oculta>" }} · ${network.rssiDbm} dBm",
                            style = MaterialTheme.typography.labelSmall,
                            maxLines = 1
                        )
                    }
                }
            } else {
                Text("El gráfico aparecerá cuando el sondeo entregue redes reales.", style = MaterialTheme.typography.labelSmall)
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.End
            ) {
                androidx.compose.material3.TextButton(onClick = { st.expanded = !st.expanded }) {
                    Text(if (st.expanded) "Ocultar gráfico" else "Ver gráfico")
                }
                if (st.active) {
                    OutlinedButton(onClick = {
                        st.userStopped = true
                        st.prefs.edit().putBoolean("wifi_sensing_opt_in", false).apply()
                        // Modo espejo (518): parar también el demonio
                        // (primero él, para que su onDestroy cierre su
                        // sesión antes de limpiar el historial propio).
                        if (FotoHoloSensingService.isRunning) FotoHoloSensingService.stop(context)
                        st.session.stop()
                        st.active = false
                        st.status = "Consentimiento Wi-Fi revocado; medición detenida."
                    }) {
                        Text("Detener y revocar")
                    }
                } else if (ContextCompat.checkSelfPermission(context, Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED) {
                    OutlinedButton(onClick = {
                        st.userStopped = false
                        st.prefs.edit().putBoolean("wifi_sensing_opt_in", true).apply()
                        st.optedIn = true
                        st.locationPermissionLauncher?.launch(Manifest.permission.ACCESS_FINE_LOCATION)
                    }) {
                        Text(if (st.optedIn) "Conceder permiso Wi-Fi" else "Activar escaneo Wi-Fi")
                    }
                } else if (!st.optedIn) {
                    OutlinedButton(onClick = {
                        st.userStopped = false
                        st.prefs.edit().putBoolean("wifi_sensing_opt_in", true).apply()
                        st.optedIn = true
                        if (lifecycleOwner.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
                            if (!st.startSensingViaCallerOrOwn()) st.status = "No se pudo iniciar. Comprueba Wi-Fi, Ubicación y permiso preciso."
                        }
                    }) {
                        Text("Activar escaneo Wi-Fi")
                    }
                } else {
                    OutlinedButton(onClick = {
                        st.userStopped = false
                        if (!st.startSensingViaCallerOrOwn()) st.status = "No se pudo iniciar. Comprueba Wi-Fi, Ubicación y permiso preciso."
                    }) {
                        Text("Reintentar escaneo")
                    }
                }
            }
        }
    }
}