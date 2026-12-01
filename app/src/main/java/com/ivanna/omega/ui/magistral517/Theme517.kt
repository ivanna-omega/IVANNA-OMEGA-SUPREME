package com.ivanna.omega.ui.magistral517

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.theme.AmberSignal
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.AuroraIce
import com.ivanna.omega.ui.theme.CoralWarn
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.MagistralGoldHi
import com.ivanna.omega.ui.theme.MagistralLine
import com.ivanna.omega.ui.theme.MagistralLineStrong
import com.ivanna.omega.ui.theme.MagistralPanel
import com.ivanna.omega.ui.theme.MagistralPanel2
import com.ivanna.omega.ui.theme.MagistralPanel3
import com.ivanna.omega.ui.theme.MagistralViolet
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.NeonMagenta
import com.ivanna.omega.ui.theme.ObsidianDeep
import com.ivanna.omega.ui.theme.ObsidianGlass
import com.ivanna.omega.ui.theme.ObsidianRaised
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.PhosphorGreen
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * IVANNA 517 — Sistema de diseño «Aurora Magistral».
 *
 * Qué es: la nueva UI de IVANNA, construida desde cero sobre main 5a34d3f.
 * NO reutiliza la UI de la rama feature/ui-magistral (la 516, rechazada por
 * Esse) ni copia sus pantallas: este paquete es el único dueño del lenguaje
 * visual nuevo y las pantallas viejas solo se alcanzan como destinos de
 * navegación, no como base visual.
 *
 * Investigación (2026-12-01, antes de escribir una línea):
 * - Material 3 Expressive (Google, mayo 2025; estable en material3 1.5.0,
 *   18 nov 2026): motion por muelles (MotionScheme), 35 formas, tipografía
 *   enfatizada, color más saturado en contenedores, Button groups, FAB menu,
 *   wavy progress. Fuentes: developer.android.com (release notes
 *   compose-material3 1.5.0), appmama.app/blog/material-3-expressive,
 *   setproduct.com/blog/material-3-expressive-guide,
 *   design.ainurhq.com (M3E a un año).
 * - QUÉ SE APLICÓ y QUÉ NO (verdad primero): el repo usa Compose 1.6.0 /
 *   material3 1.2.0 / AGP 8.5.2 / compileSdk 35. La M3E completa exige
 *   material3 1.5.0 + Compose BOM 2026.11.01 + AGP ≥ 9.1.2 + compileSdk 37.
 *   Esa migración de toolchain NO cabe en este frente (rompería el build y
 *   la CI sin poder compilar en host para verificarlo). En su lugar se
 *   aplican los PRINCIPIOS de M3E con el stack actual, implementados a mano
 *   en este paquete: muelles expresivos ([Motion517]), escala de formas
 *   ampliada (20/32/48 dp), roles tipográficos enfatizados, color con más
 *   presencia en contenedores, grupos de botones y progreso ondulado. Cuando
 *   el repo migre a material3 1.5.0, [Motion517] se sustituye por
 *   `MotionScheme.expressive()` sin tocar las pantallas: los nombres de los
 *   specs ya son los de M3E (fast/default/slow spatial + effects).
 * - Referencias de audio: Poweramp (fluidez a 120 Hz, arte que se adapta,
 *   controles grandes al alcance del pulgar), Wavelet (un control por banda,
 *   curva visible), y la regla clásica de UI de audio (robotplanet.dk):
 *   frecuencias y tiempos en escala logarítmica, volumen con ley cúbica,
 *   medidores lineales en dB. De ahí: un solo control por efecto, valor
 *   siempre visible junto a su etiqueta, y la curva/el estado antes que el
 *   ajuste.
 *
 * REGLAS DURAS de este paquete (las verifica scripts/verify_ui_517.py):
 * 1. Ningún `fontSize =` fuera de este archivo: todo tamaño de texto viene
 *    del tema ([Ivanna517Typography] o los roles enfatizados de abajo).
 * 2. Ningún `TextMuted` (0xFF57708F): su contraste es 3.39–4.07:1, FALLA el
 *    4.5:1 de WCAG AA en todas las superficies. Se usa [TextMuted517].
 * 3. Ningún Slider de Material3 directo: solo el wrapper SAFMUS
 *    (`com.ivanna.omega.ui.Slider`) o [IvannaSlider517].
 * 4. Ningún texto «Conéctate» / «Anclate»: se dice «Activar».
 * 5. Cada control lleva para QUÉ es, CUÁNDO usarlo y QUÉ NIVEL es
 *    recomendable, en español claro ([HelpLine517]).
 */

// ── Color: identidad Aurora Obsidiana, con contraste reparado ───────────────
// Contrastes medidos con el script de verificación (WCAG, fondo → texto):
//   TextPrimary   19.38:1 sobre Void · 17.77:1 sobre Soft  · 16.14:1 sobre Raised
//   TextSecondary  8.56:1 sobre Void ·  7.84:1 sobre Soft  ·  7.12:1 sobre Raised
//   TextMuted517   9.48:1 sobre Void ·  8.69:1 sobre Soft  ·  7.90:1 sobre Raised
//   MagistralGold 10.81:1 sobre Void ·  9.91:1 sobre Soft  ·  9.00:1 sobre Raised
//   AuroraCyan    15.76:1 sobre Void · 14.44:1 sobre Soft  · 13.12:1 sobre Raised
//   NeonMagenta    6.21:1 sobre Void ·  5.69:1 sobre Soft  ·  5.17:1 sobre Raised
//   CoralWarn      6.81:1 sobre Void ·  6.24:1 sobre Soft  ·  5.67:1 sobre Raised
// El TextMuted viejo (0xFF57708F) medía 3.39–4.07:1: NO se usa en la 517.

/** Gris apagado SEGURO: el único gris secundario permitido en la 517. */
val TextMuted517 = Color(0xFF9DB1CC)

/** Gris tenue solo para texto decorativo grande (kickers en mayúsculas). */
val TextFaint517 = Color(0xFF8FA6C4)

/** Superficie de tarjeta 517: elevada, sin gris lavado. */
val Surface517 = ObsidianRaised
/** Superficie hundida 517: campos, pistas de slider, medidores. */
val SurfaceInset517 = Color(0xFF070C14)
/** Superficie hero 517: la tarjeta protagonista de cada pantalla. */
val SurfaceHero517 = MagistralPanel2
/** Contorno 517: visible en OLED sin gritar. */
val Outline517 = Color(0xFF30445F)

// ── Formas expresivas (M3E: la forma es señal, no decoración) ──────────────
// M3E añade los radios 20/32/48 dp a la escala. En Compose 1.6 no existen
// como tokens, así que se declaran aquí con los mismos nombres que tendrán
// en material3 1.5.0. Regla de uso: 48 dp solo para el héroe de la pantalla,
// 32 dp para tarjetas de sección, 20 dp para tarjetas de control, 12–16 dp
// para controles pequeños. Una forma distinta = un nivel distinto.
val ShapeHero517 = RoundedCornerShape(48.dp)
val ShapeSection517 = RoundedCornerShape(32.dp)
val ShapeCard517 = RoundedCornerShape(20.dp)
val ShapeControl517 = RoundedCornerShape(16.dp)
val ShapePill517 = RoundedCornerShape(50)

private val Shapes517 = Shapes(
    extraSmall = RoundedCornerShape(4.dp),
    small = RoundedCornerShape(8.dp),
    medium = RoundedCornerShape(12.dp),
    large = RoundedCornerShape(16.dp),
    extraLarge = RoundedCornerShape(32.dp)
)

private val Colors517 = darkColorScheme(
    primary = AuroraCyan,
    onPrimary = ObsidianDeep,
    primaryContainer = Color(0xFF3AB9C6),
    onPrimaryContainer = ObsidianDeep,
    secondary = NeonMagenta,
    onSecondary = TextPrimary,
    tertiary = AmberSignal,
    onTertiary = ObsidianDeep,
    background = MagistralVoid,
    onBackground = TextPrimary,
    surface = ObsidianSoft,
    onSurface = TextPrimary,
    surfaceVariant = ObsidianGlass,
    onSurfaceVariant = TextSecondary,
    outline = Outline517,
    outlineVariant = MagistralLine,
    error = CoralWarn,
    onError = TextPrimary
)

// ── Tipografía ─────────────────────────────────────────────────────────────
// Base: la escala Ivanna existente (15 roles M3). Encima, los roles
// ENFATIZADOS de M3E: mismo tamaño, un peso más, tracking más cerrado. Se
// reservan para UNA cosa por pantalla: el número o titular que debe
// encontrarse 4 veces más rápido (investigación de Google: 46 estudios,
// 18.000 participantes). Si todo es enfático, nada lo es.
private val Sans517 = FontFamily.SansSerif
private val Mono517 = FontFamily.Monospace
private val Serif517 = FontFamily.Serif

/** Escala base 517: idéntica en tamaños a IvannaTypography (sin sorpresas). */
val Ivanna517Typography = Typography(
    displayLarge = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Light, fontSize = 46.sp, letterSpacing = 5.sp),
    displayMedium = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.ExtraLight, fontSize = 33.sp, letterSpacing = 4.sp),
    headlineLarge = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.SemiBold, fontSize = 25.sp, letterSpacing = 0.4.sp),
    headlineMedium = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.SemiBold, fontSize = 20.sp, letterSpacing = 0.2.sp),
    titleLarge = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.SemiBold, fontSize = 18.sp, letterSpacing = 0.5.sp),
    titleMedium = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.SemiBold, fontSize = 15.sp, letterSpacing = 0.35.sp),
    titleSmall = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Medium, fontSize = 13.sp, letterSpacing = 1.sp),
    bodyLarge = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Normal, fontSize = 15.sp),
    bodyMedium = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Normal, fontSize = 13.sp),
    bodySmall = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Normal, fontSize = 12.sp, letterSpacing = 0.15.sp),
    labelLarge = TextStyle(fontFamily = Mono517, fontWeight = FontWeight.Medium, fontSize = 13.sp, letterSpacing = 1.sp),
    labelMedium = TextStyle(fontFamily = Mono517, fontWeight = FontWeight.Medium, fontSize = 11.sp, letterSpacing = 1.sp),
    labelSmall = TextStyle(fontFamily = Mono517, fontWeight = FontWeight.Medium, fontSize = 10.sp, letterSpacing = 0.75.sp)
)

/**
 * Roles enfatizados 517 (M3E `*Emphasized`): mismo tamaño que el rol base,
 * un peso más y tracking cerrado. Uso: UN elemento por pantalla.
 */
object Emphasized517 {
    /** El número héroe: volumen maestro, nivel vivo, dB. */
    val displayEmphasized = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Bold, fontSize = 46.sp, letterSpacing = (-0.5).sp)
    /** El titular de sección que manda en la pantalla. */
    val headlineEmphasized = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Bold, fontSize = 25.sp, letterSpacing = 0.sp)
    /** El título de la tarjeta protagonista. */
    val titleEmphasized = TextStyle(fontFamily = Sans517, fontWeight = FontWeight.Bold, fontSize = 18.sp, letterSpacing = 0.25.sp)
    /** La etiqueta del control activo / seleccionado. */
    val labelEmphasized = TextStyle(fontFamily = Mono517, fontWeight = FontWeight.Bold, fontSize = 13.sp, letterSpacing = 0.5.sp)
    /** Wordmark ceremonial (serif, dorado). */
    val wordmark = TextStyle(fontFamily = Serif517, fontWeight = FontWeight.SemiBold, fontSize = 25.sp, letterSpacing = 2.sp)
}

/** Accesos cortos a los acentos 517 (evitan importar el tema viejo). */
object Accent517 {
    val cyan = AuroraCyan
    val ice = AuroraIce
    val gold = MagistralGold
    val goldHi = MagistralGoldHi
    val magenta = NeonMagenta
    val amber = AmberSignal
    val green = PhosphorGreen
    val red = CoralWarn
    val violet = MagistralViolet
    val line = MagistralLine
    val lineStrong = MagistralLineStrong
    val panel = MagistralPanel
    val panel3 = MagistralPanel3
}

/**
 * Tema 517: envuelve una pantalla con color + tipografía + formas 517.
 * Se aplica por pantalla (no sustituye [com.ivanna.omega.ui.theme.IvannaTheme]
 * global: el cambio es incremental y reversible por pantalla).
 */
@Composable
fun Ivanna517Theme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = Colors517,
        typography = Ivanna517Typography,
        shapes = Shapes517,
        content = content
    )
}
