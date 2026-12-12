package com.ivanna.omega.audio

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.roundToInt

/**
 * RoomScore — nota de sala 0-100 e historial (idea tipo RoomCurve, código
 * propio; sin copiar código de nadie). La nota sale del error tonal medido
 * (RMS en dB contra la referencia): 0 dB = 100, y baja suave conforme el
 * error crece. Es una nota para comparar tus mediciones entre sí, no una
 * certificación de laboratorio.
 */
object RoomScore {
    private const val PREFS = "room_score_history"
    private const val KEY = "entries"
    private const val MAX_ENTRIES = 20

    fun scoreFromErrorDb(errorDb: Float): Int {
        if (!errorDb.isFinite()) return 0
        val e = errorDb.coerceAtLeast(0f) / 2.5f
        return (100f / (1f + e * e)).roundToInt().coerceIn(0, 100)
    }

    fun label(score: Int): String = when {
        score >= 85 -> "excelente"
        score >= 70 -> "muy buena"
        score >= 55 -> "buena"
        score >= 40 -> "regular"
        else -> "a mejorar"
    }

    data class Entry(
        val timeMs: Long,
        val scoreBefore: Int,
        val scoreAfter: Int,
        val points: Int
    )

    fun record(context: Context, scoreBefore: Int, scoreAfter: Int, points: Int) {
        runCatching {
            val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            val arr = runCatching { JSONArray(prefs.getString(KEY, "[]")) }.getOrElse { JSONArray() }
            arr.put(
                JSONObject()
                    .put("t", System.currentTimeMillis())
                    .put("before", scoreBefore)
                    .put("after", scoreAfter)
                    .put("points", points)
            )
            val bounded = JSONArray()
            for (i in (arr.length() - MAX_ENTRIES).coerceAtLeast(0) until arr.length()) {
                bounded.put(arr.getJSONObject(i))
            }
            prefs.edit().putString(KEY, bounded.toString()).apply()
        }
    }

    fun history(context: Context): List<Entry> = runCatching {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        val arr = JSONArray(prefs.getString(KEY, "[]"))
        (0 until arr.length()).map { i ->
            val o = arr.getJSONObject(i)
            Entry(o.optLong("t"), o.optInt("before"), o.optInt("after"), o.optInt("points", 1))
        }
    }.getOrDefault(emptyList())

    fun last(context: Context): Entry? = history(context).lastOrNull()
}

/**
 * SpeakerSideCheck — chequeo de cables/lados invertidos (código propio).
 * En un punto a la izquierda, la bocina izquierda debe oírse más fuerte que
 * la derecha, y al revés en un punto a la derecha. Si pasa lo contrario en
 * ambos lados, lo probable es que los cables L/R estén cruzados.
 */
object SpeakerSideCheck {
    /** Una toma: posición x del teléfono y nivel medido por bocina. */
    data class Take(val pointXM: Float, val leftDb: Float, val rightDb: Float)

    enum class Verdict { OK, SWAPPED, UNKNOWN }

    fun verdict(takes: List<Take>, marginDb: Float = 1.5f): Verdict {
        val leftSide = takes.filter { it.pointXM < -0.3f }
        val rightSide = takes.filter { it.pointXM > 0.3f }
        if (leftSide.isEmpty() || rightSide.isEmpty()) return Verdict.UNKNOWN
        fun avg(list: List<Take>, pick: (Take) -> Float) =
            list.map(pick).filter { it.isFinite() }.average().toFloat()
        val leftPointLeft = avg(leftSide) { it.leftDb }
        val leftPointRight = avg(leftSide) { it.rightDb }
        val rightPointLeft = avg(rightSide) { it.leftDb }
        val rightPointRight = avg(rightSide) { it.rightDb }
        if (!listOf(leftPointLeft, leftPointRight, rightPointLeft, rightPointRight).all { it.isFinite() }) {
            return Verdict.UNKNOWN
        }
        val correct = leftPointLeft > leftPointRight + marginDb &&
            rightPointRight > rightPointLeft + marginDb
        val swapped = leftPointRight > leftPointLeft + marginDb &&
            rightPointLeft > rightPointRight + marginDb
        return when {
            swapped -> Verdict.SWAPPED
            correct -> Verdict.OK
            else -> Verdict.UNKNOWN
        }
    }

    fun message(verdict: Verdict): String? = when (verdict) {
        Verdict.SWAPPED ->
            "Ojo: parece que los cables izquierdo y derecho están cruzados. " +
                "Revisa que el cable izquierdo vaya a la bocina izquierda y el derecho a la derecha."
        Verdict.OK -> "Cables izquierdo y derecho: correctos."
        Verdict.UNKNOWN -> null
    }
}
