package com.ivanna.omega.audio

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject

/**
 * Control 28 · Aprender de tus gustos (2.5.531, función NUEVA).
 *
 * El interruptor ya no está fijo en OFF: esto es la función que faltaba.
 * Solo aprende de comparaciones A/B EXPLÍCITAS y REVERSIBLES, como pide
 * el anexo 531:
 *
 *  1. Comparación A/B explícita: Esse escucha DOS ajustes del MISMO
 *     control (A = el valor que tiene ahora, B = ese valor movido un
 *     paso) y elige cuál le gusta, sabiendo qué cambió (la tarjeta
 *     muestra los dos valores y qué control es). Nada se aprende por
 *     mirar lo que escucha ni por adivinar: solo por su elección.
 *  2. Guardar lo elegido: qué ajuste (control + valor), en qué contexto
 *     (modo + perfil, p. ej. «FOCUS · N2 APROX») y cuándo. Una entrada
 *     por control: la última elección manda.
 *  3. Reversible: «olvida lo que aprendiste» por ajuste o todo. Olvidar
 *     borra la entrada guardada; no cambia el valor que suena ahora.
 *  4. El portal aplica lo aprendido como PUNTO DE PARTIDA, sin pisar lo
 *     que Esse ponga a mano después: al entrar, solo se aplica la
 *     entrada de un control que sigue en el valor que tenía cuando se
 *     aprendió (baseline). Si Esse movió ese control a mano, su mano
 *     manda y lo aprendido no se re-aplica solo (sí se puede re-aplicar
 *     a mano con el botón «Aplicar» de cada entrada).
 *
 * El control arranca en OFF por defecto (Esse decide usarlo). Apagarlo
 * NO borra lo aprendido: solo deja de aplicarlo; lo guardado se olvida
 * solo con «Olvidar».
 *
 * Este controlador NO toca audio ni conoce la UI: guarda y lee
 * preferencias en SharedPreferences («ivanna_portal_learning_v1») y
 * la tarjeta (PortalControlCard) hace el aplicar/mostrar con los specs
 * de sliders. El campo `learning` viaja al daemon en el JSON HCR
 * (buildHcrControlsJson); el contrato del daemon (learning=0) lo
 * cambia otro agente en el responder.
 */
data class LearningTrial(
    val controlId: String,
    val title: String,
    /** Valor A: el que tiene ahora (baseline, lo que suena al empezar). */
    val valueA: Float,
    /** Valor B: el mismo control movido un paso. */
    val valueB: Float,
    val context: String
)

data class LearnedPreference(
    val controlId: String,
    val title: String,
    val chosenValue: Float,
    val context: String,
    val timestampMs: Long,
    /** Valor que tenía el control cuando se aprendió. Si el control ya
     *  no está en este valor, Esse lo movió a mano: no re-aplicar solo. */
    val baselineValue: Float
)

class PreferenceLearningController(context: Context) {

    private val prefs = context.applicationContext.getSharedPreferences(
        PREFS_NAME, Context.MODE_PRIVATE
    )

    /** OFF por defecto: Esse decide usarlo. */
    fun isLearningEnabled(): Boolean = prefs.getBoolean(KEY_ENABLED, false)

    fun setLearningEnabled(enabled: Boolean) {
        prefs.edit().putBoolean(KEY_ENABLED, enabled).apply()
    }

    /**
     * Arma una comparación A/B para un control: A es el valor actual, B
     * es ese valor movido un 20% del rango, alejándose del borde más
     * cercano (si está arriba, B baja; si está abajo, B sube). B siempre
     * es distinto de A salvo rango degenerado.
     */
    fun startTrial(
        controlId: String,
        title: String,
        currentValue: Float,
        range: ClosedFloatingPointRange<Float>,
        context: String
    ): LearningTrial {
        val span = (range.endInclusive - range.start).coerceAtLeast(0f)
        val step = span * 0.2f
        val valueB = if (step <= 0f) {
            currentValue
        } else if (currentValue - range.start < range.endInclusive - currentValue) {
            (currentValue + step).coerceAtMost(range.endInclusive)
        } else {
            (currentValue - step).coerceAtLeast(range.start)
        }
        return LearningTrial(controlId, title, currentValue, valueB, context)
    }

    /** Guarda la elección de Esse (A o B). Devuelve la entrada guardada. */
    fun recordChoice(trial: LearningTrial, choseB: Boolean): LearnedPreference {
        val entry = LearnedPreference(
            controlId = trial.controlId,
            title = trial.title,
            chosenValue = if (choseB) trial.valueB else trial.valueA,
            context = trial.context,
            timestampMs = System.currentTimeMillis(),
            baselineValue = trial.valueA
        )
        val entries = learnedPreferences().toMutableList()
        entries.removeAll { it.controlId == trial.controlId }
        entries.add(entry)
        saveAll(entries)
        return entry
    }

    fun learnedPreferences(): List<LearnedPreference> {
        val raw = prefs.getString(KEY_LEARNED, null) ?: return emptyList()
        return runCatching {
            val arr = JSONArray(raw)
            (0 until arr.length()).mapNotNull { i ->
                runCatching {
                    val o = arr.getJSONObject(i)
                    LearnedPreference(
                        controlId = o.getString("controlId"),
                        title = o.optString("title", o.getString("controlId")),
                        chosenValue = o.getDouble("chosenValue").toFloat(),
                        context = o.optString("context", ""),
                        timestampMs = o.optLong("timestampMs", 0L),
                        baselineValue = o.optDouble(
                            "baselineValue", o.getDouble("chosenValue")
                        ).toFloat()
                    )
                }.getOrNull()
            }
        }.getOrDefault(emptyList())
    }

    fun learnedPreference(controlId: String): LearnedPreference? =
        learnedPreferences().firstOrNull { it.controlId == controlId }

    fun hasLearned(controlId: String): Boolean =
        learnedPreference(controlId) != null

    /**
     * ¿Se puede aplicar sola esta entrada? Solo si el control sigue en
     * el valor que tenía cuando se aprendió (nadie lo movió a mano
     * después). Si Esse lo movió, su mano manda.
     */
    fun shouldAutoApply(entry: LearnedPreference, currentValue: Float): Boolean =
        currentValue == entry.baselineValue

    /** Olvida lo aprendido de UN ajuste. No toca el valor que suena. */
    fun forget(controlId: String) {
        val entries = learnedPreferences().filter { it.controlId != controlId }
        saveAll(entries)
    }

    /** Olvida TODO lo aprendido. No toca los valores que suenan. */
    fun forgetAll() {
        prefs.edit().remove(KEY_LEARNED).apply()
    }

    private fun saveAll(entries: List<LearnedPreference>) {
        val arr = JSONArray()
        for (e in entries) {
            arr.put(JSONObject().apply {
                put("controlId", e.controlId)
                put("title", e.title)
                put("chosenValue", e.chosenValue.toDouble())
                put("context", e.context)
                put("timestampMs", e.timestampMs)
                put("baselineValue", e.baselineValue.toDouble())
            })
        }
        prefs.edit().putString(KEY_LEARNED, arr.toString()).apply()
    }

    companion object {
        private const val PREFS_NAME = "ivanna_portal_learning_v1"
        private const val KEY_ENABLED = "learning_enabled"
        private const val KEY_LEARNED = "learned_preferences"
    }
}
