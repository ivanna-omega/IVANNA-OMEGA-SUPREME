package com.ivanna.omega.magisk

import android.net.LocalSocket
import android.net.LocalSocketAddress
import android.util.Log
import org.json.JSONObject
import java.security.SecureRandom
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/**
 * DaemonHmacAuth — cliente HMAC del plano de control (auditoría 39 H4b).
 *
 * Protocolo (ver VERIFICACION-DAEMON-512.md, § Protocolo HMAC):
 *   secreto: 32 B (64 hex) en /data/adb/ivanna_omega/daemon_auth.secret,
 *   0600 root:root. Lo genera el daemon en arranque si no existe.
 *   HELLO: {"action":"HELLO","proto":3,"nonce":"<32 hex>","hmac":"<64 hex>"}
 *   hmac = hex(HMAC-SHA256(secreto_bytes, nonce_ascii)).
 *   El daemon registra el PID de la app como autenticado 120 s; todo
 *   SET_* / SEND_* / PUSH_* exige PID autenticado (salvo UID 0).
 *
 * El secreto se lee por el canal root ya existente (`su -c cat ...`, mismo
 * patrón que MagiskBridge usa para sus probes) y se cachea en memoria (se
 * invalida ante un fallo de auth: el secreto pudo rotar). El HELLO
 * autenticado lo envía el keepalive de OmegaEngineBridge cada 5 s, así el
 * PID queda autenticado de forma continua; el reintento ante
 * `auth_required` vive en OmegaEngineBridge.exchange() y en
 * MagiskBridge.sendCommand(). Este objeto NO usa exchange() (ese método es
 * el que llama aquí en el reintento: recursión).
 */
object DaemonHmacAuth {
    private const val TAG = "IVANNA-DaemonHmacAuth"
    private const val SECRET_PATH = "/data/adb/ivanna_omega/daemon_auth.secret"
    private const val SOCKET = "omega_daemon_socket"
    // Mitad del TTL del daemon (120 s): el keepalive re-autentica cada 5 s,
    // así que 60 s de frescura siempre sobra; si el daemon reinicia, el
    // reintento ante auth_required re-autentica.
    private const val AUTH_FRESH_MS = 60_000L
    // Cooldown ante fallo de lectura del secreto (sin root concedido aún):
    // no spawnear `su` en cada probe.
    private const val SECRET_READ_FAIL_COOLDOWN_MS = 30_000L

    @Volatile private var cachedSecretHex: String? = null
    @Volatile private var lastSecretReadFailMs = 0L
    @Volatile private var lastAuthMs = 0L

    fun isAuthenticatedFresh(): Boolean =
        System.currentTimeMillis() - lastAuthMs < AUTH_FRESH_MS

    fun invalidate() {
        cachedSecretHex = null
        lastAuthMs = 0L
    }

    /** Lee el secreto por el canal root (`su -c cat ...`), con caché. */
    fun readSecret(): String? {
        cachedSecretHex?.let { return it }
        val now = System.currentTimeMillis()
        if (now - lastSecretReadFailMs < SECRET_READ_FAIL_COOLDOWN_MS) return null
        val out = runCatching {
            val p = ProcessBuilder("su", "-c", "cat $SECRET_PATH").start()
            val text = p.inputStream.bufferedReader().readText()
            p.waitFor()
            text.trim()
        }.getOrNull()
        if (out == null || out.length != 64 ||
            !out.all { it in '0'..'9' || it in 'a'..'f' || it in 'A'..'F' }) {
            lastSecretReadFailMs = now
            if (out != null) {
                Log.w(TAG, "secreto HMAC inválido (longitud ${out.length}, esperado 64 hex)")
            }
            return null
        }
        cachedSecretHex = out.lowercase()
        return cachedSecretHex
    }

    fun hmacHex(secretHex: String, nonceAscii: String): String? = runCatching {
        val key = ByteArray(32) { i ->
            ((secretHex[i * 2].digitToInt(16) shl 4) +
                secretHex[i * 2 + 1].digitToInt(16)).toByte()
        }
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(SecretKeySpec(key, "HmacSHA256"))
        val digest = mac.doFinal(nonceAscii.toByteArray(Charsets.US_ASCII))
        digest.joinToString("") { "%02x".format(it.toInt() and 0xFF) }
    }.getOrNull()

    fun randomNonceHex(): String {
        val bytes = ByteArray(16)
        SecureRandom().nextBytes(bytes)
        return bytes.joinToString("") { "%02x".format(it.toInt() and 0xFF) }
    }

    /** Construye el HELLO autenticado (o null si no hay secreto). */
    fun buildHelloJson(): JSONObject? {
        val secret = readSecret() ?: return null
        val nonce = randomNonceHex()
        val hmac = hmacHex(secret, nonce) ?: return null
        return JSONObject().apply {
            put("action", "HELLO")
            put("proto", 3)
            put("nonce", nonce)
            put("hmac", hmac)
        }
    }

    /**
     * Envía un HELLO autenticado por su propio socket efímero y devuelve
     * true si el daemon confirmó `"authenticated":true`. Actualiza el
     * reloj de frescura (60 s).
     */
    fun authenticateViaSocket(): Boolean {
        val hello = buildHelloJson() ?: return false
        val reply = runCatching {
            val sock = LocalSocket()
            try {
                sock.connect(LocalSocketAddress(SOCKET, LocalSocketAddress.Namespace.ABSTRACT))
                sock.soTimeout = 2000
                sock.outputStream.write(hello.toString().toByteArray(Charsets.UTF_8))
                sock.outputStream.flush()
                val buf = ByteArray(1024)
                val n = sock.inputStream.read(buf)
                if (n > 0) String(buf, 0, n, Charsets.UTF_8) else ""
            } finally {
                runCatching { sock.close() }
            }
        }.getOrNull() ?: return false
        val ok = reply.contains("\"authenticated\":true")
        if (ok) lastAuthMs = System.currentTimeMillis()
        return ok
    }
}
