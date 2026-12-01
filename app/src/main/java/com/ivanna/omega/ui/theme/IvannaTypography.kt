package com.ivanna.omega.ui.theme

import androidx.compose.material3.Typography
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

/**
 * IvannaMagistralTypography — jerarquía de 3 pasos (report.md §6, principio 8).
 *
 * La TIPOGRAFÍA hace la jerarquía; el COLOR hace el significado. Solo 3 pasos:
 *  1. Display / numeral enfatizado — lo único grande de la pantalla (el héroe).
 *  2. Sección sans — títulos de sección y de tarjeta, cuerpo.
 *  3. Micro-etiquetas — 11–12 sp con tracking, mayúsculas, dorado apagado o
 *     texto apagado. Es la "architectural captioning" de B&O.
 * Se evitan los tamaños intermedios sin función: el inventario encontró 36
 * tamaños .sp distintos; este sistema los reemplaza por 9 estilos con nombre.
 *
 * Serif (display/wordmark): la emoción. Sans (todo lo funcional): el trabajo.
 * Mono: SOLO telemetría y valores de control (nunca texto corrido).
 * Regla de énfasis M3 Expressive: el énfasis es PESO, no tamaño (Regular→
 * Medium, Medium→Bold), para que el layout no se mueva al enfatizar.
 * Una sola línea enfatizada por región de pantalla.
 */
object IvannaType {
    val SerifDisplay = FontFamily.Serif // wordmark, titulares ceremoniales, héroe
    val Sans = FontFamily.SansSerif // todo lo funcional
    val Mono = FontFamily.Monospace // telemetría y valores, solo eso

    /** Paso 1 — display: serif, peso 400–500, NUNCA bold; ls 0.06–0.12 em. */
    val Display = TextStyle(
        fontFamily = SerifDisplay,
        fontWeight = FontWeight.Medium,
        fontSize = 40.sp,
        lineHeight = 48.sp,
        letterSpacing = 2.4.sp,
    )

    /** Paso 1 — numeral héroe: el número que importa (Oura), sans enfatizado. */
    val HeroNumeral = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.Bold,
        fontSize = 40.sp,
        lineHeight = 44.sp,
        letterSpacing = 0.sp,
    )

    /** Paso 2 — título de sección. */
    val SectionTitle = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.SemiBold,
        fontSize = 16.sp,
        lineHeight = 22.sp,
        letterSpacing = 0.2.sp,
    )

    /** Paso 2 — título de tarjeta. */
    val CardTitle = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.SemiBold,
        fontSize = 15.sp,
        lineHeight = 20.sp,
        letterSpacing = 0.2.sp,
    )

    /** Paso 2 — cuerpo. */
    val Body = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.Normal,
        fontSize = 14.sp,
        lineHeight = 20.sp,
    )

    /** Paso 2 — cuerpo pequeño / ayuda. */
    val BodySmall = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.Normal,
        fontSize = 13.sp,
        lineHeight = 18.sp,
        letterSpacing = 0.15.sp,
    )

    /** Paso 3 — etiqueta de control. */
    val ControlLabel = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.Medium,
        fontSize = 12.sp,
        lineHeight = 16.sp,
        letterSpacing = 1.sp,
    )

    /** Paso 3 — micro-etiqueta: 11 sp, tracking 2 sp, mayúsculas en el call-site. */
    val MicroLabel = TextStyle(
        fontFamily = Sans,
        fontWeight = FontWeight.Medium,
        fontSize = 11.sp,
        lineHeight = 14.sp,
        letterSpacing = 2.sp,
    )

    /** Mono — valor de un control (el número junto al slider). */
    val ControlValue = TextStyle(
        fontFamily = Mono,
        fontWeight = FontWeight.SemiBold,
        fontSize = 13.sp,
        lineHeight = 16.sp,
        letterSpacing = 0.5.sp,
    )

    /** Mono — telemetría (lecturas en vivo, HUD). */
    val Telemetry = TextStyle(
        fontFamily = Mono,
        fontWeight = FontWeight.Medium,
        fontSize = 11.sp,
        lineHeight = 15.sp,
        letterSpacing = 0.5.sp,
    )
}

/**
 * Mapeo a los 13 slots de Material 3 (1.2.0). Los 236 usos actuales de
 * `MaterialTheme.typography.*` siguen funcionando con la jerarquía nueva:
 * ningún slot queda vacío y ninguno cambia de tamaño de forma que rompa
 * el layout (los tamaños se conservan o se acercan al token más próximo).
 * Nombre distinto de `IvannaTypography` a propósito: ese `val` ya existe en
 * IvannaTheme.kt (legado, no se toca) y este sistema no lo pisa.
 */
val IvannaMagistralTypography = Typography(
    displayLarge = IvannaType.Display,
    displayMedium = IvannaType.HeroNumeral,
    displaySmall = IvannaType.HeroNumeral,
    headlineLarge = IvannaType.SectionTitle,
    headlineMedium = IvannaType.CardTitle,
    headlineSmall = IvannaType.CardTitle,
    titleLarge = IvannaType.CardTitle,
    titleMedium = IvannaType.SectionTitle,
    titleSmall = IvannaType.ControlLabel,
    bodyLarge = IvannaType.Body,
    bodyMedium = IvannaType.BodySmall,
    bodySmall = IvannaType.BodySmall,
    labelLarge = IvannaType.ControlValue,
    labelMedium = IvannaType.ControlLabel,
    labelSmall = IvannaType.MicroLabel,
)
