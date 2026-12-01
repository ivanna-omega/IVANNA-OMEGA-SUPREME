package com.ivanna.omega.ui.home

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.SkipPrevious
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavHostController
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.audio.FusedControlsBridge
import com.ivanna.omega.audio.FusedSpatialMode
import com.ivanna.omega.audio.IvannaBridgePlayer
import com.ivanna.omega.audio.RouteSelection
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.ui.AuroraSlider
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.ToggleSwitch
import com.ivanna.omega.ui.theme.AmberSignal
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.ObsidianRaised
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.PhosphorGreen
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin

/**
 * HomeSonidoScreen — HOME = SONIDO, NO AJUSTES (informe §8).
 *
 * Nivel 1, siempre visible (16 toques, corte validado por score_413.py):
 * mini-transporte persistente, volumen maestro, bypass maestro (1 toque),
 * selector de presets, selector de salida, 4 macro-diales sobre parámetros
 * DSP REALES (Ancho/Calidez/Graves/Claridad), escenario espacial, tira
 * Signal Path (7 etapas), búsqueda, captura, selector de ruta.
 *
 * Lo que NO hay aquí a propósito:
 * - Profundidad (Depth): sin parámetro DSP; se muestra como texto, no como
 *   dial falso (ver MACRO_DIALS en HomeNav.kt).
 * - Los 413 controles: viven en Nivel 2 (FUSIÓN por operador, grupos
 *   nombrados) y en búsqueda; no en esta pantalla.
 * - Calibración: solo en el wizard (SETUP_CALIBRACION), nunca mezclada con
 *   el uso diario. Home solo muestra el aviso si el setup no está hecho.
 *
 * Reorganización, no función nueva: cada control existe y está cableado
 * (MASTER, TODO NEUTRO, perfiles, salida, captura, ruta, BridgePlayer,
 * FusedControls). Lo nuevo es la composición: el escenario 2D (vista
 * cenital, solo lectura en v1 — arrastrar la fuente es NUEVA FUNCIÓN) y la
 * tira Signal Path (chips que abren FUSIÓN).
 *
 * SAFMUS: todos los sliders son AuroraSlider; ningún Slider M3 directo.
 * El estado fusionado se carga del mismo ParameterStore que FUSIÓN y
 * CONTROL (patrón pushFused con debounce 120 ms, igual que ControlTabScreen).
 */
@Composable
fun HomeSonidoScreen(
    outerNav: NavHostController,
    dsp: MutableState<DSPState>,
    player: IvannaBridgePlayer,
    captureActive: Boolean,
    onToggleCapture: () -> Unit,
    routeSelection: RouteSelection,
    routeDetail: String,
    onSelectRoute: (RouteSelection) -> Unit,
    onOpenMusic: () -> Unit,
) {
    val context = LocalContext.current
    val paramStore = remember { ParameterStore(context) }
    var controls by remember { mutableStateOf(paramStore.loadFusedControls()) }
    val fusedScope = rememberCoroutineScope()
    var fusedPushJob by remember { mutableStateOf<kotlinx.coroutines.Job?>(null) }
    fun pushFused(next: FusedControls) {
        controls = next.clamp()
        fusedPushJob?.cancel()
        fusedPushJob = fusedScope.launch {
            delay(120)
            FusedControlsBridge.safeSetFusedControls(controls)
            paramStore.saveFusedControls(controls)
        }
    }
    val profileId = remember { paramStore.getCurrentAudioProfileId() ?: "—" }
    val setupDone = remember { SetupCalibracionPrefs.isDone(context) }

    Column(
        modifier = Modifier.fillMaxSize().background(ObsidianVoid)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        // ── Cabecera: héroe = el sonido, no un ajuste ──
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("SONIDO", color = TextPrimary, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
                Text(
                    if (controls.isNeutral()) "Cadena neutra · bit-transparente" else "Cadena activa · Matched-LUFS (0.0 dB)",
                    color = TextSecondary, style = MaterialTheme.typography.bodySmall
                )
            }
            IconButton(onClick = { outerNav.navigate(IvannaRoute.HOME_BUSCAR) }) {
                Icon(Icons.Filled.Search, contentDescription = "Buscar en los 413 controles", tint = AuroraCyan)
            }
        }

        if (!setupDone) {
            OutlinedButton(
                onClick = { outerNav.navigate(IvannaRoute.SETUP_CALIBRACION) },
                modifier = Modifier.fillMaxWidth()
            ) { Text("CONFIGURAR MI SONIDO · 2 PASOS") }
        }

        // ── Escenario espacial (vista cenital, solo lectura en v1) ──
        Text("ESCENARIO ESPACIAL", color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        SpatialStage(
            azimuthDeg = controls.spatial.azimuthDeg,
            distanceM = controls.spatial.distanceM,
            onOpenFusion = { outerNav.navigate(IvannaRoute.FUSED_OPERATORS) }
        )

        // ── Mini-transporte persistente (BridgePlayer, ya existía huérfano) ──
        MiniTransport(player = player, onOpenMusic = onOpenMusic)

        // ── Tira Signal Path: la cadena es la pantalla principal ──
        Text("CADENA DSP · TOCA UNA ETAPA PARA EDITARLA", color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        SignalPathStrip(
            controls = controls,
            onOpenFusion = { outerNav.navigate(IvannaRoute.FUSED_OPERATORS) }
        )

        // ── Macro-diales (1 dial = 1 parámetro DSP real) ──
        Text("MACROS · UN DIAL, UN PARÁMETRO REAL", color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        for (dial in MACRO_DIALS) {
            if (!dial.disponible) {
                Text(
                    "Profundidad — sin parámetro DSP. ${dial.motivoNoDisponible}",
                    color = TextSecondary, style = MaterialTheme.typography.bodySmall
                )
                continue
            }
            val value = when (dial.id) {
                "ancho" -> controls.spatial.width
                "calidez" -> controls.field.warmth
                "graves" -> controls.tonal.lowDb
                "claridad" -> controls.tonal.presenceDb
                else -> 0f
            }
            val label = when (dial.id) {
                "ancho" -> "Ancho — anchura espacial"
                "calidez" -> "Calidez"
                "graves" -> "Graves"
                "claridad" -> "Claridad"
                else -> dial.titulo
            }
            AuroraSlider(
                label = label,
                value = value,
                range = dial.rango,
                unit = if (dial.id == "ancho" || dial.id == "calidez") "" else " dB",
                displayValue = { v -> "%.2f".format(v) },
                onValueChange = { v ->
                    pushFused(
                        when (dial.id) {
                            "ancho" -> controls.copy(spatial = controls.spatial.copy(width = v))
                            "calidez" -> controls.copy(field = controls.field.copy(warmth = v))
                            "graves" -> controls.copy(tonal = controls.tonal.copy(lowDb = v))
                            "claridad" -> controls.copy(tonal = controls.tonal.copy(presenceDb = v))
                            else -> controls
                        }
                    )
                }
            )
        }

        // ── Volumen maestro + bypass maestro (1 toque) ──
        Text("VOLUMEN Y BYPASS", color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        AuroraSlider(
            label = "VOLUMEN MAESTRO",
            value = dsp.value.master,
            range = -24f..12f,
            unit = " dB",
            displayValue = { v -> "%.1f dB".format(v) },
            onValueChange = { v ->
                dsp.value = dsp.value.copy(master = v)
                dsp.value.pushToNative()
            }
        )
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(
                onClick = {
                    val neutral = controls.setNeutral()
                    controls = neutral
                    FusedControlsBridge.safeSetFusedNeutral()
                    paramStore.saveFusedControls(neutral)
                },
                modifier = Modifier.weight(1f)
            ) { Text("BYPASS · TODO NEUTRO") }
            OutlinedButton(
                onClick = { outerNav.navigate(IvannaRoute.PROFILES) },
                modifier = Modifier.weight(1f)
            ) { Text("PRESET: $profileId", maxLines = 1) }
        }

        // ── Salida + captura + ruta ──
        Text("SALIDA Y RUTA", color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(
                onClick = { pushFused(controls.copy(spatial = controls.spatial.copy(mode = FusedSpatialMode.HEADPHONES))) },
                modifier = Modifier.weight(1f)
            ) { Text(if (controls.spatial.mode == FusedSpatialMode.HEADPHONES) "● AUDÍFONOS" else "AUDÍFONOS", maxLines = 1) }
            OutlinedButton(
                onClick = { pushFused(controls.copy(spatial = controls.spatial.copy(mode = FusedSpatialMode.SPEAKERS))) },
                modifier = Modifier.weight(1f)
            ) { Text(if (controls.spatial.mode == FusedSpatialMode.SPEAKERS) "● BOCINAS · GENEZI" else "BOCINAS · GENEZI", maxLines = 1) }
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            ToggleSwitch(checked = captureActive, onCheckedChange = { onToggleCapture() }, accent = AuroraCyan)
            Text("Captura del sistema (Ruta A)", color = TextPrimary, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for ((label, sel) in listOf(
                "AUTO" to RouteSelection.AUTO,
                "RUTA A" to RouteSelection.ROUTE_A,
                "RUTA B" to RouteSelection.ROUTE_B
            )) {
                if (routeSelection == sel) {
                    Button(onClick = { onSelectRoute(sel) }, modifier = Modifier.weight(1f)) { Text(label, maxLines = 1) }
                } else {
                    OutlinedButton(onClick = { onSelectRoute(sel) }, modifier = Modifier.weight(1f)) { Text(label, maxLines = 1) }
                }
            }
        }
        if (routeDetail.isNotEmpty()) {
            Text(routeDetail, color = TextSecondary, style = MaterialTheme.typography.bodySmall)
        }
        Spacer(Modifier.height(8.dp))
    }
}

/** Escenario espacial v1: vista cenital de la sala. El oyente abajo en el
 *  centro; la fuente se coloca por azimut (0° = enfrente) y distancia
 *  (0.15–2.0 m). Solo lectura: tocar abre FUSIÓN, donde viven los sliders
 *  reales. Arrastrar la fuente es NUEVA FUNCIÓN (gesto + mapping DSP). */
@Composable
private fun SpatialStage(azimuthDeg: Float, distanceM: Float, onOpenFusion: () -> Unit) {
    Column(
        modifier = Modifier.fillMaxWidth().background(ObsidianSoft).clickable { onOpenFusion() }
            .padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Canvas(modifier = Modifier.fillMaxWidth().height(170.dp)) {
            val w = size.width
            val h = size.height
            val cx = w / 2f
            val cy = h - 28f
            val maxR = (h - 56f).coerceAtLeast(20f)
            drawRect(color = AuroraCyan, topLeft = Offset(4f, 4f), size = androidx.compose.ui.geometry.Size(w - 8f, h - 8f), style = Stroke(width = 2f), alpha = 0.35f)
            val r = (distanceM / 2.0f).coerceIn(0.075f, 1f) * maxR
            val a = azimuthDeg * PI.toFloat() / 180f
            val sx = cx + sin(a) * r
            val sy = cy - cos(a) * r
            drawLine(AuroraCyan, Offset(cx, cy), Offset(sx, sy), strokeWidth = 2f, alpha = 0.5f)
            drawCircle(color = MagistralGold, radius = 16f, center = Offset(cx, cy))
            drawCircle(color = AuroraCyan, radius = 20f, center = Offset(sx, sy))
            drawCircle(color = ObsidianVoid, radius = 12f, center = Offset(sx, sy))
        }
        Text(
            "Tú abajo · Fuente a %.0f° · %.2f m · Toca para editar en FUSIÓN".format(azimuthDeg, distanceM),
            color = TextSecondary, style = MaterialTheme.typography.bodySmall
        )
    }
}

/** Mini-transporte persistente. Monta el BridgePlayer que ya existía
 *  (antes BridgePlayerCard, eliminada 518/D10): play/pausa, anterior, siguiente,
 *  posición. Sin pista cargada (IDLE/STOPPED) el play lleva a MÚSICA a
 *  elegirla; Home no inventa un picker. El estado del player es @Volatile
 *  (no StateFlow): se sondea cada 500 ms, igual que LocalMusicScreen. */
@Composable
private fun MiniTransport(player: IvannaBridgePlayer, onOpenMusic: () -> Unit) {
    var playerState by remember { mutableStateOf(player.state) }
    LaunchedEffect(Unit) {
        while (true) {
            playerState = player.state
            delay(500)
        }
    }
    val positionMs by player.currentPositionMs.collectAsState()
    val durationMs by player.durationMs.collectAsState()
    val isPlaying = playerState == IvannaBridgePlayer.State.PLAYING
    Column(
        modifier = Modifier.fillMaxWidth().background(ObsidianRaised).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            IconButton(onClick = { player.skipToPrevious() }) {
                Icon(Icons.Filled.SkipPrevious, contentDescription = "Anterior", tint = TextPrimary)
            }
            IconButton(onClick = {
                when {
                    isPlaying -> player.pause()
                    playerState == IvannaBridgePlayer.State.PAUSED -> player.resume()
                    else -> onOpenMusic()
                }
            }) {
                Icon(
                    if (isPlaying) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                    contentDescription = if (isPlaying) "Pausa" else "Reproducir",
                    tint = AuroraCyan, modifier = Modifier.size(32.dp)
                )
            }
            IconButton(onClick = { player.skipToNext() }) {
                Icon(Icons.Filled.SkipNext, contentDescription = "Siguiente", tint = TextPrimary)
            }
            Column(Modifier.weight(1f)) {
                Text(
                    when (playerState) {
                        IvannaBridgePlayer.State.PLAYING -> "SONANDO"
                        IvannaBridgePlayer.State.PAUSED -> "PAUSA"
                        IvannaBridgePlayer.State.ERROR -> "ERROR"
                        else -> "SIN PISTA · TOCA PLAY PARA ELEGIR MÚSICA"
                    },
                    color = if (isPlaying) PhosphorGreen else AmberSignal,
                    style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold
                )
                if (durationMs > 0L) {
                    Text(
                        "%s / %s".format(formatMmSs(positionMs), formatMmSs(durationMs)),
                        color = TextSecondary, style = MaterialTheme.typography.bodySmall
                    )
                }
            }
            IconButton(onClick = onOpenMusic) {
                Icon(Icons.Filled.MusicNote, contentDescription = "Abrir Música", tint = AuroraCyan)
            }
        }
    }
}

private fun formatMmSs(ms: Long): String {
    val s = (ms / 1000L).toInt()
    return "%d:%02d".format(s / 60, s % 60)
}

/** Tira Signal Path: las 7 etapas en orden de procesado. Verde = activa,
 *  ámbar = neutra. Tocar una etapa abre FUSIÓN (v1: sin ancla de sección;
 *  el scroll a la sección es trabajo posterior en FusedOperatorsScreen).
 *  La transición morph de elemento compartido (L2b) es NUEVA FUNCIÓN. */
@Composable
private fun SignalPathStrip(controls: FusedControls, onOpenFusion: () -> Unit) {
    val active = mapOf(
        "orbe" to !controls.spatial.isNeutral(),
        "holos" to !controls.field.isNeutral(),
        "sala" to !controls.listenerRoom.isNeutral(),
        "volterra" to !controls.transducer.isNeutral(),
        "armonia" to !controls.tonal.isNeutral(),
        "pulso" to !controls.dynamics.isNeutral(),
        "neuro" to !controls.brain.isNeutral(),
    )
    Row(
        modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        for (stage in SIGNAL_PATH_STAGES) {
            val isActive = active[stage.clave] == true
            OutlinedButton(onClick = onOpenFusion) {
                Text(
                    (if (isActive) "● " else "○ ") + stage.titulo,
                    color = if (isActive) PhosphorGreen else AmberSignal,
                    style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold,
                    maxLines = 1
                )
            }
            if (stage.clave != "neuro") {
                Text("›", color = TextSecondary, style = MaterialTheme.typography.titleMedium, modifier = Modifier.align(Alignment.CenterVertically))
            }
        }
    }
}
