package com.ivanna.omega.demo

import android.content.Context
import android.util.Log
import com.ivanna.omega.dsp.DSPStatePrefs

/**
 * DEMO (v2.5.529) — silenciador de demo vencida.
 *
 * Cuando la demo vence, no basta con no encender el motor: el daemon
 * del sistema guarda el último estado que se le empujó y seguiría
 * procesando con él. Este empujón hace lo mismo que el interruptor
 * de bypass de la pantalla de control (`dsp.copy(bypass = true)` +
 * `pushToNative(force = true)`): le dice al daemon que pase el
 * audio intacto, por el mismo camino (JNI + socket system-wide)
 * que ya usa la app para todo lo demás.
 *
 * Best-effort con runCatching: si el nativo no está cargado o el
 * daemon no responde, solo queda en el log — el bloqueo de la UI
 * y la puerta de MainActivity siguen aplicando. NO guarda el
 * bypass como preferencia del usuario: es un empujón de un solo
 * uso. Cuando la licencia desbloquea la demo, el arranque normal
 * vuelve a empujar el estado guardado del usuario.
 */
object DemoSilencer {

    private const val TAG = "IVANNA.DemoSilencer"

    fun pushBypass(context: Context) {
        runCatching {
            val state = DSPStatePrefs.load(context.applicationContext)
            state.copy(bypass = true).pushToNative(force = true)
            Log.i(TAG, "bypass empujado al daemon (demo vencida)")
        }.onFailure {
            Log.w(TAG, "no se pudo empujar el bypass de demo vencida: ${it.message}")
        }
    }
}
