package com.ivanna.omega.ui.theme

import android.provider.Settings
import androidx.compose.animation.core.FiniteAnimationSpec
import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.interaction.InteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.hapticfeedback.HapticFeedback
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalContext

/**
 * IvannaMotion — lenguaje de movimiento IVANNA (UI MAGISTRAL).
 *
 * Formulado 2026-11-30 desde la investigación "Best Mobile App UIs"
 * (report.md §§4, 6, 8 + 10 principios). Ver `~/workspace/fleet/ui-magistral/MOTION.md`.
 *
 * REGLA DE ORO: cada animación tiene un PORQUÉ (orientar, confirmar, revelar,
 * dar feedback). Nunca decoración. Si es el spring/tween por defecto de Compose,
 * no basta: todo pasa por aquí.
 *
 * DOS REGISTROS, UN SOLO PREMIUM:
 * - PREMIUM (único registro para navegación y UI densa/pro): 350–600 ms,
 *   cubic-bezier(0.4, 0, 0.2, 1), cero overshoot. Springs estándar damping 0.9.
 * - EXPRESIVO (solo héroe / gesto principal): damping 0.6–0.8, con rebote.
 *   Únicos usos: lanzar un objeto sonoro, morph de preset, bypass maestro.
 * - EFECTOS (color / opacidad / elevación): damping 1.0 SIEMPRE. Un color que
 *   rebota es un glitch, no una animación.
 *
 * FÍSICA, NO DURACIONES: los springs se especifican por rigidez (stiffness) y
 * ratio de amortiguación (dampingRatio = ζ). Nota aritmética: el héroe de la
 * investigación (rigidez 300, amortiguación 24, masa 0.8) da
 * ζ = 24 / (2·√(300·0.8)) ≈ 0.77, no 0.72. En Compose `spring()` el parámetro
 * dampingRatio ES ζ, así que el héroe se fija directamente en ζ = 0.72
 * (dentro de la banda expresiva 0.6–0.8). Overshoot a ζ=0.72: ~3.8%.
 * A ζ=0.9 el overshoot es ~0.15% (invisible): por eso el estándar no rebota.
 *
 * DURACIONES (móvil ~30% más corto que escritorio):
 * micro 100–150 ms (press, toggle, ripple) · pequeña 150–250 ms (tooltip,
 * dropdown, fade) · media 250–400 ms (panel, expansión de tarjeta, transición
 * de página) · navegación premium 350–600 ms. Nunca lineal. Nunca >500 ms en
 * acciones rutinarias. <100 ms no se anima (se siente instantáneo).
 *
 * AMBIENTE vs RESPUESTA: el tope de 500 ms y la prohibición de lo lineal
 * aplican al movimiento que RESPONDE a una acción. El movimiento AMBIENTE
 * (continuo, vivo: respiración del orbe, rotación FotoHolo, visualizadores)
 * está exento del tope, pero debe ser solo transform/opacity y debe
 * detenerse con reduced-motion ([rememberIvannaReduceMotion]).
 *
 * RENDIMIENTO: animar solo transform/opacity (hilo del compositor, 60 fps).
 * Nunca top/left/width/height/box-shadow (reflow + repintado en CPU).
 * El dibujo Canvas por datos (FFT, osciloscopio) es contenido, no animación
 * de UI: queda fuera de esta regla, pero no inventa interpolación.
 *
 * DISPONIBILIDAD (Compose 1.6.0 / material3 1.2.0, verificado 2026-11-30):
 * `spring()`, `tween()`, `CubicBezierEasing`, `graphicsLayer`,
 * `HapticFeedbackType` existen y se usan aquí. NO existen en estas versiones:
 * `MotionScheme.expressive()` (exige material3 ≥1.3.0), `SharedTransitionLayout`
 * (exige Compose 1.7.0+), `animatedShapes()` (M3E). Las transiciones de
 * elemento compartido del lenguaje quedan marcadas como "requiere bump" en
 * MOTION.md hasta que la CI lo verifique. Rive NO es dependencia del proyecto:
 * el héroe se especifica para construirse con Rive O con Compose Canvas.
 */
object IvannaMotion {

    // ── Duraciones (ms) ─────────────────────────────────────────────────────
    /** Micro: press, toggle, ripple. */
    const val MICRO_MS = 120
    const val MICRO_MIN_MS = 100
    const val MICRO_MAX_MS = 150

    /** Pequeña: tooltip, dropdown, fade. */
    const val SMALL_MS = 200
    const val SMALL_MIN_MS = 150
    const val SMALL_MAX_MS = 250

    /** Media: panel, expansión de tarjeta, transición de página. */
    const val MEDIUM_MS = 300
    const val MEDIUM_MIN_MS = 250
    const val MEDIUM_MAX_MS = 400

    /** Navegación premium (único registro para navegar). */
    const val NAV_MS = 450
    const val NAV_MIN_MS = 350
    const val NAV_MAX_MS = 600

    /** Tope duro: ninguna acción rutinaria supera 500 ms. */
    const val ROUTINE_MAX_MS = 500

    /** Por debajo de 100 ms no se anima: se siente instantáneo. */
    const val INSTANT_THRESHOLD_MS = 100

    // ── Easings ─────────────────────────────────────────────────────────────
    /**
     * Easing premium: cubic-bezier(0.4, 0, 0.2, 1). Es exactamente
     * `FastOutSlowInEasing` de Compose; se nombra explícito para que el
     * lenguaje no dependa de un alias. Nunca lineal: `LinearEasing` está
     * prohibido en UI (solo se tolera dentro de un pulso ambiente continuo,
     * nunca como respuesta a una acción).
     */
    val PremiumEasing = CubicBezierEasing(0.4f, 0f, 0.2f, 1f)

    // ── Springs ─────────────────────────────────────────────────────────────
    // dampingRatio es ζ directamente. stiffness en Compose (masa implícita 1).
    object Spring {

        /**
         * HÉROE (expresivo): ζ=0.72, rigidez 300. Solo para el héroe / gesto
         * principal: lanzar un objeto sonoro, morph de preset, bypass maestro.
         * Overshoot ~3.8%: visible, contenido, nunca en UI densa.
         */
        fun <T> hero(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.72f, stiffness = 300f)

        /** Expresivo rápido (M3E fast spatial expresivo): ζ=0.6, rigidez 800. */
        fun <T> expressiveFast(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.6f, stiffness = 800f)

        /** Expresivo por defecto (M3E default spatial expresivo): ζ=0.8, rigidez 380. */
        fun <T> expressiveDefault(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.8f, stiffness = 380f)

        /** Expresivo lento (M3E slow spatial expresivo): ζ=0.8, rigidez 200. */
        fun <T> expressiveSlow(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.8f, stiffness = 200f)

        /**
         * ESTÁNDAR (todo lo denso/pro): ζ=0.9, rigidez 700. Sin rebote
         * visible (overshoot ~0.15%). Es el spring por defecto de IVANNA.
         */
        fun <T> standard(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.9f, stiffness = 700f)

        /** Estándar rápido (M3E fast spatial): ζ=0.9, rigidez 1400. */
        fun <T> standardFast(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.9f, stiffness = 1400f)

        /** Estándar lento (M3E slow spatial): ζ=0.9, rigidez 300. */
        fun <T> standardSlow(): FiniteAnimationSpec<T> = spring(dampingRatio = 0.9f, stiffness = 300f)

        /**
         * EFECTOS (color / opacidad / elevación): ζ=1.0 SIEMPRE. Nunca rebotan.
         * Un color que rebota muestra un tono incorrecto y se lee como glitch.
         */
        fun <T> effects(): FiniteAnimationSpec<T> = spring(dampingRatio = 1.0f, stiffness = 700f)
    }

    // ── Tweens (navegación y fades) ─────────────────────────────────────────
    object Tween {
        /** Transición de pantalla premium: 450 ms, bezier premium, cero overshoot. */
        fun nav(durationMillis: Int = NAV_MS): FiniteAnimationSpec<Float> =
            tween(durationMillis = durationMillis, easing = PremiumEasing)

        /** Fade / entrada pequeña. */
        fun small(): FiniteAnimationSpec<Float> =
            tween(durationMillis = SMALL_MS, easing = PremiumEasing)

        /** Entrada media (panel, tarjeta). */
        fun medium(): FiniteAnimationSpec<Float> =
            tween(durationMillis = MEDIUM_MS, easing = PremiumEasing)
    }

    // ── Press: escala + háptico ──────────────────────────────────────────────
    /** Escala de press en cada cambio de estado (regla Airbnb/M3E). */
    const val PRESS_SCALE = 0.97f

    /**
     * Escala animada de press: el llamador conecta `pressed` con
     * `interactionSource.collectIsPressedAsState()` (ver [rememberIvannaPressed]).
     * La animación usa el spring estándar: el press confirma sin rebotar.
     */
    @Composable
    fun rememberPressScale(pressed: Boolean): Float {
        val scale by animateFloatAsState(
            targetValue = if (pressed) PRESS_SCALE else 1f,
            animationSpec = Spring.standard(),
            label = "ivanna-press",
        )
        return scale
    }

    /** Lee el estado pressed de una InteractionSource (para [rememberPressScale]). */
    @Composable
    fun rememberIvannaPressed(interactionSource: InteractionSource): Boolean {
        val pressed by interactionSource.collectIsPressedAsState()
        return pressed
    }

    /** Aplica una escala (ya animada) solo con transform: nunca layout. */
    fun Modifier.ivannaPressScale(scale: Float): Modifier = graphicsLayer {
        scaleX = scale
        scaleY = scale
    }

    // ── Hápticos ────────────────────────────────────────────────────────────
    /**
     * Tick ligero en cada cambio de estado visual. `TextHandleMove` es el
     * tipo háptico más leve disponible en Compose 1.6.0; verificar en el
     * Moto G85 que se sienta como tick y no como vibración.
     */
    fun HapticFeedback.ivannaTick() {
        performHapticFeedback(HapticFeedbackType.TextHandleMove)
    }

    /** Confirmación (bypass maestro, preset aplicado, gesto héroe completado). */
    fun HapticFeedback.ivannaConfirm() {
        performHapticFeedback(HapticFeedbackType.LongPress)
    }

    // ── Entradas escalonadas ────────────────────────────────────────────────
    /**
     * Paso entre elementos al construir una cadena por etapas (al cargar un
     * preset, las etapas del Signal Path entran una por una). El valor actual
     * del código (90 ms) queda dentro de tolerancia; el tope es lo nuevo:
     * el retraso total nunca supera 400 ms aunque la cadena sea larga.
     */
    const val STAGGER_STEP_MS = 80
    const val STAGGER_MAX_DELAY_MS = 400

    /** Retraso de entrada del elemento `index`, con tope total. */
    fun staggerDelayMs(index: Int): Int =
        (index * STAGGER_STEP_MS).coerceAtMost(STAGGER_MAX_DELAY_MS)

    // ── Ambiente (exento del tope de 500 ms) ────────────────────────────────
    /**
     * Respiración del orbe: ciclo 2400 ms (valor actual de MagistralScreens,
     * conservado). Ambiente, no respuesta: por eso supera 500 ms.
     */
    const val ORBE_BREATH_MS = 2400

    /** Rotación FotoHolo: 0.35 rad/s (valor actual, conservado). */
    const val FOTOHOLO_ROTATION_RAD_PER_S = 0.35f

    // ── Reduced motion ──────────────────────────────────────────────────────
    /**
     * True si el usuario desactivó las animaciones del sistema
     * (escala de animación = 0). Sin esto, el movimiento ambiente no se
     * detiene nunca. No hay bandera de sistema "reduce motion" en Android
     * <16: esta es la señal disponible. Falta un interruptor propio en la
     * app (tarea del frente UI, no de este archivo).
     */
    @Composable
    fun rememberReduceMotion(): Boolean {
        val context = LocalContext.current
        return remember {
            Settings.Global.getFloat(
                context.contentResolver,
                Settings.Global.ANIMATOR_DURATION_SCALE,
                1f,
            ) == 0f
        }
    }
}
