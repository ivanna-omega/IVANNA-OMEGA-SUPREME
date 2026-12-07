package com.ivanna.omega.fotoholo

import android.content.Context
import android.content.SharedPreferences
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.audio.FusedControlsBridge
import com.ivanna.omega.core.ParameterStore
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * FotoHoloEnvironmentStore — memoria por entorno (531, requisito 4 de Esse).
 *
 * El selector ENTORNO de FotoHoloCard («Sala de mezcla élite», «Estadio»…)
 * antes solo guardaba el nombre de la escena: al cambiar de entorno los
 * operadores seguían con lo global y nada recordaba lo que el usuario
 * tenía en cada entorno. Ahora cada entorno tiene su foto guardada:
 *
 * - Al SALIR de un entorno se guarda su foto: los 7 operadores fusionados
 *   (todas las claves `fused_*` de ParameterStore) + FotoHolo
 *   (enabled/intensity/bypass). La foto se toma de los controles VIVOS de
 *   la pantalla cuando la tarjeta los pasa ([saveSceneSnapshot] con
 *   `liveControls`); si no, de lo persistido.
 * - Al ENTRAR a un entorno con foto guardada se restaura: se escriben las
 *   claves, se empuja al DSP por el puente fusionado (Ruta A por JNI +
 *   Ruta B por daemon, mismo camino que un slider) y se reponen los
 *   interruptores FotoHolo. Si el entorno no tiene foto (primera visita),
 *   el estado actual queda como su base: NUNCA se resetea a valores de
 *   fábrica ni se reinicia nada.
 * - El arranque de la app NO cambia: PersistedStateRestorer sigue
 *   restaurando lo global (que siempre es lo último que el usuario dejó,
 *   en el entorno que fuera). La memoria por entorno solo actúa al cambiar
 *   de entorno en la tarjeta.
 *
 * LÍMITE HONESTO: la foto cubre los operadores fusionados (la pantalla
 * OPERADORES FUSIONADOS) + FotoHolo. Los prefs legacy que
 * PersistedStateRestorer restaura solo al arrancar (AdaptiveControlsPrefs,
 * SpatialAudioPrefs, harmonic_exciter_prefs, SupremeAxes, 4D…) siguen
 * siendo globales: no se copian por entorno, porque no tienen un punto
 * único de aplicación en caliente como `safeSetFusedControls`.
 *
 * Implementación: un archivo SharedPreferences por entorno
 * (`fotoholo_env_<n>`), con un índice en `fotoholo_environments`. Copiar
 * las claves con su tipo nativo (sin JSON) hace la foto a prueba de
 * campos nuevos: si mañana se añade una clave `fused_*`, se fotografía
 * sola.
 */
object FotoHoloEnvironmentStore {
    private const val TAG = "FotoHoloEnvStore"
    private const val INDEX_PREFS = "fotoholo_environments"
    /** ParameterStore.PREFS_NAME (privado ahí); mismo literal, ver ParameterStore.kt:81. */
    private const val PARAMS_PREFS = "ivanna_omega_params"
    private const val FOTOHOLO_PREFS = "ivanna_fotoholo"
    private const val UI_PREFS = "fotoholo_ui"
    private const val FUSED_PREFIX = "fused_"
    private const val MAX_SCENES = 32

    private const val KEY_SCENE_NAME = "scene_name"
    private const val KEY_SAVED_AT_MS = "saved_at_ms"

    /** Escena que la tarjeta tiene seleccionada ahora mismo. */
    fun currentScene(context: Context): String =
        context.applicationContext.getSharedPreferences(UI_PREFS, Context.MODE_PRIVATE)
            .getString("scene", "Escenario de concierto") ?: "Escenario de concierto"

    /** true si este entorno ya tiene foto guardada. */
    fun hasSnapshot(context: Context, scene: String): Boolean =
        scenePrefs(context, scene) != null

    /** Cuándo se guardó la foto de este entorno, o null si no tiene. */
    fun snapshotSavedAtMs(context: Context, scene: String): Long? {
        val p = scenePrefs(context, scene) ?: return null
        val at = p.getLong(KEY_SAVED_AT_MS, 0L)
        return if (at > 0L) at else null
    }

    /** «12/06 23:40» para la etiqueta de la tarjeta; null sin foto. */
    fun snapshotSavedAtText(context: Context, scene: String): String? {
        val at = snapshotSavedAtMs(context, scene) ?: return null
        return runCatching {
            SimpleDateFormat("dd/MM HH:mm", Locale.getDefault()).format(Date(at))
        }.getOrNull()
    }

    /**
     * Guarda la foto del entorno [scene] con el estado actual.
     * Si [liveControls] viene (los controles vivos de la pantalla), se
     * persiste primero en lo global: el debounce de 120 ms de la pantalla
     * puede no haber guardado aún el último arrastre del slider.
     */
    fun saveSceneSnapshot(context: Context, scene: String, liveControls: FusedControls? = null) {
        val ctx = context.applicationContext
        runCatching {
            if (liveControls != null) {
                ParameterStore(ctx).saveFusedControls(liveControls)
            }
            val dst = scenePrefsForWrite(ctx, scene) ?: return
            val params = ctx.getSharedPreferences(PARAMS_PREFS, Context.MODE_PRIVATE)
            val e = dst.edit()
            e.clear()
            // Operadores fusionados: todas las claves fused_* con su tipo.
            copyPrefixed(params, e, FUSED_PREFIX)
            // FotoHolo: la verdad en memoria del motor (el bypass no vivía
            // en prefs hasta la 531; leerlo del motor lo cubre igual).
            // Las prefs FotoHolo ya guardan enabled/intensity (setEnabled/
            // setIntensity); el bypass se persiste en setBypass (531).
            e.putBoolean("fotoholo_enabled", FotoHoloEngine.enabled)
            e.putFloat("fotoholo_intensity", FotoHoloEngine.intensity)
            e.putBoolean("fotoholo_bypass", FotoHoloEngine.bypass)
            e.putString(KEY_SCENE_NAME, scene)
            e.putLong(KEY_SAVED_AT_MS, System.currentTimeMillis())
            e.apply()
            android.util.Log.i(TAG, "Foto guardada: entorno «$scene»")
        }.onFailure {
            android.util.Log.w(TAG, "No se pudo guardar la foto del entorno «$scene»", it)
        }
    }

    /**
     * Restaura la foto del entorno [scene] y la aplica al DSP.
     * Devuelve los controles restaurados (para que la pantalla sincronice
     * sus sliders), o null si el entorno no tiene foto.
     * No toca nada si no hay foto: el estado actual se queda como está.
     */
    fun restoreSceneSnapshot(context: Context, scene: String): FusedControls? {
        val ctx = context.applicationContext
        val src = scenePrefs(ctx, scene) ?: return null
        return runCatching {
            val params = ctx.getSharedPreferences(PARAMS_PREFS, Context.MODE_PRIVATE)
            val foto = ctx.getSharedPreferences(FOTOHOLO_PREFS, Context.MODE_PRIVATE)
            val pe = params.edit()
            val fe = foto.edit()
            // Devolver cada clave a su archivo, con su tipo nativo.
            for ((key, value) in src.all) {
                when {
                    key.startsWith(FUSED_PREFIX) -> putTyped(pe, key, value)
                    key == "fotoholo_enabled" && value is Boolean ->
                        fe.putBoolean("enabled", value)
                    key == "fotoholo_intensity" && value is Number ->
                        fe.putFloat("intensity", value.toFloat())
                    key == "fotoholo_bypass" && value is Boolean ->
                        fe.putBoolean("bypass", value)
                }
            }
            pe.apply()
            fe.apply()
            // Aplicar al DSP por el punto único de salida (mismo camino que
            // un slider: Ruta A por JNI + Ruta B por daemon; si el nativo
            // no cargó, solo al daemon, como hace PersistedStateRestorer).
            val store = ParameterStore(ctx)
            val restored = store.loadFusedControls()
            FusedControlsBridge.safeSetFusedControls(restored)
            if (!FusedControlsBridge.isLoaded) {
                FusedControlsBridge.pushFusedToDaemon(restored)
            }
            // FotoHolo: reponer interruptores (cada setter republica su
            // estado al daemon; setEnabled además re-evalúa el sensado).
            val enabled = src.all["fotoholo_enabled"] as? Boolean ?: FotoHoloEngine.enabled
            val intensity = (src.all["fotoholo_intensity"] as? Number)?.toFloat()
                ?: FotoHoloEngine.intensity
            val bypass = src.all["fotoholo_bypass"] as? Boolean ?: FotoHoloEngine.bypass
            FotoHoloEngine.setEnabled(ctx, enabled)
            FotoHoloEngine.setIntensity(ctx, intensity)
            FotoHoloEngine.setBypass(ctx, bypass)
            android.util.Log.i(
                TAG,
                "Foto restaurada: entorno «$scene» (guardada " +
                    "${snapshotSavedAtText(ctx, scene) ?: "—"})"
            )
            restored
        }.onFailure {
            android.util.Log.w(TAG, "No se pudo restaurar la foto del entorno «$scene»", it)
            null
        }.getOrNull()
    }

    // ── Archivos por entorno ──────────────────────────────────────────

    private fun indexPrefs(context: Context): SharedPreferences =
        context.applicationContext.getSharedPreferences(INDEX_PREFS, Context.MODE_PRIVATE)

    /** Archivo de la foto de [scene], o null si no existe. */
    private fun scenePrefs(context: Context, scene: String): SharedPreferences? {
        val idx = indexPrefs(context).getInt(indexKey(scene), -1)
        if (idx < 0) return null
        val p = context.applicationContext.getSharedPreferences(
            "fotoholo_env_$idx", Context.MODE_PRIVATE
        )
        // El marcador evita confundir un archivo reciclado con otra escena.
        return if (p.getString(KEY_SCENE_NAME, null) == scene) p else null
    }

    /** Archivo de la foto de [scene], creándolo si no existe. */
    private fun scenePrefsForWrite(context: Context, scene: String): SharedPreferences? {
        val index = indexPrefs(context)
        var idx = index.getInt(indexKey(scene), -1)
        if (idx < 0) {
            val next = index.getInt("next_index", 0)
            if (next >= MAX_SCENES) {
                // Sin sitio para una escena nueva: se reutiliza el hueco
                // más viejo en vez de perder la foto (nunca se borra nada).
                idx = oldestIndex(context) ?: 0
            } else {
                idx = next
                index.edit().putInt("next_index", next + 1).apply()
            }
            index.edit().putInt(indexKey(scene), idx).apply()
        }
        return context.applicationContext.getSharedPreferences(
            "fotoholo_env_$idx", Context.MODE_PRIVATE
        )
    }

    private fun indexKey(scene: String): String = "idx::$scene"

    private fun oldestIndex(context: Context): Int? {
        val index = indexPrefs(context)
        var oldestIdx: Int? = null
        var oldestAt = Long.MAX_VALUE
        for ((key, value) in index.all) {
            if (!key.startsWith("idx::") || value !is Int) continue
            val scene = key.removePrefix("idx::")
            val at = snapshotSavedAtMs(context, scene) ?: continue
            if (at < oldestAt) {
                oldestAt = at
                oldestIdx = value
            }
        }
        return oldestIdx
    }

    // ── Copia con tipos ───────────────────────────────────────────────

    private fun copyPrefixed(
        src: SharedPreferences,
        dst: SharedPreferences.Editor,
        prefix: String,
    ) {
        for ((key, value) in src.all) {
            if (key.startsWith(prefix)) putTyped(dst, key, value)
        }
    }

    private fun putTyped(editor: SharedPreferences.Editor, key: String, value: Any?) {
        when (value) {
            is Boolean -> editor.putBoolean(key, value)
            is Float -> editor.putFloat(key, value)
            is Int -> editor.putInt(key, value)
            is Long -> editor.putLong(key, value)
            is String -> editor.putString(key, value)
            @Suppress("UNCHECKED_CAST")
            is Set<*> -> editor.putStringSet(key, value as Set<String>)
            null -> editor.remove(key)
            else -> editor.putString(key, value.toString())
        }
    }
}
