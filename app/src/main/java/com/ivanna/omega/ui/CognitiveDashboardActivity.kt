package com.ivanna.omega.ui

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.ivanna.omega.ui.viewmodels.PerceptualViewModel
import com.ivanna.omega.ui.theme.*

/**
 * UI (2026-08-28): paleta slate/tailwind migrada a Aurora Obsidiana v3.0
 * (ObsidianVoid/Soft, AuroraCyan, PhosphorGreen, CoralWarn, AmberSignal) —
 * antes usaba su propio esquema (0A0C10/38BDF8/1E2330...) incoherente con
 * las demás 30 pantallas. Sustitución por valor, estructura intacta.
 *
 * FIX D: este archivo declaraba `class MainActivity` en com.ivanna.omega.ui,
 * homónimo del launcher real com.ivanna.omega.MainActivity (el único en el
 * AndroidManifest). Código muerto y fuente de ambigüedad en imports/Gradle.
 * No se borra: se renombra a CognitiveDashboardActivity, íntegro con su
 * CognitiveDashboardScreen.
 */
class CognitiveDashboardActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            MaterialTheme(colorScheme = darkColorScheme()) {
                Surface(
                    modifier = Modifier.fillMaxSize(),
                    color = ObsidianVoid
                ) {
                    CognitiveDashboardScreen()
                }
            }
        }
    }
}

@Composable
private fun appVersionName(): String {
    val ctx = androidx.compose.ui.platform.LocalContext.current
    return remember {
        runCatching { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName }.getOrNull() ?: "?"
    }
}

@Composable
fun CognitiveDashboardScreen(vm: PerceptualViewModel = viewModel()) {
    val state by vm.uiState.collectAsState()
    val dspDecision by vm.dspDecision.collectAsState()
    val userProfile by vm.userProfile.collectAsState()
    val haptics = LocalHapticFeedback.current

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(16.dp)
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        // Top Header
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column {
                Text(
                    text = "IVANNA OMEGA SUPREME v${appVersionName()}",
                    color = TextPrimary,
                    style = IvannaType.SectionTitle,
                    fontWeight = FontWeight.Bold,
                    fontFamily = FontFamily.Monospace
                )
                Text(
                    text = "Córtex de audio neuronal cognitivo",
                    color = AuroraCyan,
                    style = IvannaType.ControlLabel,
                    fontFamily = FontFamily.Monospace
                )
            }

            Text(
                text = when {
                    state.isMagiskConnected -> "● MAGISK IPC EN LÍNEA"
                    state.isBridgeConnected -> "● MOTOR NATIVO (sin módulo)"
                    else                    -> "○ SIN MOTOR"
                },
                color = when {
                    state.isMagiskConnected -> PhosphorGreen
                    state.isBridgeConnected -> AmberSignal
                    else                    -> CoralWarn
                },
                style = IvannaType.MicroLabel,
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.Monospace
            )
        }

        // Real-Time Evolution Graph
        Card(
            colors = CardDefaults.cardColors(containerColor = ObsidianSoft),
            shape = RoundedCornerShape(12.dp)
        ) {
            Column(modifier = Modifier.padding(16.dp)) {
                Text(
                    text = "Dinámica perceptual (fatiga frente a inmersión)",
                    color = TextSecondary,
                    style = IvannaType.ControlLabel,
                    fontFamily = FontFamily.Monospace
                )
                Spacer(modifier = Modifier.height(12.dp))
                // FIX 518-I1: leyenda con valores vivos + estado sin datos.
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(16.dp)
                ) {
                    Text("● Fatiga ${((state.fatigueHistory.lastOrNull() ?: 0f) * 100).toInt()}%", color = CoralWarn, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("● Inmersión ${((state.immersionHistory.lastOrNull() ?: 0f) * 100).toInt()}%", color = AuroraCyan, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
                if (state.fatigueHistory.size < 2 && state.immersionHistory.size < 2) {
                    Text("Sin datos — esperando señal", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
                Spacer(modifier = Modifier.height(8.dp))

                Canvas(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(120.dp)
                ) {
                    val width = size.width
                    val height = size.height
                    // FIX 518-I1: rejilla + eje Y 0/50/100 % — sin escala las
                    // dos curvas no dicen nada.
                    for (g in listOf(0f, 0.5f, 1f)) {
                        val gy = height - (g * height)
                        drawLine(
                            color = TextSecondary.copy(alpha = 0.25f),
                            start = Offset(0f, gy),
                            end = Offset(width, gy),
                            strokeWidth = 1.dp.toPx()
                        )
                    }

                    // Draw Fatigue Line (Red)
                    val fatiguePath = Path()
                    val fSize = state.fatigueHistory.size
                    if (fSize >= 2) {
                        state.fatigueHistory.forEachIndexed { i: Int, valNorm: Float ->
                            val x = (i.toFloat() / (fSize - 1)) * width
                            val y = height - (valNorm.coerceIn(0f, 1f) * height)
                            if (i == 0) fatiguePath.moveTo(x, y) else fatiguePath.lineTo(x, y)
                        }
                        drawPath(fatiguePath, color = CoralWarn, style = Stroke(width = 3.dp.toPx()))
                    }

                    // Draw Immersion Line (Cyan)
                    val immersionPath = Path()
                    val iSize = state.immersionHistory.size
                    if (iSize >= 2) {
                        state.immersionHistory.forEachIndexed { i: Int, valNorm: Float ->
                            val x = (i.toFloat() / (iSize - 1)) * width
                            val y = height - (valNorm.coerceIn(0f, 1f) * height)
                            if (i == 0) immersionPath.moveTo(x, y) else immersionPath.lineTo(x, y)
                        }
                        drawPath(immersionPath, color = AuroraCyan, style = Stroke(width = 3.dp.toPx()))
                    }
                }
                Text(
                    text = "Eje Y: 0 % abajo · 50 % centro · 100 % arriba — Eje X: último minuto",
                    color = TextSecondary,
                    style = IvannaType.MicroLabel,
                    fontFamily = FontFamily.Monospace
                )
            }
        }

        // Neural Cortex Status Card
        Card(
            colors = CardDefaults.cardColors(containerColor = ObsidianSoft),
            shape = RoundedCornerShape(12.dp)
        ) {
            // FIX 518-I2: cada columna con weight(1f) + etiquetas cortas —
            // sin weight, ~524 dp de etiquetas en ~300 dp colapsaban los gaps
            // de SpaceBetween a 0 y las etiquetas se pegaban.
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Confianza", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text("${state.neuralConfidencePercent}%", color = PhosphorGreen, style = IvannaType.SectionTitle, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text("Decisión (medido)", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(if (dspDecision.executionLatencyMs > 0f) "%.3f ms".format(dspDecision.executionLatencyMs) else "—", color = AuroraCyan, style = IvannaType.SectionTitle, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text("Modo", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(dspDecision.spatialMode ?: "STEREO", color = AmberSignal, style = IvannaType.SectionTitle, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                }
            }
            // FIX 518-I2: la tarjeta quedaba vacía bajo los valores — segunda
            // fila con la decisión DSP viva (ya observada, sin uso).
            // compressorAmount/exciterReduction son fracciones 0..1
            // (COMPRESSOR_MIN 0.1 / MAX 0.95), no dB: se muestran en %.
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 16.dp, end = 16.dp, bottom = 16.dp),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Compresor", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("%.0f%%".format(dspDecision.compressorAmount * 100f), color = TextPrimary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Objetivo LUFS", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("%.0f LUFS".format(dspDecision.loudnessTarget), color = TextPrimary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Ancho espacial", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("%.2f".format(dspDecision.spatialWidth), color = TextPrimary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Reducción de excitación", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("%.0f%%".format(dspDecision.exciterReduction * 100f), color = TextPrimary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
            }
        }

        // Aggressiveness Slider
        Card(
            colors = CardDefaults.cardColors(containerColor = ObsidianSoft),
            shape = RoundedCornerShape(12.dp)
        ) {
            Column(modifier = Modifier.padding(16.dp)) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text("Nivel de agresividad del córtex", color = TextPrimary, style = IvannaType.ControlLabel, fontFamily = FontFamily.Monospace)
                    Text("${(userProfile.aggressiveness * 100).toInt()}%", color = AuroraCyan, style = IvannaType.ControlLabel, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                }
                Slider(
                    value = userProfile.aggressiveness,
                    onValueChange = { vm.setAggressiveness(it) },
                    valueRange = 0.0f..1.0f,
                    colors = IvannaComponents.safmusSliderColors()
                )
                // FIX 518-I3: marcas de escala + qué hace el 100 %.
                // (El default sigue 0.5; el 100% guardado en el teléfono NO
                // se resetea sin orden de Esse.)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text("Conservador 0%", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("Balanceado 50%", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                    Text("Agresivo 100%", color = TextSecondary, style = IvannaType.MicroLabel, fontFamily = FontFamily.Monospace)
                }
                Text(
                    text = "A 100% el cerebro decide al máximo: más reducción de excitación y más anti-Dolby, con topes.",
                    color = TextSecondary,
                    style = IvannaType.MicroLabel,
                    fontFamily = FontFamily.Monospace
                )
            // Señalización magistral: etiqueta llana del control.
            PlainLabelBlock(spec = FusedControlSpecs.cognitiveAggressiveness)
            }
        }

        // Reset Profile Action
        Button(
            onClick = { with(IvannaMotion) { haptics.ivannaTick() }; vm.resetToNeutralProfile() },
            modifier = Modifier.fillMaxWidth(),
            colors = IvannaComponents.ghostButtonColors(),
            shape = RoundedCornerShape(8.dp)
        ) {
            Text("Volver al perfil neutro", fontFamily = FontFamily.Monospace)
        }
    }
}
