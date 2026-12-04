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
 * NO es un clamp ni un rechazo EN CARGA: no valida ni reescribe en el
 * parser (el parser sigue aceptando cualquier v1 válido). Es una
 * transformación explícita que se aplica a un archivo para producir otro
 * archivo (Fase B: los 30). DENTRO de retune() SÍ hay guardarraíles
 * (ver retune): entradas no finitas o fuera de rango → se devuelve el
 * archivo SIN CAMBIOS (fail-closed); las salidas se clampean a los
 * rangos del motor y la financiación presence/LOW respeta el piso de
 * LOW (−12 dB) para no romper Matched-LUFS.
 * TΩ NO se toca aquí: el interruptor vive en el formato (`tomega_enabled`)
 * y lo decide quien emite el perfil (para renders, false).
 * El exciter NO se toca aquí como valor: se FUERZA a 0.0 (congelado
 * 525, ítem 4: medido muerto en música, nulo −67.65 dB).
 *
 * DÓNDE VIVE EN EL PIPELINE (v2.5.525): la regla se invoca desde el
 * pipeline de perfiles de la app en
 * SonicProfileApplier.applyDerivedProfile
 * (app/src/main/java/com/ivanna/omega/sonic/SonicProfileApplier.kt),
 * con el déficit de aire MEDIDO como parámetro opcional
 * (airDeficitDb; null = no se re-afina, comportamiento actual). Sin
 * déficit medido no hay re-afinación: la regla nunca inventa un
 * déficit ni se auto-aplica en carga.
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

    /** Déficit de aire máximo que la regla admite (dB). Un déficit mayor
     *  indica medición rota, no una rola sin aire: se clampa, no se
     *  persigue (presence ya está topada en 2.5 dB). */
    const val AIR_DEFICIT_MAX_DB = 12.0f

    /** Piso de una banda EQ (dB): LOW no puede financiar presence por
     *  debajo de aquí (rango del motor, ±12 dB). */
    const val EQ_BAND_MIN_DB = -12.0f

    /** Techo de una banda EQ (dB). */
    const val EQ_BAND_MAX_DB = 12.0f

    /**
     * Re-afina [v1] con el déficit de aire MEDIDO [airDeficitDb] (dB, > 0
     * = falta aire). Si el déficit es ≤ 0, presence/LOW no se tocan (la
     * regla no baja presence por exceso de aire). Devuelve un archivo
     * nuevo; el original no se modifica.
     *
     * GUARDARRAÍLES (v2.5.525, fail-closed):
     *  - Déficit no finito (NaN/Infinity) o cualquier valor del engine
     *    no finito → se devuelve [v1] SIN CAMBIOS (no se produce un
     *    perfil corrupto). El llamador lo detecta porque
     *    describe(v1, retune(v1, d)) es vacío.
     *  - Déficit fuera de [0, 12] dB → se clampa (un déficit absurdo no
     *    debe empujar presence al tope por una medición rota).
     *  - Salidas clampadas a los rangos del motor: ORBE [0.6, 1.0],
     *    HOLOS [0, 0.35], Phi [0, 0.4], Volterra [0, 0.20] (nunca 0
     *    cuando está encendido), roomWet [0, 1], NEURO [0, 1], EQ
     *    [−12, +12] dB.
     *  - Presence se financia con LOW a neto 0 (Matched-LUFS): si LOW
     *    llegaría por debajo de −12 dB, el delta de presence se recorta
     *    a lo que LOW puede financiar (LOW queda en −12, presence sube
     *    solo eso). La ganancia neta del archivo NO cambia.
     *  - El compresor NO se toca (se copia tal cual, sin clampear:
     *    clampearlo sería tocarlo).
     *  - Exciter: se fuerza a 0.0 (congelado 525, ítem 4).
     */
    fun retune(v1: IvannaOmegaFile, airDeficitDb: Float): IvannaOmegaFile {
        val e = v1.engine
        // Fail-closed: cualquier entrada no finita → v1 sin cambios.
        if (!airDeficitDb.isFinite()) return v1
        val engineNums = listOf(
            e.orbe_amount, e.orbe_distance_m, e.holos_amount, e.phi_amount,
            e.volterra_mix, e.exciter_amount, e.trim_db, e.net_gain_db,
            e.room_wet, e.brain_adaptation,
            e.compressor.threshold_db, e.compressor.ratio,
            e.compressor.attack_ms, e.compressor.release_ms,
            e.structural_split.transient_amount, e.structural_split.tonal_amount,
        ) + e.eq_bands_db.values
        if (engineNums.any { !it.isFinite() }) return v1
        val deficit = airDeficitDb.coerceIn(0.0f, AIR_DEFICIT_MAX_DB)

        val eq = e.eq_bands_db.toMutableMap()

        // Presence: v1 + (déficit / 0.67), tope 2.5; financiada bajando LOW.
        // Guardarraíl: LOW no baja de −12 dB — si no hay margen, el delta
        // de presence se recorta a lo financiable (neto 0 preservado).
        if (deficit > 0f) {
            val v1Presence = (eq["presence_4k_8k"] ?: 0.0f).coerceIn(EQ_BAND_MIN_DB, EQ_BAND_MAX_DB)
            val v1Low = (eq["low_60_120"] ?: 0.0f).coerceIn(EQ_BAND_MIN_DB, EQ_BAND_MAX_DB)
            val targetPresence = (v1Presence + deficit / AIR_PER_PRESENCE_DB)
                .coerceAtMost(PRESENCE_MAX)
            val wantedDelta = targetPresence - v1Presence
            val fundableDelta = (v1Low - EQ_BAND_MIN_DB).coerceAtLeast(0.0f)
            val actualDelta = minOf(wantedDelta, fundableDelta)
            if (actualDelta > 0f) {
                eq["presence_4k_8k"] = v1Presence + actualDelta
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
                e.volterra_mix.coerceIn(0.0f, 1.0f)
            },
            // HOLOS / Phi: topes (si el v1 ya está por debajo, se queda).
            // Guardarraíl: también piso 0 (un negativo no es un amount).
            holos_amount = minOf(e.holos_amount, HOLOS_MAX).coerceAtLeast(0.0f),
            phi_amount = minOf(e.phi_amount, PHI_MAX).coerceAtLeast(0.0f),
            // ORBE: piso 0.6 (nunca bajarlo) y techo 1.0 (rango del motor).
            orbe_amount = maxOf(e.orbe_amount, ORBE_MIN).coerceAtMost(1.0f),
            // Sala / NEURO: valores re-afinados medidos.
            room_wet = ROOM_WET_REFINED,
            brain_adaptation = BRAIN_ADAPTATION_REFINED,
            // Exciter: CONGELADO en 0.0 (525, ítem 4 — ver IvannaOmegaFile).
            exciter_amount = 0.0f,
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
        // v2.5.525: el exciter congelado en 0.0 también se describe (si
        // el v1 lo traía distinto de 0, el refinado lo baja y debe verse).
        diff("Exciter", a.exciter_amount, b.exciter_amount)
        for (k in (a.eq_bands_db.keys + b.eq_bands_db.keys)) {
            diff("EQ $k", a.eq_bands_db[k] ?: 0.0f, b.eq_bands_db[k] ?: 0.0f)
        }
        return out
    }
}
