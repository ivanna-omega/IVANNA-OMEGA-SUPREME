package com.ivanna.omega.ui.magistral517

import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.runtime.Composable
import androidx.compose.runtime.State
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.animateColorAsState
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.Dp

/**
 * Motion517 — el sistema de movimiento de la 517.
 *
 * Principio M3E: el movimiento NO es decoración; es física con significado.
 * En M3E el motion se define con muelles (damping ratio + stiffness), no con
 * duraciones y curvas bezier. Hay dos esquemas: `standard()` (amortiguado,
 * sin rebote, para superficies utilitarias) y `expressive()` (rebote visible,
 * para héroes e interacciones clave). Cada esquema tiene 6 specs: espaciales
 * (posición/tamaño/forma: fast, default, slow) y de efectos (color/opacidad:
 * fast, default, slow, siempre amortiguados al 100% para que el color nunca
 * «rebote»).
 *
 * Este archivo replica esos valores con `spring()` de Compose 1.6 (el stack
 * actual del repo; `MotionScheme` no existe hasta material3 1.5.0). Cuando el
 * repo migre, cada spec se sustituye 1:1 por su equivalente de
 * `MotionScheme.expressive()` / `.standard()` sin tocar las pantallas.
 *
 * Valores (de la documentación M3E):
 * - expressive fast spatial:   damping 0.6, stiffness 800  (rebote marcado)
 * - expressive default spatial: damping 0.8, stiffness 380 (rebote suave)
 * - expressive slow spatial:   damping 0.8, stiffness 200  (deriva pesada)
 * - standard fast spatial:     damping 0.9, stiffness 1400 (seco, preciso)
 * - standard default spatial:  damping 0.9, stiffness 700
 * - effects (ambos esquemas):  damping 1.0, sin rebote (el color no rebota)
 *
 * PORQUÉ de cada uso (regla 517: cada animación con un porqué):
 * - fastSpatial: el dedo acaba de tocar algo → la respuesta debe ser
 *   inmediata y con vida (pulsar un toggle, abrir un grupo de botones).
 * - defaultSpatial: algo cambia de lugar o tamaño por una acción del usuario
 *   (cambio de tab, tarjeta que se expande, indicador del dock).
 * - slowSpatial: el héroe de la pantalla respira (anillo de nivel, wordmark).
 * - effects: color/opacidad SIEMPRE calmados (damping 1.0): un color que
 *   rebota parece un error, no una respuesta.
 * - press: el botón se encoge al pulsar (squish M3E): confirma el toque sin
 *   esperar a que el audio responda.
 */
object Motion517 {
    // ── Espaciales expresivos (con rebote: la UI «vive») ───────────────────
    fun <T> fastSpatial() = spring<T>(dampingRatio = 0.6f, stiffness = 800f)
    fun <T> defaultSpatial() = spring<T>(dampingRatio = 0.8f, stiffness = 380f)
    fun <T> slowSpatial() = spring<T>(dampingRatio = 0.8f, stiffness = 200f)

    // ── Espaciales estándar (sin rebote: superficies densas/utilitarias) ───
    fun <T> fastStandard() = spring<T>(dampingRatio = 0.9f, stiffness = 1400f)
    fun <T> defaultStandard() = spring<T>(dampingRatio = 0.9f, stiffness = 700f)

    // ── Efectos (color/opacidad: siempre amortiguados, sin rebote) ─────────
    fun <T> fastEffects() = spring<T>(dampingRatio = 1.0f, stiffness = 1400f)
    fun <T> defaultEffects() = spring<T>(dampingRatio = 1.0f, stiffness = 700f)
    fun <T> slowEffects() = spring<T>(dampingRatio = 1.0f, stiffness = 380f)

    // ── Legado: solo donde un muelle no tiene sentido (desvanecido puro) ───
    fun fadeFast() = tween<Float>(durationMillis = 120)
    fun fadeDefault() = tween<Float>(durationMillis = 220)
}

/** Float animado con el muelle expresivo por defecto (cambios de tamaño/posición). */
@Composable
fun animateFloat517(target: Float, expressive: Boolean = true): State<Float> =
    animateFloatAsState(
        targetValue = target,
        animationSpec = if (expressive) Motion517.defaultSpatial() else Motion517.defaultStandard(),
        label = "float517"
    )

/** Dp animado con el muelle expresivo por defecto. */
@Composable
fun animateDp517(target: Dp, expressive: Boolean = true): State<Dp> =
    animateDpAsState(
        targetValue = target,
        animationSpec = if (expressive) Motion517.defaultSpatial() else Motion517.defaultStandard(),
        label = "dp517"
    )

/** Color animado con spec de efectos (amortiguado: el color nunca rebota). */
@Composable
fun animateColor517(target: Color): State<Color> =
    animateColorAsState(
        targetValue = target,
        animationSpec = Motion517.defaultEffects(),
        label = "color517"
    )

/**
 * Escala de pulsación M3E (squish): el control se encoge a 0.96 mientras el
 * dedo lo toca y vuelve con rebote al soltar. PORQUÉ: el usuario siente que
 * tocó algo antes de que el audio responda; sin esto el botón parece muerto
 * durante los ~120 ms del debounce del DSP.
 */
@Composable
fun pressScale517(pressed: Boolean): State<Float> =
    animateFloatAsState(
        targetValue = if (pressed) 0.96f else 1f,
        animationSpec = spring(dampingRatio = 0.6f, stiffness = 800f),
        label = "press517"
    )

/** Stiffness de referencia para que el script de verificación la contraste. */
object Motion517Tokens {
    const val EXPRESSIVE_FAST_DAMPING = 0.6f
    const val EXPRESSIVE_FAST_STIFFNESS = 800f
    const val EXPRESSIVE_DEFAULT_DAMPING = 0.8f
    const val EXPRESSIVE_DEFAULT_STIFFNESS = 380f
    const val EFFECTS_DAMPING = 1.0f
    @Suppress("unused")
    fun currentSpecSummary(): String =
        "fastSpatial=spring(0.6/800) defaultSpatial=spring(0.8/380) " +
            "slowSpatial=spring(0.8/200) effects=spring(1.0/*)"
}
