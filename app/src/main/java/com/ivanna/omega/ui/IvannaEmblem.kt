package com.ivanna.omega.ui

import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.ivanna.omega.ui.theme.IvannaDesignSystem
import com.ivanna.omega.ui.theme.IvannaType
import com.ivanna.omega.ui.theme.ivannaGoldBrush

/**
 * IvannaEmblem — emblema Ω en degradado dorado (T1, frente 5).
 *
 * El Ω va en [ivannaGoldBrush] (GoldDeep → GoldBrand → GoldHi → GoldBrand
 * → GoldDeep) dentro de un anillo hairline GoldMuted. Es la marca, no un
 * texto de jerarquía: el glifo usa el estilo Display de la escala (40sp).
 * T5 (2026-11-30): el sizing paramétrico por [size] (`size * 0.62f`) queda
 * retirado — la escala no tiene paso intermedio y la auditoría exige cero
 * tamaños inline; el único call-site es 76.dp en FUSIÓN (47sp → 40sp).
 *
 * PLACEHOLDER — falta el asset de la puerquita dorada con coronita: NO
 * hay asset de la puerquita en el repo, así que el emblema es solo el Ω y
 * el hueco reservado (círculo inferior derecho, borde GoldMuted, vacío)
 * marca dónde va la puerquita cuando exista el asset. No se inventa la
 * puerquita con texto, emoji ni dibujo aproximado.
 *
 * Uso: héroe de FUSIÓN (FusedOperatorsScreen). El héroe de CONTROL
 * (OmniHeroHeader, IvannaOmniComponents.kt, otro frente) aún no lo usa:
 * pendiente de ese frente.
 */
@Composable
fun IvannaEmblem(
    modifier: Modifier = Modifier,
    size: Dp = 76.dp,
    showPiggySlot: Boolean = true,
) {
    val ivannaColors = IvannaDesignSystem.colors
    Box(modifier = modifier.size(size), contentAlignment = Alignment.Center) {
        Box(
            Modifier
                .size(size)
                .clip(CircleShape)
                .border(1.dp, ivannaColors.accentGoldMuted.copy(alpha = 0.6f), CircleShape),
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = "Ω",
                style = IvannaType.Display.copy(brush = ivannaGoldBrush()),
            )
        }
        if (showPiggySlot) {
            // Hueco reservado para la puerquita dorada con coronita
            // (asset pendiente, ver KDoc): círculo vacío, sin contenido.
            Box(
                Modifier
                    .align(Alignment.BottomEnd)
                    .size(size * 0.34f)
                    .clip(CircleShape)
                    .border(1.dp, ivannaColors.accentGoldMuted.copy(alpha = 0.6f), CircleShape)
            )
        }
    }
}
