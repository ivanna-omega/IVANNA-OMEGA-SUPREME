package com.ivanna.omega.audio.engine

/**
 * ShedMixController — rampa del shed de la Ruta A (F7a, v2.5.512, Lote 9).
 *
 * Sustituye el interruptor duro `if (!loopOverloaded)` de v2.5.375 (el DSP
 * pasaba de procesado a cero en UN solo bloque de 6.67 ms y volvía: bajo
 * sobrecarga sostenida el shed flameaba -> tronidos) por un `dspMix`
 * suavizado exponencial hacia 0/1. Logica pura, sin Android: probada en JVM.
 *
 * TAU ELEGIDO: 40 ms (punto medio del rango 30-50 ms aprobado por el
 * consejo; 30 es mas agresivo, 50 mas seguro). Calculo por bloque:
 *   dt    = 320 frames @ 48 kHz = 6.6667 ms
 *   alpha = 1 - exp(-dt/tau) = 1 - exp(-6.6667/40) = 1 - exp(-0.16667)
 *         ~= 0.1535 por bloque
 *   95 % del recorrido en ~3*tau = 120 ms (~18 bloques)
 *   99 % del recorrido en ~4.6*tau = 184 ms (~28 bloques)
 *   por debajo del umbral de omision (0.01) en ~28 bloques (~185 ms)
 * El dt real del bloque se pasa en cada `update()` (no se asume 6.67 ms).
 *
 * UMBRALES:
 * - dspMix < 0.01: se omite la llamada a DSP (se conserva el ahorro de CPU
 *   del shed duro; `buffer` ya es el seco porque el DSP no corrio).
 * - dspMix > 0.99: DSP completo, sin mezcla.
 * - En medio: se procesa y se mezcla por muestra
 *   `buffer = dryRef + dspMix * (procesado - dryRef)`. dryRef y procesado
 *   son EL MISMO BLOQUE (dryRef se copia del buffer antes del DSP, mismos
 *   indices, misma entrada): estan sample-aligned por construccion, asi que
 *   esta mezcla NO es el crossfade dry/processed entre ramas con latencia
 *   distinta BLOQUEADO por R8 (ese nunca se implementa aqui). No hay peine:
 *   es (1-m)*seco + m*procesado en el mismo instante de tiempo.
 *
 * UNA SOLA RAMPA EFECTIVA (condicion del consejo, Rol 5): esta es la unica
 * rampa del camino del shed. La rampa de mixGain 0046 (tau 0.60 s, en
 * PlaybackCaptureService) es OTRO mecanismo preexistente — intensidad del
 * delta reinyectado, no encendido/apagado del DSP — y no se toca ni se
 * duplica aqui. La rampa de controles F3c vive en el camino de controles,
 * no en este.
 *
 * EL SHED MANDA EN SATURACION EXTREMA (condicion del consejo, Rol 3,
 * obligatoria): con saturacion extrema `dspMix` se fuerza a 0 EN EL MISMO
 * BLOQUE y el DSP queda cortado aunque la rampa estuviera a medio camino.
 * El crossfade NUNCA convierte el shed en un "siempre encendido".
 * Saturacion extrema = CUALQUIERA de (todas con senal VIVA en el bucle):
 *  1. Sobrecarga sostenida: `loopOverloaded` N bloques seguidos
 *     (EXTREME_OVERLOAD_BLOCKS = 30, ~200 ms; a esas alturas la rampa de
 *     40 ms ya llevo dspMix a ~0.008, asi que el forzado es una guarda,
 *     no la transicion).
 *  2. Backlog del anillo: pendientes >= 12/16 slots (el DSP va >= ~80 ms
 *     por detras; el lector esta a punto de descartar).
 *  3. Drops con sobrecarga: bloques descartados por el anillo mientras
 *     `loopOverloaded` es true.
 *  4. Underruns con sobrecarga: underruns nuevos del AudioTrack mientras
 *     `loopOverloaded` es true.
 * NO se usa `AudioThreadBudgetGuard.isDegradingActive`/`budgetBypasses`
 * como senal extrema: `canExecute()` NO LO LLAMA NADIE en este codigo, asi
 * que ese contador es siempre 0 (senal muerta); la sobrecarga sostenida
 * (condicion 1) cubre el mismo modo de fallo con senal viva. Ver F7.md.
 */
class ShedMixController(
    val tauMs: Float = TAU_MS_DEFAULT,
    val skipThreshold: Float = SKIP_THRESHOLD,
    val fullThreshold: Float = FULL_THRESHOLD,
) {
    companion object {
        /** Tau de la rampa exponencial (ver cabecera: 40 ms, punto medio de 30-50 ms). */
        const val TAU_MS_DEFAULT = 40f
        /** Por debajo: se omite la llamada a DSP (ahorro de CPU del shed). */
        const val SKIP_THRESHOLD = 0.01f
        /** Por encima: DSP completo sin mezcla. */
        const val FULL_THRESHOLD = 0.99f
        /** Saturacion extrema: sobrecarga sostenida N bloques seguidos (~200 ms). */
        const val EXTREME_OVERLOAD_BLOCKS = 30
        /** Saturacion extrema: anillo con N slots pendientes de 16. */
        const val EXTREME_PENDING_SLOTS = 12
    }

    /** Mezcla DSP actual: 0 = seco (shed total), 1 = DSP completo. Arranca en 0 (fade-in al arrancar). */
    var dspMix: Float = 0f
        private set

    /** Bloques consecutivos con overloaded==true (se resetea al recuperarse). */
    var overloadStreak: Int = 0
        private set

    /** true si la ultima actualizacion disparo el corte por saturacion extrema. */
    var extremeActive: Boolean = false
        private set

    /** Motivo del ultimo corte extremo ("" si no hay). Solo diagnostico/log. */
    var extremeReason: String = ""
        private set

    /**
     * Avanza un bloque. `overloaded` es el `loopOverloaded` del bucle
     * (carga de la vuelta anterior > 100 %); `ringPending` es
     * `blockRing.pending()`; `newDrops`/`newUnderruns` son los deltas de
     * `blockRing.droppedBlocks` / `adaptiveLatency.underrunCount` desde el
     * bloque anterior; `dtMs` es la duracion real del bloque en ms.
     * Devuelve el `dspMix` resultante.
     */
    fun update(
        overloaded: Boolean,
        ringPending: Int,
        newDrops: Long,
        newUnderruns: Int,
        dtMs: Float,
    ): Float {
        if (overloaded) overloadStreak++ else overloadStreak = 0
        val extreme = isExtreme(overloaded, ringPending, newDrops, newUnderruns)
        extremeActive = extreme
        extremeReason = if (!extreme) "" else when {
            overloadStreak >= EXTREME_OVERLOAD_BLOCKS ->
                "sobrecarga-sostenida($overloadStreak bloques)"
            ringPending >= EXTREME_PENDING_SLOTS ->
                "backlog-anillo($ringPending/16)"
            overloaded && newDrops > 0L ->
                "drops-con-sobrecarga(+$newDrops)"
            overloaded && newUnderruns > 0 ->
                "underruns-con-sobrecarga(+$newUnderruns)"
            else -> "extrema"
        }
        if (extreme) {
            // EL SHED MANDA: corte inmediato aunque la rampa fuera a medio
            // camino; `shouldRunDsp` pasa a false en este mismo bloque.
            dspMix = 0f
            return dspMix
        }
        val dt = if (dtMs.isFinite() && dtMs > 0f) dtMs else 0f
        val target = if (overloaded) 0f else 1f
        val alpha = 1f - kotlin.math.exp(-dt / tauMs)
        dspMix = (dspMix + alpha * (target - dspMix)).coerceIn(0f, 1f)
        if (!dspMix.isFinite()) dspMix = 0f // fail-closed: nunca propagar NaN al audio
        return dspMix
    }

    private fun isExtreme(
        overloaded: Boolean,
        ringPending: Int,
        newDrops: Long,
        newUnderruns: Int,
    ): Boolean {
        if (overloadStreak >= EXTREME_OVERLOAD_BLOCKS) return true
        if (ringPending >= EXTREME_PENDING_SLOTS) return true
        if (overloaded && newDrops > 0L) return true
        if (overloaded && newUnderruns > 0) return true
        return false
    }

    /** true si el DSP debe correr este bloque (dspMix por encima del umbral de omision). */
    val shouldRunDsp: Boolean get() = dspMix >= SKIP_THRESHOLD

    /** true si hay que mezclar (DSP parcial): el DSP corrio pero la salida va hacia el seco. */
    val needsBlend: Boolean get() = dspMix >= SKIP_THRESHOLD && dspMix <= FULL_THRESHOLD

    /**
     * `buf[i] = dry[i] + dspMix * (buf[i] - dry[i])` para `i < samples`.
     * `buf` es el buffer procesado, `dry` es el dryRef del MISMO bloque.
     * Con dspMix >= 0.99 no hace nada (DSP completo); con dspMix < 0.01
     * copia el seco (shed total). No toca las muestras a partir de `samples`.
     */
    fun blendInPlace(buf: FloatArray, dry: FloatArray, samples: Int) {
        val m = dspMix
        if (m >= FULL_THRESHOLD) return
        if (m < SKIP_THRESHOLD) {
            dry.copyInto(buf, 0, 0, samples)
            return
        }
        for (i in 0 until samples) {
            buf[i] = dry[i] + m * (buf[i] - dry[i])
        }
    }

    /** (Re)arranque: el procesado entra desde 0 y sube con la rampa (~120 ms al 95 %). */
    fun reset() {
        dspMix = 0f
        overloadStreak = 0
        extremeActive = false
        extremeReason = ""
    }
}
