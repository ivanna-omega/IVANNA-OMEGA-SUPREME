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
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.CanonicalRanges
import com.ivanna.omega.ui.theme.*
import com.ivanna.omega.ui.FusedControlSpecs
import com.ivanna.omega.ui.PlainLabelBlock
import kotlin.math.*

@Composable
fun OemSpatialScreen(
    state: OemState,
    expertMode: Boolean,
    onBack: () -> Unit,
    onSetWidth: (Float) -> Unit,
    onSetAngle: (Float) -> Unit,
    onSetHrtfEnabled: (Boolean) -> Unit = {},
    onSafFeedback: (Int, Boolean) -> Unit = { _, _ -> },
    onSafReset: () -> Unit = {},
) {
    val haptics = LocalHapticFeedback.current
    val safPlusSource = remember { MutableInteractionSource() }
    val safPlusScale = IvannaMotion.rememberPressScale(IvannaMotion.rememberIvannaPressed(safPlusSource))
    val safResetSource = remember { MutableInteractionSource() }
    val safResetScale = IvannaMotion.rememberPressScale(IvannaMotion.rememberIvannaPressed(safResetSource))
    Column(
        Modifier.fillMaxSize().background(ObsidianVoid)
            .windowInsetsPadding(WindowInsets.systemBars)
    ) {
        // Header
        Row(Modifier.fillMaxWidth().background(ObsidianSoft).padding(14.dp),
            verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            IconButton(onClick = onBack, modifier = Modifier.size(32.dp)) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, null, tint = AuroraCyan)
            }
            Column(Modifier.weight(1f)) {
                Text("AUDIO ESPACIAL", color = AuroraCyan, fontWeight = FontWeight.ExtraBold,
                    style = IvannaType.ControlLabel, letterSpacing = 1.5.sp)
                Text("HRTF · SOFA · Binaural 3D", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel)
            }
            Box(Modifier.size(8.dp).clip(CircleShape)
                .background(if (state.hrtfReady) PhosphorGreen else AmberSignal))
        }

        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)) {

            // HRTF Status Card
            OemCard(Modifier.fillMaxWidth()) {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically) {
                    Text("HRTF · SOFA", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                        fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                    // FIX Fase 2: el chip conmutaba con !hrtfReady (listo) en vez
                    // de !hrtfOn (encendido): tocarlo con el motor listo lo
                    // APAGABA cuando el usuario creía encenderlo, y viceversa.
                    // Ahora conmuta el encendido real; "LISTO" solo dice que el
                    // motor lo tiene cargado, no que esté sonando.
                    Surface(shape = RoundedCornerShape(4.dp),
                        modifier = Modifier.clickable { with(IvannaMotion) { haptics.ivannaTick() }; onSetHrtfEnabled(!state.hrtfOn) },
                        color = if (state.hrtfOn) PhosphorGreen.copy(0.15f) else if (state.hrtfReady) AuroraCyan.copy(0.15f) else CoralWarn.copy(0.15f)) {
                        Text(
                            if (state.hrtfOn) "ENCENDIDO ✓" else if (state.hrtfReady) "LISTO · APAGADO" else "NO INICIALIZADO",
                            color = if (state.hrtfOn) PhosphorGreen else if (state.hrtfReady) AuroraCyan else CoralWarn,
                            style = IvannaType.MicroLabel, fontWeight = FontWeight.Bold,
                            modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp)
                        )
                    }
                }
                // Señalización magistral: etiqueta llana del chip HRTF.
                PlainLabelBlock(spec = FusedControlSpecs.oemHrtf)
                Spacer(Modifier.height(8.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                    Column(Modifier.weight(1f)) {
                        TelRow("Sujeto activo", state.hrtfSubject, AuroraCyan)
                        TelRow("Dataset", "CIPIC/KEMAR", TextSecondary)
                        TelRow("Formato", "IHR1 precalculado", TextSecondary)
                        TelRow("Interpolación", "VBAP lineal", TextSecondary)
                    }
                    Column(Modifier.weight(1f)) {
                        TelRow("Error ITD", "< 13.5 µs", PhosphorGreen)
                        TelRow("Error ILD", "< 0.7 dB", PhosphorGreen)
                        TelRow("Interp error", "< 0.4 dB", PhosphorGreen)
                        TelRow("Ancho actual", "${"%.2f".format(state.spatialWidth)}", AuroraCyan)
                    }
                }
                OemGlossaryNote(
                    "HRTF = cómo tu cabeza y tus orejas cambian el sonido según de dónde viene (sonido 3D con audífonos) · " +
                    "SOFA = el archivo que guarda mediciones de HRTF de cabezas reales · " +
                    "ITD / ILD = la diferencia de tiempo / de volumen entre tus dos oídos: así sabes de dónde viene un sonido · " +
                    "VBAP = repartir el sonido entre bocinas virtuales según su dirección."
                )
            }

            // 3D Position Map
            OemCard(Modifier.fillMaxWidth()) {
                Text("MAPA DE POSICIÓN 3D", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                    fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                Spacer(Modifier.height(8.dp))
                Box(Modifier.fillMaxWidth().height(160.dp), contentAlignment = Alignment.Center) {
                    androidx.compose.foundation.Canvas(Modifier.size(150.dp)) {
                        drawSpatialMap(state.spatialWidth)
                    }
                    Text("FRENTE", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                        modifier = Modifier.align(Alignment.TopCenter).offset(y = 4.dp))
                    Text("IZQ", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                        modifier = Modifier.align(Alignment.CenterStart).offset(x = 4.dp))
                    Text("DER", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                        modifier = Modifier.align(Alignment.CenterEnd).offset(x = (-4).dp))
                }
            }

            // Spatial Controls
            OemCard(Modifier.fillMaxWidth()) {
                Text("CONTROLES ESPACIALES", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                    fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                Spacer(Modifier.height(8.dp))
                // LEGACY (Fase 2 UI, mapa §B.2): Anchura y Ángulo duplican
                // FUSIÓN · ORBE; el toggle HRTF duplica el modo Audífonos.
                com.ivanna.omega.ui.LegacyBanner("FUSIÓN · ORBE (FusedOperatorsScreen)")

                var width by remember { mutableFloatStateOf(state.spatialWidth.coerceIn(0f, 2f)) }
                OemSliderRow("Anchura espacial", width, 0f, 2f, "${"%.2f".format(width)}×", spec = FusedControlSpecs.oemWidth) {
                    width = it; onSetWidth(it)
                }
                PlainLabelBlock(spec = FusedControlSpecs.oemWidth)

                if (expertMode) {
                    // FIX Fase 2: el ángulo empezaba en 0° local aunque el motor
                    // tuviera otro: se lee del motor (nativeGetSpatialAngleRad)
                    // y, si no hay lectura, del valor guardado en grados.
                    val ctx = androidx.compose.ui.platform.LocalContext.current
                    var angle by remember {
                        mutableFloatStateOf(readSavedAngleDeg(ctx))
                    }
                    OemSliderRow("Ángulo (°)", angle, CanonicalRanges.binauralAzimuthDeg.start, CanonicalRanges.binauralAzimuthDeg.endInclusive, "${"%.0f".format(angle)}°", spec = FusedControlSpecs.oemAngle) {
                        angle = it; onSetAngle(it)
                    }
                PlainLabelBlock(spec = FusedControlSpecs.oemAngle)
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedButton(onClick = { with(IvannaMotion) { haptics.ivannaTick() }; onSafFeedback(0, true) },
                            modifier = with(IvannaMotion) { Modifier.weight(1f).ivannaPressScale(safPlusScale) },
                            interactionSource = safPlusSource) {
                            Text("SAF +", style = IvannaType.MicroLabel, color = PhosphorGreen)
                        }
                        OutlinedButton(onClick = { with(IvannaMotion) { haptics.ivannaTick() }; onSafReset() },
                            modifier = with(IvannaMotion) { Modifier.weight(1f).ivannaPressScale(safResetScale) },
                            interactionSource = safResetSource) {
                            Text("SAF RESET", style = IvannaType.MicroLabel, color = AmberSignal)
                        }
                    }
                }
            }

            // Binaural processing info
            OemCard(Modifier.fillMaxWidth()) {
                Text("PROCESAMIENTO BINAURAL", color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.MicroLabel,
                    fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
                Spacer(Modifier.height(6.dp))
                TelRow("Estado HRTFConvolver", if (state.hrtfReady) "FFT OLA 512pt" else "—", TextSecondary)
                TelRow("Crossfade IR", "32 bloques × 512 = 341ms", TextSecondary)
                TelRow("Precisión twiddle", "double precis. (sin acum.)", PhosphorGreen)
                TelRow("NaN guard FFT", "activo (self-reset)", PhosphorGreen)
                TelRow("memory_order", "release/acquire sincronizado", PhosphorGreen)
                if (!state.hrtfReady) {
                    Spacer(Modifier.height(6.dp))
                    // La calibración Φ_SAF NO inicializa el renderer (lo hace IvannaSpatialManager.init al
                    // arrancar); decirlo mandaba al usuario a un panel que no arregla nada. Se muestra el
                    // motivo real del fallo y se ofrece reintentar.
                    val ctx = androidx.compose.ui.platform.LocalContext.current
                    Surface(shape = RoundedCornerShape(6.dp), color = AmberSignal.copy(0.12f)) {
                        Column(Modifier.padding(10.dp)) {
                            Text(
                                "Renderer HRTF no inicializado: " +
                                    (com.ivanna.omega.spatial.IvannaSpatialManager.initError ?: "inicialización en curso o sin intentar"),
                                color = AmberSignal, style = IvannaType.MicroLabel
                            )
                            TextButton(onClick = { com.ivanna.omega.spatial.IvannaSpatialManager.init(ctx.applicationContext) }) {
                                Text("REINTENTAR", color = AmberSignal, style = IvannaType.MicroLabel)
                            }
                        }
                    }
                }
            }
        }
    }
}

/**
 * Ángulo espacial guardado, en grados. Primero el motor en vivo
 * (nativeGetSpatialAngleRad, protegido: si la lib no cargó devuelve NaN);
 * si no hay lectura, el valor persistido en grados (OemViewModel lo guarda
 * en cada cambio). El default histórico 0.5 de ParameterStore se lee como
 * 0.5°, prácticamente centrado.
 */
private fun readSavedAngleDeg(context: android.content.Context): Float {
    val fromEngine = com.ivanna.omega.core.IvannaNativeLib.guardedNative(Float.NaN) {
        Math.toDegrees(com.ivanna.omega.core.IvannaNativeLib.nativeGetSpatialAngleRad().toDouble()).toFloat()
    }
    if (fromEngine.isFinite()) return fromEngine.coerceIn(-180f, 180f)
    return runCatching { com.ivanna.omega.core.ParameterStore(context).getSpatialAngle() }
        .getOrDefault(0f).takeIf { it.isFinite() }?.coerceIn(-180f, 180f) ?: 0f
}

private fun DrawScope.drawSpatialMap(width: Float) {
    val cx = size.width / 2
    val cy = size.height / 2
    val r = size.minDimension / 2 - 4f
    // Outer ring
    drawCircle(color = ObsidianEdge, radius = r, style = Stroke(1.5f))
    drawCircle(color = ObsidianInset, radius = r * 0.6f, style = Stroke(1f))
    drawCircle(color = ObsidianInset, radius = r * 0.3f, style = Stroke(1f))
    // Crosshairs
    drawLine(ObsidianEdge, start = androidx.compose.ui.geometry.Offset(cx, cy - r),
        end = androidx.compose.ui.geometry.Offset(cx, cy + r), strokeWidth = 1f)
    drawLine(ObsidianEdge, start = androidx.compose.ui.geometry.Offset(cx - r, cy),
        end = androidx.compose.ui.geometry.Offset(cx + r, cy), strokeWidth = 1f)
    // Spatial field ellipse — width > 1 = wider stereo field
    val fieldW = r * 0.7f * width.coerceIn(0.2f, 2f)
    val fieldH = r * 0.45f
    drawOval(color = AuroraCyan.copy(alpha = 0.2f), topLeft = androidx.compose.ui.geometry.Offset(cx - fieldW, cy - fieldH),
        size = androidx.compose.ui.geometry.Size(fieldW * 2, fieldH * 2))
    drawOval(color = AuroraCyan, topLeft = androidx.compose.ui.geometry.Offset(cx - fieldW, cy - fieldH),
        size = androidx.compose.ui.geometry.Size(fieldW * 2, fieldH * 2), style = Stroke(1.5f))
    // Listener dot
    drawCircle(color = PhosphorGreen, radius = 5f,
        center = androidx.compose.ui.geometry.Offset(cx, cy))
}
