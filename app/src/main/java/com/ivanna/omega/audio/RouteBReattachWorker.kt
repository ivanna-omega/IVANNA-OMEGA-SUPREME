/*
 * © 2026 Luis Uriel Pimentel Pérez — IVANNA N-P-E
 * RouteBReattachWorker.kt — Respaldo degradado del re-attach de Ruta B (F5a, v2.5.512, Lote 7).
 *
 * PROBLEMA (P5): el ciclo de re-attach del watchdog vive solo en el
 * proceso de la app y Android lo congela en segundo plano (CEM) sin un
 * FGS que ancle el proceso. El ancla principal es el FGS del Organismo
 * (511, mismo proceso) + el re-arme en MainActivity.onResume().
 *
 * RESPALDO (solo cuando el interruptor maestro del Organismo está
 * APAGADO): un trabajo periódico de WorkManager (mínimo del sistema:
 * 15 min) que despierta el proceso para que el watchdog corra al menos
 * un pase de re-attach por ventana.
 *
 * LÍMITE HONESTO (documentado, no prometido): sin FGS no hay garantía
 * en segundo plano. WorkManager puede diferir el trabajo (Doze, batería,
 * fabricante) y su mínimo es 15 min: entre ventanas, una rotación de
 * pista (Qobuz) puede quedar sin re-enganchar hasta 15 min. Este worker
 * es un respaldo DEGRADADO, no un sustituto del FGS. Si el Organismo
 * está encendido, el FGS es el ancla y este worker es no-op.
 *
 * REGLAS (las mismas de T8/OrganismFlushWorker, que es el patrón):
 *   * doWork() devuelve SIEMPRE Result.success(), también con fallo.
 *     NUNCA Result.retry(): el próximo intento es el próximo ciclo
 *     periódico (15 min), no un backoff de WorkManager encima.
 *   * Sin setBackoffCriteria en la request, por la misma razón.
 *   * Programación única (enqueueUniquePeriodicWork + KEEP): cada
 *     arranque/re-arme reintenta programar y KEEP conserva el trabajo
 *     ya encolado sin reiniciar el reloj de 15 min.
 *   * UN SOLO COORDINADOR: el worker NUNCA construye su propio
 *     IvannaGlobalEffectManager (eso crearía un SEGUNDO watchdog). Usa
 *     la instancia de la Application (la misma que onCreate y onResume).
 *     Sin ella, no-op.
 *   * El worker NO duplica el watchdog: cuando el Organismo está ON, el
 *     controlador vive y su FGS ancla el proceso — el worker no hace
 *     nada (el watchdog de 3 s ya corre ahí). Cuando está OFF, el worker
 *     ejecuta UN pase inmediato (rearmWatchdog) y el ciclo de 3 s sigue
 *     vivo mientras el proceso despierto lo sostenga.
 *   * La puerta del selector se respeta: con Ruta A seleccionada
 *     (routeBAttachEnabled=false) el pase no acopla nada — rearmWatchdog
 *     corre el ciclo, y cada camino del ciclo consulta la puerta.
 */
package com.ivanna.omega.audio

import android.content.Context
import android.util.Log
import androidx.work.CoroutineWorker
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.WorkerParameters
import com.ivanna.omega.core.IVANNAApplication
import com.ivanna.omega.organism.OrganismController
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.util.concurrent.TimeUnit

private const val TAG = "RouteBReattachWorker"

/**
 * F5a — Trabajo periódico de re-enganche de Ruta B (respaldo degradado).
 * Un pase de re-attach por ejecución (15 min), solo cuando el Organismo
 * está apagado (sin FGS que ancle el proceso). Ver cabecera: sin FGS no
 * hay garantía en segundo plano; esto es best-effort, no inmediato.
 */
class RouteBReattachWorker(
    appContext: Context,
    params: WorkerParameters
) : CoroutineWorker(appContext, params) {

    override suspend fun doWork(): Result = withContext(Dispatchers.IO) {
        runCatching { doWorkOnce() }.getOrElse { e ->
            // Cualquier excepción: éxito aparente para no entrar en retry
            // de WorkManager; el próximo ciclo periódico (15 min) lo
            // reintenta. Sin esto, un fallo persistente pondría al worker
            // en backoff de reintentos en bucle.
            Log.w(TAG, "F5a: pase de re-attach falló (${e.javaClass.simpleName}); no se reintenta dentro del worker", e)
            Result.success()
        }
    }

    private fun doWorkOnce(): Result {
        val ctx = applicationContext
        // (1) Organismo ON: el FGS ancla el proceso y el watchdog de 3 s
        // ya corre ahí. El worker NO duplica el ciclo.
        if (OrganismController.isEnabled(ctx)) {
            Log.i(TAG, "F5a: Organismo ON; el FGS ancla el watchdog, el worker no hace nada")
            return Result.success()
        }
        // (2) La instancia ÚNICA del manager es la de la Application.
        // Sin ella no hay coordinador al que pedir el pase (y construir
        // un manager nuevo crearía un segundo watchdog: prohibido).
        val app = ctx.applicationContext as? IVANNAApplication ?: run {
            Log.w(TAG, "F5a: sin IVANNAApplication; no hay manager al que pedir el pase")
            return Result.success()
        }
        // (3) Un pase inmediato de re-attach. rearmWatchdog() es
        // idempotente y corre el ciclo en el hilo del watchdog (nunca
        // en el hilo del worker ni en el principal). La puerta del
        // selector (Ruta A) la consulta cada camino del ciclo.
        runCatching { app.globalEffectManager.rearmWatchdog() }.onFailure { e ->
            Log.w(TAG, "F5a: rearmWatchdog lanzó excepción (${e.javaClass.simpleName}); se reintentará en el próximo ciclo (15 min)")
        }
        return Result.success()
    }
}

/**
 * F5a — programación del trabajo periódico de re-attach de Ruta B.
 *
 * `schedule()` es idempotente (KEEP): llamarla en cada arranque y en
 * cada onResume no reinicia el reloj de 15 min ni duplica el trabajo.
 * Sin restricción de red (el attach es local: socket del daemon +
 * binder; no necesita conectividad) y sin backoff de WorkManager.
 */
object RouteBReattachScheduler {
    /** Nombre único del trabajo periódico de re-attach. */
    const val UNIQUE_WORK_NAME = "routeb-reattach"

    /** Intervalo de repetición: el mínimo que permite WorkManager. */
    const val REPEAT_INTERVAL_MINUTES = 15L

    fun schedule(context: Context) {
        val request = PeriodicWorkRequestBuilder<RouteBReattachWorker>(
            REPEAT_INTERVAL_MINUTES, TimeUnit.MINUTES
        ).build()
        runCatching {
            WorkManager.getInstance(context.applicationContext)
                .enqueueUniquePeriodicWork(
                    UNIQUE_WORK_NAME,
                    ExistingPeriodicWorkPolicy.KEEP,
                    request
                )
        }.onFailure { e ->
            Log.w(TAG, "F5a: no se pudo programar el trabajo periódico de re-attach (${e.javaClass.simpleName})")
        }
    }

    fun cancel(context: Context) {
        runCatching {
            WorkManager.getInstance(context.applicationContext)
                .cancelUniqueWork(UNIQUE_WORK_NAME)
        }.onFailure { e ->
            Log.w(TAG, "F5a: no se pudo cancelar el trabajo periódico de re-attach (${e.javaClass.simpleName})")
        }
    }
}
