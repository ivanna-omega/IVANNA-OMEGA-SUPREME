package com.ivanna.omega.magisk

import android.net.LocalSocket
import android.net.LocalSocketAddress
import android.util.Log
import com.ivanna.omega.audio.AudioRouteManager
import com.ivanna.omega.audio.RouteBDeviceGate
import com.ivanna.omega.audio.RouteBOutput
import com.ivanna.omega.core.IVANNAApplication
import java.io.File

/**
 * MagiskBridge v2.2 — Cableado real end-to-end con abstract socket
 *
 * FIX (socket no aparece encendido, pieza 3 de N):
 *   La versión anterior detectaba el daemon con
 *   File("/dev/socket/omega_daemon_socket").exists() — ese path es del
 *   filesystem y NUNCA existe porque el daemon (ivanna_daemon /
 *   ivanna_daemon publica en el abstract namespace de Linux
 *   ("@omega_daemon_socket"), donde no hay archivo. Por eso
 *   isDaemonRunning devolvía false y el panel Magisk siempre marcaba
 *   OFFLINE, aunque persist.ivanna.daemon_active=1.
 *
 *   Y sendCommand() usaba `nc -U <path>` con la ruta del filesystem,
 *   que además de fallar por el punto anterior necesitaba `su` para
 *   correr — negando el objetivo de "socket sin root".
 *
 * v2.2:
 *   - isOmegaSocketAvailable() ahora hace probe real con LocalSocket
 *     en Namespace.ABSTRACT contra "omega_daemon_socket", igual que
 *     hacen OmegaEngineBridge.probeSocket() y OmegaEngineBridge.sendCommand().
 *   - sendCommand() escribe directamente al LocalSocket sin invocar `su`
 *     ni `nc`, en abstract namespace.
 *   - Lectura de props sin root (SystemProperties reflection) se mantiene.
 *   - Cache de estados anti-thrashing se mantiene.
 */
object MagiskBridge {

    private const val TAG = "IVANNA-MagiskBridge"

    private const val SOCKET_OMEGA = "omega_daemon_socket"

    private const val PROP_ACTIVE = "persist.ivanna.magisk_active"
    private const val PROP_VERSION = "persist.ivanna.version"
    private const val PROP_DAEMON = "persist.ivanna.daemon_active"
    // PROP_CONCERT eliminado — estado gestionado en memoria con _concertModeActive

    private const val CACHE_TTL_MS = 2000L
    private const val SOCKET_READ_TIMEOUT_MS = 500

    private data class Cached(val value: String, val stamp: Long)

    private val propCache = HashMap<String, Cached>()

    private fun getPropCached(key: String): String {
        val now = System.currentTimeMillis()
        val cached = propCache[key]
        if (cached != null && now - cached.stamp < CACHE_TTL_MS) {
            return cached.value
        }
        val value = readSystemPropNoRoot(key)
        propCache[key] = Cached(value, now)
        return value
    }

    private fun readSystemPropNoRoot(key: String): String {
        return try {
            val cls = Class.forName("android.os.SystemProperties")
            val method = cls.getMethod("get", String::class.java, String::class.java)
            (method.invoke(null, key, "") as? String).orEmpty()
        } catch (t: Throwable) {
            Log.w(TAG, "SystemProperties error $key: ${t.message}")
            ""
        }
    }

    val isModuleActive: Boolean
        get() = getPropCached(PROP_ACTIVE) == "1" || getPropCached(PROP_DAEMON) == "1"

    val moduleVersion: String
        get() = getPropCached(PROP_VERSION).ifEmpty { "unknown" }

    /**
     * Daemon vivo si:
     *   1) persist.ivanna.daemon_active=1 (setprop desde service.sh), O
     *   2) probe real al abstract socket responde.
     */
        @Volatile private var consecutiveProbeFailures = 0
    @Volatile private var lastDaemonAlive = false
    private const val PROBE_FAILURES_TO_DECLARE_DOWN = 3

val isDaemonRunning: Boolean
        get() {
            val alive = probeDaemonAlive()
            if (alive) { consecutiveProbeFailures = 0; lastDaemonAlive = true }
            else { consecutiveProbeFailures++; if (consecutiveProbeFailures >= PROBE_FAILURES_TO_DECLARE_DOWN) lastDaemonAlive = false }
            return lastDaemonAlive
        }

    private fun probeDaemonAlive(): Boolean {
            // FIX: antes la property de sistema ganaba y cortocircuitaba el probe.
            // persist.ivanna.daemon_active es *persistente*: si el daemon muere
            // (crash, kill, modulo desactivado) nadie la baja hasta el siguiente
            // arranque de service.sh, asi que la UI mostraba ONLINE con el socket
            // muerto y todos los comandos cayendo en "queued". El unico testigo
            // fiable de "puedo hablar con el daemon" es el connect() real; la
            // prop queda como pista secundaria cuando el probe falla por SELinux.
            val socketOk = try { isOmegaSocketAvailable() } catch (_: Throwable) { false }
            if (socketOk) return true
            return getPropCached(PROP_DAEMON) == "1" && propFallbackAllowed
        }


    /**
     * Solo confiamos en la prop cuando el probe nunca ha funcionado en esta
     * sesion (posible bloqueo SELinux de connectto). Si alguna vez conectamos y
     * ahora falla, el daemon esta realmente caido: no mentimos a la UI.
     */
    @Volatile private var everConnected = false
    private val propFallbackAllowed: Boolean get() = !everConnected

    // ── Diagnóstico root del socket (última respuesta visible, no genérica) ─
    /**
     * Diagnóstico real del socket con root. El mensaje "Socket no disponible
     * (daemon offline o módulo no instalado)" no distinguía nada. Esto
     * separa las 3 causas reales:
     *   1. socket ausente en /proc/net/unix → el daemon NUNCA bindeó
     *      (binario faltante/crash al arrancar) → revisar daemon.log.
     *   2. socket presente pero connect() falla → SELinux denegando
     *      connectto (untrusted_app → dominio del daemon) → sepolicy.
     *   3. sin root → la app no puede ni leer /proc/net/unix con verdad.
     * Devuelve una línea de diagnóstico legible para el panel.
     */
    fun diagnoseSocket(): String {
        // Primero el probe sin root (camino feliz)
        if (isOmegaSocketAvailable()) return "OK: socket conecta sin root"

        // L15 (auditoría 512) — ELIMINADO el probe de loopback fantasma:
        // nada lo escucha por diseño (el daemon rechaza ese transporte;
        // ver OmegaEngineBridge) y cualquier app con INTERNET podía
        // bindear ese puerto y falsificar liveness. El comentario que lo
        // justificaba (un supuesto fallback en service.sh) era rancio:
        // service.sh no abre ese puerto. Queda solo el socket abstracto
        // validado (H3) + el probe root de abajo.

        // Probe root: leer /proc/net/unix buscando el abstract socket.
        // Los abstract sockets aparecen como "@omega_daemon_socket" (el @ es
        // el byte NUL visualizado). grep -a porque el archivo tiene NULs.
        val listed = runCatching {
            val p = ProcessBuilder("su", "-c",
                "grep -a omega_daemon_socket /proc/net/unix; echo EXIT:\$?; tail -5 /data/adb/ivanna_omega/daemon.log 2>/dev/null")
                .redirectErrorStream(true).start()
            val out = p.inputStream.bufferedReader().readText()
            p.waitFor()
            out
        }.getOrElse { return "FALLO: probe root imposible (${it.javaClass.simpleName}) — ¿su concedido?" }

        return when {
            listed.contains("omega_daemon_socket") ->
                "FALLO: socket existe (daemon bindeó) pero connect() es rechazado → SELinux denial (connectto). Aplica sepolicy v2.0 y reinicia."
            listed.contains("bind(") ->
                "FALLO: el daemon arrancó pero bind() falló — últimas líneas del log:\n${listed.substringAfter("EXIT:1").take(200)}"
            listed.contains("EXIT:1") || listed.isBlank() ->
                "FALLO: socket ausente en /proc/net/unix → el daemon nunca bindeó (crash al arrancar o binario faltante). Revisa /data/adb/ivanna_omega/daemon.log y reinstala el módulo v2.3.0."
            else ->
                "FALLO: diagnóstico root sin salida útil: ${listed.take(120)}"
        }
    }

    // ── Envío de comandos (SIN root, LocalSocket directo) ──────────────────
    /**
     * Envía un comando de texto al daemon (abstract @omega_daemon_socket) y devuelve la respuesta.
     * Retorna "" si el daemon no está disponible. Sin dependencia de `nc` ni de `su`.
     */
    fun sendCommand(command: String): String {
        // 0037: gate de Ruta B — los comandos perceptuales se neutralizan
        // para bocinas/DAC antes de salir al daemon. El chequeo substring
        // va ANTES de tocar AudioManager (HELLO/GET_STATUS no pagan nada).
        val effectiveCommand = if (command.contains("SET_PERCEPTUAL_STATE") || command.contains("SEND_PERCEPTUAL_STATE")) {
            // Unificación 2.5.509 (paso 2): la puerta ya NO se evalúa aquí.
            // El modo sale del estado PUBLICADO (AudioRouteManager.
            // routeBStateFlow), evaluado una sola vez por cambio de
            // dispositivo; en frío se evalúa una vez y se publica.
            // Sin AudioManager dentro de sendCommand.
            val output = runCatching {
                AudioRouteManager.routeBState(IVANNAApplication.instance).output
            }.getOrNull() ?: RouteBOutput.SPEAKERS
            RouteBDeviceGate.gatePerceptualCommandJson(command, output)
        } else {
            command
        }
        val first = sendOnce(effectiveCommand)
        if (first != null) {
            // H4b (auditoría 39): si el daemon exige auth (primer SET_*
            // tras arrancar, o secreto rotado), autenticar el PID por
            // HELLO+HMAC y reenviar una sola vez. Las lecturas nunca
            // devuelven auth_required; el startsWith("SET_") lo deja
            // explícito.
            if (first.contains("auth_required") && effectiveCommand.startsWith("SET_")) {
                if (DaemonHmacAuth.authenticateViaSocket()) {
                    return sendOnce(effectiveCommand) ?: first
                }
            }
            return first
        }

        // Daemon offline: retorna "" (sentinel) para que callers usen isEmpty().
        // FIX v2.5.410 — el fallo se logueaba en CADA intento: sin módulo
        // instalado, el poller de telemetría (~1 intento / 1.5 s) dejó 528
        // líneas en 7 min en la captura 2026-11-11 19:09 (2 por fallo:
        // Log.d + Log.w). La entrega no cambia (el connect se sigue
        // intentando siempre); solo el LOG se limita a 1 vez / 30 s.
        logDaemonOfflineThrottled("Daemon offline — command NOT delivered: $effectiveCommand")
        return ""
    }

    /**
     * Un envío por el socket abstracto. Devuelve la respuesta (o "ACK" si
     * el daemon cerró sin responder, como un comando de texto desconocido),
     * o null si el socket falló (daemon offline). Sin dependencia de `nc`
     * ni de `su`.
     */
    private fun sendOnce(command: String): String? {
        // Abstract namespace — donde publica ivanna_daemon
        runCatching {
            LocalSocket().use { sock ->
                // LocalSocket creates its descriptor lazily in connect(); configure timeout afterwards.
                sock.connect(
                    LocalSocketAddress(SOCKET_OMEGA, LocalSocketAddress.Namespace.ABSTRACT)
                )
                sock.soTimeout = SOCKET_READ_TIMEOUT_MS
                // H3 (auditoría 512) — validar el peer ANTES de escribir:
                // solo el daemon root es legítimo; cualquier otro UID
                // bindeando el abstracto es suplantación. Sin validación
                // no se envía nada (fail-closed, mismo validador que
                // OmegaEngineBridge.exchange y que isOmegaSocketAvailable).
                val peer = DaemonPeerValidator.validatePeer(sock.fileDescriptor)
                if (peer is PeerValidation.Invalid) {
                    logDaemonOfflineThrottled("H3: peer del socket rechazado (${peer.reason}) — comando NO enviado")
                    return null
                }
                sock.outputStream.apply {
                    write(command.toByteArray(Charsets.UTF_8))
                    write("\n".toByteArray(Charsets.UTF_8))
                    flush()
                }
                // Hallazgo app 513 (H10): una sola read() de 1024 B no
                // garantiza el mensaje completo en un socket de stream; un
                // JSON partido (GET_CLOCK_TELEMETRY ~710 B) fallaba el
                // parseo del relay. Se lee hasta '}' balanceado o EOF
                // (tope 8 KiB), igual que OmegaEngineBridge.exchange().
                val buf = ByteArray(1024)
                val sb = StringBuilder()
                var depth = 0
                var started = false
                var inStr = false
                var esc = false
                while (sb.length < 8192) {
                    val n = runCatching { sock.inputStream.read(buf) }.getOrDefault(-1)
                    if (n <= 0) break
                    var done = false
                    for (i in 0 until n) {
                        val c = buf[i].toInt().toChar()
                        sb.append(c)
                        if (inStr) {
                            if (esc) esc = false
                            else if (c == '\\') esc = true
                            else if (c == '"') inStr = false
                            continue
                        }
                        when (c) {
                            '"' -> inStr = true
                            '{' -> { depth++; started = true }
                            '}' -> if (started && --depth == 0) { done = true; break }
                        }
                    }
                    if (done) break
                }
                return if (sb.isNotEmpty()) sb.toString().trim() else "ACK"
            }
        }.onFailure { logDaemonOfflineThrottled("abstract socket send failed: ${it.message}") }
        return null
    }

    // Throttle del log de daemon ausente: 1 vez / 30 s (primer fallo
    // inmediato, el resto silencioso). Solo el log; el connect se intenta
    // siempre y el valor de retorno ("") no cambia.
    @Volatile private var lastOfflineLogMs = 0L
    private const val OFFLINE_LOG_COOLDOWN_MS = 30_000L
    private fun logDaemonOfflineThrottled(msg: String) {
        val now = System.currentTimeMillis()
        if (now - lastOfflineLogMs < OFFLINE_LOG_COOLDOWN_MS) return
        lastOfflineLogMs = now
        Log.w(TAG, msg)
    }

    // Helpers extension for use{} (LocalSocket no es Closeable en API antiguo)
    private inline fun <R> LocalSocket.use(block: (LocalSocket) -> R): R {
        try { return block(this) } finally { runCatching { close() } }
    }

    fun setPreset(name: String) = sendCommand("SET_PRESET:$name")
    fun getStatus() = sendCommand("STATUS")
    fun getTelemetry() = sendCommand("GET_TELEMETRY")
    fun reloadParams() = sendCommand("RELOAD_PARAMS")
    fun setBypass(v: Boolean) = sendCommand("SET_BYPASS:${if (v) 1 else 0}")

    fun setDrive(v: Float) = sendCommand("SET_PF_DRIVE:$v")
    fun setWet(v: Float) = sendCommand("SET_PF_WET:$v")
    fun setMix(v: Float) = sendCommand("SET_PF_MIX:$v")
    fun setAlpha(v: Float) = sendCommand("SET_PF_ALPHA:$v")
    fun setBeta(v: Float) = sendCommand("SET_PF_BETA:$v")
    fun setGamma(v: Float) = sendCommand("SET_PF_GAMMA:$v")
    fun setFreq(v: Float) = sendCommand("SET_PF_FREQ:$v")
    fun setResonance(v: Float) = sendCommand("SET_PF_RESONANCE:$v")
    fun setLow(v: Float) = sendCommand("SET_PF_LOW:$v")
    fun setMid(v: Float) = sendCommand("SET_PF_MID:$v")
    fun setHigh(v: Float) = sendCommand("SET_PF_HIGH:$v")
    fun setPresence(v: Float) = sendCommand("SET_PF_PRESENCE:$v")
    fun setMaster(v: Float) = sendCommand("SET_PF_MASTER:$v")

    // FIX Bug-5: estado en memoria — setSystemProp(PROP_CONCERT) siempre fallaba desde app
    @Volatile private var _concertModeActive = false

    fun setConcertMode(enabled: Boolean) {
        if (enabled) {
            setPreset("Spatial")
            sendCommand("SET_REVERB:0.7")
        } else {
            setPreset("Warm")
            sendCommand("SET_REVERB:0.0")
        }
        _concertModeActive = enabled
        Log.i(TAG, "ConcertMode=$enabled")
    }

    val isConcertModeActive: Boolean
        get() = _concertModeActive
    // exec(), ProcResult y setSystemProp eliminados — eran dead code que añadía 3 s de latencia

    /**
     * Probe real de conectividad al daemon vía abstract namespace @omega_daemon_socket.
     * NO necesita fallback a filesystem — el PF Engine legacy fue removido.
     * soTimeout garantiza que connect() no se bloquee si el backlog está al límite.
     * L15 (auditoría 512): eliminado el segundo probe de loopback
     * (nada lo escucha por diseño; falsificable por cualquier app con
     * INTERNET). Queda solo el abstracto, con validación del peer (H3).
     */
    private fun isOmegaSocketAvailable(): Boolean {
        val abstractOk = runCatching {
            LocalSocket().use { sock ->
                // connect() must create the LocalSocket descriptor before setting its timeout.
                sock.connect(
                    LocalSocketAddress(SOCKET_OMEGA, LocalSocketAddress.Namespace.ABSTRACT)
                )
                sock.soTimeout = SOCKET_READ_TIMEOUT_MS
                // H3 — el probe solo vale si el peer es el daemon root.
                val peer = DaemonPeerValidator.validatePeer(sock.fileDescriptor)
                if (peer is PeerValidation.Invalid) {
                    Log.w(TAG, "H3: peer del socket rechazado en probe (${peer.reason})")
                    false
                } else {
                    true
                }
            }
        }.getOrDefault(false)
        if (abstractOk) { everConnected = true; return true }
        return false
    }
}
