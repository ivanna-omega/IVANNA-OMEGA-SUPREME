package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.audio.ActiveRoute
import com.ivanna.omega.audio.BridgeStartHandshake
import com.ivanna.omega.audio.LevelsSource
import com.ivanna.omega.audio.MetricFreshness
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.ui.theme.AmberSignal
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.GlassHighlight
import com.ivanna.omega.ui.theme.NeonMagenta
import com.ivanna.omega.ui.theme.ObsidianEdge
import com.ivanna.omega.ui.theme.ObsidianGlass
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.PhosphorGreen
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * F4a (v2.5.512) — etiqueta de ruta activa para el panel ENGINE.
 * Ruta B solo con beacon válido (PROCESSING = procesando bloques,
 * ENABLED_IDLE = insertado, en espera); un efecto registrado pero mudo
 * jamás se anuncia como Ruta B.
 */
private fun routeLabel(metrics: OmegaMetrics): String = when (metrics.activeRoute) {
    ActiveRoute.UNKNOWN -> "—"
    ActiveRoute.NONE -> "Ninguna"
    ActiveRoute.ROUTE_A -> "A · motor/captura"
    ActiveRoute.ROUTE_B -> if (metrics.routeBProcessing) "B · procesando" else "B · en espera"
    ActiveRoute.BOTH -> "A + B"
}

private fun routeColor(metrics: OmegaMetrics): Color = when (metrics.activeRoute) {
    ActiveRoute.ROUTE_B -> PhosphorGreen
    ActiveRoute.ROUTE_A -> AuroraCyan
    ActiveRoute.BOTH -> AmberSignal
    else -> TextSecondary
}

/**
 * F4a — línea de niveles con fuente y frescura. FRESH muestra el valor
 * real con su fuente; STALE muestra los últimos conocidos como
 * desactualizados, con su edad; UNAVAILABLE dice "sin datos" (nunca 0).
 * La latencia NO se incluye aquí: no hay fuente de latencia del daemon
 * (GET_STATUS no la trae) y no se finge.
 */
private fun levelsLine(metrics: OmegaMetrics): String {
    val source = when (metrics.levelsSource) {
        LevelsSource.ROUTE_B -> "Ruta B · efecto"
        LevelsSource.ROUTE_A -> "Ruta A · motor/captura"
        LevelsSource.NONE -> null
    }
    // 2.5.531 (BOTH por foco): con las dos rutas vivas, la etiqueta dice
    // cuál se muestra («mostrando B»); «vía espejo» cuando los niveles
    // vienen del espejo del daemon (GET_TELEMETRY), no del puente nativo.
    val shown = if (metrics.activeRoute == ActiveRoute.BOTH && source != null) {
        "Ruta A + B · mostrando " + if (metrics.levelsSource == LevelsSource.ROUTE_B) "B" else "A"
    } else source
    val mirror = if (metrics.levelsViaMirror) " · vía espejo" else ""
    return when (metrics.levelsFreshness) {
        MetricFreshness.FRESH -> {
            val rms = metrics.rmsLevel
            val peak = metrics.peakLevel
            "Niveles: RMS %.3f · Peak %.3f (%s%s)".format(rms, peak, shown ?: "—", mirror)
        }
        MetricFreshness.STALE -> {
            val ageS = (metrics.levelsAgeMs ?: 0L) / 1000L
            "Niveles desactualizados · hace ${ageS}s (últimos: RMS %.3f · Peak %.3f, %s%s)".format(
                metrics.rmsLevel, metrics.peakLevel, shown ?: "—", mirror
            )
        }
        MetricFreshness.UNAVAILABLE -> "Niveles: sin datos (sin fuente viva)"
    }
}

/** F4a — estado de sesión del daemon (GET_STATUS) cuando Ruta B confirma. */
private fun daemonLine(metrics: OmegaMetrics): String {
    val evidence = when (metrics.routeBEvidenceFreshness) {
        MetricFreshness.FRESH -> "evidencia hace ${((metrics.routeBEvidenceAgeMs ?: 0L) / 1000L)}s"
        MetricFreshness.STALE -> "evidencia desactualizada · hace ${((metrics.routeBEvidenceAgeMs ?: 0L) / 1000L)}s"
        MetricFreshness.UNAVAILABLE -> "sin evidencia del daemon"
    }
    val session = metrics.daemonSessionPackage.takeIf { it.isNotBlank() } ?: "—"
    return "Daemon: gen ${metrics.daemonSnapshotGeneration} · frames ${metrics.daemonProcessedFrames} · " +
        "${metrics.daemonStatus} · sesión $session · $evidence"
}

@Composable
fun EngineStatusCard(
    metrics: OmegaMetrics,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(18.dp))
            .background(Brush.verticalGradient(listOf(ObsidianGlass, ObsidianSoft.copy(alpha = 0.9f))))
            .border(1.dp, AuroraCyan.copy(alpha = 0.35f), RoundedCornerShape(18.dp))
            .border(1.dp, GlassHighlight, RoundedCornerShape(topStart = 18.dp, topEnd = 18.dp))
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Text(
            "IVANNA OMEGA ENGINE",
            style = MaterialTheme.typography.titleMedium,
            color = TextPrimary,
            fontWeight = FontWeight.Bold
        )
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            StatusLine("DSP", if (metrics.dspActive) "ACTIVE" else "STANDBY", if (metrics.dspActive) PhosphorGreen else AmberSignal)
            Text(if (metrics.activeCodec != "—") "${metrics.activeCodec} · ${metrics.sampleRate / 1000}kHz" else "${metrics.sampleRate / 1000}kHz", style = MaterialTheme.typography.labelLarge, color = AuroraCyan)
        }
        // F4a (v2.5.512) — ruta activa inequívoca + fuente y frescura de
        // los niveles. La Ruta B solo se anuncia cuando el beacon la
        // confirma (RouteArbiter/DSPBridge.effectState), nunca por mero
        // registro del efecto. Los niveles NUNCA se fingen: sin fuente son
        // "sin datos", congelados son "desactualizados · hace Xs".
        DividerGlow()
        Text("RUTA ACTIVA", style = MaterialTheme.typography.labelMedium, color = NeonMagenta, fontWeight = FontWeight.Bold)
        StatusLine("RUTA", routeLabel(metrics), routeColor(metrics))
        Text(
            levelsLine(metrics),
            style = MaterialTheme.typography.bodySmall,
            color = TextSecondary
        )
        if (metrics.routeBConfirmed) {
            Text(
                daemonLine(metrics),
                style = MaterialTheme.typography.bodySmall,
                color = TextSecondary
            )
        }
        // 2.5.531: estado EFECTIVO reconciliado con el daemon (lo que el
        // motor corre de verdad, no lo que dice el perfil). Solo se muestra
        // —con insignia de origen («por socket» / «por el cerebro»)— cuando
        // difiere del último push del panel; si el daemon aún no lo publicó,
        // no se inventa nada (la fila no aparece).
        val effOrbe = metrics.effectiveOrbeAmount
        val effHolos = metrics.effectiveHolosAmount
        if (effOrbe != null && effHolos != null && metrics.effectiveDiffersFromProfile) {
            Text(
                "Efectivo: ORBE %.2f · HOLOS %.2f · ${metrics.effectiveOrigin}".format(effOrbe, effHolos),
                style = MaterialTheme.typography.bodySmall,
                color = AmberSignal
            )
        }
        // 2.5.531 [BRIDGE_START]: bloque compacto del arranque del puente
        // (la sección completa con los cinco pasos vive en «Salud del
        // sistema» / NeonProfilerPanel).
        DividerGlow()
        Text("PUENTE · ARRANQUE", style = MaterialTheme.typography.labelMedium, color = NeonMagenta, fontWeight = FontWeight.Bold)
        BridgeStartLine()
        // v2.5.530: latencia y carga DSP SOLO con fuente real; sin fuente,
        // "no disponible", nunca 0.0ms / 0% fingidos. La latencia real la
        // publica PlaybackCaptureService (updateRefinedTelemetry) y la
        // bandera latencyAvailable lo confirma; la carga DSP real viene
        // del mismo sitio (AudioThreadBudgetGuard). cpuPercent nunca se
        // publica en el flujo compartido, así que no es fuente válida.
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(
                if (!metrics.latencyAvailable) "Latency: no disponible"
                else if (metrics.jitterMs > 0.05f) "Latency: %.1fms (±%.1fms)".format(metrics.latencyMs, metrics.jitterMs)
                else "Latency: %.1fms".format(metrics.latencyMs),
                style = MaterialTheme.typography.labelMedium, color = TextSecondary
            )
            Text(
                if (!metrics.dspLoadAvailable) "DSP Load: no disponible"
                else "DSP Load: %.0f%%".format(if (metrics.dspLoadPercent > 0f) metrics.dspLoadPercent else metrics.cpuPercent),
                style = MaterialTheme.typography.labelMedium, color = AmberSignal
            )
        }
        DividerGlow()
        Text("AI ANALYSIS", style = MaterialTheme.typography.labelMedium, color = NeonMagenta, fontWeight = FontWeight.Bold)
        // v2.5.530: el género NPE viene de Ruta A (IvannaNpeEngine /
        // AudioPipeline); sin fuente de niveles viva (levelsSource NONE)
        // un género guardado sería rancio de otra sesión (p. ej. en
        // Ruta B con YouTube Music), así que no se muestra.
        // 2.5.531: el gate es la RUTA QUE ALIMENTA EL NPE (A o A+B), no
        // cualquier levelsSource: en Ruta B sola el género guardado es de
        // otra sesión y no se muestra («Sin clasificación todavía»).
        Text(
            if ((metrics.activeRoute != ActiveRoute.ROUTE_A && metrics.activeRoute != ActiveRoute.BOTH) || metrics.yamnetCategory.isBlank() || metrics.yamnetCategory == "—") "Sin clasificación todavía"
            else "${metrics.yamnetCategory}  ·  %.0f%% confidence".format(metrics.yamnetConfidence * 100f),
            style = MaterialTheme.typography.bodySmall,
            color = TextSecondary
        )
        DividerGlow()
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Column {
                Text("SPATIAL", style = MaterialTheme.typography.labelMedium, color = AuroraCyan, fontWeight = FontWeight.Bold)
                StatusLine("HRTF", if (metrics.hrtfActive) "ON" else "OFF", if (metrics.hrtfActive) PhosphorGreen else AmberSignal)
            }
            Text("Width: %.0f%%".format(metrics.spatialWidth * 100f), style = MaterialTheme.typography.labelLarge, color = AuroraCyan)
        }
        // 4D: ruta de salida detectada por AudioRoutingManager
        if (metrics.audioRoute != "—") {
            DividerGlow()
            StatusLine("OUTPUT", metrics.audioRoute, when (metrics.audioRoute) {
                "USB-DAC"   -> PhosphorGreen
                "Bluetooth" -> AuroraCyan
                "Headphone" -> AmberSignal
                else        -> TextSecondary
            })
        }
    }
}

/** 2.5.531 [BRIDGE_START] — línea compacta del arranque del puente. */
@Composable
private fun BridgeStartLine() {
    val bridge by BridgeStartHandshake.snapshot.collectAsState()
    Text(
        when {
            bridge.bridgeAlive -> "Puente vivo" + (bridge.lastBridgeReadAgeMs?.let { " · última lectura hace ${it} ms" } ?: "")
            bridge.bridgeStarted == null -> "Puente: sin dato aún"
            else -> "Puente muerto · reintentos ${bridge.retryAttempts}/${bridge.maxRetries}"
        },
        style = MaterialTheme.typography.bodySmall,
        color = if (bridge.bridgeAlive) PhosphorGreen else AmberSignal
    )
}

@Composable
private fun StatusLine(label: String, value: String, accent: Color) {
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        Text("$label:", style = MaterialTheme.typography.labelMedium, color = TextSecondary)
        Box(Modifier.size(8.dp).clip(CircleShape).background(accent))
        Text(value, style = MaterialTheme.typography.labelLarge, color = accent, fontWeight = FontWeight.Bold)
    }
}

@Composable
private fun DividerGlow() {
    Spacer(
        Modifier
            .fillMaxWidth()
            .height(1.dp)
            .background(Brush.horizontalGradient(listOf(Color.Transparent, ObsidianEdge, Color.Transparent)))
    )
}
