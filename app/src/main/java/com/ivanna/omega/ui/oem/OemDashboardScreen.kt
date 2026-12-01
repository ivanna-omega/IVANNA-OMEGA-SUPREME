package com.ivanna.omega.ui.oem

import com.ivanna.omega.ui.FusedControlSpecs
import com.ivanna.omega.ui.PlainLabelBlock
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.*
import androidx.compose.foundation.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.*
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.theme.*
import com.ivanna.omega.ui.FusedControlSpecs
import com.ivanna.omega.ui.PlainLabelBlock

@Composable
fun OemDashboardScreen(
    state: OemState,
    expertMode: Boolean,
    onToggleExpert: () -> Unit,
    onMeasureLatency: () -> Unit,
    onResetClips: () -> Unit,
    onOpenSpatial: () -> Unit,
    onOpenAcoustic: () -> Unit,
    onOpenAi: () -> Unit,
    onOpenThermal: () -> Unit,
    onOpenTelemetry: () -> Unit,
    onToggleAux: () -> Unit = {},
) {
    Column(
        Modifier.fillMaxSize().background(ObsidianVoid)
            .windowInsetsPadding(WindowInsets.systemBars)
            .verticalScroll(rememberScrollState())
    ) {
        // ── Header ────────────────────────────────────────────────────────────
        OemHeader(state = state, expertMode = expertMode, onToggleExpert = onToggleExpert)

        Column(Modifier.padding(horizontal = 14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {

            // ── Motor + Backend row ───────────────────────────────────────────
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                EngineStateCard(state, Modifier.weight(1f))
                BackendCard(state, Modifier.weight(1f))
            }

            // ── Live signal meters ────────────────────────────────────────────
            SignalMetersCard(state)

            // ── Latency + Clips row ───────────────────────────────────────────
            if (expertMode) {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    LatencyCard(state = state, onMeasure = onMeasureLatency, modifier = Modifier.weight(1f))
                    ClipCard(state = state, onReset = onResetClips, modifier = Modifier.weight(1f))
                }
            }

            // ── Navigation cards ──────────────────────────────────────────────
            Spacer(Modifier.height(2.dp))
            Text("MÓDULOS", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                fontWeight = FontWeight.Bold, letterSpacing = 2.sp)
            Spacer(Modifier.height(4.dp))

            NavModuleCard("AUDIO ESPACIAL · HRTF · SOFA",
                "Posición 3D · Sujeto HRTF · Validación SHA256",
                Icons.Default.SurroundSound, AuroraCyan,
                indicator = if (state.hrtfOn) "ACTIVO" else if (state.auxOn) "EN PAUSA (AUX)" else if (state.hrtfReady || state.hrtfLoaded) "LISTO" else "INACTIVO",
                indicatorOk = state.hrtfOn, onClick = onOpenSpatial)

            NavModuleCard("MODO AUX · ALTAVOCES",
                if (state.auxOn) "Graves coherentes · cruce ${(60 + 20 * Math.round((state.auxXoverHz - 60f) / 20f)).coerceIn(60, 200)} Hz · coherencia ${Math.round(state.auxCoherence * 7f) * 100 / 7} %"
                else "Toca para activar: salida por AUX / amplificador",
                Icons.Default.Speaker, AmberSignal,
                indicator = if (state.auxOn) "ACTIVO" else "APAGADO",
                indicatorOk = state.auxOn, onClick = onToggleAux)
            // Señalización magistral: etiqueta llana del modo AUX.
            PlainLabelBlock(spec = FusedControlSpecs.oemAux)

            NavModuleCard("ACÚSTICA · SAF · RIR",
                "Sala activa · RT60 · Difusión · Ambiente",
                Icons.Default.Waves, PhosphorGreen,
                indicator = when { state.rirOn && state.rirLoaded -> "ACTIVO"; state.rirLoaded -> "LISTO"; state.rirOn -> "CARGANDO"; else -> "DESACTIVADA" },
                indicatorOk = state.rirOn && state.rirLoaded, onClick = onOpenAcoustic)

            NavModuleCard("IA ADAPTATIVA",
                state.dominantLabel.let { if (it == "—") "Sin señal activa" else "Detectado: $it · Confianza ${(maxOf(state.probVoice, state.probMusic, state.probBass) * 100).toInt()}%" },
                Icons.Default.Psychology, NeonMagenta,
                indicator = if (state.adaptiveRunning) "ACTIVA" else "FALLBACK",
                indicatorOk = state.adaptiveRunning, onClick = onOpenAi)

            NavModuleCard("CONTROL TÉRMICO",
                when (state.thermalLevel) {
                    OemState.ThermalLevel.NORMAL   -> "SoC dentro de límites normales"
                    OemState.ThermalLevel.LIGHT    -> "Reducción leve del excitador"
                    OemState.ThermalLevel.MODERATE -> "Reducción de espacialidad y compresor"
                    OemState.ThermalLevel.SEVERE   -> "Protección térmica agresiva activa"
                },
                Icons.Default.Thermostat,
                when (state.thermalLevel) {
                    OemState.ThermalLevel.NORMAL   -> PhosphorGreen
                    OemState.ThermalLevel.LIGHT    -> AmberSignal
                    OemState.ThermalLevel.MODERATE -> AmberSignal
                    OemState.ThermalLevel.SEVERE   -> CoralWarn
                },
                indicator = "${(state.thermalLoad * 100).toInt()}% carga",
                indicatorOk = state.thermalLevel == OemState.ThermalLevel.NORMAL,
                onClick = onOpenThermal)

            // FIX (autodiagnóstico invisible): SelfHealingAgent ya repara
            // fallos reales en silencio — el usuario nunca veía evidencia.
            val lastHeal = state.healLog.lastOrNull()
            NavModuleCard(
                "AUTO-REPARACIÓN",
                lastHeal?.let {
                    "${if (it.success) "✓" else "✗"} ${it.fault} → ${it.detail}"
                } ?: "Sin incidencias — sistema estable",
                Icons.Default.HealthAndSafety,
                if (lastHeal == null || lastHeal.success) PhosphorGreen else AmberSignal,
                indicator = "${state.healLog.size} eventos",
                indicatorOk = lastHeal == null || lastHeal.success,
                onClick = onOpenTelemetry
            )

            if (expertMode) {
                NavModuleCard("TELEMETRÍA OEM · DIAGNÓSTICO",
                    "FastRPC · HAL · XRuns · Watchdog · Threads DSP",
                    Icons.Default.Analytics, AmberSignal,
                    indicator = "EXPERTO", indicatorOk = true, onClick = onOpenTelemetry)
            }

            Spacer(Modifier.height(16.dp))
        }
    }
}

// ── Subcomponentes ────────────────────────────────────────────────────────────

@Composable
private fun OemHeader(state: OemState, expertMode: Boolean, onToggleExpert: () -> Unit) {
    val engineColor by animateColorAsState(
        targetValue = when (state.engineState) {
            OemState.EngineState.ACTIVE     -> PhosphorGreen
            OemState.EngineState.SUSPENDED  -> IvannaDesignSystem.colors.textSecondary
            OemState.EngineState.POWER_SAVE -> AmberSignal
            OemState.EngineState.RECOVERY   -> CoralWarn
            else                            -> IvannaDesignSystem.colors.textSecondary
        }, animationSpec = IvannaMotion.Spring.effects(), label = "engineColor"
    )

    Box(
        Modifier.fillMaxWidth()
            .background(Brush.verticalGradient(listOf(ObsidianSoft, ObsidianVoid)))
            .padding(horizontal = 16.dp, vertical = 14.dp)
    ) {
        Column {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("IVANNA OMEGA SUPREME",
                        color = AuroraCyan, style = IvannaType.ControlLabel,
                        fontWeight = FontWeight.ExtraBold, letterSpacing = 1.5.sp)
                    Row(verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        PulseDot(engineColor)
                        Text(
                            when (state.engineState) {
                                OemState.EngineState.ACTIVE     -> "Motor activo"
                                OemState.EngineState.SUSPENDED  -> "Motor suspendido"
                                OemState.EngineState.POWER_SAVE -> "Modo ahorro"
                                OemState.EngineState.RECOVERY   -> "Modo recuperación"
                                else                            -> "Inicializando…"
                            },
                            color = engineColor, style = IvannaType.Telemetry, fontFamily = FontFamily.Monospace
                        )
                    }
                }
                // Toggle experto
                Surface(
                    onClick = onToggleExpert,
                    color = if (expertMode) AmberSignal.copy(alpha = 0.15f) else ObsidianSoft,
                    shape = RoundedCornerShape(20.dp),
                    border = BorderStroke(1.dp, if (expertMode) AmberSignal else ObsidianEdge)
                ) {
                    Row(Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                        verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Default.Tune, null, tint = if (expertMode) AmberSignal else IvannaDesignSystem.colors.textSecondary,
                            modifier = Modifier.size(13.dp))
                        Text(if (expertMode) "EXPERTO" else "USUARIO",
                            color = if (expertMode) AmberSignal else IvannaDesignSystem.colors.textSecondary,
                            style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp)
                    }
                }
            }
        }
    }
}

@Composable
private fun EngineStateCard(state: OemState, modifier: Modifier) {
    OemCard(modifier) {
        Text("MOTOR", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
            letterSpacing = 1.sp)
        Spacer(Modifier.height(4.dp))
        Text(
            when (state.backend) {
                OemState.AudioBackend.HEXAGON_DSP -> "Hexagon DSP"
                OemState.AudioBackend.NEON_ARM64  -> "NEON ARM64"
                OemState.AudioBackend.CPU_FALLBACK -> "CPU Fallback"
                else                              -> "Detectando…"
            },
            color = when (state.backend) {
                OemState.AudioBackend.HEXAGON_DSP -> PhosphorGreen
                OemState.AudioBackend.NEON_ARM64  -> AuroraCyan
                else                              -> AmberSignal
            },
            style = IvannaType.ControlLabel, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace
        )
        Text(if (state.daemonAlive) "Daemon RT ✓" else "Sin daemon",
            color = if (state.daemonAlive) PhosphorGreen.copy(alpha = 0.8f) else AmberSignal,
            style = IvannaType.MicroLabel)
    }
}

@Composable
private fun BackendCard(state: OemState, modifier: Modifier) {
    OemCard(modifier) {
        Text("RUTA DE AUDIO", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
            letterSpacing = 1.sp)
        Spacer(Modifier.height(4.dp))
        val routeName = when (state.activeRoute.toInt()) {
            1 -> "AURICULARES"; 2 -> "ALTAVOZ"; 3 -> "USB OTG"; 4 -> "BLUETOOTH"; else -> "DETECCIÓN…"
        }
        Text(routeName, color = AuroraCyan, style = IvannaType.ControlLabel,
            fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
        if (state.usbStreaming)
            Text("USB Pro 384kHz/32bit", color = PhosphorGreen, style = IvannaType.MicroLabel)
    }
}

@Composable
private fun SignalMetersCard(state: OemState) {
    OemCard(Modifier.fillMaxWidth()) {
        Text("SEÑAL EN VIVO", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
            letterSpacing = 1.sp)
        Spacer(Modifier.height(8.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            MiniMeter("RMS",  state.rms,  AuroraCyan,    Modifier.weight(1f))
            MiniMeter("PEAK", state.peak, NeonMagenta,   Modifier.weight(1f))
            MiniMeter("GR",   (state.grDb / 30f).coerceIn(0f,1f), AmberSignal, Modifier.weight(1f), label2 = "${"%.1f".format(state.grDb)}dB")
            MiniMeter("SAF",  state.reverbLevel, PhosphorGreen, Modifier.weight(1f))
        }
        Spacer(Modifier.height(6.dp))
        // DSP chain bar
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(3.dp)) {
            DspChiplet("EQ",   state.signalActive, AuroraCyan)
            DspChiplet("COMP", state.compAmount > 0.1f, AmberSignal)
            DspChiplet("EXC",  state.exciterRed < 0.9f, NeonMagenta)
            DspChiplet("WIDE", state.spatialWidth > 0.5f, PhosphorGreen)
            DspChiplet("HRTF", state.hrtfOn, AuroraCyan)
            DspChiplet("LIM",  state.safetyMargin < 0.1f, CoralWarn)
        }
        OemGlossaryNote(
            "RMS = nivel promedio, lo que se siente fuerte · PEAK = el pico más alto, lo que puede saturar · " +
            "GR = cuánto está reduciendo el compresor en ese momento · SAF = el sistema que aprende de tu sala · " +
            "HRTF = cómo tu cabeza y tus orejas ponen los sonidos en 3D con audífonos · LIM = limitador de seguridad."
        )
    }
}

@Composable
private fun LatencyCard(state: OemState, onMeasure: () -> Unit, modifier: Modifier) {
    val medirHaptics = LocalHapticFeedback.current
    val medirSource = remember { MutableInteractionSource() }
    val medirScale = IvannaMotion.rememberPressScale(IvannaMotion.rememberIvannaPressed(medirSource))
    OemCard(modifier) {
        Text("LATENCIA DSP", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
            letterSpacing = 1.sp)
        Spacer(Modifier.height(4.dp))
        if (state.latencyUs > 0L) {
            Text("${"%.2f".format(state.latencyUs / 1000.0)} ms",
                color = AuroraCyan, style = IvannaType.Body, fontWeight = FontWeight.ExtraBold,
                fontFamily = FontFamily.Monospace)
            Text("${state.latencyUs} µs", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
        } else {
            Text("—", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.Body, fontFamily = FontFamily.Monospace)
        }
        Spacer(Modifier.height(6.dp))
        OutlinedButton(onClick = { with(IvannaMotion) { medirHaptics.ivannaTick() }; onMeasure() },
            modifier = with(IvannaMotion) { Modifier.fillMaxWidth().ivannaPressScale(medirScale) },
            contentPadding = PaddingValues(0.dp),
            colors = IvannaComponents.ghostButtonColors(),
            border = BorderStroke(1.dp, IvannaDesignSystem.colors.accentGoldMuted.copy(alpha = 0.5f)),
            interactionSource = medirSource
        ) { Text("MEDIR", style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp) }
    }
}

@Composable
private fun ClipCard(state: OemState, onReset: () -> Unit, modifier: Modifier) {
    val resetHaptics = LocalHapticFeedback.current
    val resetSource = remember { MutableInteractionSource() }
    val resetScale = IvannaMotion.rememberPressScale(IvannaMotion.rememberIvannaPressed(resetSource))
    OemCard(modifier) {
        Text("CLIPPING", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
            letterSpacing = 1.sp)
        Spacer(Modifier.height(4.dp))
        Text("${state.clipCount}",
            color = if (state.clipCount > 0) CoralWarn else PhosphorGreen,
            style = IvannaType.Body, fontWeight = FontWeight.ExtraBold, fontFamily = FontFamily.Monospace)
        Text("eventos totales", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
        Spacer(Modifier.height(6.dp))
        OutlinedButton(onClick = { with(IvannaMotion) { resetHaptics.ivannaTick() }; onReset() },
            modifier = with(IvannaMotion) { Modifier.fillMaxWidth().ivannaPressScale(resetScale) },
            contentPadding = PaddingValues(0.dp),
            colors = ButtonDefaults.outlinedButtonColors(contentColor = CoralWarn),
            border = BorderStroke(1.dp, CoralWarn.copy(alpha = 0.5f)),
            interactionSource = resetSource
        ) { Text("RESET", style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp) }
    }
}

@Composable
private fun NavModuleCard(title: String, subtitle: String, icon: ImageVector, color: Color,
    indicator: String, indicatorOk: Boolean, onClick: () -> Unit) {
    Surface(
        onClick = onClick,
        modifier = Modifier.fillMaxWidth(),
        color = ObsidianSoft,
        shape = RoundedCornerShape(10.dp),
        border = BorderStroke(1.dp, color.copy(alpha = 0.25f))
    ) {
        Row(Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            Box(Modifier.size(38.dp).clip(RoundedCornerShape(8.dp)).background(color.copy(alpha = 0.12f)),
                contentAlignment = Alignment.Center) {
                Icon(icon, null, tint = color, modifier = Modifier.size(20.dp))
            }
            Column(Modifier.weight(1f)) {
                Text(title, color = TextPrimary, fontWeight = FontWeight.Bold, style = IvannaType.MicroLabel,
                    letterSpacing = 0.4.sp)
                Text(subtitle, color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, lineHeight = 13.sp)
            }
            Column(horizontalAlignment = Alignment.End) {
                Row(verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    Box(Modifier.size(6.dp).clip(CircleShape)
                        .background(if (indicatorOk) color else IvannaDesignSystem.colors.textSecondary))
                    Text(indicator, color = if (indicatorOk) color else IvannaDesignSystem.colors.textSecondary,
                        style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold)
                }
                Icon(Icons.Default.ChevronRight, null, tint = IvannaDesignSystem.colors.textSecondary.copy(alpha = 0.5f),
                    modifier = Modifier.size(16.dp))
            }
        }
    }
}

// ── Atoms ─────────────────────────────────────────────────────────────────────

@Composable
fun OemCard(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    Surface(modifier = modifier, color = ObsidianSoft, shape = RoundedCornerShape(10.dp),
        border = BorderStroke(1.dp, ObsidianEdge)) {
        Column(Modifier.padding(12.dp), content = content)
    }
}

@Composable
private fun MiniMeter(label: String, value: Float, color: Color, modifier: Modifier,
    label2: String? = null) {
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        Text(label, color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(3.dp))
        Box(Modifier.fillMaxWidth().height(3.dp).clip(RoundedCornerShape(2.dp))
            .background(ObsidianEdge)) {
            Box(Modifier.fillMaxWidth(value.coerceIn(0f, 1f)).fillMaxHeight()
                .clip(RoundedCornerShape(2.dp)).background(color))
        }
        Spacer(Modifier.height(2.dp))
        Text(label2 ?: "${"%.3f".format(value)}", color = color, style = IvannaType.Telemetry,
            fontFamily = FontFamily.Monospace)
    }
}

@Composable
private fun DspChiplet(label: String, active: Boolean, color: Color) {
    Box(Modifier.clip(RoundedCornerShape(3.dp))
        .background(if (active) color.copy(alpha = 0.18f) else ObsidianEdge)
        .padding(horizontal = 5.dp, vertical = 2.dp)) {
        Text(label, color = if (active) color else IvannaDesignSystem.colors.textSecondary,
            style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold)
    }
}

@Composable
fun PulseDot(color: Color, size: Dp = 7.dp) {
    val inf = rememberInfiniteTransition(label = "pulse")
    val alpha by inf.animateFloat(initialValue = 1f, targetValue = 0.3f,
        animationSpec = infiniteRepeatable(tween(900), RepeatMode.Reverse), label = "alpha")
    Box(Modifier.size(size).clip(CircleShape).background(color.copy(alpha = alpha)))
}
