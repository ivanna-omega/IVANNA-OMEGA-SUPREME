package com.ivanna.omega.ui

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.audio.Iso226Calibrator
import com.ivanna.omega.audio.IvannaGlobalEffectManager
import com.ivanna.omega.core.IVANNAApplication
import com.ivanna.omega.ui.theme.*
import com.ivanna.omega.ui.theme.IvannaMotion.ivannaConfirm
import com.ivanna.omega.ui.theme.IvannaMotion.ivannaPressScale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

// Frecuencias de las 10 bandas EQ (etiquetas para la curva)
private val BAND_LABELS = listOf("31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "12.5k")

// ── Ficha magistral · Adaptive (prototipo aprobado, Pantalla V, módulo K) ───
// Texto exacto del prototipo; nada inventado. SpecInfo / SpecInfoButton
// viven en SpecSheet.kt, mismo paquete.
//
// SIN EQUIVALENTE EXACTO del control «Intensidad de compensación» (70 %)
// del prototipo: este panel calibra por Phon — «Nivel de escucha»
// [40, 85] Phon y «Nivel de referencia» [70, 90] Phon — con preview de
// curva y botón APLICAR. Los sliders, rangos y callbacks se conservan tal
// cual; el botón «i» se ancla al título del módulo, que sí es el ISO 226.
private val Iso226Spec = SpecInfo(
    title = "Compensación ISO 226 · Sonoridad",
    what = "A volumen bajo, tu oído pierde graves y agudos (curvas de igual sonoridad ISO 226): la misma mezcla se oye delgada. Esta compensación restaura ese balance dentro de la cadena, escalada por este control. Ojo: el signo importa — una compensación invertida produce exactamente el sonido «bofo» contrario.",
    purpose = "Para que la mezcla suene igual de mezclada en voz baja que en alto: escucha nocturna completa, sin subir el volumen y sin perder el cuerpo del grave ni el aire.",
    whenUse = "Escucha nocturna o a volumen bajo-medio: intensidad alta (70–100 %) si tu volumen habitual es bajo. Es el primer control que tocar antes de culpar a la etapa de graves.",
    whenAvoid = "A volumen alto la compensación sobra: engorda el grave y carga los agudos — bájala o apágala. Y nunca la uses para «arreglar» una grabación mal mezclada: corrige tu oído, no la mezcla."
)

/**
 * Iso226CalibratorPanel — Calibrador perceptual ISO 226:2003 con UI completa.
 *
 * FIX (auditoría 2026-08-12): Iso226Calibrator.applyAll() existía y estaba
 * correctamente implementado (3 capas: Equalizer nativo, DSPBridge, socket daemon)
 * pero NINGÚN composable lo llamaba. No había slider de Phon, no había botón
 * de aplicar, no había visualización de la curva de compensación resultante.
 *
 * Este panel cierra el hueco:
 *   - Slider listenPhon [40, 85] Phon — nivel real de escucha del usuario
 *   - Slider refPhon   [70, 90] Phon — nivel de referencia de masterización
 *   - Preview de la curva de compensación (10 bandas) en tiempo real
 *   - Botón APLICAR → Iso226Calibrator.applyAll() → EQ + DSPBridge + OmegaBridge
 *   - Estado de cada capa (checkmarks de aplicación)
 *
 * Se puede incrustar en una pantalla de control o usarse como pantalla standalone.
 */
@Composable
fun Iso226CalibratorPanel(
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val scope   = rememberCoroutineScope()

    // Estado local de los sliders — inicia desde la última calibración aplicada.
    // load() restaura las prefs ANTES del remember (se ejecuta primero en la
    // composición): sin esto los sliders volvían a 85/80 Phon en cada arranque
    // aunque persist() sí guardaba al aplicar.
    // restoreIfSaved() ya existe en Iso226Calibrator: lee listen_phon/ref_phon
    // de SharedPreferences y re-aplica la curva si estaba calibrada. Se llama
    // ANTES de los remember{} para que los sliders abran con el valor real.
    // effectManager puede ser null en previews — el restore es best-effort.
    remember {
        runCatching {
            val em = (context.applicationContext as? com.ivanna.omega.core.IVANNAApplication)?.globalEffectManager
            if (em != null) Iso226Calibrator.restoreIfSaved(context, em)
        }
        true
    }
    var listenPhon by remember { mutableFloatStateOf(Iso226Calibrator.listenPhon) }
    var refPhon    by remember { mutableFloatStateOf(Iso226Calibrator.refPhon)    }

    // Curva de compensación preview (recalculada en cada cambio de slider)
    val gains = remember(listenPhon, refPhon) {
        Iso226Calibrator.computeCompensation(listenPhon, refPhon)
    }

    // Estado de la última aplicación
    var lastResult by remember { mutableStateOf<Iso226Calibrator.CalibrationResult?>(null) }
    var applying   by remember { mutableStateOf(false) }

    val isCalibrated = Iso226Calibrator.isCalibrated

    // 520 ítem 9 (P2): aplicar en vivo al soltar el slider. El
    // effectManager se sube aquí (antes vivía junto al botón, después de
    // los sliders) para que onValueChangeFinished pueda usarlo. Es el
    // MISMO camino que el botón APLICAR (applyAll + persist en IO);
    // si effectManager == null el panel no aplica (igual que el botón,
    // que se deshabilita) y el usuario sigue viendo la preview.
    val effectManager = remember {
        (context.applicationContext as? IVANNAApplication)?.globalEffectManager
    }
    fun applyIso226() {
        if (!applying && effectManager != null) {
            applying = true
            scope.launch(Dispatchers.IO) {
                val result = Iso226Calibrator.applyAll(context, listenPhon, refPhon, effectManager)
                Iso226Calibrator.persist(context)
                lastResult = result
                applying = false
            }
        }
    }

    var naelActive by remember {
        mutableStateOf(
            if (com.ivanna.omega.core.IvannaNativeLib.isLoaded)
                runCatching { com.ivanna.omega.core.IvannaNativeLib.nativeIsIso226Enabled() }.getOrDefault(false)
            else false
        )
    }

    // Colores del tema magistral (oro con jerarquía sobre fondo oscuro
    // profundo; el cian queda solo para lo interactivo / vivo: sliders,
    // botón APLICAR y curva en vivo, que conservan su cian).
    val panelBg    = MagistralVoid
    val cardBg     = MagistralPanel
    val borderCol  = MagistralLine
    val textSecondary  = IvannaDesignSystem.colors.textSecondary

    Column(
        modifier = modifier
            .fillMaxWidth()
            .background(panelBg, RoundedCornerShape(16.dp))
            .border(1.dp, borderCol, RoundedCornerShape(16.dp))
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        // ── Header ─────────────────────────────────────────────────────────────
        // K · Compensación ISO 226 · Sonoridad: botón «i» junto al título del
        // módulo (ver Iso226Spec: el control «Intensidad de compensación»
        // del prototipo no existe con ese nombre en este panel).
        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    "ISO 226:2003  EQUAL-LOUDNESS",
                    color = MagistralGoldHi,
                    style = IvannaType.ControlLabel,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 1.5.sp,
                    fontFamily = MagistralSerif
                )
                Text(
                    "Compensación perceptual · 29 frecuencias · 3 capas",
                    color = textSecondary,
                    style = IvannaType.Telemetry,
                    fontFamily = FontFamily.Monospace
                )
            }
            SpecInfoButton(spec = Iso226Spec)
            Switch(
                checked = naelActive,
                onCheckedChange = { en ->
                    naelActive = en
                    if (com.ivanna.omega.core.IvannaNativeLib.isLoaded) {
                        runCatching { com.ivanna.omega.core.IvannaNativeLib.nativeSetNaelEnabled(en) }
                    }
                }
            )
            PlainLabelBlock(spec = FusedControlSpecs.isoNael)
            if (isCalibrated) {
                Text(
                    "✓",
                    color = AuroraCyan,
                    style = IvannaType.SectionTitle,
                    fontWeight = FontWeight.Bold
                )
            }
        }
        // Señalización magistral: etiqueta llana del interruptor NAEL.
        PlainLabelBlock(spec = FusedControlSpecs.iso226Nael)

        // VÍA ALTERNATIVA (Fase 2 UI, mapa §B.2): herramienta de
        // calibración por phon (motor NAEL nativo); el interruptor de uso
        // diario es FUSIÓN · ARMONÍA · Loudness.
        LegacyBanner("FUSIÓN · ARMONÍA · Compensación de loudness (FusedOperatorsScreen)")

        // ── Slider: listenPhon ─────────────────────────────────────────────────
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text("Nivel de escucha", color = TextPrimary, style = IvannaType.ControlLabel)
                Text(
                    "${listenPhon.toInt()} Phon",
                    color = AuroraCyan,
                    style = IvannaType.ControlLabel,
                    fontWeight = FontWeight.Bold,
                    fontFamily = FontFamily.Monospace
                )
            }
            Slider(
                value = listenPhon,
                onValueChange = { listenPhon = it },
                onValueChangeFinished = { applyIso226() },
                valueRange = 40f..85f,
                steps = 44,
                colors = IvannaComponents.safmusSliderColors()
            )
            Text(
                "Volumen real en tus audífonos al escuchar",
                color = textSecondary, style = IvannaType.Telemetry, fontFamily = FontFamily.Monospace
            )
            // Señalización magistral: etiqueta llana del nivel de escucha.
            PlainLabelBlock(spec = FusedControlSpecs.iso226Phon)
        }
            PlainLabelBlock(spec = FusedControlSpecs.isoListenPhon)

        // ── Slider: refPhon ────────────────────────────────────────────────────
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text("Nivel de referencia", color = TextPrimary, style = IvannaType.ControlLabel)
                Text(
                    "${refPhon.toInt()} Phon",
                    color = AuroraCyan.copy(alpha = 0.75f),
                    style = IvannaType.ControlLabel,
                    fontWeight = FontWeight.Bold,
                    fontFamily = FontFamily.Monospace
                )
            }
            Slider(
                value = refPhon,
                onValueChange = { refPhon = it },
                onValueChangeFinished = { applyIso226() },
                valueRange = 70f..90f,
                steps = 19,
                colors = IvannaComponents.safmusSliderColors()
            )
            Text(
                "Nivel de masterización (80 Phon = estudio, 85 Phon = broadcast)",
                color = textSecondary, style = IvannaType.Telemetry, fontFamily = FontFamily.Monospace
            )
            // Señalización magistral: etiqueta llana del nivel de referencia.
            PlainLabelBlock(spec = FusedControlSpecs.iso226Phon)
        }
            PlainLabelBlock(spec = FusedControlSpecs.isoRefPhon)

        // ── Preview de la curva de compensación (10 bandas) ───────────────────
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .background(cardBg, RoundedCornerShape(10.dp))
                .border(1.dp, borderCol, RoundedCornerShape(10.dp))
                .padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Text(
                "CURVA DE COMPENSACIÓN",
                color = textSecondary, style = IvannaType.Telemetry,
                letterSpacing = 1.sp, fontFamily = FontFamily.Monospace
            )
            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(4.dp),
                verticalAlignment = Alignment.Bottom
            ) {
                val maxAbsGain = gains.maxOf { kotlin.math.abs(it) }.coerceAtLeast(0.1f)
                gains.forEachIndexed { i, g ->
                    val norm = (g / 12f).coerceIn(-1f, 1f)
                    val barH by animateFloatAsState(
                        targetValue = kotlin.math.abs(norm),
                        animationSpec = tween(durationMillis = 180, easing = IvannaMotion.PremiumEasing),
                        label = "bar$i"
                    )
                    val barColor = if (g >= 0)
                        Brush.verticalGradient(listOf(AuroraCyan, AuroraCyan.copy(alpha = 0.4f)))
                    else
                        Brush.verticalGradient(listOf(CoralWarn, CoralWarn.copy(alpha = 0.4f)))

                    Column(
                        modifier = Modifier.weight(1f),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.Bottom
                    ) {
                        Box(
                            modifier = Modifier
                                .fillMaxWidth()
                                .height((barH * 40f).dp)
                                .background(barColor, RoundedCornerShape(2.dp))
                        )
                        Spacer(Modifier.height(2.dp))
                        Text(
                            BAND_LABELS[i],
                            style = IvannaType.Telemetry, color = textSecondary,
                            fontFamily = FontFamily.Monospace
                        )
                        Text(
                            "%+.1f".format(g),
                            style = IvannaType.Telemetry,
                            color = if (g >= 0) AuroraCyan else CoralWarn,
                            fontFamily = FontFamily.Monospace
                        )
                    }
                }
            }
        }

        // ── Botón APLICAR (mismo camino que soltar el slider) ───────────────
        val haptic = LocalHapticFeedback.current
        val applyPressSource = remember { MutableInteractionSource() }
        val applyPressed = IvannaMotion.rememberIvannaPressed(applyPressSource)
        val applyPressScale = IvannaMotion.rememberPressScale(applyPressed)
        Button(
            onClick = {
                haptic.ivannaConfirm()
                applyIso226()
            },
            enabled = !applying && effectManager != null,
            interactionSource = applyPressSource,
            modifier = Modifier.fillMaxWidth().ivannaPressScale(applyPressScale),
            shape = RoundedCornerShape(10.dp),
            colors = ButtonDefaults.buttonColors(
                containerColor = AuroraCyan,
                contentColor = ObsidianDeep,
                disabledContainerColor = AuroraCyan.copy(alpha = 0.3f)
            )
        ) {
            if (applying) {
                CircularProgressIndicator(
                    modifier = Modifier.size(16.dp),
                    color = ObsidianDeep,
                    strokeWidth = 2.dp
                )
                Spacer(Modifier.width(8.dp))
            }
            Text(
                if (applying) "APLICANDO…" else "APLICAR ISO 226",
                fontWeight = FontWeight.Bold,
                style = IvannaType.BodySmall,
                letterSpacing = 1.sp
            )
        }

        // ── Estado de la última aplicación ─────────────────────────────────────
        lastResult?.let { r ->
            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                listOf(
                    "EQ" to r.eqApplied,
                    "DSP" to r.dspApplied,
                    "DAEMON" to r.socketApplied
                ).forEach { (label, ok) ->
                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .background(
                                if (ok) AuroraCyan.copy(alpha = 0.08f)
                                else ObsidianSoft,
                                RoundedCornerShape(6.dp)
                            )
                            .padding(vertical = 6.dp, horizontal = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.Center
                    ) {
                        Text(
                            if (ok) "✓" else "○",
                            color = if (ok) AuroraCyan else textSecondary,
                            style = IvannaType.ControlLabel,
                            fontWeight = FontWeight.Bold
                        )
                        Spacer(Modifier.width(4.dp))
                        Text(
                            label,
                            color = if (ok) AuroraCyan else textSecondary,
                            style = IvannaType.Telemetry,
                            fontFamily = FontFamily.Monospace,
                            letterSpacing = 0.5.sp
                        )
                    }
                }
            }
        }
    }
}
