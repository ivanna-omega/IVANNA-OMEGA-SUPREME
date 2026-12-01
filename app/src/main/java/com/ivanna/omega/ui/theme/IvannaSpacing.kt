package com.ivanna.omega.ui.theme

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Shapes
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

/**
 * IvannaSpacing — escala única de espaciado, radios, bordes y elevación.
 *
 * El inventario encontró 55 valores .dp distintos y 15 radios: este sistema
 * los reemplaza por una escala de 4 px (Linear) con 10 pasos. Todo padding,
 * gap y margen de las pantallas usa estos nombres; ningún literal .dp nuevo
 * en componentes (los 1295 usos actuales se migran por el frente de belleza
 * según el MAPEO de SISTEMA-DISENO.md).
 *
 * Radios (report.md §3): M3 Expressive usa 20/32/48 dp; en pantallas densas
 * y de datos se usan 12/20/28 dp. Los valores son dp planos: NO exigen
 * material3 1.5.0 (ver CHOQUES C-02). Las formas morfeables de 35 lados
 * (Cookie/Clover/Burst) y el morphing en press SÍ exigen 1.5.0: quedan
 * reservados, no se usan.
 *
 * Tarjetas casi invisibles (regla B&O, report.md §6): la tarjeta NO tiene
 * padding propio, ni borde, ni sombra — solo existe el contenido y su
 * etiqueta. El espaciado vive en la LISTA (gaps), no en la caja. La única
 * "caja" permitida es el hairline de 1 px como divisor o como borde fantasma
 * de botón. Elevación: superficies tonales (más claras al subir), NO sombras;
 * la sombra solo existe en la capa flotante (transporte) y en sheets.
 */
@Immutable
data class IvannaSpacing(
    // ── Escala (pasos de 4 px; 2 y 6 solo para micro-ajustes) ─────────────
    val none: Dp = 0.dp,
    val hairline: Dp = 1.dp, // divisor / borde fantasma
    val xxs: Dp = 2.dp,
    val xs: Dp = 4.dp,
    val sm: Dp = 6.dp,
    val md: Dp = 8.dp,
    val lg: Dp = 12.dp,
    val xl: Dp = 16.dp,
    val xxl: Dp = 20.dp,
    val xxxl: Dp = 24.dp,
    val section: Dp = 32.dp,

    // ── Layout ────────────────────────────────────────────────────────────
    val screenMargin: Dp = 16.dp, // margen de pantalla
    val sectionGap: Dp = 24.dp, // entre secciones
    val cardGap: Dp = 12.dp, // entre tarjetas/filas
    val controlGap: Dp = 12.dp, // entre controles
    val rowGap: Dp = 8.dp, // dentro de una fila
    val labelGap: Dp = 4.dp, // etiqueta → control
    val minTouch: Dp = 48.dp, // altura mínima táctil
    val minTouchCompact: Dp = 44.dp, // filas densas
)

/** Radios de esquina del sistema (un solo juego, sin variantes por pantalla). */
object IvannaRadius {
    val small = 12.dp // denso: chips, filas, campos
    val medium = 20.dp // tarjetas, botones, controles (radio base)
    val large = 28.dp // sheets, héroe, tarjetas grandes
    val expressiveLarge = 32.dp // reservado M3E (20/32/48): héroe expresivo
    val expressiveExtraLarge = 48.dp // reservado M3E: héroe / FAB menu
    val pill = 50 // porcentaje: píldoras y StatusPill (RoundedCornerShape(50))
}

/** Formas M3 del tema (valores planos, compatibles con material3 1.2.0). */
val IvannaShapes = Shapes(
    extraSmall = RoundedCornerShape(IvannaRadius.small),
    small = RoundedCornerShape(IvannaRadius.small),
    medium = RoundedCornerShape(IvannaRadius.medium),
    large = RoundedCornerShape(IvannaRadius.large),
    extraLarge = RoundedCornerShape(IvannaRadius.expressiveLarge),
)

/** Elevación: tonal antes que sombra. Solo la capa flotante proyecta sombra. */
object IvannaElevation {
    val flat = 0.dp // tarjetas y contenido: plano, el tono hace el relieve
    val raised = 0.dp // superficie elevada: más clara, sin sombra
    val floating = 4.dp // transporte flotante y sheets: única sombra del sistema
}

val LocalIvannaSpacing = staticCompositionLocalOf { IvannaSpacing() }
