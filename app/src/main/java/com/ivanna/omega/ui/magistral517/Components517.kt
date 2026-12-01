package com.ivanna.omega.ui.magistral517

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.KeyboardArrowRight
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.ui.Slider as SafmusSlider
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * Kit de componentes 517. Un solo lenguaje visual para toda la app:
 * - Una tarjeta = una idea. Una sección = un tema. Un control = un efecto.
 * - Todo texto sale del tema (cero `fontSize =` en este archivo).
 * - Todo slider pasa por el wrapper SAFMUS ([SafmusSlider]): nunca el
 *   Slider de Material3 directo (la 1.5.0 lo rompe además: cambio source-
 *   breaking en el Slider de M3E; el wrapper es el único punto de cambio).
 * - Todo control explica para QUÉ es, CUÁNDO usarlo y QUÉ NIVEL es
 *   recomendable, en español claro ([HelpLine517]).
 */

/** Nivel de conocimiento recomendado para un control. */
enum class ControlLevel517(val label: String, val color: Color) {
    BASICO("Básico", Accent517.green),
    INTERMEDIO("Intermedio", Accent517.amber),
    AVANZADO("Avanzado", Accent517.magenta)
}

/** Chip de nivel: dice de un vistazo a quién va dirigido el control. */
@Composable
fun LevelChip517(level: ControlLevel517, modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .clip(ShapePill517)
            .background(level.color.copy(alpha = 0.16f))
            .padding(horizontal = 9.dp, vertical = 4.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(
            level.label,
            color = level.color,
            style = MaterialTheme.typography.labelSmall,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1
        )
    }
}

/**
 * La línea de ayuda de cada control: PARA QUÉ / CUÁNDO / NIVEL.
 * PORQUÉ existe: Esse pidió español claro para el público general. Un
 * control sin esta línea es un control que solo entiende su autor.
 */
@Composable
fun HelpLine517(
    paraQue: String,
    cuando: String,
    level: ControlLevel517,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(3.dp)
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(
                "Para qué:",
                color = Accent517.cyan,
                style = MaterialTheme.typography.bodySmall,
                fontWeight = FontWeight.SemiBold
            )
            Text(
                paraQue,
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.weight(1f)
            )
        }
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(
                "Cuándo:",
                color = Accent517.cyan,
                style = MaterialTheme.typography.bodySmall,
                fontWeight = FontWeight.SemiBold
            )
            Text(
                cuando,
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.weight(1f)
            )
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(
                "Nivel recomendado:",
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
            LevelChip517(level)
        }
    }
}

/**
 * Encabezado de sección 517: kicker (IVANNA / SECCIÓN) + título enfatizado
 * + subtítulo. El kicker es la brújula: dice en qué parte de la app estás
 * sin leer nada más. La línea dorada separa la sección de la anterior.
 */
@Composable
fun SectionHeader517(
    kicker: String,
    title: String,
    subtitle: String,
    accent: Color = Accent517.gold,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(7.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Box(Modifier.size(7.dp).background(accent, CircleShape))
            Text(
                kicker,
                color = TextMuted517,
                style = MaterialTheme.typography.labelSmall
            )
        }
        Text(
            title,
            color = TextPrimary,
            style = Emphasized517.headlineEmphasized
        )
        Text(
            subtitle,
            color = TextSecondary,
            style = MaterialTheme.typography.bodyMedium
        )
        Box(
            Modifier.fillMaxWidth().height(1.dp).background(
                Brush.horizontalGradient(
                    listOf(accent.copy(alpha = 0.85f), accent.copy(alpha = 0.18f), Color.Transparent)
                )
            )
        )
    }
}

/**
 * Tarjeta de control 517: icono real (nunca un punto de color genérico),
 * título, subtítulo, chip de nivel y contenido. Es el ÚNICO contenedor de
 * controles de la 517: si algo no cabe en una ControlCard517, es que no
 * pertenece a esa pantalla.
 */
@Composable
fun ControlCard517(
    title: String,
    subtitle: String,
    icon: ImageVector,
    accent: Color,
    level: ControlLevel517? = null,
    onHelp: (() -> Unit)? = null,
    modifier: Modifier = Modifier,
    content: @Composable () -> Unit
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        color = Surface517,
        shape = ShapeCard517,
        border = BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
        shadowElevation = 2.dp
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 15.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Box(
                    modifier = Modifier.size(42.dp).background(
                        Brush.linearGradient(
                            listOf(accent.copy(alpha = 0.23f), accent.copy(alpha = 0.06f))
                        ),
                        ShapeControl517
                    ),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(icon, contentDescription = null, tint = accent, modifier = Modifier.size(22.dp))
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    Text(
                        title,
                        color = TextPrimary,
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 2
                    )
                    Text(
                        subtitle,
                        color = TextSecondary,
                        style = MaterialTheme.typography.bodySmall,
                        maxLines = 2
                    )
                }
                if (level != null) LevelChip517(level)
                if (onHelp != null) {
                    Icon(
                        Icons.Filled.Info,
                        contentDescription = "Ayuda sobre $title",
                        tint = TextMuted517,
                        modifier = Modifier.size(20.dp).clickable(onClick = onHelp)
                    )
                }
            }
            content()
        }
    }
}

/**
 * Slider 517: el ÚNICO slider de la app nueva. Envuelve el wrapper SAFMUS
 * (sanitiza y clampiza el valor antes de tocar el DSP) y añade lo que el
 * slider pelado no tiene: etiqueta + valor mono siempre visibles, marca de
 * la zona recomendada, y la línea de ayuda (para qué / cuándo / nivel).
 * PORQUÉ la marca de zona: el usuario no debe adivinar dónde suena bien;
 * la zona verde ES la respuesta.
 */
@Composable
fun IvannaSlider517(
    label: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    unit: String,
    paraQue: String,
    cuando: String,
    level: ControlLevel517,
    recommendedRange: ClosedFloatingPointRange<Float>? = null,
    displayValue: ((Float) -> String)? = null,
    onValueChange: (Float) -> Unit,
    modifier: Modifier = Modifier
) {
    var showHelp by remember { mutableStateOf(false) }
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                label,
                style = MaterialTheme.typography.labelMedium,
                color = TextSecondary,
                modifier = Modifier.weight(1f).padding(end = 8.dp)
            )
            Icon(
                Icons.Filled.Info,
                contentDescription = "Ayuda sobre $label",
                tint = TextMuted517,
                modifier = Modifier.size(18.dp).clickable { showHelp = !showHelp }
            )
            Spacer(Modifier.width(8.dp))
            Text(
                displayValue?.invoke(value) ?: "%.2f%s".format(value, if (unit.isNotEmpty()) " $unit" else ""),
                style = Emphasized517.labelEmphasized,
                color = Accent517.cyan,
                maxLines = 1
            )
        }
        // Marca de zona recomendada: una pista tenue bajo el slider.
        // Pesos (no dp): la zona es una fracción del rango, no un ancho fijo.
        if (recommendedRange != null) {
            val span = range.endInclusive - range.start
            val startFrac = ((recommendedRange.start - range.start) / span).coerceIn(0f, 1f)
            val endFrac = ((recommendedRange.endInclusive - range.start) / span).coerceIn(0f, 1f)
            Box(
                modifier = Modifier.fillMaxWidth().height(4.dp).clip(ShapePill517)
                    .background(SurfaceInset517)
            ) {
                Row(Modifier.fillMaxWidth()) {
                    if (startFrac > 0f) Spacer(Modifier.weight(startFrac))
                    Box(
                        modifier = Modifier.weight((endFrac - startFrac).coerceAtLeast(0.02f))
                            .height(4.dp)
                            .background(Accent517.green.copy(alpha = 0.45f), ShapePill517)
                    )
                    if (endFrac < 1f) Spacer(Modifier.weight(1f - endFrac))
                }
            }
        }
        SafmusSlider(
            value = value,
            onValueChange = onValueChange,
            valueRange = range,
            modifier = Modifier.fillMaxWidth()
        )
        if (showHelp) {
            HelpLine517(paraQue = paraQue, cuando = cuando, level = level)
        }
    }
}

/**
 * Grupo de botones M3E (Button group): un contenedor, varias opciones, una
 * sola activa. Los botones se encogen al pulsar (squish) y el activo crece
 * con muelle: la forma MISMA dice cuál está activo, sin leer etiquetas.
 * PORQUÉ: un grupo de radio es una lista; un grupo de botones es una
 * decisión. Las decisiones (ruta, modo, salida) van en grupo de botones.
 */
@Composable
fun ToggleGroup517(
    options: List<String>,
    selectedIndex: Int,
    onSelect: (Int) -> Unit,
    accent: Color = Accent517.cyan,
    modifier: Modifier = Modifier
) {
    Row(
        modifier = modifier
            .fillMaxWidth()
            .clip(ShapeControl517)
            .background(SurfaceInset517)
            .padding(4.dp),
        horizontalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        options.forEachIndexed { index, label ->
            val selected = index == selectedIndex
            val interaction = remember { MutableInteractionSource() }
            val pressed by interaction.collectIsPressedAsState()
            val scale by pressScale517(pressed)
            val bg by animateColor517(
                if (selected) accent.copy(alpha = 0.22f) else Color.Transparent
            )
            Box(
                modifier = Modifier
                    .weight(1f)
                    .graphicsLayer(scaleX = scale, scaleY = scale)
                    .clip(ShapeControl517)
                    .background(bg)
                    .clickable(interactionSource = interaction, indication = null) { onSelect(index) }
                    .padding(vertical = 10.dp),
                contentAlignment = Alignment.Center
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    if (selected) {
                        Icon(
                            Icons.Filled.Check,
                            contentDescription = null,
                            tint = accent,
                            modifier = Modifier.size(15.dp)
                        )
                    }
                    Text(
                        label,
                        color = if (selected) TextPrimary else TextSecondary,
                        style = if (selected) Emphasized517.labelEmphasized
                        else MaterialTheme.typography.labelMedium,
                        maxLines = 1
                    )
                }
            }
        }
    }
}

/**
 * Interruptor maestro 517: grande, con etiqueta de estado («Activado» /
 * «Apagado») y color que cambia con muelle. PORQUÉ es grande: es la acción
 * que más se toca; un switch de 24 dp en una app de audio es un error de
 * diseño, no un ahorro de espacio.
 */
@Composable
fun MasterSwitch517(
    title: String,
    subtitle: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    accent: Color = Accent517.cyan,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        color = if (checked) accent.copy(alpha = 0.14f) else Surface517,
        shape = ShapeCard517,
        border = BorderStroke(
            1.dp,
            if (checked) accent.copy(alpha = 0.65f) else Outline517.copy(alpha = 0.55f)
        ),
        shadowElevation = 2.dp
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Text(
                    title,
                    color = TextPrimary,
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold
                )
                Text(
                    subtitle,
                    color = TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
                Text(
                    if (checked) "Activado" else "Apagado",
                    color = if (checked) accent else TextMuted517,
                    style = Emphasized517.labelEmphasized
                )
            }
            Switch(
                checked = checked,
                onCheckedChange = onCheckedChange,
                colors = SwitchDefaults.colors(
                    checkedThumbColor = Accent517.ice,
                    checkedTrackColor = accent,
                    uncheckedThumbColor = TextMuted517,
                    uncheckedTrackColor = SurfaceInset517
                )
            )
        }
    }
}

/** Píldora de estado: un dato vivo con su etiqueta (ruta, latencia, RMS…). */
@Composable
fun StatusPill517(
    label: String,
    value: String,
    accent: Color,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier
            .clip(ShapeControl517)
            .background(SurfaceInset517)
            .padding(horizontal = 12.dp, vertical = 9.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(label, color = TextMuted517, style = MaterialTheme.typography.labelSmall, maxLines = 1)
        Text(
            value,
            color = accent,
            style = Emphasized517.labelEmphasized,
            maxLines = 1
        )
    }
}

/**
 * Tarjeta de enlace 517: una puerta a otra pantalla, con icono real, título,
 * descripción y flecha. Es la ÚNICA forma de navegar entre secciones: si una
 * pantalla no tiene tarjeta aquí ni en el dock, es huérfana y el script de
 * verificación la caza.
 */
@Composable
fun QuickLinkCard517(
    title: String,
    subtitle: String,
    icon: ImageVector,
    accent: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val scale by pressScale517(pressed)
    Surface(
        onClick = onClick,
        modifier = modifier.fillMaxWidth().graphicsLayer(scaleX = scale, scaleY = scale),
        color = Surface517,
        shape = ShapeCard517,
        border = BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
        shadowElevation = 2.dp,
        interactionSource = interaction
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 15.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(13.dp)
        ) {
            Box(
                modifier = Modifier.size(42.dp).background(
                    Brush.linearGradient(
                        listOf(accent.copy(alpha = 0.23f), accent.copy(alpha = 0.06f))
                    ),
                    ShapeControl517
                ),
                contentAlignment = Alignment.Center
            ) {
                Icon(icon, contentDescription = null, tint = accent, modifier = Modifier.size(22.dp))
            }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Text(
                    title,
                    color = TextPrimary,
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 2
                )
                Text(
                    subtitle,
                    color = TextSecondary,
                    style = MaterialTheme.typography.bodySmall,
                    maxLines = 2
                )
            }
            Icon(
                Icons.AutoMirrored.Filled.KeyboardArrowRight,
                contentDescription = "Abrir $title",
                tint = accent,
                modifier = Modifier.size(23.dp)
            )
        }
    }
}
