package com.ivanna.omega.ui.theme

import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.SwitchDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider

/**
 * IvannaDesignSystem — PUNTO DE ENTRADA ÚNICO del sistema de diseño magistral.
 *
 * Todo componente lee el tema desde aquí: colores semánticos
 * ([LocalIvannaColors]), espaciado ([LocalIvannaSpacing]) y los slots de
 * Material 3 (colorScheme / typography / shapes). El movimiento vive en
 * [IvannaMotion] (frente de movimiento: `MOTION.md`, mismo directorio del
 * frente; este archivo no lo duplica ni lo redefine).
 *
 * CAPA 3 (componente): los tokens de componente son ALIAS de la capa
 * semántica, no valores nuevos ([IvannaComponents]). Si un componente
 * necesita un color que no existe como rol semántico, el rol se añade en
 * [IvannaColors]; nunca se inventa un color en el componente.
 *
 * ENGANCHE (lo hace el frente de belleza, NO este archivo):
 * `MainActivity.kt:440`, dentro de `OmegaApp()` (línea 372), hoy dice
 * `IvannaTheme { … }`. El cambio es una línea:
 *     IvannaMagistralTheme { … }   // en lugar de IvannaTheme { … }
 * `IvannaTheme` (Aurora Obsidiana v3.0, `IvannaTheme.kt`) queda como LEGADO:
 * no se borra hasta que la migración de los 1848 usos termine (ver MAPEO en
 * SISTEMA-DISENO.md). Nada de este sistema toca `MainActivity.kt`,
 * `IvannaNavigation.kt` ni `IvannaRoute.kt`.
 *
 * SAFMUS: todo `Slider` de la app resuelve al wrapper de
 * `SafmusComposeSlider.kt` (único import permitido de M3 Slider). Los
 * colores del slider se fijan con [IvannaComponents.safmusSliderColors];
 * jamás se importa `androidx.compose.material3.Slider` fuera del wrapper.
 */
@Composable
fun IvannaMagistralTheme(content: @Composable () -> Unit) {
    val colors = IvannaColors()
    CompositionLocalProvider(
        LocalIvannaColors provides colors,
        LocalIvannaSpacing provides IvannaSpacing(),
    ) {
        MaterialTheme(
            colorScheme = ivannaDarkColorScheme(colors),
            typography = IvannaMagistralTypography,
            shapes = IvannaShapes,
            content = content,
        )
    }
}

/** Atajo de lectura para los componentes: `IvannaDesignSystem.colors`. */
object IvannaDesignSystem {
    val colors: IvannaColors
        @Composable get() = LocalIvannaColors.current
    val spacing: IvannaSpacing
        @Composable get() = LocalIvannaSpacing.current
}

/**
 * Tokens de componente (capa 3): alias de roles semánticos + espaciado +
 * tipografía. Estados: normal / activo / deshabilitado / error (ver
 * SISTEMA-DISENO.md §Componentes para la tabla completa).
 */
object IvannaComponents {

    /** Slider SAFMUS: pista activa y thumb dorado de marca; valor en mono dorado apagado. */
    @Composable
    fun safmusSliderColors(colors: IvannaColors = LocalIvannaColors.current) =
        SliderDefaults.colors(
            thumbColor = colors.accentGold,
            activeTrackColor = colors.accentGold,
            inactiveTrackColor = colors.trackInactive,
            activeTickColor = colors.canvas,
            inactiveTickColor = colors.canvas,
            disabledThumbColor = colors.textDisabled,
            disabledActiveTrackColor = colors.disabledFill,
            disabledInactiveTrackColor = colors.trackInactive,
            disabledActiveTickColor = colors.canvas,
            disabledInactiveTickColor = colors.canvas,
        )

    /** Interruptor: ON = pista dorada + thumb tinta; OFF = pista transparente con borde hairline. */
    @Composable
    fun switchColors(colors: IvannaColors = LocalIvannaColors.current) =
        SwitchDefaults.colors(
            checkedThumbColor = colors.onAccent,
            checkedTrackColor = colors.accentGold,
            checkedBorderColor = colors.accentGold,
            uncheckedThumbColor = colors.textMuted,
            uncheckedTrackColor = colors.canvas,
            uncheckedBorderColor = colors.border,
            disabledCheckedThumbColor = colors.textDisabled,
            disabledCheckedTrackColor = colors.disabledFill,
            disabledCheckedBorderColor = colors.borderDisabled,
            disabledUncheckedThumbColor = colors.textDisabled,
            disabledUncheckedTrackColor = colors.canvas,
            disabledUncheckedBorderColor = colors.borderDisabled,
        )

    /** Botón primario: UNA acción por pantalla. Relleno dorado, texto tinta. */
    @Composable
    fun primaryButtonColors(colors: IvannaColors = LocalIvannaColors.current) =
        ButtonDefaults.buttonColors(
            containerColor = colors.accentGold,
            contentColor = colors.onAccent,
            disabledContainerColor = colors.disabledFill,
            disabledContentColor = colors.textDisabled,
        )

    /** Botón fantasma (B&O): fondo transparente, borde hairline 1 px dorado apagado. El contorno ES la affordance. */
    @Composable
    fun ghostButtonColors(colors: IvannaColors = LocalIvannaColors.current) =
        ButtonDefaults.outlinedButtonColors(
            containerColor = colors.canvas,
            contentColor = colors.accentGoldMuted,
            disabledContainerColor = colors.canvas,
            disabledContentColor = colors.textDisabled,
        )

    /** Botón de texto: sin fondo ni borde; solo para acciones terciarias. */
    @Composable
    fun textButtonColors(colors: IvannaColors = LocalIvannaColors.current) =
        ButtonDefaults.textButtonColors(
            containerColor = colors.canvas,
            contentColor = colors.textSecondary,
            disabledContainerColor = colors.canvas,
            disabledContentColor = colors.textDisabled,
        )
}
