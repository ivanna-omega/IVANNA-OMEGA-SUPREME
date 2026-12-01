package com.ivanna.omega.ui.theme

import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color

/**
 * IvannaColors — CAPA 2 del sistema de diseño magistral (semántica).
 *
 * Cada color tiene UN rol nombrado por su uso, nunca por su hue. La app es
 * solo oscura: no hay modo claro (el canvas cálido casi-negro ES la marca).
 * Los componentes leen estos roles (vía [LocalIvannaColors] o
 * `MaterialTheme.colorScheme`); jamás un hex crudo ni una primitiva.
 *
 * Regla 90/10 (report.md §6, principio 2): ~90% del viewport es neutro
 * (canvas + superficies + texto), ~10% es acento, y el acento es dorado.
 * El cian/cobalto/esmeralda son SIGNIFICADO (vivo/sistema/éxito), no acento.
 */
@Immutable
data class IvannaColors(
    // ── Superficies: se aclaran al subir (950 → 900 → 850 → 800) ──────────
    val canvas: Color = IvannaPrimitives.Neutral950,
    val surface: Color = IvannaPrimitives.Neutral900,
    val surfaceRaised: Color = IvannaPrimitives.Neutral850,
    val surfaceHighest: Color = IvannaPrimitives.Neutral800,
    val surfaceInset: Color = IvannaPrimitives.Neutral950, // campos hundidos = canvas
    val scrim: Color = IvannaPrimitives.Neutral950.copy(alpha = IvannaPrimitives.AlphaScrim),

    // ── Texto: off-white cálido, nunca #FFFFFF en cuerpo ───────────────────
    val textPrimary: Color = IvannaPrimitives.Neutral100,
    val textSecondary: Color = IvannaPrimitives.Neutral400,
    // T2 (2026-12-01): Neutral600 = 2.63:1 sobre canvas, FALLA AA (4.5:1);
    // Neutral500 = 5.17:1 sobre canvas, PASA AA. El rol queda seguro para
    // usos futuros; los archivos de esta oleada usan textSecondary, no este rol.
    val textMuted: Color = IvannaPrimitives.Neutral500,
    val textDisabled: Color = IvannaPrimitives.Neutral600.copy(
        alpha = IvannaPrimitives.AlphaDisabled
    ),

    // ── Acento dorado: UN acento por región, nunca dos ─────────────────────
    val accentGold: Color = IvannaPrimitives.GoldBrand, // héroe, primario, emblema
    val accentGoldMuted: Color = IvannaPrimitives.GoldMuted, // micro, reglas, eyebrow
    val accentGoldVivid: Color = IvannaPrimitives.GoldVivid, // activo / advertencia
    val onAccent: Color = IvannaPrimitives.GoldInk, // texto/botón sobre dorado

    // ── Señal (significado, no acento) ─────────────────────────────────────
    val live: Color = IvannaPrimitives.CyanLive, // vivo / telemetría
    val liveDim: Color = IvannaPrimitives.CyanLive.copy(alpha = 0.55f),
    val system: Color = IvannaPrimitives.CobaltSystem, // ruta / daemon / sistema
    val success: Color = IvannaPrimitives.EmeraldSuccess,
    val warning: Color = IvannaPrimitives.GoldVivid, // ámbar = familia dorada
    val danger: Color = IvannaPrimitives.Danger,

    // ── Bordes: hairline 1px, nunca cajas pesadas ──────────────────────────
    val borderHairline: Color = IvannaPrimitives.Neutral300.copy(alpha = 0.13f),
    val border: Color = IvannaPrimitives.Neutral700,
    val borderStrong: Color = IvannaPrimitives.Neutral600,
    val borderDisabled: Color = IvannaPrimitives.Neutral700.copy(
        alpha = IvannaPrimitives.AlphaDisabled
    ),

    // ── Estados ────────────────────────────────────────────────────────────
    val disabledFill: Color = IvannaPrimitives.Neutral800.copy(
        alpha = IvannaPrimitives.AlphaDisabled
    ),
    val trackInactive: Color = IvannaPrimitives.Neutral700.copy(
        alpha = IvannaPrimitives.AlphaTrackInactive
    ),
)

/** Degradado dorado del emblema (puerquita/Ω): marca → luz → marca → profundo. */
fun ivannaGoldBrush(): Brush = Brush.horizontalGradient(
    listOf(
        IvannaPrimitives.GoldDeep,
        IvannaPrimitives.GoldBrand,
        IvannaPrimitives.GoldHi,
        IvannaPrimitives.GoldBrand,
        IvannaPrimitives.GoldDeep,
    )
)

/**
 * Mapeo a Material 3 (1.2.0, el fijado en el proyecto — ver CHOQUES C-02).
 * El dorado de marca es `primary`: así los Switch/Slider/Button sin color
 * explícito dejan de salir morados (el fallo que IvannaTheme v3.0 ya corrigió
 * con cian; aquí el primario pasa a ser dorado, como manda la marca).
 * `secondary` es dorado apagado (nunca cian: el cian es señal, no acento).
 * `tertiary` es cian vivo: solo donde el componente pide explícitamente
 * el tercer rol (telemetría), nunca como acento decorativo.
 */
fun ivannaDarkColorScheme(colors: IvannaColors = IvannaColors()) = darkColorScheme(
    primary = colors.accentGold,
    onPrimary = colors.onAccent,
    primaryContainer = colors.accentGoldMuted,
    onPrimaryContainer = colors.onAccent,
    secondary = colors.accentGoldMuted,
    onSecondary = colors.onAccent,
    tertiary = colors.live,
    onTertiary = colors.canvas,
    background = colors.canvas,
    onBackground = colors.textPrimary,
    surface = colors.surface,
    onSurface = colors.textPrimary,
    surfaceVariant = colors.surfaceRaised,
    onSurfaceVariant = colors.textSecondary,
    surfaceContainer = colors.surface,
    surfaceContainerLow = colors.canvas,
    surfaceContainerHigh = colors.surfaceRaised,
    surfaceContainerHighest = colors.surfaceHighest,
    outline = colors.border,
    outlineVariant = colors.borderHairline,
    error = colors.danger,
    onError = colors.textPrimary,
)

val LocalIvannaColors = staticCompositionLocalOf { IvannaColors() }
