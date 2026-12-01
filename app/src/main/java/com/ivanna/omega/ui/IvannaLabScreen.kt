package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.audio.IvannaLabMonitor
import com.ivanna.omega.ui.theme.*

// Paleta realineada con IvannaTheme Aurora Obsidiana v3.0 (nombres intactos):
// fondos gris plano → obsidiana azul; semáforo de alertas → tonos del tema
// (PhosphorGreen/AmberSignal/CoralWarn) para coherencia con el resto de la app.

// Umbrales de alerta pedidos en el brief: THD>1% = rojo, SNR<60dB = amarillo.
private fun thdColor(thd: Float) = when {
    thd < 0f -> IvannaColors().textSecondary
    thd > 1f -> CoralWarn
    thd > 0.3f -> AmberSignal
    else -> PhosphorGreen
}
private fun snrColor(snr: Float) = when {
    snr < 0f && snr != -1f -> PhosphorGreen
    snr == -1f -> IvannaColors().textSecondary
    snr < 60f -> AmberSignal
    else -> PhosphorGreen
}

@Composable
fun IvannaLabScreen(modifier: Modifier = Modifier) {
    val haptics = LocalHapticFeedback.current
    val medirSource = remember { MutableInteractionSource() }
    val medirScale = IvannaMotion.rememberPressScale(IvannaMotion.rememberIvannaPressed(medirSource))
    val snapshot by IvannaLabMonitor.snapshot.collectAsState()
    val autoActive by IvannaLabMonitor.autoMeasureActive.collectAsState()

    Column(
        // Fase 2: scroll para que quepa el panel CMA-ES re-hospedado abajo.
        modifier = modifier.fillMaxSize().background(ObsidianVoid).padding(16.dp)
            .verticalScroll(rememberScrollState())
    ) {
        Text("IVANNA LAB", color = AuroraCyan, style = IvannaType.SectionTitle, fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp)
        Text("THD · IMD · LUFS · SNR · Peak · True Peak", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
        Spacer(Modifier.height(16.dp))

        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Button(
                onClick = { with(IvannaMotion) { haptics.ivannaTick() }; IvannaLabMonitor.measureNow() },
                colors = IvannaComponents.primaryButtonColors(),
                interactionSource = medirSource,
                modifier = with(IvannaMotion) { Modifier.weight(1f).ivannaPressScale(medirScale) },
                shape = RoundedCornerShape(10.dp)
            ) { Text("MEDIR AHORA", fontWeight = FontWeight.Bold, style = IvannaType.ControlLabel) }

            OutlinedButton(
                onClick = { with(IvannaMotion) { haptics.ivannaTick() }; IvannaLabMonitor.resetAndStart() },
                shape = RoundedCornerShape(10.dp)
            ) { Text("RESET", style = IvannaType.ControlLabel) }
        }

        Spacer(Modifier.height(10.dp))
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("Auto-medición cada 30s", color = TextPrimary, style = IvannaType.BodySmall, modifier = Modifier.weight(1f))
            Switch(
                checked = autoActive,
                colors = IvannaComponents.switchColors(),
                onCheckedChange = { on ->
                    if (on) IvannaLabMonitor.startAutoMeasure() else IvannaLabMonitor.stopAutoMeasure()
                }
            )
            PlainLabelBlock(spec = FusedControlSpecs.labAutoMeasure)
        }
            // Señalización magistral: etiqueta llana del interruptor.
            PlainLabelBlock(spec = FusedControlSpecs.labAutoMeasure)

        Spacer(Modifier.height(20.dp))

        if (snapshot == null) {
            Text("Sin mediciones todavía — pulsa MEDIR AHORA o activa auto-medición.",
                color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.ControlLabel)
        } else {
            val s = snapshot!!
            LabMetricRow("THD", s.thd, "%", thdColor(s.thd))
            LabMetricRow("IMD", s.imd, "%", TextPrimary)
            LabMetricRow("LUFS Integrado", s.lufs, "LUFS", TextPrimary)
            LabMetricRow("Rango Dinámico (LU)", s.luRange, "LU", TextPrimary)
            LabMetricRow("SNR", s.snr, "dB", snrColor(s.snr))
            LabMetricRow("Peak", s.peak, "dBFS", TextPrimary)
            LabMetricRow("True Peak", s.truepeak, "dBTP", TextPrimary)

            Spacer(Modifier.height(16.dp))
            if (s.report.isNotBlank()) {
                Column(
                    Modifier.fillMaxWidth().border(1.dp, ObsidianEdge, RoundedCornerShape(10.dp))
                        .background(ObsidianSoft, RoundedCornerShape(10.dp)).padding(12.dp)
                ) {
                    Text("REPORTE", color = AuroraCyan, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                    Spacer(Modifier.height(6.dp))
                    Text(s.report, color = TextSecondary, style = IvannaType.MicroLabel, lineHeight = 15.sp)
                }
            }
        }

        // ── EQ evolutivo CMA-ES (Fase 2: re-hospedado aquí) ───────────────
        // Antes solo BrainScreen lo usaba (huérfana borrada): el panel es el
        // monitor del ecualizador FIR evolutivo de 512 bandas — su sitio es
        // el laboratorio, junto a las mediciones de la cadena.
        Spacer(Modifier.height(16.dp))
        Text("EQ EVOLUTIVO · CMA-ES", color = AuroraCyan, style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
        Spacer(Modifier.height(6.dp))
        Text(
            "El motor genoma evolutivo (LM-CMA-ES) prueba muchas soluciones y se " +
                "queda con la mejor. El paso σ es la distancia de mutación por " +
                "generación: menor valor = calibración de mayor precisión.",
            color = TextSecondary, style = IvannaType.MicroLabel, lineHeight = 15.sp
        )
        Spacer(Modifier.height(8.dp))
        CmaEsFitnessPanel()
    }
}

@Composable
private fun LabMetricRow(label: String, value: Float, unit: String, color: Color) {
    Row(
        Modifier.fillMaxWidth().padding(vertical = 4.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = TextSecondary, style = IvannaType.BodySmall)
        Text(
            if (value == -1f) "—" else "%.2f %s".format(value, unit),
            color = color, style = IvannaType.Body, fontWeight = FontWeight.Bold
        )
    }
}
