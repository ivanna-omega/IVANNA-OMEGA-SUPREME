package com.ivanna.omega.ui.oem

import com.ivanna.omega.ui.FusedControlSpecs
import com.ivanna.omega.ui.PlainLabelBlock
import androidx.compose.material.icons.automirrored.filled.ArrowBack

import androidx.compose.foundation.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.*
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.theme.*

@Composable
fun OemAiScreen(
    state: OemState,
    expertMode: Boolean,
    onBack: () -> Unit,
    onSetAdaptEnabled: (Boolean) -> Unit = {}
) {
    val haptics = LocalHapticFeedback.current
    Column(
        Modifier.fillMaxSize().background(ObsidianVoid)
            .windowInsetsPadding(WindowInsets.systemBars)
    ) {
        Row(Modifier.fillMaxWidth().background(ObsidianSoft).padding(14.dp),
            verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            IconButton(onClick = onBack, modifier = Modifier.size(32.dp)) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, null, tint = NeonMagenta)
            }
            Column(Modifier.weight(1f)) {
                Text("IA ADAPTATIVA", color = NeonMagenta, fontWeight = FontWeight.ExtraBold,
                    style = IvannaType.ControlLabel, letterSpacing = 1.5.sp)
                Text("Clasificador · Decisiones · Aprendizaje", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
            }
            PulseDot(if (state.adaptiveRunning) NeonMagenta else IvannaDesignSystem.colors.textSecondary)
        }

        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)) {

            // Classifier probabilities
            OemCard(Modifier.fillMaxWidth()) {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically) {
                    Text("CLASIFICADOR DE CONTENIDO", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                        fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                    Surface(shape = RoundedCornerShape(4.dp),
                        modifier = Modifier.clickable { with(IvannaMotion) { haptics.ivannaTick() }; onSetAdaptEnabled(!state.adaptiveRunning) },
                        color = if (state.adaptiveRunning) NeonMagenta.copy(0.15f) else ObsidianEdge) {
                        Text(if (state.adaptiveRunning) "ADAPTANDO" else "FALLBACK",
                            color = if (state.adaptiveRunning) NeonMagenta else IvannaDesignSystem.colors.textSecondary,
                            style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
                            modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp))
                    }
                }
                // Señalización magistral: etiqueta llana del chip de adaptación.
                PlainLabelBlock(spec = FusedControlSpecs.oemAdapt)
                Spacer(Modifier.height(10.dp))
                ClassBar("VOZ",    state.probVoice,   AuroraCyan,    state.dominantClass == 0)
                Spacer(Modifier.height(5.dp))
                ClassBar("MÚSICA", state.probMusic,   NeonMagenta,   state.dominantClass == 1)
                Spacer(Modifier.height(5.dp))
                ClassBar("BAJOS",  state.probBass,    AmberSignal,   state.dominantClass == 2)
                Spacer(Modifier.height(5.dp))
                ClassBar("SILENCIO",state.probSilence,IvannaDesignSystem.colors.textSecondary,     state.dominantClass == 3)
                Spacer(Modifier.height(8.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Clase dominante:", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
                    Text(state.dominantLabel, color = NeonMagenta, fontWeight = FontWeight.Bold,
                        style = IvannaType.Telemetry, fontFamily = FontFamily.Monospace)
                }
                // FIX 518 (FIX 6): la IA distingue «SIN TELEMETRÍA» de
                // «SILENCIO» — dos estados distintos, no un solo «sin
                // datos». Sin telemetría = el clasificador no publica
                // (vector nativo ausente); silencio = publica y la señal
                // es silencio (dominantClass==3 con telemetría).
                Spacer(Modifier.height(6.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Estado del clasificador:", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
                    Text(
                        when {
                            !state.classifierHasTelemetry -> "SIN TELEMETRÍA"
                            state.dominantClass == 3 -> "SILENCIO"
                            else -> "PUBLICANDO"
                        },
                        color = when {
                            !state.classifierHasTelemetry -> AmberSignal
                            state.dominantClass == 3 -> IvannaDesignSystem.colors.textSecondary
                            else -> PhosphorGreen
                        },
                        fontWeight = FontWeight.Bold,
                        style = IvannaType.Telemetry, fontFamily = FontFamily.Monospace
                    )
                }
                if (!state.classifierHasTelemetry) {
                    Text(
                        "El clasificador no publica todavía (motor sin cargar o sin vector nativo). No es silencio: es ausencia de telemetría.",
                        color = AmberSignal, style = IvannaType.MicroLabel
                    )
                }
            }

            // Decisiones IA
            OemCard(Modifier.fillMaxWidth()) {
                Text("AJUSTES AUTOMÁTICOS ACTIVOS", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                    fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                Spacer(Modifier.height(8.dp))
                TelRow("Ancho espacial IA", "${"%.2f".format(state.spatialWidth)}×", NeonMagenta)
                TelRow("Reducción excitador", "${"%.0f".format(state.exciterRed * 100)}%",
                    if (state.exciterRed > 0.5f) AmberSignal else PhosphorGreen)
                TelRow("Compresor adaptativo", "${"%.0f".format(state.compAmount * 100)}%", AuroraCyan)
                TelRow("Voz protegida", if (state.voiceProtect > 0.5f) "Sí" else "No",
                    if (state.voiceProtect > 0.5f) PhosphorGreen else IvannaDesignSystem.colors.textSecondary)
                TelRow("Margen de seguridad",
                    if (state.signalActive) "${"%.0f".format(state.safetyMargin * 100)}%" else "Sin señal",
                    PhosphorGreen)
            }

            // Evolutionary EQ
            if (expertMode) {
                OemCard(Modifier.fillMaxWidth()) {
                    Text("EVOLUTIONARY EQ (CMA-ES)", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                        fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                    Spacer(Modifier.height(8.dp))
                    TelRow("Mejor fitness", "${"%.4f".format(state.evoBestFitness)}", AuroraCyan)
                    TelRow("Generación", "${state.evoGeneration}", NeonMagenta)
                    Text("El EQ evolutivo optimiza los coeficientes de filtro minimizando " +
                         "la desviación perceptual desde la respuesta de referencia HRTF.",
                        color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel, lineHeight = 12.sp)
                }
            }

            // Learning mode info
            OemCard(Modifier.fillMaxWidth()) {
                Text("APRENDIZAJE · BIAS EMA", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                    fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                Spacer(Modifier.height(6.dp))
                Text(
                    "Cuando el usuario corrige un parámetro que la IA ajustó automáticamente, " +
                    "el sistema registra la corrección en learning_bias.jsonl. La próxima vez " +
                    "que detecte el mismo contenido, incorpora el sesgo aprendido. Sin modelo " +
                    "TFLite externo: todo el aprendizaje ocurre on-device.",
                    color = TextSecondary, style = IvannaType.MicroLabel
                )
            }

            if (!state.adaptiveRunning) {
                Surface(shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, AmberSignal.copy(0.3f)),
                    color = AmberSignal.copy(0.07f), modifier = Modifier.fillMaxWidth()) {
                    Row(Modifier.padding(12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Default.Warning, null, tint = AmberSignal, modifier = Modifier.size(16.dp))
                        Text("Motor adaptativo en modo fallback. Activa el módulo Magisk " +
                             "para habilitar el pipeline completo.",
                            color = AmberSignal, style = IvannaType.MicroLabel)
                    }
                }
            }
        }
    }
}

@Composable
private fun ClassBar(label: String, value: Float, color: Color, dominant: Boolean) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(label, color = if (dominant) color else IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
            fontWeight = if (dominant) FontWeight.Bold else FontWeight.Normal,
            modifier = Modifier.width(52.dp))
        Box(Modifier.weight(1f).height(8.dp).clip(RoundedCornerShape(4.dp)).background(ObsidianEdge)) {
            Box(Modifier.fillMaxWidth(value.coerceIn(0f, 1f)).fillMaxHeight()
                .clip(RoundedCornerShape(4.dp))
                .background(if (dominant) color else color.copy(alpha = 0.4f)))
        }
        Text("${"%.0f".format(value * 100)}%",
            color = if (dominant) color else IvannaDesignSystem.colors.textSecondary, style = IvannaType.Telemetry,
            fontFamily = FontFamily.Monospace, modifier = Modifier.width(34.dp))
    }
}
