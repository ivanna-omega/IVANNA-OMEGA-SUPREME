package com.ivanna.omega.sonic

import android.content.Context
import android.net.Uri
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.HttpURLConnection
import java.net.URL

class SonicApiClient(
    private val baseUrl: String,
    private val bearerToken: String,
    private val connectTimeoutMs: Int = 20_000,
    private val readTimeoutMs: Int = 60_000,
) {
    private fun connection(path: String, method: String): HttpURLConnection {
        val url = URL(baseUrl.trimEnd('/') + path)
        return (url.openConnection() as HttpURLConnection).apply {
            requestMethod = method
            connectTimeout = connectTimeoutMs
            readTimeout = readTimeoutMs
            setRequestProperty("Authorization", "Bearer $bearerToken")
            setRequestProperty("Accept", "application/json")
            useCaches = false
        }
    }

    suspend fun uploadTrack(
        context: Context,
        uri: Uri,
        displayName: String,
    ): JSONObject = withContext(Dispatchers.IO) {
        val encodedName = Uri.encode(displayName.ifBlank { "audio.wav" })
        val conn = connection("/v1/tracks", "POST")
        try {
            conn.doOutput = true
            conn.setChunkedStreamingMode(256 * 1024)
            conn.setRequestProperty("Content-Type", "application/octet-stream")
            conn.setRequestProperty("X-Filename", encodedName)

            val input = context.contentResolver.openInputStream(uri)
                ?: error("No se pudo abrir el URI de audio")
            input.use { source ->
                conn.outputStream.use { sink ->
                    val buffer = ByteArray(1024 * 1024)
                    while (true) {
                        val read = source.read(buffer)
                        if (read < 0) break
                        if (read > 0) sink.write(buffer, 0, read)
                    }
                    sink.flush()
                }
            }
            readJson(conn)
        } finally {
            conn.disconnect()
        }
    }

    suspend fun getJob(jobId: String): JSONObject = withContext(Dispatchers.IO) {
        val conn = connection("/v1/jobs/$jobId", "GET")
        try { readJson(conn) } finally { conn.disconnect() }
    }

    /**
     * ¿Está vivo el servidor SONIC? GET /health (sin auth). Devuelve true
     * solo con 2xx; cualquier excepción de red, timeout o código no-2xx
     * devuelve false (nunca lanza). Fallback SONIC_OFFLINE (orden de Esse
     * 2026-12-04, vía real SONIC): si el servidor cae, la app mantiene el
     * último perfil válido y marca SONIC_OFFLINE en telemetría; nunca se
     * aplica un perfil parcial ni se inventa una medición.
     */
    suspend fun isServerReachable(): Boolean = withContext(Dispatchers.IO) {
        val conn = runCatching { connection("/health", "GET") }.getOrNull()
            ?: return@withContext false
        try {
            conn.responseCode in 200..299
        } catch (_: Exception) {
            false
        } finally {
            conn.disconnect()
        }
    }

    private fun readJson(conn: HttpURLConnection): JSONObject {
        val code = conn.responseCode
        val stream = if (code in 200..299) conn.inputStream else conn.errorStream
        val body = stream?.use { input ->
            BufferedReader(InputStreamReader(input, Charsets.UTF_8)).use { it.readText() }
        }.orEmpty()
        if (code !in 200..299) {
            throw IllegalStateException("SONIC API HTTP $code: ${body.take(1000)}")
        }
        return JSONObject(body)
    }
}

/**
 * El servidor SONIC no responde (red caída, timeout, conexión rechazada).
 * Distinto de un análisis fallido: aquí NO hay medición y NO se aplica
 * nada. El llamador debe mantener el último perfil válido y marcar
 * SONIC_OFFLINE en telemetría (orden de Esse 2026-12-04, vía real SONIC).
 */
class SonicOfflineException(message: String, cause: Throwable? = null) :
    IllegalStateException(message, cause)
