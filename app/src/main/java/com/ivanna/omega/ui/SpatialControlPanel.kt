package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.platform.LocalContext
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.core.IvannaAssetProvider
import com.ivanna.omega.magisk.MagiskBridge
import com.ivanna.omega.magisk.OmegaEngineBridge
import com.ivanna.omega.spatial.IvannaSpatialEngine
import com.ivanna.omega.spatial.IvannaSpatialManager
import com.ivanna.omega.spatial.SpatialControlStore
import com.ivanna.omega.ui.theme.*
import org.json.JSONObject

/**
 * Fichas magistrales — Pantalla VI · Spatial (prototipo aprobado, texto exacto).
 * L = HRTF, M = Head-Tracking · Parallax. La ficha N (FotoHolo) vive en
 * FotoHoloCard; este panel no tiene módulo FotoHolo.
 */
private val spatialScreenSpec = SpecInfo(
    title = "Spatial",
    what = "El entorno de geometría del escenario: cómo tu cabeza filtra el sonido (HRTF), cómo el campo sigue tus movimientos (head-tracking con parallax) y cómo tu sala entra en el modelo (FotoHolo).",
    purpose = "Control decide cuánto campo hay; Spatial decide dónde está cada cosa en ese campo. Sin esta capa bien configurada, ORBE coloca fuentes con la anatomía de otra persona o con la geometría de otro cuarto.",
    whenUse = "Al estrenar audífonos (elige HRTF), al llegar a un cuarto nuevo (FotoHolo) y siempre que uses ORBE con movimiento de cabeza (head-tracking activo).",
    whenAvoid = "No mezcles capas: HRTF es para audífonos; con bocinas gobiernan la corrección de sala y el campo ORBE·HOLOS. Forzar todo a la vez colorea el centro y deshace la imagen."
)

/**
 * SpatialControlPanel — control real de SAF / datasets / upmixer.
 *
 * REORG 524 (DUP-10/11/12): las tarjetas HRTF, RIR e HÍBRIDO MAGISTRAL
 * salieron de este panel; sus dueños únicos son SpatialAudioPanel
 * (HRTF, RIR + selector de sala + Distancia/Reflexiones, híbrido).
 * Este panel conserva SAF (dueño), DATASETS, UPMIXER 4-stems y ESTADO
 * DEL MOTOR. Los campos HRTF/RIR/híbrido de SpatialControlStore se
 * conservan como LEGACY (sin UI aquí) para no romper prefs guardadas.
 *
 * Cableado (sin controles decorativos):
 *  SAF on/int    → daemon SET_SAF_STATE (command_server lo procesa de verdad)
 *  Persistencia  → SpatialControlStore (SharedPreferences) en cada cambio
 *  Bidireccional → OmegaMetrics.shared (hrtfActive, rms, sampleRate) + estado
 *                  de carga del dataset leído del filesystem real.
 */
@Composable
fun SpatialControlPanel(onBack: () -> Unit = {}) {
    val context = LocalContext.current
    var cfg by remember { mutableStateOf(SpatialControlStore.load(context)) }
    val metrics by OmegaMetrics.shared.collectAsState()
    // Los cambios de sliders pueden generar muchos eventos por segundo. El canal
    // conflado manda solo el último snapshot y ejecuta el IPC en IO, no en Compose.
    val daemonConfigUpdates = remember {
        kotlinx.coroutines.channels.Channel<SpatialControlStore.SpatialConfig>(
            kotlinx.coroutines.channels.Channel.CONFLATED
        )
    }
    // REORG 524 (DUP-10/11/12): el canal conflado ya solo manda SAF.
    // HRTF (sujeto + system-wide), RIR (setRoom/disableRoom) y SET_REVERB
    // se retiraron: su dueño es SpatialAudioPanel, que los aplica directo.
    LaunchedEffect(daemonConfigUpdates) {
        for (config in daemonConfigUpdates) {
            kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
                runCatching {
                    OmegaEngineBridge.sendCommand(JSONObject().apply {
                        put("action", "SET_SAF_STATE")
                        put("enabled", config.safEnabled)
                        put("intensity", config.safIntensity.toDouble())
                        put("timestamp", System.currentTimeMillis())
                    })
                }
            }
        }
    }
    // v2.5.31 — estado REAL de los datasets (SOFA/HRTF/RIR/SAF): despliegue desde el APK + conteo en disco.
    // Antes los textos de este panel solo miraban /system/etc y /data/adb (rutas de root): sin root decían
    // «no desplegado» aunque los datasets estuvieran extraídos en filesDir.
    var dsStatus by remember { mutableStateOf<IvannaAssetProvider.Status?>(null) }
    LaunchedEffect(Unit) {
        kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
            IvannaAssetProvider.ensureDeployed(context)
            while (true) {
                val st = IvannaAssetProvider.status(context)
                dsStatus = st
                kotlinx.coroutines.delay(if (st.extracting) 1000L else 5000L)
            }
        }
    }

    // REORG 524 (DUP-10): syncHybrid retirado con la tarjeta HÍBRIDO
    // MAGISTRAL (dueño: SpatialAudioPanel). Solo queda la distancia.
    LaunchedEffect(Unit) {
        IvannaSpatialEngine.setDistance(cfg.reflectionDistance)
    }

    fun apply(c: SpatialControlStore.SpatialConfig) {
        cfg = c
        SpatialControlStore.save(context, c)
        // Distancia / Reflexiones → IvannaSpatialEngine (nativeSetReflectionDelay/Gain)
        IvannaSpatialEngine.setDistance(c.reflectionDistance)
        // REORG 524 (DUP-11/12): nativeSetHRTFEnabled retirado (dueño:
        // SpatialAudioPanel). El canal conflado solo manda SAF.
        // No llamar DSPBridge.setParams aquí: sus parámetros
        // controlan otra cadena (exciter/compresor/EQ) y la llamada completa
        // restablecía drive, wet, mix, compresión, EQ y master en cada movimiento
        // de cualquier slider espacial. Eso hacía que los efectos se pisaran y
        // que los cambios de otros controles parecieran no tener efecto.
        // Upmixer 4-Stems + posiciones 3D → IvannaSpatialManager
        IvannaSpatialManager.setUpmixerEnabled(c.upmixerEnabled)
        IvannaSpatialManager.setStemPosition(0, c.stem0X, c.stem0Y, c.stem0Z, c.stem0Width)
        IvannaSpatialManager.setStemPosition(1, c.stem1X, c.stem1Y, c.stem1Z, c.stem1Width)
        IvannaSpatialManager.setStemPosition(2, c.stem2X, c.stem2Y, c.stem2Z, c.stem2Width)
        IvannaSpatialManager.setStemPosition(3, c.stem3X, c.stem3Y, c.stem3Z, c.stem3Width)
        daemonConfigUpdates.trySend(c)
    }

    // Estado real de carga de datasets (filesystem, no simulado)
    // REORG 524 (DUP-11/12): ihr1 / rirDir / rirMeta retirados con las
    // tarjetas HRTF y RIR (dueño: SpatialAudioPanel).
    val safModel = remember(dsStatus) { IvannaAssetProvider.safModelFile(context) }

    Column(
        Modifier.fillMaxSize().background(MagistralVoid)
            .verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("CONTROL ESPACIAL", color = MagistralGoldHi,
                style = IvannaType.SectionTitle.copy(fontFamily = MagistralSerif, fontWeight = FontWeight.Bold),
                letterSpacing = 2.sp,
                modifier = Modifier.weight(1f))
            OutlinedButton(onClick = onBack) { Text("← VOLVER", style = IvannaType.MicroLabel) }
        }

        // ── Ficha del entorno · Spatial (Pantalla VI del prototipo) ────────
        ScreenSpecCard(spatialScreenSpec)

        // REORG 524 (DUP-11/12): las tarjetas HRTF y RIR salieron de
        // este panel. Dueño único: SpatialAudioPanel (HRTF con dataset
        // IHR1 medido; RIR con selector de sala + Distancia/Reflexiones).
        // ── SAF ──
        PanelCard("SAF — PERSONALIZACIÓN Φ") {
            ToggleRow("Adaptación SAF", cfg.safEnabled) { apply(cfg.copy(safEnabled = it)) }
            SliderRow("Intensidad", cfg.safIntensity, 0f..1f) { apply(cfg.copy(safIntensity = it)) }
            val model = safModel
            Text(
                if (model?.exists() == true) {
                    "SAF_model.json ✓ (${model.length() / 1024} KB)"
                } else {
                    "SAF_model.json no desplegado"
                },
                color = if (model?.exists() == true) PhosphorGreen else AmberSignal,
                style = IvannaType.Telemetry)
        }

        // ── DATASETS (v2.5.31): SOFA / HRTF / RIR / SAF desplegados y verificados ──
        PanelCard("DATASETS — DESPLIEGUE") {
            val st = dsStatus
            if (st == null) {
                Text("Comprobando datasets…", color = AmberSignal, style = IvannaType.Telemetry)
            } else {
                listOf(st.sofa, st.hrtf, st.rir, st.saf).forEach { d ->
                    val origen = when (d.source) {
                        IvannaAssetProvider.Source.MODULE -> "módulo Magisk"
                        IvannaAssetProvider.Source.ROOT -> "/data/adb"
                        IvannaAssetProvider.Source.APK_EXTRACTED -> "APK (sin root)"
                        IvannaAssetProvider.Source.MISSING -> "no desplegado"
                    }
                    val cuenta = if (d.expected > 0) "${d.files}/${d.expected}" else "${d.files}"
                    Text(
                        "${if (d.complete) "✓" else "…"} ${d.name}: $cuenta · ${d.bytes / 1024 / 1024} MB · $origen",
                        color = if (d.complete) PhosphorGreen else AmberSignal,
                        style = IvannaType.Telemetry)
                }
                if (st.extracting) {
                    Text("Extrayendo datasets del APK en segundo plano…", color = AmberSignal,
                        style = IvannaType.Telemetry)
                }
                TextButton(onClick = {
                    Thread({ IvannaAssetProvider.redeploy(context) }, "IvannaRedeploy").start()
                }) { Text("RE-DESPLEGAR DATASETS", style = IvannaType.MicroLabel) }
            }
        }

        // ── UPMIXER 4-STEMS 3D (B2: setUpmixerEnabled + setStemPosition) ──
        PanelCard("UPMIXER 4-STEMS 3D — ${if (cfg.upmixerEnabled) "ACTIVO" else "BYPASS"}") {
            ToggleRow("Activar Upmixer Neural (Crossfade Atómico)", cfg.upmixerEnabled) {
                apply(cfg.copy(upmixerEnabled = it))
            }
            Text("Stem activo:", color = TextSecondary, style = IvannaType.MicroLabel)
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                SpatialControlStore.STEMS.forEachIndexed { idx, label ->
                    SpatialChip(
                        label = label,
                        selected = cfg.selectedStem == idx,
                        onClick = { apply(cfg.copy(selectedStem = idx)) }
                    )
                }
            }
            val curX = when (cfg.selectedStem) { 0 -> cfg.stem0X; 1 -> cfg.stem1X; 2 -> cfg.stem2X; else -> cfg.stem3X }
            val curY = when (cfg.selectedStem) { 0 -> cfg.stem0Y; 1 -> cfg.stem1Y; 2 -> cfg.stem2Y; else -> cfg.stem3Y }
            val curZ = when (cfg.selectedStem) { 0 -> cfg.stem0Z; 1 -> cfg.stem1Z; 2 -> cfg.stem2Z; else -> cfg.stem3Z }
            val curW = when (cfg.selectedStem) { 0 -> cfg.stem0Width; 1 -> cfg.stem1Width; 2 -> cfg.stem2Width; else -> cfg.stem3Width }

            fun updateSelectedStem(nx: Float = curX, ny: Float = curY, nz: Float = curZ, nw: Float = curW) {
                val updated = when (cfg.selectedStem) {
                    0 -> cfg.copy(stem0X = nx, stem0Y = ny, stem0Z = nz, stem0Width = nw)
                    1 -> cfg.copy(stem1X = nx, stem1Y = ny, stem1Z = nz, stem1Width = nw)
                    2 -> cfg.copy(stem2X = nx, stem2Y = ny, stem2Z = nz, stem2Width = nw)
                    else -> cfg.copy(stem3X = nx, stem3Y = ny, stem3Z = nz, stem3Width = nw)
                }
                apply(updated)
            }

            SliderRow("Posición X (Izq/Der)", curX, -1.5f..1.5f) { updateSelectedStem(nx = it) }
            SliderRow("Posición Y (Elevación)", curY, -1.5f..1.5f) { updateSelectedStem(ny = it) }
            SliderRow("Posición Z (Profundidad)", curZ, -1.5f..1.5f) { updateSelectedStem(nz = it) }
            SliderRow("Anchura Objeto (Width)", curW, 0.05f..1.0f) { updateSelectedStem(nw = it) }
            TextButton(onClick = {
                com.ivanna.omega.spatial.IvannaSpatialManager.reset()
                apply(SpatialControlStore.SpatialConfig())
            }) {
                Text("REINICIAR ESCENA 3D / STEMS", color = AuroraCyan, style = IvannaType.Telemetry)
            }
        }

        // REORG 524 (DUP-10): la tarjeta HÍBRIDO MAGISTRAL salió de
        // este panel. Dueño único: SpatialAudioPanel (híbrido magistral).
        // ── Telemetría bidireccional (DSP → UI) ──
        PanelCard("ESTADO DEL MOTOR") {
            Text("SR ${metrics.sampleRate / 1000} kHz · RMS ${"%.3f".format(metrics.rmsLevel)} · " +
                 "HRTF ${if (metrics.hrtfActive) "ON" else "OFF"} · " +
                 "daemon ${if (MagiskBridge.isDaemonRunning) "ONLINE" else "OFFLINE"}",
                color = TextPrimary, style = IvannaType.Telemetry)
        }
    }
}

@Composable
private fun PanelCard(title: String, spec: SpecInfo? = null,
                      content: @Composable ColumnScope.() -> Unit) {
    Column(
        Modifier.fillMaxWidth()
            .background(MagistralPanel, RoundedCornerShape(12.dp))
            .border(1.dp, MagistralLine, RoundedCornerShape(12.dp))
            .padding(14.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(title, color = MagistralGoldHi,
                style = IvannaType.CardTitle.copy(fontFamily = MagistralSerif, fontWeight = FontWeight.Bold),
                letterSpacing = 1.5.sp,
                modifier = Modifier.weight(1f))
            if (spec != null) SpecInfoButton(spec)
        }
        content()
    }
}

@Composable
private fun ToggleRow(label: String, value: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically) {
        Text(label, color = MagistralMuted, style = IvannaType.ControlLabel)
        Switch(checked = value, onCheckedChange = onChange, colors = IvannaComponents.switchColors())
    }
    ControlHelpText(label)
}

@Composable
private fun SliderRow(label: String, value: Float, range: ClosedFloatingPointRange<Float>,
                      onChange: (Float) -> Unit) {
    Column {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, color = MagistralMuted, style = IvannaType.ControlLabel)
            Text("%.2f".format(value), color = AuroraCyan, style = IvannaType.ControlValue)
        }
        Slider(value = value, onValueChange = onChange, valueRange = range, colors = IvannaComponents.safmusSliderColors())
        ControlHelpText(label)
    }
}

/** Chip seleccionable (sujeto HRTF / stem 3D) con press 0.97 + tick háptico. */
@Composable
private fun SpatialChip(label: String, selected: Boolean, onClick: () -> Unit) {
    val press = rememberIvannaPressState()
    Text(
        label,
        color = if (selected) AuroraCyan else IvannaDesignSystem.colors.textSecondary,
        style = IvannaType.Telemetry,
        modifier = Modifier
            .border(1.dp, if (selected) AuroraCyan else ObsidianEdge, RoundedCornerShape(6.dp))
            .ivannaPress(press.scale)
            .clickable(
                interactionSource = press.interactionSource,
                indication = null,
                onClick = { press.tick(); onClick() }
            )
            .padding(horizontal = 8.dp, vertical = 4.dp)
    )
}
