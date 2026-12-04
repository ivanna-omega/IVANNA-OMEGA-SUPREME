package com.ivanna.omega.sonic

import android.content.Context
import android.net.Uri
import kotlinx.coroutines.delay
import org.json.JSONObject

class SonicAnalysisCoordinator(private val api: SonicApiClient) {
    /**
     * Importa y espera resultado. La llamada debe ejecutarse desde una
     * coroutine; la transferencia y las llamadas de red usan Dispatchers.IO.
     * El análisis pesado se ejecuta en el servidor, no en el dispositivo.
     *
     * Fallback SONIC_OFFLINE (orden de Esse 2026-12-04, vía real SONIC):
     * si el servidor no responde (red caída, timeout, conexión rechazada),
     * lanza [SonicOfflineException] — distinto de un análisis fallido.
     * El llamador debe mantener el último perfil válido y marcar
     * SONIC_OFFLINE en telemetría; nunca se aplica un perfil parcial ni
     * se inventa una medición.
     */
    suspend fun analyze(
        context: Context,
        uri: Uri,
        displayName: String,
        pollIntervalMs: Long = 2500L,
        maxWaitMs: Long = 6L * 60L * 60L * 1000L,
        onStatus: (String) -> Unit = {},
    ): JSONObject {
        val accepted = try {
            api.uploadTrack(context, uri, displayName)
        } catch (e: Exception) {
            throw SonicOfflineException(
                "SONIC_OFFLINE: el servidor no responde al subir el audio (${e.message}); " +
                    "se mantiene el último perfil válido",
                e
            )
        }
        val jobId = accepted.getString("job_id")
        val deadline = System.currentTimeMillis() + maxWaitMs
        while (System.currentTimeMillis() < deadline) {
            val job = try {
                api.getJob(jobId)
            } catch (e: Exception) {
                throw SonicOfflineException(
                    "SONIC_OFFLINE: el servidor no responde al consultar el trabajo $jobId " +
                        "(${e.message}); se mantiene el último perfil válido",
                    e
                )
            }
            val status = job.optString("status", "unknown")
            onStatus(status)
            when (status) {
                "done" -> return job
                "failed" -> error("El análisis SONIC falló: ${job.optString("error")}")
                "queued", "running" -> delay(pollIntervalMs)
                else -> error("Estado de trabajo desconocido: $status")
            }
        }
        error("Se agotó el tiempo de consulta. El trabajo puede seguir ejecutándose: $jobId")
    }
}
