package com.ivanna.omega.demo

import android.content.Context
import android.content.SharedPreferences

/**
 * DEMO (v2.5.529) — dónde se guarda la hora del primer arranque.
 *
 * La interfaz existe para que los tests inyecten un store en memoria
 * sin Android. La implementación real es SharedPreferences privado
 * de la app. Solo se guarda UN número: la hora del primer arranque.
 *
 * LIMITACIÓN HONESTA v1 (2026-12-06): el inicio de la demo vive en
 * los datos de la app, en el teléfono. Si el usuario borra los datos
 * de la app (Ajustes → Almacenamiento → Borrar datos) o desinstala y
 * vuelve a instalar, el reloj vuelve a empezar: la demo se reinicia.
 * No hay anti-trampas en v1: eso exigiría guardar el inicio en el
 * servidor, ligado a la cuenta o al aparato, y la demo de hoy no
 * tiene cuenta ni servidor que la ancle.
 */
interface DemoStore {
    /** Hora del primer arranque (epoch ms), o null si nunca se abrió. */
    fun getFirstRunMillis(): Long?

    /** Guarda la hora del primer arranque (solo se llama una vez). */
    fun setFirstRunMillis(millis: Long)
}

/** Store en memoria (tests y nada más). */
class InMemoryDemoStore : DemoStore {
    private var firstRunMillis: Long? = null

    override fun getFirstRunMillis(): Long? = firstRunMillis
    override fun setFirstRunMillis(millis: Long) { firstRunMillis = millis }
}

/** Store real: SharedPreferences privado "ivanna_demo". */
class SharedPreferencesDemoStore(context: Context) : DemoStore {
    private val prefs: SharedPreferences =
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    override fun getFirstRunMillis(): Long? {
        val value = prefs.getLong(KEY_FIRST_RUN_MS, NO_FIRST_RUN)
        return if (value == NO_FIRST_RUN) null else value
    }

    override fun setFirstRunMillis(millis: Long) {
        prefs.edit().putLong(KEY_FIRST_RUN_MS, millis).apply()
    }

    companion object {
        const val PREFS_NAME = "ivanna_demo"

        /** Hora del primer arranque de la demo (epoch ms). */
        const val KEY_FIRST_RUN_MS = "demo_first_run_ms"

        private const val NO_FIRST_RUN = -1L
    }
}
