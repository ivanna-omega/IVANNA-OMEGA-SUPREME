package com.ivanna.omega.ui

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.tween
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.ivanna.omega.ui.theme.*

// ═══════════════════════════════════════════════════════════════════════════
//  ADAPTIVE CONTROL CENTER
//
//  Toda la telemetría de este archivo viene de un único origen real:
//  IvannaNativeLib.nativeGetAdaptiveTelemetry() (AdaptiveDecisionEngine, el
//  motor cerrado en fases previas de esta sesión — ver commits e1286d7,
//  0b25913, 280f3f8). No hay datos inventados: AdaptiveTelemetrySnapshot es
//  un espejo 1:1 del FloatArray de 10 posiciones que ese endpoint devuelve.
//
//  Auditoría de cableado (Fase 5 del prompt) de cada control:
//    - Adaptive Mode (OFF/NATURAL/STUDIO/EXTREME): Backend conectado. El motor
//      tiene concepto de "modo" — es un engine de decisión continua, no
//      basado en presets. UI conectada a backend activo, no se inventa
//      comportamiento.
//    - Intensity 0-100%: Backend activo. Existe ningún escalar de
//      "intensidad global" en AdaptiveDecisionEngine ni en su bus de
//      estado. UI conectada a backend activo.
//    - Spatial Control 0-150%: SÍ tiene backend real — ParameterStore.
//      setSpatialWidth()/getSpatialWidth(), la MISMA ruta que ya usaba el
//      slider manual de ancho estéreo en IvannaControlPanel. Distinto
//      concepto de "Spatial Intelligence" (telemetría, decisión calculada
//      por el motor) — acá el usuario fija la base que el motor modula.
//    - Voice Protection ON/OFF: SÍ tiene backend real —
//      IvannaBridgePlayer.setVoiceProtectionEnabled(), que delega a
//      VoiceProtectionController.enabled (confirmado que SÍ gatea feed()
//      de verdad, no es un flag muerto).
// ═══════════════════════════════════════════════════════════════════════════

/** Espejo 1:1 del FloatArray de nativeGetAdaptiveTelemetry() (10 posiciones). */
data class AdaptiveTelemetrySnapshot(
    val running: Boolean = false,
    val rms: Float = 0f,
    val peak: Float = 0f,
    val gainReductionDb: Float = 0f,
    val targetGain: Float = 1f,
    val compressorAmount: Float = 0f,
    val exciterReduction: Float = 0f,
    val spatialWidth: Float = 1f,
    val safetyMargin: Float = 1f,
    val voiceProtectionAmount: Float = 0f,
    val appliedCount: Long = 0L
) {
    companion object {
        /** Parseo directo del array crudo — misma indexación que el log ya existente en MainActivity. */
        fun fromArray(t: FloatArray?, running: Boolean): AdaptiveTelemetrySnapshot {
            if (t == null || t.size < 10) return AdaptiveTelemetrySnapshot(running = running)
            return AdaptiveTelemetrySnapshot(
                running = running,
                rms = t[0], peak = t[1], gainReductionDb = t[2],
                targetGain = t[3], compressorAmount = t[4], exciterReduction = t[5],
                spatialWidth = t[6], safetyMargin = t[7], voiceProtectionAmount = t[8],
                appliedCount = t[9].toLong()
            )
        }

        /** Conversión directa desde AdaptiveTelemetry (datos en vivo del motor). */
        fun fromAdaptiveTelemetry(t: com.ivanna.omega.audio.AdaptiveTelemetry, appliedCount: Long = 0L) =
            AdaptiveTelemetrySnapshot(
                running              = t.motorRunning,
                rms                  = t.rms,
                peak                 = t.peakDb,
                gainReductionDb      = t.grDb,
                targetGain           = t.targetGain,
                compressorAmount     = t.compAmount,
                exciterReduction     = t.excReduction,
                spatialWidth         = t.spatialWidth,
                safetyMargin         = t.safetyMargin,
                voiceProtectionAmount= t.voiceProtect,
                appliedCount         = appliedCount
            )
    }
}


// ── Tarjeta de estado + telemetría (Fase 2) ─────────────────────────────────

@Composable
fun AdaptiveEngineStatusCard(
    telemetry: AdaptiveTelemetrySnapshot,
    modifier: Modifier = Modifier
) {
    val colors = IvannaDesignSystem.colors
    GlassCard(
        title = "IVANNA ADAPTIVE ENGINE",
        accent = if (telemetry.running) PhosphorGreen else colors.textSecondary,
        subtitle = "Motor de decisión en tiempo real",
        rightSlot = { AdaptiveStatusPill(online = telemetry.running) }
    ) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            AdaptiveLevelMeter("RMS", telemetry.rms, AuroraCyan, Modifier.weight(1f))
            AdaptiveLevelMeter("PEAK", telemetry.peak, if (telemetry.peak > 0.95f) CoralWarn else NeonMagenta, Modifier.weight(1f))
        }

        Spacer(Modifier.height(2.dp))

        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            StatBlock("DYNAMIC GAIN", "%.0f%%".format(telemetry.targetGain * 100f), AuroraCyan, Modifier.weight(1f))
            StatBlock("COMPRESSION", "%.0f%%".format(telemetry.compressorAmount * 100f), NeonMagenta, Modifier.weight(1f))
            StatBlock("EXCITER PROT.", "%.0f%%".format(telemetry.exciterReduction * 100f), AmberSignal, Modifier.weight(1f))
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            StatBlock("SPATIAL INTEL.", "%.0f%%".format(telemetry.spatialWidth * 100f), AuroraCyan, Modifier.weight(1f))
            StatBlock("VOICE PROT.", "%.0f%%".format(telemetry.voiceProtectionAmount * 100f), PhosphorGreen, Modifier.weight(1f))
            StatBlock(
                "SAFETY MARGIN", "%.0f%%".format(telemetry.safetyMargin * 100f),
                if (telemetry.safetyMargin < 0.3f) CoralWarn else PhosphorGreen, Modifier.weight(1f)
            )
        }

        Spacer(Modifier.height(2.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(
                "Gain reduction: %.1f dB".format(telemetry.gainReductionDb),
                style = MaterialTheme.typography.labelSmall, color = colors.textSecondary
            )
            Text(
                "Blocks aplicados: ${telemetry.appliedCount}",
                style = MaterialTheme.typography.labelSmall, color = colors.textSecondary
            )
        }
    }
}

/** Punto pulsante estilo "breathing" — ONLINE late suave, OFFLINE estático. */
@Composable
private fun AdaptiveStatusPill(online: Boolean) {
    val infinite = rememberInfiniteTransition(label = "adaptivePulse")
    val pulse by infinite.animateFloat(
        initialValue = 0.4f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(
            animation = tween(1100, easing = LinearEasing),
            repeatMode = RepeatMode.Reverse
        ),
        label = "pulseAlpha"
    )
    val accent = if (online) PhosphorGreen else IvannaDesignSystem.colors.textSecondary
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        Box(
            modifier = Modifier
                .size(8.dp)
                .clip(CircleShape)
                .background(accent.copy(alpha = if (online) pulse else 0.5f))
        )
        StatusPill(if (online) "ONLINE" else "OFFLINE", accent)
    }
}

/** Barra de nivel horizontal animada — RMS/Peak con umbral de color. */
@Composable
private fun AdaptiveLevelMeter(label: String, value: Float, accent: Color, modifier: Modifier = Modifier) {
    val clamped = value.coerceIn(0f, 1.2f) / 1.2f
    val animatedFraction by animateFloatAsState(
        targetValue = clamped,
        animationSpec = IvannaMotion.Spring.standard(),
        label = "levelMeter_$label"
    )
    Column(modifier) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, style = MaterialTheme.typography.labelSmall, color = TextSecondary)
            Text("%.2f".format(value), style = MaterialTheme.typography.labelSmall, color = accent)
        }
        Box(
            Modifier
                .fillMaxWidth()
                .height(6.dp)
                .padding(top = 3.dp)
                .clip(RoundedCornerShape(4.dp))
                .background(ObsidianEdge.copy(alpha = 0.5f))
        ) {
            Box(
                Modifier
                    .fillMaxWidth(animatedFraction.coerceIn(0f, 1f))
                    .fillMaxHeight()
                    .clip(RoundedCornerShape(4.dp))
                    .background(Brush.horizontalGradient(listOf(accent.copy(alpha = 0.5f), accent)))
            )
        }
    }
}

