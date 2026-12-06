package com.ivanna.omega.ui

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.tween
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.AnimatedVisibilityScope
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.fadeIn
import androidx.compose.animation.slideInVertically
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.BarChart
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.theme.*
import kotlin.math.max
import kotlin.math.min

// ═══════════════════════════════════════════════════════════════════════════
//  HERO HEADER con anillo OMNI
// ═══════════════════════════════════════════════════════════════════════════
@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun OmniHeroHeader(
    omegaMode: Int,
    npeActive: Boolean,
    spatialActive: Boolean,
    autoMode: Boolean,
    omniLevel: Float,
    // v2.5.530: la píldora de ruta se alimenta de la salida del resolver
    // (OmegaMetrics.shared.activeRoute: beacon + captura + unified
    // fresco), NO del PipelineState crudo del nativo. El PipelineState
    // decía ROUTE_A con solo el motor encendido y fabricaba "A + B
    // (solapadas)" con YouTube Music en Ruta B; el resolver exige
    // evidencia de procesamiento. "SIN AUDIO" solo cuando el resolver
    // dice NONE/UNKNOWN sin fuente.
    activeRoute: com.ivanna.omega.audio.ActiveRoute = com.ivanna.omega.audio.ActiveRoute.UNKNOWN,
    // v2.5.369: las funciones insignia activas por defecto (ORBE, HOLOS,
    // Φ, Volterra) también se ven aquí arriba — antes el héroe solo
    // mostraba OPE/NPE/BINAURAL/AUTO/RUTA y había que bajar dos tercios
    // del panel para saber que ORBE/HOLOS/Φ/Volterra están sonando.
    orbeActive: Boolean = false,
    holosActive: Boolean = false,
    hyperActive: Boolean = false,
    volterraActive: Boolean = false
) {
    val infinite = rememberInfiniteTransition(label = "omniPulse")
    val pulse by infinite.animateFloat(
        initialValue = 0.85f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(tween(2200, easing = LinearEasing), RepeatMode.Reverse),
        label = "pulse"
    )
    val ringProgress by animateFloatAsState(targetValue = omniLevel.coerceIn(0f, 1f), label = "ringProgress")

    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        Box(contentAlignment = Alignment.Center, modifier = Modifier.size(72.dp)) {
            Canvas(modifier = Modifier.size(72.dp)) {
                val strokeW = 5.dp.toPx()
                drawArc(
                    color = ObsidianEdge,
                    startAngle = -90f, sweepAngle = 360f, useCenter = false,
                    style = Stroke(width = strokeW)
                )
                // T2: el anillo era un degradado cian→magenta→ámbar; ahora es
                // familia dorada (mismos stops que ivannaGoldBrush). El cian
                // queda solo para lo vivo/telemetría.
                drawArc(
                    brush = Brush.sweepGradient(listOf(IvannaPrimitives.GoldDeep, IvannaPrimitives.GoldBrand, IvannaPrimitives.GoldHi, IvannaPrimitives.GoldBrand, IvannaPrimitives.GoldDeep)),
                    startAngle = -90f, sweepAngle = 360f * ringProgress, useCenter = false,
                    style = Stroke(width = strokeW)
                )
            }
            Box(
                modifier = Modifier
                    .size((44 * pulse).dp)
                    .clip(CircleShape)
                    .background(
                        Brush.radialGradient(
                            listOf(OmniGoldCore.copy(alpha = 0.9f), IvannaPrimitives.GoldHi.copy(alpha = 0.25f), Color.Transparent)
                        )
                    )
            )
            Text("OMNI", style = IvannaType.MicroLabel.copy(fontWeight = FontWeight.Bold), color = ObsidianDeep)
        }

        Column(modifier = Modifier.weight(1f)) {
            // T2: el héroe OMNI (33sp legacy, displayMedium) pasa a
            // HeroNumeral (40sp sans bold): único numeral grande.
            Text(
                "IVANNA",
                style = IvannaType.HeroNumeral,
                color = TextPrimary
            )
            Text(
                "OMEGA · SUPREME",
                style = IvannaType.SectionTitle,
                color = IvannaDesignSystem.colors.accentGold
            )
            Spacer(Modifier.height(6.dp))
            // FlowRow permite que los indicadores se adapten a pantallas estrechas
            // y fuentes grandes sin recortar la ruta activa ni empujar el título fuera.
            FlowRow(
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
                maxItemsInEachRow = 3
            ) {
                StatusPill(
                    text = when (omegaMode) { 1 -> "OPE +NHO"; 2 -> "OPE +SPATIAL"; 3 -> "OPE +HRTF"; else -> "OPE DSP" },
                    accent = AuroraCyan
                )
                if (npeActive) StatusPill("NPE", NeonMagenta)
                if (spatialActive) StatusPill("BINAURAL", PhosphorGreen)
                if (autoMode) StatusPill("AUTO IA", AmberSignal)
                // Funciones insignia activas (v2.5.369): se muestran solo
                // cuando suenan de verdad (amount > 0 / toggle ON).
                if (orbeActive) StatusPill("ORBE", NeonMagenta)
                if (holosActive) StatusPill("HOLOS", NeonMagenta)
                if (hyperActive) StatusPill("Φ", AuroraCyan)
                if (volterraActive) StatusPill("VOLTERRA", AmberSignal)
                val routeText = when (activeRoute) {
                    com.ivanna.omega.audio.ActiveRoute.ROUTE_A -> "RUTA A"
                    com.ivanna.omega.audio.ActiveRoute.ROUTE_B -> "RUTA B"
                    com.ivanna.omega.audio.ActiveRoute.BOTH -> "RUTA A+B"
                    else -> "SIN AUDIO"
                }
                // T2: sin ruta = texto secundario del sistema
                // (onSurfaceVariant); el gris apagado legacy falla
                // AA (4.07:1 sobre ObsidianVoid).
                val routeAccent = if (activeRoute == com.ivanna.omega.audio.ActiveRoute.NONE ||
                    activeRoute == com.ivanna.omega.audio.ActiveRoute.UNKNOWN)
                    MaterialTheme.colorScheme.onSurfaceVariant else PhosphorGreen
                StatusPill(routeText, routeAccent)
            }
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════════
//  HUD DE TELEMETRÍA con mini-sparkline
// ═══════════════════════════════════════════════════════════════════════════
@Composable
internal fun LiveTelemetryHud(
    rmsDb: Float,
    rmsHistory: List<Float>,
    agcDb: Float,
    genre: String,
    confidence: Float,
    thd: Float,
    evoFitness: Float,
    evoGeneration: Int
) {
    GlassCard(title = "TELEMETRÍA EN VIVO", accent = PhosphorGreen, subtitle = "NPE + Kernel Evolutivo · tiempo real") {
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Box(
                modifier = Modifier
                    .weight(1.3f)
                    .height(46.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(ObsidianDeep.copy(alpha = 0.55f))
                    .border(1.dp, PhosphorGreen.copy(alpha = 0.35f), RoundedCornerShape(10.dp))
            ) {
                Sparkline(
                    values = rmsHistory,
                    minVal = -60f,
                    maxVal = 0f,
                    color = PhosphorGreen,
                    modifier = Modifier.fillMaxSize().padding(6.dp)
                )
            }
            StatBlock("RMS", "%.1f dB".format(rmsDb), PhosphorGreen, Modifier.weight(1f))
            StatBlock("AGC", "%.1f dB".format(agcDb), AmberSignal, Modifier.weight(1f))
        }
        Spacer(Modifier.height(4.dp))
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatBlock("GÉNERO", genre, NeonMagenta, Modifier.weight(1.3f))
            // Sin género no hay confianza que mostrar: antes salía "GÉNERO —" junto a "CONF. 83 %".
            StatBlock("CONF.", if (genre.isBlank() || genre == "\u2014" || genre == "—") "\u2014" else "%.0f%%".format(confidence * 100f), AuroraCyan, Modifier.weight(1f))
            StatBlock("GEN·FIT", "$evoGeneration · %.2f".format(evoFitness), AmberSignal, Modifier.weight(1.2f))
        }
    }
}

@Composable
private fun Sparkline(
    values: List<Float>,
    minVal: Float,
    maxVal: Float,
    color: Color,
    modifier: Modifier = Modifier
) {
    Canvas(modifier = modifier) {
        if (values.size < 2) return@Canvas
        val range = max(1e-3f, maxVal - minVal)
        val stepX = size.width / (values.size - 1)
        var prev: Offset? = null
        values.forEachIndexed { i, v ->
            val t = min(1f, max(0f, (v - minVal) / range))
            val point = Offset(i * stepX, size.height * (1f - t))
            prev?.let { p -> drawLine(color = color.copy(alpha = 0.85f), start = p, end = point, strokeWidth = 2.5f) }
            prev = point
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════════
//  MASTER BAR
// ═══════════════════════════════════════════════════════════════════════════
@Composable
internal fun MasterBar(
    onOpenProfiles: () -> Unit = {},
    onOpenMagisk: () -> Unit = {},
    antiDolbyEnabled: Boolean,
    onAntiDolbyChange: (Boolean) -> Unit,
    autoMode: Boolean,
    onAutoModeChange: (Boolean) -> Unit,
    onOpenVisualizer: () -> Unit,
    onOpenAdaptive: () -> Unit = {},
    onOpenAdaptiveEngineManual: () -> Unit = {}
) {
    // T2 (IvannaMotion): cada acción de la MasterBar confirma con press
    // 0.97 + tick háptico; cada Surface lleva su propio estado de press.
    val pressVisualizer = rememberIvannaPressState()
    val pressAdaptive = rememberIvannaPressState()
    val pressManual = rememberIvannaPressState()
    val pressProfiles = rememberIvannaPressState()
    val pressMagisk = rememberIvannaPressState()
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            FlagToggle("ANTI-DOLBY", antiDolbyEnabled, CoralWarn, Modifier.weight(1f), onAntiDolbyChange)
            FlagToggle("AUTO IA", autoMode, AmberSignal, Modifier.weight(1f), onAutoModeChange)
            Surface(
                onClick = { pressVisualizer.tick(); onOpenVisualizer() },
                modifier = Modifier.weight(1f).height(58.dp).ivannaPress(pressVisualizer.scale),
                shape = RoundedCornerShape(10.dp),
                color = AuroraCyan.copy(alpha = 0.14f),
                border = androidx.compose.foundation.BorderStroke(1.dp, AuroraCyan),
                interactionSource = pressVisualizer.interactionSource
            ) {
                Row(
                    modifier = Modifier.fillMaxSize(),
                    horizontalArrangement = Arrangement.Center,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    // v2.5.369: icono de barras (espectro), no de play —
                    // el visualizador no reproduce nada, muestra el espectro.
                    Icon(Icons.Filled.BarChart, contentDescription = null, tint = AuroraCyan)
                    Spacer(Modifier.width(4.dp))
                    Text("VISUALIZER", style = IvannaType.ControlLabel.copy(fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp), color = AuroraCyan)
                }
            }
        }
        // Botón ADE — fila separada para no saturar la MasterBar
        Surface(
            onClick = { pressAdaptive.tick(); onOpenAdaptive() },
            modifier = Modifier.fillMaxWidth().height(46.dp).ivannaPress(pressAdaptive.scale),
            shape = RoundedCornerShape(10.dp),
            color = NeonMagenta.copy(alpha = 0.10f),
            border = androidx.compose.foundation.BorderStroke(1.dp, NeonMagenta.copy(alpha = 0.55f)),
            interactionSource = pressAdaptive.interactionSource
        ) {
            Row(
                modifier = Modifier.fillMaxSize(),
                horizontalArrangement = Arrangement.Center,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("◈", color = NeonMagenta, style = IvannaType.Body)
                Spacer(Modifier.width(6.dp))
                Text(
                    "ADAPTIVE ENGINE",
                    style = IvannaType.ControlLabel.copy(fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp),
                    color = NeonMagenta
                )
            }
        }
        // Botón Modo Manual / Voice Protection — fila propia, mismo patrón
        // que el botón ADE de arriba (commit MAGISTRAL bb4fa6b, conectado
        // a la UI: antes compilaba sin ningún punto de entrada).
        Surface(
            onClick = { pressManual.tick(); onOpenAdaptiveEngineManual() },
            modifier = Modifier.fillMaxWidth().height(46.dp).ivannaPress(pressManual.scale),
            shape = RoundedCornerShape(10.dp),
            color = PhosphorGreen.copy(alpha = 0.10f),
            border = androidx.compose.foundation.BorderStroke(1.dp, PhosphorGreen.copy(alpha = 0.55f)),
            interactionSource = pressManual.interactionSource
        ) {
            Row(
                modifier = Modifier.fillMaxSize(),
                horizontalArrangement = Arrangement.Center,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("◇", color = PhosphorGreen, style = IvannaType.Body)
                Spacer(Modifier.width(6.dp))
                Text(
                    "MODO MANUAL · VOICE PROTECTION",
                    style = IvannaType.ControlLabel.copy(fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp),
                    color = PhosphorGreen
                )
            }
        }
        // FASE 5: botones de PROFILES y MAGISK — antes no existían en la
        // MasterBar (sólo ADE / Modo Manual / Visualizer). ProfileSelector +
        // MagiskStatusPanel viven ahora como pantallas reales detrás de estos.
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Surface(
                onClick = { pressProfiles.tick(); onOpenProfiles() },
                modifier = Modifier.weight(1f).height(46.dp).ivannaPress(pressProfiles.scale),
                shape = RoundedCornerShape(10.dp),
                color = AmberSignal.copy(alpha = 0.10f),
                border = androidx.compose.foundation.BorderStroke(1.dp, AmberSignal.copy(alpha = 0.55f)),
                interactionSource = pressProfiles.interactionSource
            ) {
                Row(
                    modifier = Modifier.fillMaxSize(),
                    horizontalArrangement = Arrangement.Center,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text("♫", color = AmberSignal, style = IvannaType.Body)
                    Spacer(Modifier.width(6.dp))
                    Text(
                        "PROFILES",
                        style = IvannaType.ControlLabel.copy(fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp),
                        color = AmberSignal
                    )
                }
            }
            Surface(
                onClick = { pressMagisk.tick(); onOpenMagisk() },
                modifier = Modifier.weight(1f).height(46.dp).ivannaPress(pressMagisk.scale),
                shape = RoundedCornerShape(10.dp),
                color = AuroraCyan.copy(alpha = 0.08f),
                border = androidx.compose.foundation.BorderStroke(1.dp, AuroraCyan.copy(alpha = 0.50f)),
                interactionSource = pressMagisk.interactionSource
            ) {
                Row(
                    modifier = Modifier.fillMaxSize(),
                    horizontalArrangement = Arrangement.Center,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text("⌬", color = AuroraCyan, style = IvannaType.Body)
                    Spacer(Modifier.width(6.dp))
                    Text(
                        "MAGISK",
                        style = IvannaType.ControlLabel.copy(fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp),
                        color = AuroraCyan
                    )
                }
            }
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════════
//  GLASS CARD — doble borde (glow exterior + highlight especular superior)
// ═══════════════════════════════════════════════════════════════════════════
@Composable
internal fun GlassCard(
    title: String,
    accent: Color,
    subtitle: String? = null,
    rightSlot: (@Composable () -> Unit)? = null,
    content: @Composable ColumnScope.() -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(20.dp))
            .background(
                Brush.verticalGradient(
                    listOf(ObsidianRaised.copy(alpha = 0.98f), ObsidianSoft.copy(alpha = 0.96f), ObsidianInset)
                )
            )
            .border(1.dp, GlassOutline.copy(alpha = 0.72f), RoundedCornerShape(20.dp))
            .border(1.dp, GlassHighlight, RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp, bottomStart = 0.dp, bottomEnd = 0.dp))
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(Brush.radialGradient(listOf(accent, accent.copy(alpha = 0.3f))))
                    )
                    Text(title, style = IvannaType.CardTitle, color = TextPrimary)
                }
                if (subtitle != null) {
                    Spacer(Modifier.height(2.dp))
                    Text(subtitle, style = MaterialTheme.typography.bodySmall, color = TextSecondary)
                }
            }
            if (rightSlot != null) rightSlot()
        }
        content()
    }
}

// ═══════════════════════════════════════════════════════════════════════════
//  AURORA SLIDER — con glow detrás del thumb
// ═══════════════════════════════════════════════════════════════════════════
@Composable
internal fun AuroraSlider(
    label: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    unit: String = "",
    displayValue: ((Float) -> String)? = null,
    spec: SpecInfo? = null, // v2.5.473 §6: "i" junto al control
    // Fase 2: true = la ficha (spec.what) se ve bajo el control, no solo
    // detrás del botón ⓘ. Por defecto apagado: las pantallas densas lo
    // encienden solo en sus controles principales.
    showSpecInline: Boolean = false,
    onValueChange: (Float) -> Unit
) {
    val safeValue = com.ivanna.omega.safmus.SafmusUniversalKernel
        .sanitizeControlValue(value, range.start, range.endInclusive) ?: range.start
    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            // La etiqueta toma el espacio sobrante y se parte en varias líneas; el valor conserva su
            // ancho natural en UNA línea. Antes ambos competían: con etiquetas largas el valor se
            // partía carácter a carácter ("7 5 . 0 m m") y se solapaba con la etiqueta.
            Text(
                label,
                style = IvannaType.ControlLabel,
                color = TextSecondary,
                modifier = Modifier.weight(1f).padding(end = 8.dp)
            )
            if (spec != null) SpecInfoButtonSmall(spec = spec, modifier = Modifier.padding(end = 8.dp))
            Text(
                displayValue?.invoke(value) ?: "%.2f%s".format(value, if (unit.isNotEmpty()) " $unit" else ""),
                // T2: el valor es ControlValue (mono) en dorado apagado,
                // como manda safmusSliderColors; el cian queda para
                // telemetría viva.
                style = IvannaType.ControlValue,
                color = IvannaDesignSystem.colors.accentGoldMuted,
                maxLines = 1,
                softWrap = false
            )
        }
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = 2.dp)
                .background(
                    Brush.horizontalGradient(listOf(IvannaDesignSystem.colors.accentGold.copy(alpha = 0.18f), Color.Transparent)),
                    RoundedCornerShape(8.dp)
                )
        ) {
            Slider(
                value = safeValue,
                onValueChange = { proposed ->
                    com.ivanna.omega.safmus.SafmusUniversalKernel
                        .sanitizeControlValue(proposed, range.start, range.endInclusive)
                        ?.let(onValueChange)
                },
                valueRange = range,
                // T2: colores del token del sistema (pista/thumb dorados).
                colors = IvannaComponents.safmusSliderColors(),
                modifier = Modifier.fillMaxWidth()
            )
        }
        // Toda barra compartida muestra una explicación específica del control, no solo el valor.
        ControlHelpText(label)
        // Fase 2: además, la ficha de 4 partes (FusedControlSpecs) visible:
        // su "qué es" bajo el control cuando el llamador lo pide.
        if (showSpecInline && spec != null) SpecInline(spec = spec)
        // Señalización magistral: etiqueta llana (sección + Para qué / Cuándo
        // + Nivel) bajo el control cuando tiene ficha mapeada. Contraste AA:
        // mínimo 11sp, sin gris apagado (ver RouteSections.kt).
        PlainLabelBlock(spec = spec)
    }
}

// ═══════════════════════════════════════════════════════════════════════════
//  Resto de componentes atómicos
// ═══════════════════════════════════════════════════════════════════════════
/**
 * Interruptor compartido. T2: los colores los fija el token del sistema
 * ([IvannaComponents.switchColors], un solo acento dorado); `accent` se
 * conserva solo por compatibilidad con los llamadores existentes (otros
 * archivos) y ya no colorea el interruptor. El cambio de estado confirma
 * con un tick háptico. El spring estándar de IvannaMotion no tiene gancho
 * en el Switch de M3 1.2.0 (su animación interna no expone AnimationSpec);
 * el spring explícito vive en [FlagToggle].
 */
@Composable
internal fun ToggleSwitch(
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    @Suppress("UNUSED_PARAMETER") accent: Color
) {
    val haptic = LocalHapticFeedback.current
    Switch(
        checked = checked,
        onCheckedChange = {
            with(IvannaMotion) { haptic.ivannaTick() }
            onCheckedChange(it)
        },
        colors = IvannaComponents.switchColors()
    )
}

@Composable
internal fun FlagToggle(
    label: String,
    checked: Boolean,
    accent: Color,
    modifier: Modifier = Modifier,
    onCheckedChange: (Boolean) -> Unit
) {
    // T2: cambios de estado con el spring estándar de IvannaMotion (nunca
    // el spring por defecto de Compose); apagado = texto secundario del
    // sistema (onSurfaceVariant).
    val bg by animateColorAsState(if (checked) accent.copy(alpha = 0.20f) else Color.Transparent, animationSpec = IvannaMotion.Spring.standard(), label = "flagBg")
    val border by animateColorAsState(if (checked) accent else ObsidianEdge, animationSpec = IvannaMotion.Spring.standard(), label = "flagBorder")
    val fg by animateColorAsState(if (checked) accent else MaterialTheme.colorScheme.onSurfaceVariant, animationSpec = IvannaMotion.Spring.standard(), label = "flagFg")
    val press = rememberIvannaPressState()
    Surface(
        onClick = { press.tick(); onCheckedChange(!checked) },
        modifier = modifier.height(60.dp).ivannaPress(press.scale),
        interactionSource = press.interactionSource,
        shape = RoundedCornerShape(14.dp),
        color = bg,
        border = androidx.compose.foundation.BorderStroke(1.dp, border)
    ) {
        Column(
            modifier = Modifier.fillMaxSize().padding(6.dp),
            verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Text(label, style = IvannaType.MicroLabel.copy(fontWeight = FontWeight.SemiBold), color = fg)
            Text(if (checked) "ON" else "OFF", style = IvannaType.ControlLabel.copy(fontWeight = FontWeight.Bold), color = fg)
        }
    }
}

@Composable
internal fun StatusPill(text: String, accent: Color) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(50))
            .background(Brush.horizontalGradient(listOf(accent.copy(alpha = 0.19f), accent.copy(alpha = 0.08f))))
            .border(1.dp, accent.copy(alpha = 0.48f), RoundedCornerShape(50))
            .padding(horizontal = 9.dp, vertical = 5.dp)
    ) {
        Text(text, style = IvannaType.MicroLabel.copy(fontWeight = FontWeight.SemiBold), color = accent)
    }
}

@Composable
internal fun StatBlock(label: String, value: String, accent: Color, modifier: Modifier = Modifier) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(ObsidianDeep.copy(alpha = 0.55f))
            .border(1.dp, accent.copy(alpha = 0.35f), RoundedCornerShape(10.dp))
            .padding(vertical = 8.dp, horizontal = 10.dp)
    ) {
        Text(label, style = IvannaType.MicroLabel, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(2.dp))
        Text(value, style = IvannaType.ControlValue.copy(fontWeight = FontWeight.Bold), color = accent)
    }
}

// ── Encabezado de sección + fila de tabs compartidos ────────────────────────
// Antes cada pantalla (SONIDO / SISTEMA / CEREBRO) repetía el mismo bloque:
// título 11sp ExtraBold con letterSpacing 3sp + ScrollableTabRow con los
// mismos paddings. Un solo componente = una sola jerarquía visual en toda
// la app; si el estilo cambia, cambia en todas partes a la vez.
@Composable
internal fun IvannaScreenHeader(title: String, accent: Color) {
    Text(
        title,
        color = accent,
        style = IvannaType.MicroLabel.copy(fontWeight = FontWeight.ExtraBold, letterSpacing = 3.sp),
        modifier = Modifier.padding(horizontal = 16.dp, vertical = 12.dp)
    )
}

@Composable
internal fun IvannaTabRow(
    tabs: List<String>,
    selectedTabIndex: Int,
    onTabSelected: (Int) -> Unit,
    accent: Color
) {
    ScrollableTabRow(
        selectedTabIndex = selectedTabIndex,
        containerColor = Color.Transparent,
        contentColor = accent,
        edgePadding = 16.dp
    ) {
        tabs.forEachIndexed { i, title ->
            Tab(
                selected = selectedTabIndex == i,
                onClick = { onTabSelected(i) },
                text = {
                    Text(
                        title,
                        style = IvannaType.MicroLabel.copy(
                            fontWeight = if (selectedTabIndex == i) FontWeight.Bold else FontWeight.Normal
                        ),
                        color = if (selectedTabIndex == i) accent else MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            )
        }
    }
    HorizontalDivider(color = ObsidianEdge, thickness = 0.5.dp)
}

// ═══════════════════════════════════════════════════════════════════════════
//  MOTION COMPARTIDA (T2) — press + stagger, todo por IvannaMotion
// ═══════════════════════════════════════════════════════════════════════════
/**
 * Estado de press compartido (IvannaMotion): escala 0.97 + tick háptico.
 * El llamador cablea `interactionSource` en su Surface/clickable y aplica
 * la escala con [ivannaPress] (solo transform, nunca layout).
 */
internal class IvannaPressState(
    val interactionSource: MutableInteractionSource,
    val scale: Float,
    val tick: () -> Unit
)

@Composable
internal fun rememberIvannaPressState(): IvannaPressState {
    val interactionSource = remember { MutableInteractionSource() }
    val pressed = IvannaMotion.rememberIvannaPressed(interactionSource)
    val scale = IvannaMotion.rememberPressScale(pressed)
    val haptic = LocalHapticFeedback.current
    return IvannaPressState(
        interactionSource = interactionSource,
        scale = scale,
        tick = { with(IvannaMotion) { haptic.ivannaTick() } }
    )
}

/** Escala de press (IvannaMotion, solo transform) lista para encadenar. */
internal fun Modifier.ivannaPress(scale: Float): Modifier =
    with(IvannaMotion) { Modifier.ivannaPressScale(scale) }

/**
 * Entrada escalonada de una tarjeta de lista (IvannaMotion): fade + subida
 * corta con el easing premium (nunca lineal), retraso por índice con tope
 * total de 400 ms ([IvannaMotion.staggerDelayMs]). Solo transform/opacity.
 * Cada tarjeta posee su propio flag de visibilidad: al componerse por
 * primera vez entra con su retraso; no hay estado que cablear fuera.
 */
@Composable
internal fun IvannaStaggeredItem(
    index: Int,
    modifier: Modifier = Modifier,
    content: @Composable AnimatedVisibilityScope.() -> Unit
) {
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { visible = true }
    AnimatedVisibility(
        visible = visible,
        enter = fadeIn(
            animationSpec = tween(
                durationMillis = IvannaMotion.SMALL_MS,
                delayMillis = IvannaMotion.staggerDelayMs(index),
                easing = IvannaMotion.PremiumEasing
            )
        ) + slideInVertically(
            animationSpec = tween(
                durationMillis = IvannaMotion.MEDIUM_MS,
                delayMillis = IvannaMotion.staggerDelayMs(index),
                easing = IvannaMotion.PremiumEasing
            )
        ) { it / 4 },
        modifier = modifier
    ) { content() }
}
