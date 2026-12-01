package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
// v2.5.448: NO importar androidx.compose.material3.Slider — el contrato
// SAFMUS (scripts/check_safmus_transversal_wiring.py) prohíbe el Slider
// directo de Material3 en este paquete. Se usa el wrapper compartido
// `Slider` de SafmusComposeSlider.kt (mismo paquete, sin import), que
// sanea los valores con SafmusUniversalKernel.sanitizeControlValue.
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.core.Ivanna4DNative
import com.ivanna.omega.core.IvannaNativeLib
import com.ivanna.omega.spatial.WfsCalibrationManager
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.GlassOutline
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.IvannaComponents
import com.ivanna.omega.ui.theme.IvannaDesignSystem
import com.ivanna.omega.ui.theme.IvannaMotion
import com.ivanna.omega.ui.theme.IvannaMotion.ivannaPressScale
import com.ivanna.omega.ui.theme.IvannaMotion.ivannaTick
import com.ivanna.omega.ui.theme.IvannaType
import java.util.Locale

/**
 * WFS · CALIBRACIÓN DE SALA — v2.5.448 (refinamiento magistral + sin root).
 *
 * Directiva de Esse (2026-11-15): este sub-entorno no estaba refinado y debe
 * funcionar SIN root. Antes usaba el tema Material por defecto (morado) y el
 * 4D dependía del daemon (Ruta B, root) como vía principal.
 *
 * Ahora:
 * - Tema IVANNA magistral (ObsidianVoid, AuroraCyan, tarjetas ObsidianSoft).
 * - SIN ROOT: la geometría WFS y el 4D se aplican por el motor NATIVO EN
 *   PROCESO (libivanna_omega.so, Ruta A) — que es la vía primaria. El envío
 *   al daemon (SET_4D / Ruta B) queda como refuerzo best-effort, no como
 *   requisito. Al abrir el panel se carga la librería nativa y se restaura
 *   la geometría guardada, así los controles actúan aunque nunca se haya
 *   reproducido audio antes.
 * - Estado honesto: dice si se aplicó en el motor de la app o si solo quedó
 *   guardado (motor no cargado).
 */
@Composable
fun WfsCalibrationPanel() {
    val ctx = LocalContext.current
    var lx by remember { mutableStateOf(WfsCalibrationManager.listenerX) }
    var ly by remember { mutableStateOf(WfsCalibrationManager.listenerY) }
    var lz by remember { mutableStateOf(WfsCalibrationManager.listenerZ) }
    var yaw by remember { mutableStateOf(WfsCalibrationManager.listenerYawDegrees) }
    var nativeReady by remember { mutableStateOf(false) }
    var status by remember {
        mutableStateOf("Ajusta la geometría de escucha. Al soltar un control, IVANNA guarda la posición y la aplica en el motor de la app (sin root).")
    }

    // Al abrir: cargar la librería nativa (en proceso, sin root) y restaurar
    // la geometría guardada, para que los controles actúen desde el primer
    // toque aunque el motor aún no se haya usado en esta sesión.
    LaunchedEffect(Unit) {
        nativeReady = IvannaNativeLib.isLoaded || Ivanna4DNative.isAvailable
        WfsCalibrationManager.restore(ctx)
        lx = WfsCalibrationManager.listenerX
        ly = WfsCalibrationManager.listenerY
        lz = WfsCalibrationManager.listenerZ
        yaw = WfsCalibrationManager.listenerYawDegrees
    }

    fun applyPosition() {
        val sent = WfsCalibrationManager.setListener(ctx, lx, ly, lz, yaw)
        status = if (sent) {
            "Geometría aplicada en el motor de la app (sin root). Esto confirma el envío al motor, no una medición acústica ni una mejora audible automática."
        } else {
            "Motor nativo no cargado: los valores quedaron guardados y se aplicarán cuando el motor arranque. No hace falta root."
        }
    }

    fun fmt(value: Float) = String.format(Locale.getDefault(), "%.2f", value)

    Column(
        Modifier.fillMaxSize().background(ObsidianVoid)
            .verticalScroll(rememberScrollState()).padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // ── Cabecera ───────────────────────────────────────────────────
        Text(
            "WFS · CALIBRACIÓN DE SALA",
            color = AuroraCyan, fontWeight = FontWeight.ExtraBold, style = IvannaType.SectionTitle
        )
        Text(
            "Indica dónde está tu cabeza y hacia dónde miras respecto al conjunto virtual de siete altavoces. Funciona sin root: la geometría se aplica en el motor de la app. WFS solo ofrece el resultado esperado cuando la salida y el sistema de altavoces son compatibles; no convierte unos audífonos estéreo en un arreglo WFS físico.",
            color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.BodySmall
        )
        Text(
            if (nativeReady) "Motor en proceso: LISTO (sin root)" else "Motor en proceso: cargando…",
            color = if (nativeReady) AuroraCyan else IvannaDesignSystem.colors.textSecondary, style = IvannaType.ControlLabel, fontWeight = FontWeight.Bold
        )

        WfsCard("1 · Posición izquierda / derecha", "Oyente X: ${fmt(lx)} m de 0 a 3,5 m") {
            WfsSlider(lx, 0f..3.5f, { lx = it }, { applyPosition() }, spec = FusedControlSpecs.wfsX)
            WfsHelp("Qué hace: mueve el punto de escucha a lo ancho de la sala. Úsalo para corregir si tu asiento queda desplazado del centro. Cuándo sí: asiento descentrado. Cuándo no: si escuchas centrado, déjalo en 1.75 m.")
        }

        WfsCard("2 · Altura del oyente", "Oyente Y: ${fmt(ly)} m de 0 a 3,5 m") {
            WfsSlider(ly, 0f..3.5f, { ly = it }, { applyPosition() }, spec = FusedControlSpecs.wfsY)
            WfsHelp("Qué hace: ajusta la altura de referencia de los altavoces virtuales respecto a tus oídos. Mide desde el suelo aproximadamente. Cuándo sí: si tus oídos quedan muy por encima o por debajo de los altavoces. Cuándo no: en audífonos, la altura la manda el HRTF, no este control.")
        }

        WfsCard("3 · Distancia al frente / fondo", "Oyente Z: ${fmt(lz)} m de 0 a 7 m") {
            WfsSlider(lz, 0f..7f, { lz = it }, { applyPosition() }, spec = FusedControlSpecs.wfsZ)
            WfsHelp("Qué hace: sitúa el punto de escucha desde la parte frontal hacia el fondo. Ajústalo a la distancia real entre el asiento y el frente de la sala. Cuándo sí: sala real con medidas conocidas. Cuándo no: si no conoces la distancia, usa el preset 7ch.")
        }

        WfsCard("4 · Orientación del oyente", "Giro horizontal: ${fmt(yaw)}°") {
            WfsSlider(yaw, 0f..360f, { yaw = it }, { applyPosition() }, spec = FusedControlSpecs.wfsYaw)
            WfsHelp("Qué hace: gira el marco de referencia alrededor del eje vertical y recalcula las coordenadas relativas de los siete altavoces. Úsalo si escuchas mirando hacia un lado; 0° conserva la orientación original. Cuándo no: si miras al frente, déjalo en 0°.")
        }

        WfsCard("Acciones rápidas", null) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                WfsButton("Aplicar preset 7ch", Modifier.weight(1f)) {
                    val sent = WfsCalibrationManager.applyLayout(ctx, "7ch-default")
                    status = if (sent) "Preset 7ch aplicado en el motor de la app (sin root) con la geometría actual. Aún requiere escucha y validación en la sala."
                        else "No se pudo aplicar el preset: motor nativo no disponible. Quedó guardado."
                }
                WfsButton("Centrar", Modifier.weight(1f)) {
                    lx = 1.75f
                    ly = 1.20f
                    lz = 3.50f
                    yaw = 0f
                    applyPosition()
                }
            }
            WfsHelp("Preset 7ch: reenvía el diseño de siete altavoces virtuales. Centrar: restaura una posición de referencia y orientación frontal.")
        }

        WfsCard("Estado de aplicación", null) {
            Text(status, color = IvannaDesignSystem.colors.textPrimary, style = IvannaType.Body)
        }

        Text(
            "Recomendaciones: en audífonos, usa el modo binaural/HRTF en lugar de WFS físico; en estéreo por AUX o DAC USB-C, elige la salida estéreo normal salvo que conectes un arreglo multicanal real. Para una sala 7.1, confirma primero el número de canales que acepta tu receptor. Haz los ajustes a volumen moderado y cambia una variable por vez.",
            color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.ControlLabel
        )
        Spacer(Modifier.height(16.dp))
    }
}

@Composable
private fun WfsCard(title: String, value: String?, content: @Composable () -> Unit) {
    Column(
        Modifier.fillMaxWidth()
            .background(ObsidianSoft, RoundedCornerShape(14.dp))
            .border(1.dp, GlassOutline.copy(alpha = 0.5f), RoundedCornerShape(14.dp))
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Text(title, color = AuroraCyan, fontWeight = FontWeight.Bold, style = IvannaType.CardTitle)
        if (value != null) Text(value, color = IvannaDesignSystem.colors.textPrimary, style = IvannaType.Body)
        content()
    }
}

@Composable
private fun WfsSlider(
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    onValueChange: (Float) -> Unit,
    onValueChangeFinished: (() -> Unit)?,
    spec: SpecInfo? = null // Señalización magistral: etiqueta llana
) {
    Column {
        Slider(
            value = value,
            onValueChange = onValueChange,
            onValueChangeFinished = onValueChangeFinished,
            valueRange = range,
            modifier = Modifier.fillMaxWidth(),
            colors = IvannaComponents.safmusSliderColors()
        )
        // Señalización magistral: etiqueta llana bajo el control.
        PlainLabelBlock(spec = spec)
    }
}

@Composable
private fun WfsHelp(text: String) {
    Text(text, color = IvannaDesignSystem.colors.textSecondary, style = IvannaType.ControlLabel)
}

@Composable
private fun WfsButton(label: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val haptic = LocalHapticFeedback.current
    val pressSource = remember { MutableInteractionSource() }
    val pressed = IvannaMotion.rememberIvannaPressed(pressSource)
    val pressScale = IvannaMotion.rememberPressScale(pressed)
    Button(
        onClick = {
            haptic.ivannaTick()
            onClick()
        },
        interactionSource = pressSource,
        modifier = modifier.ivannaPressScale(pressScale),
        colors = ButtonDefaults.buttonColors(containerColor = AuroraCyan, contentColor = IvannaDesignSystem.colors.onAccent)
    ) {
        Text(label, fontWeight = FontWeight.Bold, style = IvannaType.Body)
    }
}
