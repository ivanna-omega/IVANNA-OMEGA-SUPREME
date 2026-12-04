package com.ivanna.omega.audio

/**
 * Regla de re-afinación Fase A → Fase B (v2.5.523, orden de Esse 2026-12-04).
 *
 * Función PURA (sin I/O, sin estado): toma un perfil v1 (.ivanna.json) y el
 * déficit de aire MEDIDO (dB) y devuelve el perfil re-afinado. Es la
 * codificación de `ivanna-2112-render522/REGLA-REAFINACION-FASE-B.md`
 * (medición 2112, coordinador 33d54899, 2026-12-04 06:30).
 *
 * Reglas (medidas, no inventadas):
 *  - Volterra 0.55→0.20: tope 0.20, NUNCA 0 (apagarlo quita cuerpo).
 *  - HOLOS 0.5→0.35, Phi 0.5→0.4 (topes: si el v1 ya está por debajo, se queda).
 *  - roomWet 0.22→0.08, NEURO (brain_adaptation) 1.0→0.3.
 *  - ORBE nunca bajo 0.6 (bajarlo empeora corrLR).
 *  - presence = v1 + (déficit_aire / 0.67), tope 2.5 dB; se financia
 *    bajando LOW en la misma cantidad (neto 0, Matched-LUFS).
 *  - El compresor NO se toca.
 *  - dRMS se juzga por uniformidad (rango ≤1 dB), no por nivel absoluto
 *    (la regla no toca dRMS).
 *
 * NO es un clamp ni un rechazo: no valida ni reescribe en carga (el parser
 * sigue aceptando cualquier v1 válido). Es una transformación explícita que
 * se aplica a un archivo para producir otro archivo (Fase B: los 30).
 * TΩ NO se toca aquí: el interruptor vive en el formato (`tomega_enabled`)
 * y lo decide quien emite el perfil (para renders, false).
 */
object IvannaRetuneRule {
    /** Tope de Volterra (0.55 → 0.20; nunca 0). */
    const val VOLTERRA_MAX = 0.20f

    /** Tope de HOLOS (0.5 → 0.35). */
    const val HOLOS_MAX = 0.35f

    /** Tope de Phi (0.5 → 0.4). */
    const val PHI_MAX = 0.4f

    /** roomWet re-afinado (0.22 → 0.08). */
    const val ROOM_WET_REFINED = 0.08f

    /** Adaptación NEURO·Ω re-afinada (1.0 → 0.3). */
    const val BRAIN_ADAPTATION_REFINED = 0.3f

    /** Piso de ORBE (nunca bajo 0.6). */
    const val ORBE_MIN = 0.6f

    /** Tope de presence (2.5 dB). */
    const val PRESENCE_MAX = 2.5f

    /** 1 dB de presence ≈ 0.67 dB de aire (medido Fase A). */
    const val AIR_PER_PRESENCE_DB = 0.67f

    /**
     * Re-afina [v1] con el déficit de aire MEDIDO [airDeficitDb] (dB, > 0
     * = falta aire). Si el déficit es ≤ 0, presence/LOW no se tocan (la
     * regla no baja presence por exceso de aire). Devuelve un archivo
     * nuevo; el original no se modifica.
     */
    fun retune(v1: IvannaOmegaFile, airDeficitDb: Float): IvannaOmegaFile {
        val e = v1.engine
        val eq = e.eq_bands_db.toMutableMap()

        // Presence: v1 + (déficit / 0.67), tope 2.5; financiada bajando LOW.
        if (airDeficitDb > 0f) {
            val v1Presence = eq["presence_4k_8k"] ?: 0.0f
            val v1Low = eq["low_60_120"] ?: 0.0f
            val targetPresence = (v1Presence + airDeficitDb / AIR_PER_PRESENCE_DB)
                .coerceAtMost(PRESENCE_MAX)
            val actualDelta = targetPresence - v1Presence
            if (actualDelta > 0f) {
                eq["presence_4k_8k"] = targetPresence
                eq["low_60_120"] = v1Low - actualDelta
            }
        }

        val refined = e.copy(
            // Volterra: tope 0.20, nunca 0 (si está encendido y el mix es
            // 0 o negativo — degenerado — se sube al tope, no se apaga).
            volterra_mix = if (e.volterra_enabled) {
                if (e.volterra_mix <= 0f) VOLTERRA_MAX
                else minOf(e.volterra_mix, VOLTERRA_MAX)
            } else {
                e.volterra_mix
            },
            // HOLOS / Phi: topes (si el v1 ya está por debajo, se queda).
            holos_amount = minOf(e.holos_amount, HOLOS_MAX),
            phi_amount = minOf(e.phi_amount, PHI_MAX),
            // ORBE: piso 0.6 (nunca bajarlo).
            orbe_amount = maxOf(e.orbe_amount, ORBE_MIN),
            // Sala / NEURO: valores re-afinados medidos.
            room_wet = ROOM_WET_REFINED,
            brain_adaptation = BRAIN_ADAPTATION_REFINED,
            eq_bands_db = eq,
            // Compresor: NO se toca (se copia tal cual).
        )
        return v1.copy(engine = refined)
    }

    /** Describe qué cambió (para log/reporte; no afecta al audio). */
    fun describe(v1: IvannaOmegaFile, refined: IvannaOmegaFile): List<String> {
        val a = v1.engine
        val b = refined.engine
        val out = mutableListOf<String>()
        fun diff(label: String, x: Float, y: Float) {
            if (x != y) out += "$label: $x → $y"
        }
        diff("Volterra", a.volterra_mix, b.volterra_mix)
        diff("HOLOS", a.holos_amount, b.holos_amount)
        diff("Phi", a.phi_amount, b.phi_amount)
        diff("ORBE", a.orbe_amount, b.orbe_amount)
        diff("roomWet", a.room_wet, b.room_wet)
        diff("NEURO", a.brain_adaptation, b.brain_adaptation)
        for (k in (a.eq_bands_db.keys + b.eq_bands_db.keys)) {
            diff("EQ $k", a.eq_bands_db[k] ?: 0.0f, b.eq_bands_db[k] ?: 0.0f)
        }
        return out
    }
}
