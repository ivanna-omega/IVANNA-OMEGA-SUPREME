package com.ivanna.omega.magisk
import android.net.LocalSocket
import android.net.LocalSocketAddress
import android.util.Log
import com.ivanna.omega.audio.AudioRouteManager
import com.ivanna.omega.audio.RouteBDeviceGate
import com.ivanna.omega.audio.RouteBOutput
import com.ivanna.omega.core.IVANNAApplication
import com.ivanna.omega.dsp.DSPState
import org.json.JSONObject
import org.json.JSONArray
import com.ivanna.omega.safmus.SafmusUniversalKernel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.io.InputStream
import java.io.OutputStream
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

object OmegaEngineBridge {
    private const val TAG = "OmegaEngineBridge"
    private const val SOCKET_PRIMARY = "omega_daemon_socket"
    private const val MIN_PROTO_VERSION = 2   // coincide con OMEGA_PROTO_VERSION del daemon (command_server.h)
    private const val CONNECT_TIMEOUT = 2000
    @Volatile var isConnected = false; private set
    // Versión REAL del módulo reportada por el daemon en el handshake HELLO
    // (campo "moduleVersion"). Es la fuente viva: a diferencia de la prop
    // persist.ivanna.version (que queda obsoleta hasta el reinicio), ésta la
    // publica el binario que está corriendo AHORA. Vacía hasta el primer HELLO.
    @Volatile var liveModuleVersion: String = ""; private set
    @Volatile private var lastLatencyMs = 0f
    // H3 (auditoría 512) — último peer validado del socket abstracto.
    // -1 = aún no validado (o la última validación falló). El daemon
    // corre como root: cualquier otro UID bindeando el nombre es
    // suplantación y el comando NO se envía (ver exchange()).
    @Volatile var lastValidatedPeerPid: Int = -1; private set
    @Volatile var lastPeerValidationFailure: String? = null; private set
    // v2.5.380 — throttle 1/30 s para los logs de fallo del socket
    // (exchange() se llama cada 3 s desde el watchdog; sin throttle el
    // logcat se llenaría de la misma línea).
    @Volatile private var lastExchangeFailLogMs = 0L
    private fun logExchangeFailureThrottled(msg: String) {
        val now = System.currentTimeMillis()
        if (now - lastExchangeFailLogMs < 30_000L) return
        lastExchangeFailLogMs = now
        Log.w(TAG, msg)
    }
    private val reconnecting = AtomicBoolean(false)

    // ── Keepalive: probe suave cada 5 s ──────────────────────────────────
    // Sin esto isConnected solo se refresca cuando la UI pulsa un boton —
    // tras un boot o una caida del daemon el panel quedaba DESCONECTADO
    // hasta intervencion manual. Un hilo daemon ligero hace probeSocket()
    // periodico (1 probe/5s, timeout 2s — coste despreciable) y la UI
    // siempre refleja el estado real del socket.
    @Volatile private var keepaliveStarted = false
    @Volatile private var lastSupremeAxesPayload: JSONObject? = null
    /**
     * 518 (FotoHolo) — gancho de reconexión del daemon. Lo registra
     * FotoHoloCaller.init; el puente (magisk) no importa fotoholo para no
     * crear un ciclo de paquetes. Se invoca tras re-publicar DSPState y
     * ejes supremos en la reconexión.
     */
    var onReconnect: (() -> Unit)? = null
    fun startKeepalive() {
        if (keepaliveStarted) return
        keepaliveStarted = true
        Thread({
            var alive = true
            var wasConnected = false
            while (alive) {
                try {
                    val nowConnected = connect()
                    if (nowConnected && !wasConnected) {
                        // 522: el daemon pudo reiniciarse (quizá con
                        // soporte persistente nuevo): levantar el veto
                        // del canal persistente para re-probarlo.
                        persistentDisabledUntilMs = 0L
                        persistentConsecutiveFailures = 0
                        // Dedup perceptual: el daemon pudo reiniciarse mientras
                        // no había tráfico; invalidar el caché para que el
                        // próximo empuje perceptual se re-envíe aunque sea
                        // idéntico (fail-closed: enviar de más).
                        perceptualDedup.reset()
                        perceptualThrottle.reset()
                        // F6 (v2.5.512, Lote 8) — force-sync DSP tras
                        // reinicio del daemon: el socket se reconectó pero
                        // el daemon nuevo parte sin los pfParams; re-emitir
                        // el último snapshot DSP aunque sea idéntico. Si
                        // en este proceso aún no se empujó nada, no-op.
                        // (Antes de F6 este re-empuje no existía: el daemon
                        // reiniciado se quedaba con defaults hasta el
                        // próximo cambio de slider/perfil.)
                        runCatching { DSPState.republishLastPushed("daemon-reconnect") }
                        lastSupremeAxesPayload?.let { payload ->
                            runCatching { sendCommand(payload) }
                        }
                        // 518 (FotoHolo): el daemon nuevo parte sin el estado
                        // FotoHolo; el llamador lo republica y re-arranca el
                        // sensado si toca (FotoHoloCaller.onDaemonReconnected).
                        runCatching { onReconnect?.invoke() }
                    }
                    wasConnected = nowConnected
                    Thread.sleep(5000)
                }
                catch (_: InterruptedException) { alive = false }  // return ilegal en lambda SAM → flag
                catch (_: Throwable) { /* probe ya maneja sus errores */ }
            }
        }, "omega-socket-keepalive").apply { isDaemon = true }.start()
    }

    // ── Poller único compartido de GET_STATUS (518, FIX 5 / lote 2) ──────
    // Un solo sondeo cada 2 s alimenta MagiskStatusPanel, Salud del Sistema
    // y ENGINE. Antes cada pantalla sondeaba por su lado (connect() +
    // requestControlPlaneEvidence() por ciclo) y cada fallo transitorio
    // volcaba isConnected a false → SelfHealingAgent registraba
    // "daemon_disconnect" espurios (~33). Ahora:
    //  - Un solo hilo sondea GET_STATUS por canal efímero cada 2 s.
    //  - El resultado se publica en controlPlaneEvidence (StateFlow).
    //  - La conexión tiene histéresis: 2 fallos seguidos para marcar
    //    desconectado; un éxito marca conectado. Un fallo aislado no
    //    desconecta ni genera daemon_disconnect.
    //  - Las pantallas coleccionan el flujo; ya no sondean ni reconectan.
    //  - El keepalive (HELLO cada 5 s) y el heartbeat perceptual (1.5 s)
    //    siguen aparte: son mantenimiento de conexión y empuje de estado,
    //    no sondeo de GET_STATUS.
    private val controlPlaneEvidenceFlow = MutableStateFlow<ControlPlaneEvidence?>(null)
    /** Última evidencia GET_STATUS del poller único (null = aún sin sondeo). */
    val controlPlaneEvidence: StateFlow<ControlPlaneEvidence?> = controlPlaneEvidenceFlow.asStateFlow()
    private val controlPlaneConnectedFlow = MutableStateFlow(false)
    /** Estado de conexión con histéresis (ver setConnectedHysteresis). */
    val controlPlaneConnected: StateFlow<Boolean> = controlPlaneConnectedFlow.asStateFlow()
    @Volatile private var controlPlanePollingStarted = false
    private val connectionFailStreak = AtomicInteger(0)
    /** Fallos seguidos para declarar desconectado (histéresis). */
    private const val CONNECTION_FAILS_TO_DISCONNECT = 2
    /** Intervalo del poller único de GET_STATUS. */
    private const val CONTROL_PLANE_POLL_INTERVAL_MS = 2000L

    /**
     * Actualiza isConnected (y el flujo controlPlaneConnected) con
     * histéresis: un éxito conecta de inmediato y resetea la racha; un
     * fallo solo desconecta tras CONNECTION_FAILS_TO_DISCONNECT fallos
     * seguidos. Evita que un fallo transitorio (daemon ocupado, socket
     * lento) voltee isConnected y dispare un daemon_disconnect espurio
     * en SelfHealingAgent. Todas las vías que actualizan isConnected
     * por fallo transitorio (probeSocket, ensureSocket,
     * sendCommandBlocking, requestCommand, poller) pasan por aquí; el
     * handshake por proto incompatible y el disconnect() explícito
     * ponen false directo (fallo duro, no transitorio) y sincronizan
     * el flujo a mano.
     */
    private fun setConnectedHysteresis(connected: Boolean) {
        if (connected) {
            connectionFailStreak.set(0)
            isConnected = true
            if (!controlPlaneConnectedFlow.value) controlPlaneConnectedFlow.value = true
        } else {
            if (connectionFailStreak.incrementAndGet() >= CONNECTION_FAILS_TO_DISCONNECT) {
                isConnected = false
                if (controlPlaneConnectedFlow.value) controlPlaneConnectedFlow.value = false
            }
        }
    }

    /**
     * Arranca (una sola vez) el poller único de GET_STATUS. Idempotente:
     * el segundo arranque es no-op. El hilo sondea por canal efímero cada
     * CONTROL_PLANE_POLL_INTERVAL_MS y publica la evidencia y el estado
     * de conexión con histéresis. Las pantallas coleccionan
     * controlPlaneEvidence / controlPlaneConnected en vez de sondear.
     */
    fun startControlPlanePolling() {
        if (controlPlanePollingStarted) return
        controlPlanePollingStarted = true
        Thread({
            var alive = true
            while (alive) {
                try {
                    val ev = runCatching { requestControlPlaneEvidence() }.getOrNull()
                    if (ev != null) {
                        controlPlaneEvidenceFlow.value = ev
                        setConnectedHysteresis(true)
                    } else {
                        setConnectedHysteresis(false)
                    }
                    Thread.sleep(CONTROL_PLANE_POLL_INTERVAL_MS)
                } catch (_: InterruptedException) { alive = false }
                catch (_: Throwable) { /* requestControlPlaneEvidence ya maneja sus errores */ }
            }
        }, "omega-control-plane-poller").apply { isDaemon = true }.start()
    }

    // ── H5 (auditoría 512) — Heartbeat de re-publicación ─────────────────
    // v2.5.531 (§3.2.4, V-1): ESTE HILO ERA EL RE-EMPUJE PERIÓDICO QUE
    // BORRABA LO PUESTO POR SOCKET. Antes re-enviaba cada 1500 ms el
    // último estado perceptual COMPLETO con forceResend (saltándose
    // dedup + throttle): ORBE/HOLOS puestos por socket duraban minutos
    // y la app los sobrescribía con sus valores calculados (0.528/0.364).
    // Ahora el hilo SOLO re-envía por el camino normal (sendCommand sin
    // forceResend: dedup + throttle mandan). Sin cambio real no hay
    // envío: el hilo es un re-enviador de RECUPERACIÓN, no un re-empuje
    // periódico. Solo transmite de verdad tras un reset del dedup
    // (reconexión del keepalive o envío fallido: el daemon pudo perder
    // su estado) — ese era el caso H5 original y sigue cubierto. La
    // cadencia de 1500 ms solo marca cada cuánto se COMPRUEBA si toca
    // re-enviar, no cada cuánto se envía.
    @Volatile var lastHeartbeatResendMs: Long = 0L; private set
    @Volatile var heartbeatResendCount: Int = 0; private set
    private val lastPerceptualPayload = java.util.concurrent.ConcurrentHashMap<String, JSONObject>()
    @Volatile private var perceptualHeartbeatStarted = false
    @Volatile private var perceptualHeartbeatThread: Thread? = null

    fun startPerceptualHeartbeat(intervalMs: Long = 1500L) {
        if (perceptualHeartbeatStarted) return
        perceptualHeartbeatStarted = true
        val t = Thread({
            while (perceptualHeartbeatStarted) {
                try {
                    Thread.sleep(intervalMs)
                } catch (_: InterruptedException) {
                    break
                }
                if (!perceptualHeartbeatStarted) break
                if (!isConnected) continue
                if (!isPerceptualHeartbeatDue(lastHeartbeatResendMs, System.currentTimeMillis(), intervalMs)) continue
                for ((_, cached) in lastPerceptualPayload.entries.toList()) {
                    val copy = runCatching { JSONObject(cached.toString()) }.getOrNull() ?: continue
                    // 531 V-1: SIN forceResend — el dedup corta el
                    // re-envío idéntico (ver sendCommand). Solo se
                    // transmite si algo cambió de verdad o si el dedup
                    // se reseteó (daemon reiniciado / envío fallido).
                    if (sendCommand(copy)) {
                        lastHeartbeatResendMs = System.currentTimeMillis()
                        heartbeatResendCount++
                    }
                }
            }
        }, "omega-perceptual-heartbeat").apply { isDaemon = true }
        perceptualHeartbeatThread = t
        t.start()
    }

    fun stopPerceptualHeartbeat() {
        perceptualHeartbeatStarted = false
        perceptualHeartbeatThread?.interrupt()
        perceptualHeartbeatThread = null
    }

    // Canal de control autenticado: solo socket UNIX abstracto.
    // El daemon rechaza TCP por diseño; no anunciar un fallback que nunca puede
    // completar el contrato de seguridad.
    private interface Channel {
        val output: OutputStream
        val input: InputStream
        fun close()
    }
    private class UnixChannel(val s: LocalSocket) : Channel {
        override val output get() = s.outputStream
        override val input  get() = s.inputStream
        override fun close() = s.close()
    }
    @Volatile private var persistentChannel: Channel? = null
    // 522 — SOCKET PERSISTENTE (auditoría 521 §7 ítem 16; orden de Esse).
    // El daemon 522 mantiene la conexión y despacha N comandos; el
    // persistente es la vía primaria y el efímero el fallback. Si el
    // daemon es viejo (cierra tras cada respuesta), el 2.º comando sobre
    // el canal falla con EOF y exchangeRaw cae al efímero; tras 2 fallos
    // seguidos el persistente se desactiva 60 s para no pagar un intento
    // fallido por comando contra un daemon viejo (ver
    // exchangeOnPersistent). La reconexión del keepalive resetea el
    // veto: un daemon nuevo puede traer soporte persistente.
    @Volatile private var persistentDisabledUntilMs: Long = 0L
    @Volatile private var persistentConsecutiveFailures: Int = 0
    private const val PERSISTENT_DISABLE_MS = 60_000L
    private const val PERSISTENT_MAX_CONSECUTIVE_FAILURES = 2

    fun connect(): Boolean {
        if (reconnecting.compareAndSet(false, true)) {
            try { return probeSocket() } finally { reconnecting.set(false) }
        }
        return isConnected
    }
    private fun probeSocket(): Boolean {
        // Un connect() exitoso solo prueba que el kernel aceptó el socket;
        // no prueba autorización SO_PEERCRED ni compatibilidad de protocolo.
        // Exigir respuesta HELLO real antes de anunciar CONECTADO.
        // H4b (auditoría 39): el probe lleva el HELLO autenticado cuando
        // hay secreto (DaemonHmacAuth): así el PID de la app queda
        // autenticado 120 s y los SET_* posteriores no pagan el reintento.
        // Sin secreto (daemon viejo), HELLO plano como antes.
        val hello = DaemonHmacAuth.buildHelloJson()
            ?: JSONObject().apply { put("action", "HELLO"); put("proto", MIN_PROTO_VERSION) }
        val ex = exchange(hello)
        val reply = ex.reply?.let { runCatching { JSONObject(it) }.getOrNull() }
        val proto = reply?.optInt("proto", -1) ?: -1
        val ok = ex.reached && proto >= MIN_PROTO_VERSION
        if (ok) {
            val live = reply?.optString("moduleVersion", "") ?: ""
            if (live.isNotBlank()) liveModuleVersion = live
        } else {
            Log.w(TAG, "Probe HELLO no validado: reached=${ex.reached} proto=$proto; conexión rechazada o protocolo incompatible")
        }
        // Lote 2: histéresis — un fallo transitorio del probe no voltea
        // isConnected ni genera daemon_disconnect espurio.
        setConnectedHysteresis(ok)
        return ok
    }
    @Synchronized
    private fun ensureSocket(): Channel? {
        // 522 — CANAL PERSISTENTE REAL. Antes código muerto: nadie lo
        // llamaba y cada comando abría su propia conexión efímera. Ahora
        // es la vía primaria de exchangeRaw: el daemon 522 mantiene la
        // conexión y despacha N comandos. La validez del canal NO se
        // deduce de isConnected (histéresis: puede estar en false
        // transitorio con el canal vivo): se prueba usándolo; si el
        // uso falla, exchangeOnPersistent lo cierra y cae al efímero.
        // Peer H3 validado aquí, igual que en el camino efímero: solo
        // UID 0 (root) es el daemon legítimo.
        persistentChannel?.let { return it }
        val unix = runCatching {
            val sock = LocalSocket()
            sock.connect(LocalSocketAddress(SOCKET_PRIMARY, LocalSocketAddress.Namespace.ABSTRACT))
            // CONNECT_TIMEOUT: espera máxima de respuesta por comando en
            // el canal persistente (el daemon corta un comando a medias
            // a los 1000 ms, así que 2000 ms deja margen sin colgar).
            sock.soTimeout = CONNECT_TIMEOUT
            when (val peer = DaemonPeerValidator.validatePeer(sock)) {
                is PeerValidation.Valid -> {
                    lastValidatedPeerPid = peer.pid
                    lastPeerValidationFailure = null
                }
                is PeerValidation.Invalid -> {
                    lastValidatedPeerPid = -1
                    lastPeerValidationFailure = peer.reason
                    logExchangeFailureThrottled("H3: peer del socket persistente rechazado (${peer.reason}) — canal NO creado")
                    runCatching { sock.close() }
                    throw SecurityException("H3: peer inválido: ${peer.reason}")
                }
            }
            UnixChannel(sock)
        }.onFailure { e ->
            logExchangeFailureThrottled("ensureSocket: connect persistente falló: ${e.message}")
        }.getOrNull() ?: return null
        persistentChannel = unix
        return unix
    }

    /**
     * Lee UNA respuesta JSON del canal (llaves balanceadas, consciente
     * de strings/escapes). Devuelve null si el canal se cierra, el
     * timeout vence o la respuesta supera 64 KiB sin cerrarse: en el
     * canal persistente un EOF a mitad de respuesta es un canal muerto,
     * no una respuesta parcial (nunca se entrega JSON truncado).
     */
    private fun readJsonReply(input: InputStream): String? {
        val buf = ByteArray(8192)
        val sb = StringBuilder()
        var depth = 0
        var started = false
        var inStr = false
        var esc = false
        while (true) {
            val n = try { input.read(buf) } catch (_: Exception) { -1 }
            if (n <= 0) return null
            for (i in 0 until n) {
                val c = buf[i].toInt().toChar()
                sb.append(c)
                if (inStr) { if (esc) esc = false else if (c == '\\') esc = true else if (c == '"') inStr = false; continue }
                when (c) {
                    '"' -> inStr = true
                    '{' -> { depth++; started = true }
                    '}' -> if (started && --depth == 0) return sb.toString()
                }
            }
            if (sb.length > 65536) return null
        }
    }

    /**
     * Intenta el comando por el canal persistente. Devuelve el Exchange
     * si el canal respondió, o null si no se intentó (persistente vetado)
     * o si falló (canal roto: se cierra y el llamador cae al efímero).
     * Un fallo aquí NO toca isConnected directamente: el llamador
     * (exchangeRaw -> exchange) lo deduce del resultado del efímero, y
     * la histéresis (setConnectedHysteresis) absorbe el transitorio.
     */
    private fun exchangeOnPersistent(payload: JSONObject): Exchange? {
        if (System.currentTimeMillis() < persistentDisabledUntilMs) return null
        val t0 = System.nanoTime()
        val channel = ensureSocket() ?: return null
        val reply = try {
            channel.output.write(payload.toString().toByteArray(Charsets.UTF_8))
            channel.output.flush()
            readJsonReply(channel.input)
        } catch (e: Exception) {
            logExchangeFailureThrottled("exchange persistente error: ${e.message}")
            null
        }
        if (reply != null) {
            persistentConsecutiveFailures = 0
            lastLatencyMs = (System.nanoTime() - t0) / 1_000_000f
            return Exchange(true, reply)
        }
        // Canal roto (daemon viejo que cerró tras la 1.ª respuesta,
        // daemon reiniciado, EOF/timeout): cerrarlo y caer al efímero.
        // No se reintenta sobre el mismo canal: el 2.º comando sobre un
        // socket cerrado por el daemon es exactamente el bug viejo
        // (EPIPE/read=-1) que parpadeaba isConnected.
        runCatching { channel.close() }
        if (persistentChannel === channel) persistentChannel = null
        persistentConsecutiveFailures++
        if (persistentConsecutiveFailures >= PERSISTENT_MAX_CONSECUTIVE_FAILURES) {
            persistentDisabledUntilMs = System.currentTimeMillis() + PERSISTENT_DISABLE_MS
            persistentConsecutiveFailures = 0
            Log.w(TAG, "Canal persistente vetado ${PERSISTENT_DISABLE_MS / 1000}s tras $PERSISTENT_MAX_CONSECUTIVE_FAILURES fallos seguidos (daemon viejo o inestable); se usa el efímero")
        }
        return null
    }
    @Synchronized
    /**
     * Handshake de protocolo: envía HELLO y exige que el daemon responda una
     * versión >= MIN_PROTO_VERSION. Si el daemon no responde o es más viejo,
     * la conexión se considera inválida (isConnected=false) aunque el socket
     * esté abierto — un socket vivo no implica contrato compatible.
     */
    fun handshake(): Boolean {
        return try {
            val resp = requestCommand(JSONObject().apply { put("action", "HELLO"); put("proto", MIN_PROTO_VERSION) })
            val proto = resp?.optInt("proto", -1) ?: -1
            val okProto = proto >= MIN_PROTO_VERSION
            if (!okProto) {
                Log.w(TAG, "Handshake HELLO: proto=$proto < mínimo $MIN_PROTO_VERSION — daemon incompatible")
                // Fallo DURO (daemon incompatible): false directo, no
                // histéresis (la histéresis es para fallos transitorios).
                // Se sincroniza el flujo para no dejarlo en true.
                isConnected = false
                controlPlaneConnectedFlow.value = false
            } else {
                // Capturar la versión viva del módulo si el daemon la publica.
                val live = resp?.optString("moduleVersion", "") ?: ""
                if (live.isNotBlank()) liveModuleVersion = live
                Log.i(TAG, "Handshake HELLO OK — proto=$proto daemon=${resp?.optString("daemon","?")} moduleVersion=$liveModuleVersion")
            }
            okProto
        } catch (e: Exception) {
            Log.w(TAG, "Handshake HELLO falló: ${e.message}")
            // Lote 2: fallo transitorio (socket) → histéresis, no false directo.
            setConnectedHysteresis(false)
            false
        }
    }

    private val ioExecutor = java.util.concurrent.Executors.newSingleThreadExecutor { r ->
        Thread(r, "omega-bridge-io").apply { isDaemon = true }
    }

    private val pendingByAction = java.util.concurrent.ConcurrentHashMap<String, JSONObject>()
    private val drainScheduled = java.util.concurrent.atomic.AtomicBoolean(false)

    // Dedup de empuje perceptual (micro-cortes TIDAL, 2026-11-21): la app
    // re-empujaba SET/SEND_PERCEPTUAL_STATE ~2/s aunque nada cambiara y el
    // daemon republicaba el snapshot en cada generación. Ver
    // PerceptualStateDedup: solo se envía si algo cambió (post-puerta).
    // Fail-closed: ante fallo de comparación, se envía.
    private val perceptualDedup = PerceptualStateDedup()

    // Throttle de empuje perceptual (crujido al abrir/cambiar ventana,
    // 2026-11-21): el dedup corta duplicados exactos, pero las ráfagas de
    // la UI empujan valores que jitterean apenas por encima de su epsilon
    // y el daemon reconfigura ~20/s. Segundo filtro (PerceptualStateThrottle):
    // no enviar la misma acción más de una vez por 100 ms, salvo cambio
    // grande. El valor final no se pierde: si un empuje se suprime, su
    // último payload queda en throttleTrailing y se envía diferido al
    // cierre de la ventana (≤100 ms de retraso para un cambio de slider).
    private val perceptualThrottle = PerceptualStateThrottle()
    private val throttleFlushExecutor = java.util.concurrent.Executors.newSingleThreadScheduledExecutor { r ->
        Thread(r, "omega-throttle-flush").apply { isDaemon = true }
    }
    private val throttleTrailing = java.util.concurrent.ConcurrentHashMap<String, JSONObject>()
    private val throttleFlushPending = java.util.concurrent.ConcurrentHashMap<String, Boolean>()

    /** Envío diferido del trailing del throttle (al cierre de la ventana). */
    private fun flushThrottledPerceptual(action: String) {
        throttleFlushPending.remove(action)
        // Si la ventana se reinició (un envío grande llegó después de
        // programar este diferido), reprogramar en vez de enviar antes de
        // tiempo: el throttle nunca debe enviar dos veces en <100 ms.
        val delay = perceptualThrottle.delayUntilFlushMs(action)
        if (delay > 0L) {
            if (throttleFlushPending.putIfAbsent(action, true) == null) {
                throttleFlushExecutor.schedule(
                    { flushThrottledPerceptual(action) },
                    delay,
                    java.util.concurrent.TimeUnit.MILLISECONDS,
                )
            }
            return
        }
        val payload = throttleTrailing.remove(action) ?: return
        val comparable = runCatching { perceptualPayloadToMap(payload) }.getOrNull()
        if (comparable != null) {
            // Si el valor ya se envió por otro camino (cambio grande), el
            // throttle lo sabe y el diferido no procede (valor obsoleto).
            if (!perceptualThrottle.noteFlushed(action, comparable)) return
        }
        // Despacho directo (ya pasó puerta + dedup + throttle): no re-entrar
        // a sendCommand para no re-disparar el throttle.
        runCatching { sendCommandBlocking(payload) }
    }

    private fun drainPending() {
        try {
            while (true) {
                val key = pendingByAction.keys.firstOrNull() ?: break
                val p = pendingByAction.remove(key) ?: continue
                sendCommandBlocking(p)
            }
        } finally {
            drainScheduled.set(false)
            // Carrera: un comando pudo llegar entre el último poll y el reset.
            if (pendingByAction.isNotEmpty() && drainScheduled.compareAndSet(false, true)) {
                ioExecutor.execute { drainPending() }
            }
        }
    }

    /**
     * FIX (estado del daemon parpadeando cada segundo, comandos perdidos,
     * 522): el daemon 521 atendía UN comando por conexión y la cerraba.
     * La app reutilizaba un «canal persistente»: el 1.er comando iba
     * bien, el 2.º escribía en un socket ya cerrado (EPIPE / read=-1) →
     * isConnected=false y el comando se perdía; el siguiente reconectaba
     * → true. Resultado: «Corriendo · SHM lista» ↔ «Caído o sin root» y
     * la mitad de los comandos sin entregar. Desde la 522 el daemon
     * mantiene la conexión (N comandos) y la app reutiliza el canal
     * persistente de verdad (ensureSocket/exchangeOnPersistent); si el
     * canal se rompe, el comando cae al camino efímero (exchangeEphemeral,
     * una conexión por comando, con un reintento) sin tocar isConnected
     * hasta que la histéresis (2 fallos) lo declare. El daemon viejo
     * (cierra tras cada respuesta) sigue funcionando: el persistente
     * falla en el 2.º comando, el efímero entrega, y tras 2 fallos el
     * persistente se veta 60 s.
     */
    @Synchronized
    private fun sendCommandBlocking(payload: JSONObject): Boolean {
        var ex = exchange(payload)
        if (!ex.reached) ex = exchange(payload)   // el daemon pudo reiniciarse entre sondas
        // Lote 2: histéresis — un fallo transitorio del comando no voltea
        // isConnected ni genera daemon_disconnect espurio.
        setConnectedHysteresis(ex.reached)
        if (!ex.reached) {
            // Dedup perceptual: el daemon no recibió el comando (caído o
            // reiniciado) y pudo perder su estado. Invalidar el caché para
            // que el próximo empuje perceptual se re-envíe aunque sea
            // idéntico al último aceptado (fail-closed: enviar de más).
            perceptualDedup.reset()
            // Throttle: igual que el dedup, invalidar para que el próximo
            // empuje no se suprima por una ventana de un estado perdido.
            perceptualThrottle.reset()
        }
        return ex.reached
    }

    private fun areFiniteNumericArgs(args: Array<out Any>): Boolean =
        args.all { value ->
            when (value) {
                is Float -> value.isFinite()
                is Double -> value.isFinite()
                else -> true
            }
        }

    /** SAFMUS boundary: no JSON command carrying NaN/Inf may cross into JNI or the daemon. */
    private fun hasFiniteNumericValues(value: Any?): Boolean {
        return when (value) {
            is Float -> value.isFinite()
            is Double -> value.isFinite()
            is JSONObject -> {
                val keys = value.keys()
                var valid = true
                while (keys.hasNext() && valid) {
                    valid = hasFiniteNumericValues(value.opt(keys.next()))
                }
                valid
            }
            is JSONArray -> {
                var valid = true
                for (i in 0 until value.length()) {
                    if (!hasFiniteNumericValues(value.opt(i))) { valid = false; break }
                }
                valid
            }
            is Iterable<*> -> value.all { hasFiniteNumericValues(it) }
            is Array<*> -> value.all { hasFiniteNumericValues(it) }
            else -> true
        }
    }

    fun sendCommand(payload: JSONObject, forceResend: Boolean = false): Boolean {
        if (!hasFiniteNumericValues(payload)) {
            Log.w(TAG, "SAFMUS rechazó comando con valor numérico no finito: ${payload.optString("action", "unknown")}")
            return false
        }
        // 0037: gate de Ruta B — los comandos perceptuales se neutralizan
        // para bocinas/DAC antes de salir al daemon (coalescencia o directo).
        // El `return false` del re-parseo SOLO puede dispararse para
        // comandos perceptuales: el resto pasa intacto por la rama de arriba.
        // El round-trip es seguro (el helper solo reescribe números y el
        // payload es JSON válido); si el re-parseo fallara, no se envía nada
        // (fail-closed, nunca estado coloreado).
        val action = payload.optString("action", "")
        val gatedPayload = if (action != "SEND_PERCEPTUAL_STATE" && action != "SET_PERCEPTUAL_STATE") {
            payload
        } else {
            // Unificación 2.5.509 (paso 2): la puerta ya NO se evalúa aquí.
            // El modo sale del estado PUBLICADO (AudioRouteManager.
            // routeBStateFlow), evaluado una sola vez por cambio de
            // dispositivo; en frío (sin datos) se evalúa una vez y se
            // publica. Sin AudioManager dentro de sendCommand.
            val output = runCatching {
                AudioRouteManager.routeBState(IVANNAApplication.instance).output
            }.getOrNull() ?: RouteBOutput.SPEAKERS
            val gated = RouteBDeviceGate.gatePerceptualCommandJson(payload.toString(), output)
            runCatching { JSONObject(gated) }.getOrNull() ?: return false
        }
        // H5 — cachear la copia POST-PUERTA por acción (solo
        // SET_/SEND_PERCEPTUAL_STATE): es lo que el heartbeat re-envía
        // cada 1500 ms. Copia profunda: el llamador puede mutar su JSON.
        if (action == "SEND_PERCEPTUAL_STATE" || action == "SET_PERCEPTUAL_STATE") {
            runCatching { lastPerceptualPayload[action] = JSONObject(gatedPayload.toString()) }
        }
        // Dedup de empuje perceptual (micro-cortes TIDAL, 2026-11-21): la
        // app re-empuja SET/SEND_PERCEPTUAL_STATE ~2/s aunque nada cambie
        // (PerceptualCortex por bloque PCM, FusedControls en cada apply) y
        // el daemon republica el snapshot en cada generación nueva; el
        // efecto re-aplica y ese re-trabajo produce underruns. Solo se envía
        // si algo cambió de verdad. La comparación es sobre el payload
        // POST-PUERTA (lo que el daemon realmente recibe): en bocinas la
        // puerta neutraliza campos, así que dos payloads pre-puerta
        // distintos pueden ser el mismo post-puerta, y un cambio de modo
        // (bocinas→audífonos) con los mismos sliders SÍ cambia el
        // post-puerta y debe enviarse. Fail-closed: si la conversión o la
        // comparación falla, se envía como antes. Si se suprime un duplicado,
        // se devuelve isConnected: el daemon ya tiene ese estado.
        // Tronidos 493 (c): SET_HEAD_POSE también se deduplica. La pose
        // publicaba hasta 20/s por MagiskBridge directo; cada envío
        // ensucia la generación del snapshot y el efecto re-aplica todo.
        if (!forceResend && (action == "SEND_PERCEPTUAL_STATE" || action == "SET_PERCEPTUAL_STATE" ||
            action == "SET_HEAD_POSE")) {
            val comparable = runCatching { perceptualPayloadToMap(gatedPayload) }.getOrNull()
            if (comparable != null && !perceptualDedup.shouldSend(action, comparable)) {
                return isConnected
            }
        }
        // Throttle de empuje perceptual (crujido al abrir/cambiar ventana,
        // 2026-11-21): segundo filtro tras el dedup. Las ráfagas de la UI
        // jitterean apenas por encima del epsilon del dedup y cada jitter
        // se enviaba; el daemon reconfiguraba ~20/s. No enviar la misma
        // acción más de una vez por 100 ms, salvo cambio grande (modo,
        // >5% relativo, flip 0↔no-cero). Si se suprime, el último payload
        // queda para envío diferido al cierre de la ventana (≤100 ms de
        // retraso). Fail-closed: ante fallo de comparación, se envía.
        if (!forceResend && (action == "SEND_PERCEPTUAL_STATE" || action == "SET_PERCEPTUAL_STATE" ||
            action == "SET_HEAD_POSE")) {
            val comparable = runCatching { perceptualPayloadToMap(gatedPayload) }.getOrNull()
            if (comparable != null && !perceptualThrottle.shouldSend(action, comparable)) {
                throttleTrailing[action] = JSONObject(gatedPayload.toString())
                if (throttleFlushPending.putIfAbsent(action, true) == null) {
                    val delay = perceptualThrottle.delayUntilFlushMs(action)
                    throttleFlushExecutor.schedule(
                        { flushThrottledPerceptual(action) },
                        delay.coerceAtLeast(0L),
                        java.util.concurrent.TimeUnit.MILLISECONDS,
                    )
                }
                return isConnected
            }
            // Un envío inmediato (grande o ventana vencida) deja obsoleto
            // cualquier diferido pendiente de esa acción.
            if (comparable != null) throttleTrailing.remove(action)
        }
        val isMainThread = runCatching {
            android.os.Looper.getMainLooper()?.thread === Thread.currentThread()
        }.getOrDefault(false)
        if (isMainThread) {
            // Arrastrar un slider dispara decenas de comandos/s; con un ejecutor de
            // cola ilimitada cada uno esperaba su ida y vuelta al daemon (hasta 2 s
            // de timeout si el canal estaba stale) y la cola crecía sin tope: el
            // daemon recibía valores viejos tarde. Ahora el ÚLTIMO payload de cada
            // acción reemplaza al pendiente (estado, no eventos) y un solo drenaje
            // corre en el hilo de E/S.
            val key = action
            if (action == "SET_AUDIO_FEATURES") {
                // Merge partial HRTF/adaptive updates so two rapid UI toggles cannot erase each other.
                pendingByAction.compute(key) { _, previous ->
                    if (previous == null) {
                        JSONObject(gatedPayload.toString())
                    } else {
                        JSONObject(previous.toString()).apply {
                            if (gatedPayload.has("hrtfEnabled")) put("hrtfEnabled", gatedPayload.optInt("hrtfEnabled"))
                            if (gatedPayload.has("adaptiveEnabled")) put("adaptiveEnabled", gatedPayload.optInt("adaptiveEnabled"))
                        }
                    }
                }
            } else {
                pendingByAction[key] = gatedPayload
            }
            if (drainScheduled.compareAndSet(false, true)) {
                ioExecutor.execute { drainPending() }
            }
            return isConnected
        }
        return sendCommandBlocking(gatedPayload)
    }
    @Synchronized
    fun requestCommand(payload: JSONObject): JSONObject? {
        if (!hasFiniteNumericValues(payload)) return null
        var ex = exchange(payload)
        if (!ex.reached) ex = exchange(payload)
        // Lote 2: histéresis — un fallo transitorio no voltea isConnected.
        setConnectedHysteresis(ex.reached)
        val text = ex.reply ?: return null
        return runCatching { JSONObject(text) }.getOrNull()
    }

    /**
     * Ruta B: pose de escena (azimut ±π, elevación ±π/4, distancia 0.5..2) hacia el efecto del sistema
     * (libomega_effect) vía bus de control v8. El daemon valida y rechaza lo fuera de rango.
     * Devuelve si el comando salió; la aplicación real se confirma con requestCommand (campo "ok").
     */
    fun setScenePose(azimuthRad: Float, elevationRad: Float, distance: Float): Boolean =
        sendCommand(JSONObject().apply {
            put("action", "SET_SCENE_POSE")
            put("azimuthRad", azimuthRad.toDouble())
            put("elevationRad", elevationRad.toDouble())
            put("distance", distance.toDouble())
        })

    fun clearScenePose(): Boolean =
        sendCommand(JSONObject().apply { put("action", "SET_SCENE_POSE"); put("clear", 1) })

    /**
     * Route B: switches consumed inside libomega_effect / audioserver.
     * The daemon reply distinguishes a published request from an effect-consumed generation.
     * Call from Dispatchers.IO because requestCommand performs a synchronous socket round trip.
     */
    fun setAudioFeatures(hrtfEnabled: Boolean, adaptiveEnabled: Boolean): JSONObject? =
        requestCommand(JSONObject().apply {
            put("action", "SET_AUDIO_FEATURES")
            put("hrtfEnabled", if (hrtfEnabled) 1 else 0)
            put("adaptiveEnabled", if (adaptiveEnabled) 1 else 0)
        })

    // Partial updates preserve the other feature bit and can be called safely from UI callbacks.
    fun queueSystemWideHrtfEnabled(enabled: Boolean): Boolean =
        sendCommand(JSONObject().apply {
            put("action", "SET_AUDIO_FEATURES")
            put("hrtfEnabled", if (enabled) 1 else 0)
        })

    fun queueSystemWideAdaptiveEnabled(enabled: Boolean): Boolean =
        sendCommand(JSONObject().apply {
            put("action", "SET_AUDIO_FEATURES")
            put("adaptiveEnabled", if (enabled) 1 else 0)
        })

    fun getAudioFeaturesStatus(): JSONObject? =
        requestCommand(JSONObject().apply { put("action", "GET_AUDIO_FEATURES_STATUS") })

    /** Read measurements produced by omega_effect (not app-local state). */
    fun getProcessorEvidence(): JSONObject? =
        requestCommand(JSONObject().apply { put("action", "GET_PROCESSOR_EVIDENCE") })

    fun setPFParams(vararg params: Float): Boolean {
        if (params.any { !it.isFinite() }) return false
        return sendCommand(JSONObject().apply { put("action","SET_PF_PARAMS"); put("params", params.toList()) })
    }
    fun pushAdaptiveState(targetGain: Float, compAmount: Float, excRed: Float): Boolean {
        val g = SafmusUniversalKernel.sanitizeControlValue(targetGain, 0f, 2f) ?: return false
        val c = SafmusUniversalKernel.sanitizeControlValue(compAmount, 0f, 1f) ?: return false
        val e = SafmusUniversalKernel.sanitizeControlValue(excRed, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply { put("action","SET_ADAPTIVE_STATE"); put("targetGain",g); put("compAmount",c); put("excRed",e); put("timestamp",System.currentTimeMillis()) })
    }
    fun setRoom(rt60S: Float, wet: Float = 0.22f, roomIdx: Int = -1): Boolean {
        if (!rt60S.isFinite() || rt60S < 0f) return false
        val rt60 = if (rt60S == 0f) 0f
            else SafmusUniversalKernel.sanitizeControlValue(rt60S, 0.1f, 1.5f) ?: return false
        val safeWet = SafmusUniversalKernel.sanitizeControlValue(wet, 0f, 1f) ?: return false
        val safeIdx = roomIdx.coerceIn(-1, 199)
        val metadataCompatible = safeIdx == -1 || (
            isRirDatasetLoaded() && safeIdx < rirRoomCount() && rirRoomInfo(safeIdx) != null
        )
        // The native RIR loader resamples source WAVs to the active engine rate.
        val rirGate = SafmusUniversalKernel.gateRirConfiguration(
            explicitlySelectedOrMeasured = rt60 == 0f || rt60 in 0.1f..1.5f,
            metadataCompatible = metadataCompatible,
            sampleRateCompatible = safeIdx == -1 || metadataCompatible
        )
        if (!rirGate.allowed) {
            Log.w(TAG, "SAFMUS rechazó SET_ROOM_RT60: ${rirGate.reason}")
            return false
        }
        runCatching { nativeSetLocalRoom(rt60, safeWet, safeIdx) }
        return sendCommand(JSONObject().apply { put("action","SET_ROOM_RT60"); put("rt60",rt60); put("wet",safeWet); put("idx",safeIdx) })
    }
    fun disableRoom(): Boolean = setRoom(0f,0f)

    /**
     * F-5 (matriz root/sin-root, 2026-11-30): pegada (dynamics.punch,
     * 0..1) hacia Ruta B. El responder ya lo soporta
     * (daemon_command_responder.h: SET_PUNCH, clave "punchAmount"); solo
     * existía el comentario de IvannaNativeLib.kt:627 ("Ruta B vía daemon
     * (SET_PUNCH)") sin emisor real. El monto se codifica en ext_flags16
     * bits 0..3 (omega_punch_encode) al aplicar en perceptual_state.h.
     */
    fun setPunch(amount: Float): Boolean {
        val a = SafmusUniversalKernel.sanitizeControlValue(amount, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply {
            put("action", "SET_PUNCH")
            put("punchAmount", a)
        })
    }

    /**
     * F-4 (matriz root/sin-root, 2026-11-30): modo del cerebro NEURO·Ω
     * (brain.mode) hacia Ruta B. El responder ya lo soporta
     * (daemon_command_responder.h: SET_NPE, clave "enabled" más
     * lateralInhib/ohc/masterDb opcionales); ningún `.kt` construía esa
     * acción. Mapeo: AUTO (adapta) = NPE encendido, MANUAL (observa, no
     * actúa) = NPE apagado. La cantidad de adaptación ya viaja por
     * SET_INTENSITY (brain.adaptation); aquí solo va el modo on/off.
     */
    fun setNpeEnabled(enabled: Boolean): Boolean =
        sendCommand(JSONObject().apply {
            put("action", "SET_NPE")
            put("enabled", if (enabled) 1 else 0)
        })

    /**
     * F-3 (matriz root/sin-root, 2026-11-30): dinámica espacial temporal
     * (transducer.temporalAmount, 0..1) hacia Ruta B. El responder ya lo
     * soporta (daemon_command_responder.h: SET_TEMPORAL_FIELD, claves
     * "temporalAmount" / "temporalEnabled" / "temporalAuto"); ningún `.kt`
     * construía esa acción. temporalEnabled sigue al monto (0 = apagado);
     * temporalAuto no existe en FusedControls y se conserva el vigente
     * (ausente = no tocar).
     */
    fun setTemporalField(amount: Float): Boolean {
        val a = SafmusUniversalKernel.sanitizeControlValue(amount, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply {
            put("action", "SET_TEMPORAL_FIELD")
            put("temporalAmount", a)
            put("temporalEnabled", if (a > 0f) 1 else 0)
        })
    }

    /**
     * F-2 (matriz root/sin-root, 2026-11-30): flag XTC (cancelación de
     * diafonía, altavoces) hacia Ruta B. El responder ya lo soporta
     * (daemon_command_responder.h: SET_XTC / SET_CROSSTALK, claves
     * "enabled" o "xtcEnabled"); ningún `.kt` construía esa acción. El
     * XTC de Φ sí viajaba por hyperXtcEnabled en SET_PERCEPTUAL_STATE;
     * este es el interruptor del CrosstalkCanceller (FusedSpatial).
     */
    fun setXtcEnabled(enabled: Boolean): Boolean =
        sendCommand(JSONObject().apply {
            put("action", "SET_XTC")
            put("enabled", if (enabled) 1 else 0)
        })

    /**
     * F-1 (matriz root/sin-root, 2026-11-30): corrección de sala medida
     * (10 bandas, cut-only −12..0 dB) hacia Ruta B. El responder ya lo
     * soporta (daemon_command_responder.h: SET_ROOM_CORRECTION, claves
     * "roomCorrDb" o "db", 10 valores); ningún `.kt` construía esa acción,
     * así que MEDIR SALA no sonaba en Ruta B. Fail-closed: tamaño distinto
     * de 10 o valor no finito/invalidable = no se envía nada.
     * La llama FusedControlsBridge.pushFusedToDaemon con la corrección
     * efectiva (espejo o medida guardada, effectiveRoomCorrDb).
     */
    fun setRoomCorrection(roomCorrDb: List<Float>): Boolean {
        if (roomCorrDb.size != 10) return false
        val gains = roomCorrDb.map {
            SafmusUniversalKernel.sanitizeControlValue(it, -12f, 0f) ?: return false
        }
        return sendCommand(JSONObject().apply {
            put("action", "SET_ROOM_CORRECTION")
            put("roomCorrDb", gains)
        })
    }

    /** Sala RIR que el motor asigna para un RT60 objetivo (lectura del dataset cargado, no el comando). */
    data class RoomAssignment(
        val idx: Int, val name: String, val nominalRt60S: Float,
        val measuredRt60S: Float?, val volumeM3: Float, val dimsM: String
    ) {
        fun describe(): String = "sala #$idx $name · RT60 nominal %.2f s".format(nominalRt60S) +
            (measuredRt60S?.let { " (medido T20 %.2f s)".format(it) } ?: "") +
            " · %.0f m³ · %s".format(volumeM3, dimsM)
    }

    /**
     * Replica RirDataset::findNearestByRT60 (|rt60_nominal - objetivo| mínimo, primer empate) sobre
     * la tabla ya cargada en el motor; con índice explícito >= 0 devuelve esa sala.
     * null = dataset no cargado (la UI debe decir que NO hay sala asignada, no inventar una).
     */
    fun resolveRoomAssignment(targetRt60S: Float, explicitIdx: Int = -1): RoomAssignment? {
        if (!isRirDatasetLoaded()) return null
        val n = rirRoomCount()
        if (n <= 0) return null
        fun parse(i: Int): RoomAssignment? {
            val f = rirRoomInfo(i)?.split('|') ?: return null
            val nominal = f.getOrNull(1)?.toFloatOrNull() ?: return null
            return RoomAssignment(
                idx = i, name = f[0].removeSuffix(".wav"), nominalRt60S = nominal,
                measuredRt60S = f.getOrNull(5)?.toFloatOrNull()?.takeIf { it > 0f },
                volumeM3 = f.getOrNull(2)?.toFloatOrNull() ?: 0f, dimsM = f.getOrNull(4) ?: "?"
            )
        }
        if (explicitIdx in 0 until n) return parse(explicitIdx)
        if (!targetRt60S.isFinite() || targetRt60S <= 0.01f) return null
        var best = -1; var bestDiff = Float.MAX_VALUE
        for (i in 0 until n) {
            val nominal = rirRoomInfo(i)?.split('|')?.getOrNull(1)?.toFloatOrNull() ?: continue
            val d = kotlin.math.abs(nominal - targetRt60S)
            if (d < bestDiff) { bestDiff = d; best = i }
        }
        return if (best >= 0) parse(best) else null
    }
    fun getRoomStatus(): JSONObject? = requestCommand(JSONObject().apply { put("action","GET_ROOM_STATUS") })

    /**
     * 518 (FotoHolo) — read-back del último SET_FOTOHOLO_STATE aceptado por
     * el daemon (GET_FOTOHOLO_STATUS, daemon_command_responder.h). Sin él,
     * SET_FOTOHOLO_STATE era solo-escritura: la app no podía distinguir
     * "el daemon tiene mi estado" de "el daemon reinició y lo perdió".
     * null = daemon no disponible o demasiado viejo para el comando.
     */
    data class FotoHoloDaemonStatus(
        val published: Boolean,
        val enabled: Boolean,
        val intensity: Float,
        val generation: Long
    )

    fun getFotoHoloStatus(): FotoHoloDaemonStatus? {
        val raw = requestCommand(JSONObject().apply { put("action", "GET_FOTOHOLO_STATUS") })
            ?: return null
        return parseFotoHoloStatus(raw)
    }

    /**
     * Parseo puro de la respuesta GET_FOTOHOLO_STATUS (sin I/O). Extraído
     * de getFotoHoloStatus para poder probarlo en host con JSON de ejemplo.
     * Devuelve null si "ok" es false o si faltan las claves (daemon viejo:
     * sin inventar).
     */
    internal fun parseFotoHoloStatus(json: JSONObject): FotoHoloDaemonStatus? {
        if (!json.optBoolean("ok", false)) return null
        if (!json.has("published") || !json.has("enabled") ||
            !json.has("intensity") || !json.has("generation")) return null
        val intensity = json.optDouble("intensity", Double.NaN).toFloat()
        if (!intensity.isFinite()) return null
        return FotoHoloDaemonStatus(
            published = json.optBoolean("published", false),
            enabled = json.optBoolean("enabled", false),
            intensity = intensity.coerceIn(0f, 1f),
            generation = json.optLong("generation", 0L)
        )
    }
    /**
     * FIX (botón TELEMETRY muerto): antes reutilizaba el canal persistente con
     * requestCommand(). Si ese canal se había quedado medio-abierto (daemon
     * reiniciado, conexión stale) el read() se bloqueaba hasta el timeout y el
     * botón parecía no hacer nada. Además un JSON de respuesta >4096 B o una
     * respuesta partida en 2 recv() dejaba el JSON truncado → JSONObject() lanzaba
     * y devolvía null → "Omega OFFLINE" aunque el daemon estuviera vivo.
     *
     * 522: el canal persistente es real (el daemon 522 lo mantiene vivo) y
     * ya no se queda medio-abierto sin detectarlo: un EOF/timeout a mitad
     * de respuesta cierra el canal y el comando cae al camino efímero
     * (exchangeEphemeral, una conexión por comando). La lectura es en
     * bucle hasta '}' balanceado; un JSON truncado es fallo, no respuesta
     * parcial. Devuelve SIEMPRE una cadena legible con la causa.
     */
    data class ControlPlaneEvidence(
        val daemonReachable: Boolean,
        val snapshotGeneration: Long,
        val dspAppliedGeneration: Long,
        val processedFrames: Long,
        val effectState: Int,
        val status: String,
        val effectConsumerPresent: Boolean,
        val spatialArbitrationKnown: Boolean,
        val upmixingEnabled: Boolean,
        val upmixingImmersivity: Float,
        val wfsEnabled: Boolean,
        val wfsSpread: Float,
        // v2.5.379 — sesión de música descubierta por el daemon root (dumpsys).
        // 0 = sin sesión descubierta (sin música: fail-closed). gen = contador
        // que incrementa solo cuando la sesión descubierta cambia.
        val discoveredSessionId: Int = 0,
        val discoveredSessionGen: Long = 0L,
        // FASE A (2026-11-18) — package de la sesión descubierta + app en
        // foreground (daemon root, /proc oom_score_adj). "" = desconocido
        // (daemon viejo): el manager conserva el comportamiento anterior.
        val discoveredSessionPackage: String = "",
        val foregroundPackage: String = "",
        // M9 (auditoría 512) — campos que el daemon YA emite en GET_STATUS
        // (daemon_command_responder.h:400-401) y la app no parseaba.
        // publishedSnapshotGeneration = snapshot_generation del daemon
        // (gen del snapshot publicado; distinta de snapshotGeneration,
        // que es la "generation" del protocolo). null = daemon viejo sin
        // el campo. lastWriterUid/lastWriterPid = contrato con el daemon
        // (en 512 aún no los emite): se parsean si vienen, null si no.
        val publishedSnapshotGeneration: Long? = null,
        val perceptualGeneration: Long? = null,
        val snapshotOrbeAmount: Float? = null,
        val snapshotHolosAmount: Float? = null,
        val lastWriterUid: Int? = null,
        val lastWriterPid: Int? = null
    ) {
        /** Spatial priority used by omega_apply_snapshot: WFS, then HOA, then M/S. */
        val spatialOwner: String?
            get() = if (!spatialArbitrationKnown) null else when {
                wfsEnabled -> "WFS"
                upmixingEnabled -> "HOA"
                else -> "MS"
            }
        val dspHasAppliedCurrentSnapshot: Boolean
            get() = snapshotGeneration > 0L && dspAppliedGeneration >= snapshotGeneration &&
                effectState == 2 && status == "dsp_block_applied"
    }

    /**
     * BUG 513 #1 (Ruta B, "Motor adaptativo Inactivo"): pipe[7] solo cuenta
     * Ruta A (g_lastAdaptiveApplied solo se incrementa en nativeProcess).
     * En Ruta B el motor real es AdaptiveEngineV2 dentro de omega_effect
     * (audioserver) y publica su avance en GET_PROCESSOR_EVIDENCE
     * (adaptive_enabled / adaptive_apply_blocks). Solo el AVANCE del
     * contador cuenta como "corre": congelado o ausente = Inactivo.
     */
    data class AdaptiveEvidence(
        val adaptiveEnabled: Boolean,
        val adaptiveApplyBlocks: Long
    )

    /** Read-back real de la evidencia del efecto (sin I/O en el parseo). */
    fun requestAdaptiveEvidence(): AdaptiveEvidence? {
        val raw = queryDaemonEphemeral(JSONObject().apply { put("action", "GET_PROCESSOR_EVIDENCE") }) ?: return null
        val json = runCatching { JSONObject(raw) }.getOrNull() ?: return null
        return parseAdaptiveEvidence(json)
    }

    /**
     * Parseo puro de la respuesta GET_PROCESSOR_EVIDENCE a AdaptiveEvidence
     * (sin I/O). Extraído de requestAdaptiveEvidence para poder probarlo en
     * host con JSON de ejemplo. Devuelve null si "ok" es false o si faltan
     * las claves adaptativas (daemon viejo: sin inventar).
     */
    internal fun parseAdaptiveEvidence(json: JSONObject): AdaptiveEvidence? {
        if (!json.optBoolean("ok", false)) return null
        if (!json.has("adaptive_enabled") || !json.has("adaptive_apply_blocks")) return null
        return AdaptiveEvidence(
            adaptiveEnabled = json.optInt("adaptive_enabled", 0) != 0,
            adaptiveApplyBlocks = json.optLong("adaptive_apply_blocks", 0L)
        )
    }

    /** Read-back real: el daemon informa la generación del último snapshot usado por un bloque DSP completo. */
    fun requestControlPlaneEvidence(): ControlPlaneEvidence? {
        val raw = queryDaemonEphemeral(JSONObject().apply { put("action", "GET_STATUS") }) ?: return null
        val json = runCatching { JSONObject(raw) }.getOrNull() ?: return null
        return parseControlPlaneEvidence(json)
    }

    /** Read-back real del estado HCR del daemon (2.5.523 C8): generación
     *  (nº de SET_HCR_CONTROLS aceptados; 0 = reiniciado sin empujes) y
     *  profileLevel (0..4). null = daemon sin responder. La tarjeta lo usa
     *  para detectar reinicios del daemon y re-empujar el perfil. */
    fun getHcrStatus(): JSONObject? {
        val raw = queryDaemonEphemeral(JSONObject().apply { put("action", "GET_HCR_STATUS") })
            ?: return null
        return runCatching { JSONObject(raw) }.getOrNull()
    }

    /**
     * Parseo puro de la respuesta GET_STATUS a ControlPlaneEvidence (sin I/O).
     * Extraído de requestControlPlaneEvidence para poder probarlo en host con
     * JSON de ejemplo. Devuelve null si "ok" es false. Un daemon viejo (sin
     * discovered_session_id en el JSON) da 0 = sin sesión descubierta.
     */
    internal fun parseControlPlaneEvidence(json: JSONObject): ControlPlaneEvidence? {
        if (!json.optBoolean("ok", false)) return null
        return ControlPlaneEvidence(
            daemonReachable = true,
            snapshotGeneration = json.optLong("generation", 0L),
            dspAppliedGeneration = json.optLong("dsp_applied_generation", 0L),
            processedFrames = json.optLong("dsp_frames", 0L),
            effectState = json.optInt("effect_state", -1),
            status = json.optString("status", "unknown"),
            effectConsumerPresent = json.optString("consumer", "null") == "omega_effect",
            spatialArbitrationKnown = json.has("upmixing_enabled") &&
                json.has("upmixing_immersivity") && json.has("wfs_enabled") && json.has("wfs_spread") &&
                json.optDouble("upmixing_enabled", Double.NaN).isFinite() &&
                json.optDouble("upmixing_immersivity", Double.NaN).isFinite() &&
                json.optDouble("wfs_enabled", Double.NaN).isFinite() &&
                json.optDouble("wfs_spread", Double.NaN).isFinite(),
            upmixingEnabled = json.optDouble("upmixing_enabled", 0.0) >= 0.5,
            upmixingImmersivity = json.optDouble("upmixing_immersivity", Double.NaN).toFloat(),
            wfsEnabled = json.optDouble("wfs_enabled", 0.0) >= 0.5,
            wfsSpread = json.optDouble("wfs_spread", Double.NaN).toFloat(),
            discoveredSessionId = json.optInt("discovered_session_id", 0),
            discoveredSessionGen = json.optLong("discovered_session_gen", 0L),
            discoveredSessionPackage = json.optString("discovered_session_package", ""),
            foregroundPackage = json.optString("foreground_package", ""),
            // M9 — presencia con has() (ausencia = null, no ceros
            // inventados); orbe/holos vía optDouble + isFinite().
            // percGen=0 debe distinguirse de null (caso SNAPSHOT_NEUTRAL).
            publishedSnapshotGeneration = json.optLong("snapshot_generation", 0L)
                .takeIf { json.has("snapshot_generation") },
            perceptualGeneration = json.optLong("perceptual_generation", 0L)
                .takeIf { json.has("perceptual_generation") },
            snapshotOrbeAmount = json.optDouble("orbe_amount", Double.NaN)
                .takeIf { it.isFinite() }?.toFloat(),
            snapshotHolosAmount = json.optDouble("holos_amount", Double.NaN)
                .takeIf { it.isFinite() }?.toFloat(),
            lastWriterUid = json.optInt("last_writer_uid", 0)
                .takeIf { json.has("last_writer_uid") },
            lastWriterPid = json.optInt("last_writer_pid", 0)
                .takeIf { json.has("last_writer_pid") }
        )
    }

    /**
     * Compatibilidad para las pantallas que todavía consumen telemetría como texto.
     * Usa exclusivamente el read-back de GET_STATUS; no convierte ausencia de datos
     * en una confirmación de procesamiento DSP.
     */
    fun requestTelemetry(): String {
        val evidence = requestControlPlaneEvidence()
            ?: return "Control plane: telemetry unavailable"
        return buildString {
            append("daemon=").append(if (evidence.daemonReachable) "OK" else "OFFLINE")
            append(" snapshotGen=").append(evidence.snapshotGeneration)
            append(" dspAppliedGen=").append(evidence.dspAppliedGeneration)
            append(" frames=").append(evidence.processedFrames)
            append(" effectState=").append(evidence.effectState)
            append(" consumer=").append(evidence.effectConsumerPresent)
            append(" status=").append(evidence.status)
            append(" spatialOwner=").append(evidence.spatialOwner ?: "UNKNOWN")
            append(" wfsSpread=").append(evidence.wfsSpread)
            append(" hoaImmersivity=").append(evidence.upmixingImmersivity)
            append(" currentSnapshotApplied=").append(evidence.dspHasAppliedCurrentSnapshot)
        }
    }

    /**
     * Abre una conexión NUEVA (solo socket UNIX abstracto), envía un
     * comando JSON y lee la respuesta completa balanceando llaves. Sin canal
     * persistente → imposible que quede stale. Cierra siempre.
     */
    /** reached = se pudo abrir la conexión y entregar el comando; reply = respuesta JSON (si la hubo). */
    private class Exchange(val reached: Boolean, val reply: String?)

    private fun queryDaemonEphemeral(payload: JSONObject): String? = exchange(payload).reply

    @Synchronized
    private fun exchange(payload: JSONObject): Exchange {
        // H4b (auditoría 39): si el daemon responde auth_required (el PID
        // no está autenticado: primer SET_* tras arrancar, o el secreto
        // rotó), autenticar por HELLO+HMAC y reenviar UNA vez. El reintento
        // vive aquí (punto único de inserción de los comandos JSON): los
        // llamadores no cambian. Las lecturas nunca devuelven
        // auth_required, así que el reintento solo se dispara para SET_*.
        val first = exchangeRaw(payload)
        val reply = first.reply
        if (reply != null && reply.contains("\"error\":\"auth_required\"")) {
            DaemonHmacAuth.invalidate()  // el secreto pudo rotar: re-leerlo
            if (DaemonHmacAuth.authenticateViaSocket()) {
                return exchangeRaw(payload)
            }
        }
        return first
    }

    private fun exchangeRaw(payload: JSONObject): Exchange {
        // 522 — persistente primero, efímero como fallback. El daemon
        // 522 mantiene la conexión; si el canal falla (daemon viejo que
        // cerró, reinicio, EOF), el efímero entrega el comando igual.
        // Nunca se reintenta sobre un canal roto: eso era el bug que
        // parpadeaba isConnected (2.º comando sobre socket cerrado).
        exchangeOnPersistent(payload)?.let { return it }
        return exchangeEphemeral(payload)
    }

    private fun exchangeEphemeral(payload: JSONObject): Exchange {
        val t0 = System.nanoTime()
        val channel: Channel = runCatching {
            val sock = LocalSocket()
            sock.connect(LocalSocketAddress(SOCKET_PRIMARY, LocalSocketAddress.Namespace.ABSTRACT))
            sock.soTimeout = 3000
            // H3 (auditoría 512) — punto ÚNICO de inserción: todos los
            // caminos (probeSocket, sendCommandBlocking, requestCommand,
            // handshake) pasan por exchange(). Validar el peer ANTES de
            // escribir: el abstract namespace no tiene control de acceso
            // por nombre y cualquier app podía bindearlo y suplantar al
            // daemon. Solo UID 0 (root) es el daemon legítimo. Ante peer
            // inválido: no se envía nada, Exchange(false, null) e
            // isConnected=false (lo ponen los llamadores con ex.reached).
            when (val peer = DaemonPeerValidator.validatePeer(sock)) {
                is PeerValidation.Valid -> {
                    lastValidatedPeerPid = peer.pid
                    lastPeerValidationFailure = null
                }
                is PeerValidation.Invalid -> {
                    lastValidatedPeerPid = -1
                    lastPeerValidationFailure = peer.reason
                    logExchangeFailureThrottled("H3: peer del socket rechazado (${peer.reason}) — comando NO enviado")
                    runCatching { sock.close() }
                    throw SecurityException("H3: peer inválido: ${peer.reason}")
                }
            }
            UnixChannel(sock)
        }.onFailure { e ->
            // v2.5.380 — log visible (throttle 1/30 s): el connect fallido
            // era un retorno silencioso (Exchange(false, null) sin motivo).
            logExchangeFailureThrottled("exchange: connect falló: ${e.message}")
        }.getOrNull() ?: return Exchange(false, null)
        try {
            channel.output.write(payload.toString().toByteArray(Charsets.UTF_8))
            channel.output.flush()
            // 522: solo se acepta JSON con llaves balanceadas; un EOF o
            // timeout a mitad de respuesta es fallo (reached=false), no
            // una respuesta parcial: el llamador reintenta una vez.
            val reply = readJsonReply(channel.input)
            lastLatencyMs = (System.nanoTime() - t0) / 1_000_000f
            return Exchange(reply != null, reply)
        } catch (e: Exception) {
            // v2.5.380 — throttle 1/30 s (antes logueaba en cada fallo).
            logExchangeFailureThrottled("exchange error: ${e.message}")
            return Exchange(false, null)
        } finally {
            runCatching { channel.close() }
        }
    }

    fun setIntensity(intensity: Float): Boolean {
        val safe = SafmusUniversalKernel.sanitizeControlValue(intensity, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply { put("action","SET_INTENSITY"); put("intensity", safe) })
    }
    fun setIntensity(intensity: Double): Boolean {
        if (!intensity.isFinite()) return false
        return setIntensity(intensity.toFloat())
    }
    fun setIntensity(vararg args: Any): Boolean {
        if (!areFiniteNumericArgs(args)) return false
        return sendCommand(JSONObject().apply { put("action","SET_INTENSITY"); put("args", args.map { it.toString() }) })
    }

    fun setHarmonicGain(gain: Float): Boolean {
        val safe = SafmusUniversalKernel.sanitizeControlValue(gain, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply { put("action","SET_HARMONIC_GAIN"); put("gain", safe) })
    }
    fun setHarmonicGain(gain: Double): Boolean {
        if (!gain.isFinite()) return false
        return setHarmonicGain(gain.toFloat())
    }

    fun pushSAFState(deltaEnergy: Float, metricNorm: Float, memory: Float, gain: Float): Boolean {
        if (!deltaEnergy.isFinite() || !metricNorm.isFinite() || !memory.isFinite() || !gain.isFinite()) return false
        return sendCommand(JSONObject().apply { put("action","PUSH_SAF_STATE"); put("deltaEnergy", deltaEnergy); put("metricNorm", metricNorm); put("memory", memory); put("gain", gain.coerceIn(0f, 1f)) })
    }
    /**
     * Envía el vector latente q[7] real de Φ_SAF-Room^∞ (SaFRoomBridge.getParams())
     * al daemon — este es el único punto donde q[7] llega al bus (saf_q en
     * OmegaDspSnapshot), que omega_effect.cpp aplica vía setSafLatentParams().
     * Antes de este método, SpatialAudioPanel activaba el switch SAF pero nunca
     * enviaba el vector calculado; el DSP nunca recibía la calibración real.
     */
    fun pushSafLatentQ(q: FloatArray, gain: Float = 1.0f): Boolean {
        if (q.size < 7 || q.take(7).any { !it.isFinite() }) return false
        val safeGain = SafmusUniversalKernel.sanitizeControlValue(gain, 0f, 1f) ?: return false
        val safeQ = FloatArray(7) { i -> q[i].coerceIn(-1f, 1f) }
        runCatching { nativePushLocalSafLatent(safeQ, safeGain) }
        return sendCommand(JSONObject().apply {
            put("action", "PUSH_SAF_STATE")
            put("q", JSONArray(safeQ.toList()))
            put("gain", safeGain)
        })
    }
    fun pushSAFState(json: JSONObject): Boolean = sendCommand(JSONObject().apply { put("action","PUSH_SAF_STATE"); put("state", json) })
    fun pushSAFState(vararg args: Any): Boolean {
        if (!areFiniteNumericArgs(args)) return false
        return sendCommand(JSONObject().apply { put("action","PUSH_SAF_STATE"); put("args", args.map { it.toString() }) })
    }

    fun sendPerceptualState(compressor: Float, exciterRed: Float, highCut: Float, spatialWidth: Float, loudnessTarget: Float, harmonicGain: Float, antiDolby: Float): Boolean {
        val comp = SafmusUniversalKernel.sanitizeControlValue(compressor, -24f, 0f) ?: return false
        val exciter = SafmusUniversalKernel.sanitizeControlValue(exciterRed, 0f, 1f) ?: return false
        val cutoff = SafmusUniversalKernel.sanitizeControlValue(highCut, 1000f, 24000f) ?: return false
        val width = SafmusUniversalKernel.sanitizeControlValue(spatialWidth, 0f, 2f) ?: return false
        // 0032 extensión: el rango incluye 0 (antes [-30, -5] lo clampaba
        // a -5). 0 = neutro/bypass (valor de makeNeutral): es lo que el
        // gate manda para bocinas. Los llamadores con target real (-16)
        // no cambian (siguen dentro del rango).
        val loudness = SafmusUniversalKernel.sanitizeControlValue(loudnessTarget, -30f, 0f) ?: return false
        val harmonic = SafmusUniversalKernel.sanitizeControlValue(harmonicGain, 0f, 1f) ?: return false
        val anti = SafmusUniversalKernel.sanitizeControlValue(antiDolby, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply { put("action","SEND_PERCEPTUAL_STATE"); put("compressor", comp); put("exciterRed", exciter); put("highCut", cutoff); put("spatialWidth", width); put("loudnessTarget", loudness); put("harmonicGain", harmonic); put("antiDolby", anti) })
    }
    fun sendPerceptualState(json: JSONObject): Boolean = sendCommand(JSONObject().apply { put("action","SEND_PERCEPTUAL_STATE"); put("state", json) })
    /**
     * HCR (v2.5.522, relevo Ruta B): envía los controles HCR completos al
     * daemon por el socket ya autenticado (mismo canal que
     * SEND_PERCEPTUAL_STATE; H4b: todo SET_* exige PID autenticado). El
     * daemon los stashea y los publica al bus HCR como único escritor (la
     * app no puede crear omega_hcr_snapshot: /data/adb es root-only).
     * No pasa por el dedup/throttle perceptual (sendCommand solo los
     * aplica a SEND/SET_PERCEPTUAL_STATE y SET_HEAD_POSE): cada push de
     * la tarjeta llega al daemon. Los valores ya vienen sanitizados por
     * la tarjeta (coerceIn); SAFMUS rechaza lo no finito.
     */
    fun sendHcrControls(json: JSONObject): Boolean =
        sendCommand(JSONObject(json.toString()).apply { put("action", "SET_HCR_CONTROLS") })
    fun sendPerceptualState(vararg args: Any): Boolean {
        if (!areFiniteNumericArgs(args)) return false
        return sendCommand(JSONObject().apply { put("action","SEND_PERCEPTUAL_STATE"); put("args", args.map { it.toString() }) })
    }

    fun setRouteProfile(json: JSONObject): Boolean = sendCommand(JSONObject().apply { put("action","SET_ROUTE_PROFILE"); put("profile", json) })
    fun setRouteProfile(a: Float, b: Float, c: Float): Boolean {
        if (!a.isFinite() || !b.isFinite() || !c.isFinite()) return false
        return sendCommand(JSONObject().apply { put("action","SET_ROUTE_PROFILE"); put("a", a); put("b", b); put("c", c) })
    }
    fun setRouteProfile(a: Float, b: Float): Boolean {
        if (!a.isFinite() || !b.isFinite()) return false
        return sendCommand(JSONObject().apply { put("action","SET_ROUTE_PROFILE"); put("a", a); put("b", b) })
    }
    fun setRouteProfile(vararg args: Any): Boolean {
        if (args.any { it is Float && !it.isFinite() || it is Double && !it.isFinite() }) return false
        return sendCommand(JSONObject().apply { put("action","SET_ROUTE_PROFILE"); put("args", args.map { it.toString() }) })
    }

    fun pushYamnetScores(speech: Float, music: Float, classId: Int, confidence: Float): Boolean {
        val s = SafmusUniversalKernel.sanitizeControlValue(speech, 0f, 1f) ?: return false
        val m = SafmusUniversalKernel.sanitizeControlValue(music, 0f, 1f) ?: return false
        val conf = SafmusUniversalKernel.sanitizeControlValue(confidence, 0f, 1f) ?: return false
        return sendCommand(JSONObject().apply { put("action","PUSH_YAMNET_SCORES"); put("speech", s); put("music", m); put("classId", classId.coerceAtLeast(0)); put("confidence", conf) })
    }
    fun pushYamnetScores(speech: Float, music: Float, classId: Float, confidence: Float): Boolean =
        if (!classId.isFinite()) false else pushYamnetScores(speech, music, classId.toInt(), confidence)
    fun pushYamnetScores(json: JSONObject): Boolean = sendCommand(JSONObject().apply { put("action","PUSH_YAMNET_SCORES"); put("scores", json) })
    fun pushYamnetScores(scores: FloatArray): Boolean {
        if (scores.any { !it.isFinite() }) return false
        return sendCommand(JSONObject().apply { put("action","PUSH_YAMNET_SCORES"); put("scores", scores.map { it.coerceIn(0f, 1f) }) })
    }
    fun pushYamnetScores(scores: List<Float>): Boolean {
        if (scores.any { !it.isFinite() }) return false
        return sendCommand(JSONObject().apply { put("action","PUSH_YAMNET_SCORES"); put("scores", scores.map { it.coerceIn(0f, 1f) }) })
    }
    fun pushYamnetScores(vararg args: Any): Boolean {
        if (args.any { it is Float && !it.isFinite() || it is Double && !it.isFinite() }) return false
        return sendCommand(JSONObject().apply { put("action","PUSH_YAMNET_SCORES"); put("args", args.map { it.toString() }) })
    }

    fun setPinnaMetrics(json: JSONObject): Boolean = sendCommand(JSONObject().apply { put("action","SET_PINNA_METRICS"); put("metrics", json) })
    fun setPinnaMetrics(width: Float, height: Float, depth: Float): Boolean {
        val w = SafmusUniversalKernel.sanitizeControlValue(width, 20f, 45f) ?: return false
        val h = SafmusUniversalKernel.sanitizeControlValue(height, 50f, 80f) ?: return false
        val d = SafmusUniversalKernel.sanitizeControlValue(depth, 15f, 35f) ?: return false
        return sendCommand(JSONObject().apply { put("action","SET_PINNA_METRICS"); put("width", w); put("height", h); put("depth", d) })
    }
    fun setPinnaMetrics(vararg args: Any): Boolean {
        if (!areFiniteNumericArgs(args)) return false
        return sendCommand(JSONObject().apply { put("action","SET_PINNA_METRICS"); put("args", args.map { it.toString() }) })
    }

    /**
     * Sincroniza los 5 Ejes de Supremacía Cuántico-Neuromórfica con el daemon Magisk (`ivanna_daemon`),
     * el cual los publica mediante seqlock en `OmegaControlBus` (`OmegaDspSnapshot`) hacia `omega_effect.so`
     * en `audioserver` (Ruta B system-wide).
     */
    fun pushSupremeAxesState(
        warpedLatticeEnabled: Boolean,
        warpedLatticeMicroChirp: Boolean,
        warpedLatticeBlDrive: Float,
        warpedLatticeLambda: Float,
        transharmonicCvnnEnabled: Boolean,
        transharmonicHarmonicGain: Float,
        transharmonicImdCancel: Float,
        transharmonicAnalogTapeDrive: Float = 0.25f,
        snnHoaUpmixerEnabled: Boolean,
        snnHoaImmersivity: Float,
        snnSpikeThreshold: Float,
        pinnaManifoldEnabled: Boolean,
        pinnaManifoldWetMix: Float,
        pinnaConchaDepth: Float,
        pinnaHelixCurl: Float,
        pinnaHeadWidth: Float,
        farrowMsoEnabled: Boolean,
        msoItdNanoseconds: Float,
        ebpfBypassActive: Boolean
    ): Boolean {
        val blDrive = SafmusUniversalKernel.sanitizeControlValue(warpedLatticeBlDrive, 0f, 1f) ?: return false
        val lambda = SafmusUniversalKernel.sanitizeControlValue(warpedLatticeLambda, 0.50f, 0.85f) ?: return false
        val harmonic = SafmusUniversalKernel.sanitizeControlValue(transharmonicHarmonicGain, 0f, 1f) ?: return false
        val imd = SafmusUniversalKernel.sanitizeControlValue(transharmonicImdCancel, 0f, 1f) ?: return false
        val tape = SafmusUniversalKernel.sanitizeControlValue(transharmonicAnalogTapeDrive, 0f, 1f) ?: return false
        val immersivity = SafmusUniversalKernel.sanitizeControlValue(snnHoaImmersivity, 0f, 1f) ?: return false
        val spike = SafmusUniversalKernel.sanitizeControlValue(snnSpikeThreshold, 0.15f, 1.50f) ?: return false
        val wet = SafmusUniversalKernel.sanitizeControlValue(pinnaManifoldWetMix, 0f, 1f) ?: return false
        val concha = SafmusUniversalKernel.sanitizeControlValue(pinnaConchaDepth, -1f, 1f) ?: return false
        val helix = SafmusUniversalKernel.sanitizeControlValue(pinnaHelixCurl, -1f, 1f) ?: return false
        val headWidth = SafmusUniversalKernel.sanitizeControlValue(pinnaHeadWidth, -1f, 1f) ?: return false
        val itd = SafmusUniversalKernel.sanitizeControlValue(msoItdNanoseconds, -50000f, 50000f) ?: return false
        val payload = JSONObject().apply {
            put("action", "SET_SUPREME_AXES")
            put("warpedLatticeEnabled", if (warpedLatticeEnabled) 1.0f else 0.0f)
            put("warpedLatticeMicroChirp", if (warpedLatticeMicroChirp) 1.0f else 0.0f)
            put("warpedLatticeBlDrive", blDrive)
            put("warpedLatticeLambda", lambda)
            put("transharmonicCvnnEnabled", if (transharmonicCvnnEnabled) 1.0f else 0.0f)
            put("transharmonicHarmonicGain", harmonic)
            put("transharmonicImdCancel", imd)
            put("transharmonicAnalogTapeDrive", tape)
            put("snnHoaUpmixerEnabled", if (snnHoaUpmixerEnabled) 1.0f else 0.0f)
            put("snnHoaImmersivity", immersivity)
            put("snnSpikeThreshold", spike)
            put("pinnaManifoldEnabled", if (pinnaManifoldEnabled) 1.0f else 0.0f)
            put("pinnaManifoldWetMix", wet)
            put("pinnaConchaDepth", concha)
            put("pinnaHelixCurl", helix)
            put("pinnaHeadWidth", headWidth)
            put("farrowMsoEnabled", if (farrowMsoEnabled) 1.0f else 0.0f)
            put("msoItdNanoseconds", itd)
            put("ebpfBypassActive", if (ebpfBypassActive) 1.0f else 0.0f)
        }
        val accepted = sendCommand(payload)
        if (accepted) lastSupremeAxesPayload = payload
        return accepted
    }

    fun disconnect() { isConnected = false; controlPlaneConnectedFlow.value = false; runCatching { persistentChannel?.close() }; persistentChannel = null; persistentDisabledUntilMs = 0L; persistentConsecutiveFailures = 0 }
    fun getStatus(): Boolean = isConnected
    fun getLastLatencyMs(): Float = lastLatencyMs

    // ── RIR dataset: listado real de salas + fallback sin root (2026-09-19) ──
    @JvmStatic external fun nativeGetRirRoomCount(): Int
    @JvmStatic external fun nativeGetLocalRirTailStatus(): Int
    @JvmStatic external fun nativeIsRirDatasetLoaded(): Boolean
    @JvmStatic external fun nativeGetRirRoomInfo(idx: Int): String?
    @JvmStatic external fun nativeSetRirDataDir(dir: String): Boolean
    @JvmStatic external fun nativeSetLocalRoom(rt60S: Float, wet: Float, roomIdx: Int)
    @JvmStatic external fun nativePushLocalSafLatent(q: FloatArray, gain: Float)
    // M9 (auditoría 512) — accesorio JNI: lee el último snapshot APLICADO
    // por omega_effect desde el bus local de telemetría
    // (OMEGA_EFFECT_LOCAL_BUS_PATH, ivanna_omega_jni.cpp). Devuelve
    // double[3] = {generation, orbe_amount, holos_amount} o null si el bus
    // no está abierto / aún no hay snapshot válido (fail-closed).
    @JvmStatic external fun nativeReadControlBusSnapshot(): DoubleArray?

    /**
     * M9 — último snapshot aplicado por el efecto, leído del bus local.
     * null = sin binding JNI (librería no cargada / host de pruebas) o sin
     * snapshot válido aún. Nunca lanza (UnsatisfiedLinkError en host → null).
     */
    data class FileSnapshot(val generation: Long, val orbeAmount: Float, val holosAmount: Float)

    @JvmStatic
    fun readFileSnapshot(): FileSnapshot? = runCatching {
        val raw = nativeReadControlBusSnapshot() ?: return null
        if (raw.size < 3) return null
        val gen = raw[0]
        if (!gen.isFinite() || gen < 0.0) return null
        val orbe = raw[1].toFloat()
        val holos = raw[2].toFloat()
        if (!orbe.isFinite() || !holos.isFinite()) return null
        FileSnapshot(gen.toLong(), orbe, holos)
    }.getOrNull()
    // v2.5.428 — Fatigue Mitigator LOCAL: high-cut IIR 1er orden en Ruta A
    // (ivanna_omega_jni.cpp). El slider de fatiga antes solo enviaba highCut
    // al daemon (muerto); ahora el cutoff vive en el proceso de la app.
    @JvmStatic external fun nativeSetFatigueHighCut(highCutHz: Float)

    /**
     * Aplica el high-cut de fatiga al DSP LOCAL de Ruta A (v2.5.428).
     * Rango del panel: 16000–19500 Hz; se acepta 1000–24000.
     * >=20000 Hz = transparente. No depende del daemon.
     */
    @JvmStatic
    fun setFatigueHighCutLocal(highCutHz: Float): Boolean {
        val cutoff = SafmusUniversalKernel.sanitizeControlValue(highCutHz, 1000f, 24000f) ?: return false
        return runCatching { nativeSetFatigueHighCut(cutoff); true }.getOrDefault(false)
    }

    /** Estado de la cola RIR local: -1 desconocido/no inicializada, 0 normal, 1 cola retrasada omitida por presupuesto. */
    @JvmStatic
    fun localRirTailStatus(): Int = runCatching { nativeGetLocalRirTailStatus() }.getOrDefault(-1)

    /** true si el dataset RIR (200 salas) esta cargado en el motor nativo. */
    @JvmStatic
    fun isRirDatasetLoaded(): Boolean = runCatching { nativeIsRirDatasetLoaded() }.getOrDefault(false)

    /** Numero de salas indexadas (0 si no hay dataset). */
    @JvmStatic
    fun rirRoomCount(): Int = runCatching { nativeGetRirRoomCount() }.getOrDefault(0)

    /** "nombre|rt60|volumen|distancia|WxHxD" de la sala idx, o null. */
    @JvmStatic
    fun rirRoomInfo(idx: Int): String? = runCatching { nativeGetRirRoomInfo(idx) }.getOrNull()

    /**
     * Fallback sin root: extrae assets/ivanna_omega/rir/ (metadata.csv +
     * rir_0000.wav..rir_0011.wav, ~0.73 MB) a filesDir/rir la primera vez y
     * apunta el dataset nativo ahi. Idempotente; no-op si root ya lo cargo.
     */
    @JvmStatic
    fun ensureRirDataset(ctx: android.content.Context): Boolean {
        if (isRirDatasetLoaded()) return true
        return runCatching {
            // Dataset COMPLETO (12 WAV + metadata, ~0.73 MB) en disco ANTES de indexar: el loader nativo descarta
            // filas sin WAV y marcaba "cargado" con 5 salas. Idempotente. Llamar fuera del hilo UI.
            val dst = com.ivanna.omega.core.IvannaAssetProvider.ensureRirComplete(ctx)
            nativeSetRirDataDir(dst.absolutePath)
        }.getOrDefault(false)
    }
}

/**
 * H5 (auditoría 512) — ¿toca re-publicar el estado perceptual completo?
 * Pura (testeable en host). Nunca enviado (lastResendMs <= 0) = debido de
 * inmediato; después, debido cuando pasó el intervalo completo (>=).
 */
internal fun isPerceptualHeartbeatDue(lastResendMs: Long, nowMs: Long, intervalMs: Long): Boolean {
    if (lastResendMs <= 0L) return true
    return nowMs - lastResendMs >= intervalMs
}
