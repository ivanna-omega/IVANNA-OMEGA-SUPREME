package com.ivanna.omega.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.audio.RouteLifecycle
import com.ivanna.omega.audio.RouteSelection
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
 * F4b (v2.5.512, Lote 6) — Selector de ruta AUTO / Ruta A / Ruta B.
 *
 * Vive en la pantalla principal (CONTROL), justo encima del panel
 * ENGINE de métricas: una activa = la otra desactivada por completo,
 * con el panel de métricas siempre funcionando (Lote 5).
 *
 * - AUTO: comportamiento actual — el árbitro decide por beacon; la
 *   captura en modo delta cuando el módulo procesa.
 * - Ruta A: sin attach de omega a ninguna sesión + captura encendida.
 *   Arrancar la captura exige el consentimiento de MediaProjection:
 *   al tocar Ruta A aparece el diálogo del sistema.
 * - Ruta B: captura apagada + attach de omega activo (el watchdog lo
 *   acopla al aparecer la sesión de música descubierta por el daemon).
 *
 * Los botones se deshabilitan mientras el cambio está en curso
 * (STARTING/STOPPING) para no apilar applies; el motor además
 * serializa y cancela el apply anterior. El estado (lifecycle +
 * detalle) es la verdad del selector, no un deseo: ERROR dice qué
 * falló y que el reintento es tocar de nuevo.
 */
@Composable
fun RouteSelectorCard(
    selection: RouteSelection,
    lifecycle: RouteLifecycle,
    detail: String,
    onSelectRoute: (RouteSelection) -> Unit,
    modifier: Modifier = Modifier
) {
    val busy = lifecycle == RouteLifecycle.STARTING || lifecycle == RouteLifecycle.STOPPING
    val stateColor = when (lifecycle) {
        RouteLifecycle.ACTIVE -> PhosphorGreen
        RouteLifecycle.STARTING, RouteLifecycle.STOPPING -> AmberSignal
        RouteLifecycle.ERROR -> NeonMagenta
        RouteLifecycle.OFF -> TextSecondary
    }
    val stateLabel = when (lifecycle) {
        RouteLifecycle.OFF -> "Sin aplicar"
        RouteLifecycle.STARTING -> "Aplicando…"
        RouteLifecycle.ACTIVE -> "Activa"
        RouteLifecycle.STOPPING -> "Cambiando…"
        RouteLifecycle.ERROR -> "Error"
    }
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
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                "RUTA DE AUDIO",
                style = MaterialTheme.typography.labelMedium,
                color = NeonMagenta,
                fontWeight = FontWeight.Bold
            )
            Text(
                stateLabel,
                style = MaterialTheme.typography.labelMedium,
                color = stateColor,
                fontWeight = FontWeight.Bold
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            RouteOptionButton(
                label = "AUTO",
                selected = selection == RouteSelection.AUTO,
                enabled = !busy,
                onClick = { onSelectRoute(RouteSelection.AUTO) },
                modifier = Modifier.weight(1f)
            )
            RouteOptionButton(
                label = "Ruta A",
                selected = selection == RouteSelection.ROUTE_A,
                enabled = !busy,
                onClick = { onSelectRoute(RouteSelection.ROUTE_A) },
                modifier = Modifier.weight(1f)
            )
            RouteOptionButton(
                label = "Ruta B",
                selected = selection == RouteSelection.ROUTE_B,
                enabled = !busy,
                onClick = { onSelectRoute(RouteSelection.ROUTE_B) },
                modifier = Modifier.weight(1f)
            )
        }
        PlainLabelBlock(spec = FusedControlSpecs.routeSelector)
        Text(
            when (selection) {
                RouteSelection.AUTO -> "AUTO: el árbitro decide por beacon; captura en delta si el módulo procesa."
                RouteSelection.ROUTE_A -> "Ruta A: solo captura del sistema, sin efecto omega en ninguna sesión."
                RouteSelection.ROUTE_B -> "Ruta B: solo efecto global omega, captura apagada."
            },
            style = MaterialTheme.typography.bodySmall,
            color = TextSecondary
        )
        if (detail.isNotBlank()) {
            Text(
                detail,
                style = MaterialTheme.typography.bodySmall,
                color = if (lifecycle == RouteLifecycle.ERROR) NeonMagenta else TextPrimary
            )
        }
    }
}

@Composable
private fun RouteOptionButton(
    label: String,
    selected: Boolean,
    enabled: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    Button(
        onClick = onClick,
        enabled = enabled,
        modifier = modifier,
        colors = ButtonDefaults.buttonColors(
            containerColor = if (selected) AuroraCyan else Color.Transparent,
            contentColor = if (selected) Color.Black else TextPrimary,
            disabledContainerColor = ObsidianEdge.copy(alpha = 0.4f),
            disabledContentColor = TextSecondary
        ),
        border = if (selected) null else BorderStroke(1.dp, AuroraCyan.copy(alpha = 0.5f)),
        shape = RoundedCornerShape(12.dp)
    ) {
        Text(
            label,
            style = MaterialTheme.typography.labelLarge,
            fontWeight = if (selected) FontWeight.Bold else FontWeight.Normal
        )
    }
}
