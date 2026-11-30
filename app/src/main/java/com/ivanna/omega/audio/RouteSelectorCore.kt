package com.ivanna.omega.audio

/**
 * F4b (v2.5.512, Lote 6) — Selector de ruta AUTO / Ruta A / Ruta B.
 *
 * Núcleo PURO (sin imports de Android): la máquina de estados, las
 * decisiones y la secuencia de apply viven aquí para poder probarse en
 * JVM sin Robolectric (mismo patrón que RouteMetricsResolver del Lote 5).
 * El coordinador Android ([RouteSelector]) solo aporta las puertas reales
 * (IvannaGlobalEffectManager, PlaybackCaptureService, RouteArbiter,
 * ParameterStore) y el StateFlow de la UI.
 *
 * AUTORIDAD ÚNICA (sin segunda autoridad paralela):
 * - DESEADA: este selector. Es el único escritor de la selección
 *   persistida y el único que ordena arrancar/parar rutas.
 * - OBSERVADA: [RouteArbiter]. El selector NO reimplementa su
 *   clasificación: lee el estado observado vía `RouteGates.observe()`,
 *   que por dentro llama a `RouteArbiter.evaluate(routeARunning)` —
 *   esa función NO tenía llamadores (0 hits fuera de su KDoc) y el
 *   selector la convierte en la lectura observada que alimenta la
 *   confirmación. El beacon (`systemWideEffectProcessing()`) sigue
 *   siendo la única evidencia de que Ruta B procesa de verdad.
 * - AUTO no es "sin árbitro": es el comportamiento actual — la captura
 *   decide con su guarda de beacon en `CaptureEngine.start()` y su
 *   refresco `systemWideCached` cada 2 s (modo delta cuando el módulo
 *   procesa) — y el selector en AUTO no toca ninguna puerta.
 *
 * EXCLUSIVIDAD: una ruta activa = la otra desactivada por completo.
 * Ninguna ruta nueva se activa hasta que el teardown/release de la
 * anterior esté CONFIRMADO (ver [RouteSelectorEngine.applySelection]).
 * Las operaciones son idempotentes: aplicar la selección ya activa es
 * no-op, y re-aplicar una selección en ERROR reintenta desde el estado
 * real de las puertas, no desde un estado asumido.
 *
 * Los tiempos de espera son topes acotados (tunables, no valores
 * acústicos): el beacon tiene ventana de inactividad de 2000 ms en
 * `DSPBridge.effectState(idleMs)`, así que 3 s bastan para declarar
 * que sigue procesando tras un detach; la parada del servicio es
 * asíncrona (stopService → onDestroy) y 5 s la cubren; el arranque de
 * captura exige el diálogo de consentimiento de MediaProjection y el
 * usuario puede tardar, así que 30 s antes de declarar ERROR.
 */

// ── Selección persistida ────────────────────────────────────────────────

/**
 * Selección de ruta del usuario. Se persiste como String en
 * [com.ivanna.omega.core.ParameterStore] (clave `route_selector`,
 * una sola fuente). Un valor desconocido o ausente es AUTO
 * (fail-closed: comportamiento actual, sin forzar ninguna ruta).
 */
enum class RouteSelection {
    AUTO,
    ROUTE_A,
    ROUTE_B;

    companion object {
        fun parse(raw: String?): RouteSelection = when (raw) {
            "ROUTE_A" -> ROUTE_A
            "ROUTE_B" -> ROUTE_B
            else -> AUTO
        }

        fun serialize(selection: RouteSelection): String = selection.name
    }
}

/** Ciclo de vida de la APLICACIÓN de la selección (no de la ruta). */
enum class RouteLifecycle {
    /** Nunca aplicado (antes del restore de arranque). */
    OFF,
    /** Teardown/arranque en curso; la UI deshabilita los botones. */
    STARTING,
    /** Puertas en la posición pedida; la ruta pedida está impuesta. */
    ACTIVE,
    /** Teardown de la ruta anterior en curso. */
    STOPPING,
    /** La última aplicación falló; el detalle dice qué y cómo reintentar. */
    ERROR
}

/**
 * Estado observable del selector. `captureRunning` y
 * `routeBProcessing` son LECTURAS (puertas/árbitro), nunca valores
 * asumidos: se refrescan en cada aplicación y en cada cambio externo
 * de captura vía [RouteSelector.refreshObservation].
 */
data class RouteSelectorState(
    val selection: RouteSelection = RouteSelection.AUTO,
    val lifecycle: RouteLifecycle = RouteLifecycle.OFF,
    val captureRunning: Boolean = false,
    val routeBProcessing: Boolean = false,
    val detail: String = "",
    val lastError: String? = null
)

// ── Informe de detach (Ruta B) ──────────────────────────────────────────

/**
 * Resultado del detach síncrono de Ruta B
 * (`IvannaGlobalEffectManager.detachRouteBNow()`).
 *
 * `verifiedLocalClean` es la confirmación DURA: cero instancias de
 * AudioEffect omega en el proceso (sesiones + global). Sin ella el
 * selector NO activa la ruta nueva. El beacon es la confirmación
 * BLANDA (el efecto en audioserver tarda ≤2 s en dejar de reportar
 * procesamiento tras el release): se verifica aparte, con su propio
 * tope, y su fallo es ERROR `beacon_stale_after_detach`, no un
 * "activo" fingido.
 */
data class RouteBDetachReport(
    /** Sesiones liberadas (omega + stock: el manager entero es el lado B). */
    val detachedSessions: Int = 0,
    /** Había un omega global (sesión 0, preexistente) que se liberó. */
    val hadGlobalOmega: Boolean = false,
    /** Instancias omega que QUEDARON tras el detach (0 = limpio). */
    val omegaRemaining: Int = 0,
    /** true solo si [omegaRemaining] == 0. */
    val verifiedLocalClean: Boolean = false
)

// ── Puertas (inyectables: reales en RouteSelector, falsas en tests) ─────

/** Lectura observada combinada (captura + árbitro) en un instante. */
data class ObservedRoutes(
    val captureRunning: Boolean,
    val routeBProcessing: Boolean,
    /** Registro en queryEffects(): null = no se pudo enumerar. */
    val routeBPresent: Boolean?
)

/**
 * Operaciones que el selector necesita sobre las rutas. Cada una es
 * idempotente por contrato: parar una captura parada, soltar una Ruta B
 * ya suelta o habilitar un attach ya habilitado son no-op.
 */
interface RouteGates {
    /** Lectura observada actual (captura + `RouteArbiter.evaluate`). */
    fun observe(): ObservedRoutes

    /** Pide parar la captura (stopService; asíncrono, confirmar con [observe]). */
    fun stopCapture()

    /**
     * Pide arrancar la captura. En Android dispara el flujo de
     * consentimiento de MediaProjection (diálogo del sistema): el
     * arranque solo se confirma cuando [observe] ve captura corriendo.
     * Sin callback enlazado es no-op (el arranque expira en ERROR
     * `capture_not_started`, nunca se finge activo).
     */
    fun requestCaptureStart()

    /** true si alguna instancia omega sigue acoplada (sesión o global). */
    fun isRouteBAttached(): Boolean

    /** Número de instancias omega acopladas (sesiones + global). */
    fun routeBAttachedCount(): Int

    /** Puerta de attach de Ruta B: false = ningún camino puede acoplar omega. */
    fun setRouteBAttachEnabled(enabled: Boolean)
    fun isRouteBAttachEnabled(): Boolean

    /**
     * Detach SÍNCRONO de Ruta B: deshabilita el attach, cancela cierres
     * pendientes, libera TODAS las sesiones (omega + stock) y el omega
     * global, resetea el estado de sesión descubierta/huérfano y
     * devuelve el informe de verificación local.
     */
    fun detachRouteBNow(): RouteBDetachReport
}

// ── Motor de aplicación (puro, suspendido solo por los polls) ───────────

object RouteSelectorEngine {

    /** Tope para que la captura se detenga tras stopService. */
    const val CAPTURE_STOP_TIMEOUT_MS: Long = 5_000L

    /**
     * Tope para que la captura arranque tras pedir el consentimiento.
     * El diálogo de MediaProjection lo controla el usuario: 30 s antes
     * de declarar ERROR (reintentable tocando Ruta A de nuevo).
     */
    const val CAPTURE_START_TIMEOUT_MS: Long = 30_000L

    /**
     * Tope para que el beacon deje de reportar procesamiento tras el
     * detach. El nativo clasifica con ventana de inactividad de 2000 ms
     * (`DSPBridge.effectState(idleMs)`): 3 s cubren ese retardo; si
     * sigue procesando después, es beacon rancio o efecto colgado y se
     * declara ERROR en vez de fingir Ruta A limpia.
     */
    const val BEACON_QUIET_TIMEOUT_MS: Long = 3_000L

    const val POLL_STEP_MS: Long = 250L

    private suspend fun pollUntil(
        timeoutMs: Long,
        sleep: suspend (Long) -> Unit,
        condition: () -> Boolean
    ): Boolean {
        var waited = 0L
        while (waited <= timeoutMs) {
            if (condition()) return true
            if (waited == timeoutMs) break
            sleep(POLL_STEP_MS)
            waited += POLL_STEP_MS
        }
        return condition()
    }

    private fun error(
        state: RouteSelectorState,
        code: String,
        detail: String
    ): RouteSelectorState = state.copy(
        lifecycle = RouteLifecycle.ERROR,
        lastError = code,
        detail = detail
    )

    private fun observedDetail(
        selection: RouteSelection,
        obs: ObservedRoutes
    ): String = when {
        obs.routeBProcessing && obs.captureRunning ->
            "AUTO — A + B solapadas (transitorio; el delta manda, no hay doble procesado)"
        obs.routeBProcessing ->
            "AUTO — Ruta B procesando (el árbitro manda)"
        obs.captureRunning ->
            "AUTO — Ruta A (captura) activa"
        else -> "AUTO — sin ruta activa"
    }

    /**
     * Restaura la selección persistida en el arranque. SOLO arma las
     * puertas; NUNCA toca la captura (no puede estar corriendo tras
     * muerte del proceso y su arranque exige consentimiento del
     * usuario) ni pide attach. El arranque de captura, si toca, es
     * gesto del usuario sobre el botón Ruta A.
     */
    fun restoreState(
        selection: RouteSelection,
        gates: RouteGates
    ): RouteSelectorState {
        return when (selection) {
            RouteSelection.AUTO -> {
                gates.setRouteBAttachEnabled(true)
                val obs = gates.observe()
                RouteSelectorState(
                    selection = selection,
                    lifecycle = RouteLifecycle.ACTIVE,
                    captureRunning = obs.captureRunning,
                    routeBProcessing = obs.routeBProcessing,
                    detail = observedDetail(selection, obs)
                )
            }
            RouteSelection.ROUTE_A -> {
                // Puerta cerrada ANTES de que el watchdog arranque
                // (IVANNAApplication llama a restore() antes de
                // startSessionScanner): ninguna sesión puede acoplarse.
                gates.setRouteBAttachEnabled(false)
                val obs = gates.observe()
                RouteSelectorState(
                    selection = selection,
                    lifecycle = RouteLifecycle.ACTIVE,
                    captureRunning = obs.captureRunning,
                    routeBProcessing = obs.routeBProcessing,
                    detail = "Ruta A restaurada · captura detenida — toca Ruta A para arrancarla"
                )
            }
            RouteSelection.ROUTE_B -> {
                gates.setRouteBAttachEnabled(true)
                val obs = gates.observe()
                RouteSelectorState(
                    selection = selection,
                    lifecycle = RouteLifecycle.ACTIVE,
                    captureRunning = obs.captureRunning,
                    routeBProcessing = obs.routeBProcessing,
                    detail = if (obs.routeBProcessing) "Ruta B restaurada · procesando"
                    else "Ruta B restaurada · armada — esperando sesión de música"
                )
            }
        }
    }

    /**
     * Aplica [desired] desde [current], con teardown CONFIRMADO antes
     * de activar la ruta nueva. Idempotente: si la selección ya está
     * ACTIVE no toca ninguna puerta. Reentrante: re-aplicar tras un
     * ERROR relee las puertas y reintenta desde el estado real.
     *
     * Orden de teardown (consejo, Rol 1/Rol 5 — orden inverso al
     * arranque, limpieza explícita, nada colgando):
     * - Ruta B: puerta de attach OFF → detach síncrono (release +
     *   nulling + reset de sesión descubierta/huérfano) → confirmación
     *   local (cero instancias) → confirmación beacon quieto.
     * - Ruta A: stopService → confirmar captura parada → (el servicio,
     *   en onDestroy, para el motor y LUEGO MediaProjection.stop(),
     *   orden inverso al arranque: motor → proyección → wake lock).
     */
    suspend fun applySelection(
        desired: RouteSelection,
        current: RouteSelectorState,
        gates: RouteGates,
        sleep: suspend (Long) -> Unit
    ): RouteSelectorState {
        // Idempotencia: misma selección ya ACTIVE, sin tocar puertas.
        if (desired == current.selection && current.lifecycle == RouteLifecycle.ACTIVE) {
            return current
        }
        return when (desired) {
            RouteSelection.AUTO -> applyAuto(current, gates)
            RouteSelection.ROUTE_A -> applyRouteA(current, gates, sleep)
            RouteSelection.ROUTE_B -> applyRouteB(current, gates, sleep)
        }
    }

    private fun applyAuto(
        current: RouteSelectorState,
        gates: RouteGates
    ): RouteSelectorState {
        // AUTO = comportamiento actual: reabrir la puerta de attach y
        // no forzar ninguna ruta. La captura queda como esté (si el
        // usuario la tenía encendida, sigue; si no, no se arranca sola:
        // su arranque exige consentimiento).
        gates.setRouteBAttachEnabled(true)
        val obs = gates.observe()
        return current.copy(
            selection = RouteSelection.AUTO,
            lifecycle = RouteLifecycle.ACTIVE,
            captureRunning = obs.captureRunning,
            routeBProcessing = obs.routeBProcessing,
            detail = observedDetail(RouteSelection.AUTO, obs),
            lastError = null
        )
    }

    private suspend fun applyRouteA(
        current: RouteSelectorState,
        gates: RouteGates,
        sleep: suspend (Long) -> Unit
    ): RouteSelectorState {
        var state = current.copy(
            selection = RouteSelection.ROUTE_A,
            lifecycle = RouteLifecycle.STOPPING,
            detail = "Desactivando Ruta B…",
            lastError = null
        )
        // 1. Puerta OFF primero: el watchdog no puede re-acoplar
        //    mientras se desmonta (ni broadcast, ni escáner, ni
        //    descubrimiento por daemon, ni reintento, ni doctor).
        gates.setRouteBAttachEnabled(false)
        // 2. Detach síncrono con confirmación local dura.
        val report = gates.detachRouteBNow()
        if (!report.verifiedLocalClean) {
            return error(
                state, "detach_incomplete",
                "Ruta B no se pudo liberar por completo (quedan " +
                    "${report.omegaRemaining} instancias omega) — Ruta A NO activada"
            )
        }
        // 3. Confirmación blanda: el beacon debe quedar quieto. El
        //    efecto en audioserver tarda ≤2 s en dejar de reportar.
        val quiet = pollUntil(BEACON_QUIET_TIMEOUT_MS, sleep) {
            !gates.observe().routeBProcessing
        }
        if (!quiet) {
            return error(
                state, "beacon_stale_after_detach",
                "El efecto sigue procesando tras liberar las instancias " +
                    "(beacon rancio o efecto colgado) — reintenta Ruta A"
            )
        }
        // 4. Captura: si ya corre, no se pide consentimiento de nuevo.
        state = state.copy(
            lifecycle = RouteLifecycle.STARTING,
            detail = "Ruta B liberada · arrancando captura…"
        )
        if (!gates.observe().captureRunning) {
            gates.requestCaptureStart()
        }
        val started = pollUntil(CAPTURE_START_TIMEOUT_MS, sleep) {
            gates.observe().captureRunning
        }
        if (!started) {
            return error(
                state, "capture_not_started",
                "La captura no arrancó (falta el permiso de " +
                    "MediaProjection) — toca Ruta A de nuevo para reintentarlo"
            )
        }
        val obs = gates.observe()
        return state.copy(
            lifecycle = RouteLifecycle.ACTIVE,
            captureRunning = true,
            routeBProcessing = obs.routeBProcessing,
            detail = "Ruta A activa · captura encendida · Ruta B liberada"
        )
    }

    private suspend fun applyRouteB(
        current: RouteSelectorState,
        gates: RouteGates,
        sleep: suspend (Long) -> Unit
    ): RouteSelectorState {
        var state = current.copy(
            selection = RouteSelection.ROUTE_B,
            lifecycle = RouteLifecycle.STOPPING,
            detail = "Deteniendo captura…",
            lastError = null
        )
        // 1. Teardown de Ruta A confirmado ANTES de armar la B.
        if (gates.observe().captureRunning) {
            gates.stopCapture()
            val stopped = pollUntil(CAPTURE_STOP_TIMEOUT_MS, sleep) {
                !gates.observe().captureRunning
            }
            if (!stopped) {
                // Fail-closed: la puerta de attach se queda cerrada
                // (estaba cerrada por la Ruta A anterior o se cierra
                // aquí) para no solapar B sobre una A viva.
                gates.setRouteBAttachEnabled(false)
                return error(
                    state, "capture_stop_timeout",
                    "La captura no se detuvo en ${CAPTURE_STOP_TIMEOUT_MS / 1000} s — " +
                        "Ruta B NO armada (sin solape)"
                )
            }
        }
        // 2. Armar la B: abrir la puerta de attach. El attach en sí es
        //    oportunista (el watchdog acopla al aparecer la sesión
        //    descubierta por el daemon, ≤3 s): ACTIVE aquí significa
        //    "captura parada + attach habilitado", no "efecto ya
        //    procesando". Si no hay música, no hay sesión y el beacon
        //    no confirma nada — eso es esperado, no un fallo.
        gates.setRouteBAttachEnabled(true)
        val obs = gates.observe()
        return state.copy(
            lifecycle = RouteLifecycle.ACTIVE,
            captureRunning = false,
            routeBProcessing = obs.routeBProcessing,
            detail = if (obs.routeBProcessing) "Ruta B activa · procesando"
            else "Ruta B armada · esperando sesión de música (el attach lo hace el watchdog al aparecer la sesión)"
        )
    }
}
