package com.ivanna.omega.audio

import android.content.Context
import android.content.Intent
import android.util.Log
import com.ivanna.omega.core.IVANNAApplication
import com.ivanna.omega.core.ParameterStore
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/**
 * F4b (v2.5.512, Lote 6) — Coordinador Android del selector de ruta.
 *
 * Capa fina sobre [RouteSelectorEngine] (puro): aporta las puertas
 * reales, la persistencia ([ParameterStore], una sola fuente) y el
 * [StateFlow] que observa la UI. Toda la decisión vive en el motor.
 *
 * Hilos: todo corre en Dispatchers.IO (scope propio). `select()` es
 * serializado con [Mutex] y cancela el apply anterior: un segundo tap
 * reemplaza el deseo pendiente en vez de solapar dos applies (el
 * motor relee las puertas, así que el apply superviviente parte del
 * estado real, no de uno asumido). Doble tap en la misma selección
 * ACTIVE es no-op.
 *
 * Arranque: [IVANNAApplication.onCreate] llama a [restore] ANTES de
 * `globalEffectManager.startSessionScanner()`, para que una Ruta A
 * persistida cierre la puerta de attach antes de que el watchdog
 * pueda acoplar nada. El restore NUNCA arranca la captura (exige
 * consentimiento de MediaProjection, gesto del usuario).
 *
 * Captura: el arranque lo dispara MainActivity, que enlaza su
 * `startCapture()` (diálogo de consentimiento) con [bindCaptureStart].
 * Sin callback enlazado, pedir Ruta A expira en ERROR
 * `capture_not_started` (nunca se finge captura activa).
 */
object RouteSelector {

    private const val TAG = "RouteSelector"

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mutex = Mutex()
    private var applyJob: Job? = null

    private val _state = MutableStateFlow(RouteSelectorState())
    val state: StateFlow<RouteSelectorState> = _state.asStateFlow()

    /** Callback de MainActivity: lanza el consentimiento de captura. */
    @Volatile
    private var captureStartRequest: (() -> Unit)? = null

    fun bindCaptureStart(request: () -> Unit) {
        captureStartRequest = request
    }

    fun unbindCaptureStart() {
        captureStartRequest = null
    }

    /**
     * true si la UI puede arrancar la captura con el botón viejo
     * (onToggleCapture). Con Ruta B seleccionada la captura está
     * desactivada por el selector: el botón no arranca nada.
     */
    fun canStartCapture(): Boolean = _state.value.selection != RouteSelection.ROUTE_B

    /** Puertas reales sobre el proceso vivo. */
    private class RealGates(private val appContext: Context) : RouteGates {

        private fun manager(): IvannaGlobalEffectManager =
            (appContext.applicationContext as IVANNAApplication).globalEffectManager

        override fun observe(): ObservedRoutes {
            val capturing = PlaybackCaptureService.isCapturing.value
            // RouteArbiter.evaluate() NO tenía llamadores: el selector
            // la convierte en la lectura observada que alimenta la
            // confirmación (estado + log de transición). Se llama en
            // hilo de control (IO), nunca en el hilo de audio.
            runCatching { RouteArbiter.evaluate(capturing) }
            return ObservedRoutes(
                captureRunning = capturing,
                routeBProcessing = runCatching {
                    RouteArbiter.systemWideEffectProcessing()
                }.getOrDefault(false),
                routeBPresent = runCatching {
                    RouteArbiter.systemWideEffectPresence()
                }.getOrNull()
            )
        }

        override fun stopCapture() {
            runCatching {
                appContext.stopService(
                    Intent(appContext, PlaybackCaptureService::class.java)
                )
            }.onFailure { Log.w(TAG, "stopCapture: ${it.message}") }
        }

        override fun requestCaptureStart() {
            val request = captureStartRequest
            if (request == null) {
                Log.w(TAG, "requestCaptureStart sin callback enlazado (MainActivity no enlazó startCapture)")
                return
            }
            runCatching { request() }
                .onFailure { Log.w(TAG, "requestCaptureStart: ${it.message}") }
        }

        override fun isRouteBAttached(): Boolean =
            runCatching { manager().omegaAttachedCount > 0 }.getOrDefault(false)

        override fun routeBAttachedCount(): Int =
            runCatching { manager().omegaAttachedCount }.getOrDefault(0)

        override fun setRouteBAttachEnabled(enabled: Boolean) =
            manager().setRouteBAttachEnabled(enabled)

        override fun isRouteBAttachEnabled(): Boolean =
            runCatching { manager().isRouteBAttachEnabled() }.getOrDefault(true)

        override fun detachRouteBNow(): RouteBDetachReport =
            manager().detachRouteBNow()
    }

    private fun gates(context: Context): RouteGates = RealGates(context.applicationContext)

    /**
     * Restaura la selección persistida y arma las puertas. La
     * selección se refleja en el StateFlow de inmediato; el armado de
     * puertas corre en IO. No toca la captura (ver motor).
     */
    fun restore(context: Context) {
        val app = context.applicationContext
        val selection = runCatching {
            RouteSelection.parse(ParameterStore(app).getRouteSelection())
        }.getOrDefault(RouteSelection.AUTO)
        _state.value = _state.value.copy(
            selection = selection,
            lifecycle = RouteLifecycle.STARTING,
            detail = "Restaurando selector…"
        )
        scope.launch {
            mutex.withLock {
                runCatching {
                    _state.value = RouteSelectorEngine.restoreState(selection, gates(app))
                }.onFailure {
                    Log.w(TAG, "restore falló: ${it.message}")
                    _state.value = _state.value.copy(
                        lifecycle = RouteLifecycle.ERROR,
                        lastError = "restore_failed",
                        detail = "No se pudo restaurar el selector — AUTO como fallback (puerta de attach abierta)"
                    )
                    // Fail-closed: sin restore fiable, AUTO (puerta
                    // abierta, comportamiento actual).
                    runCatching { gates(app).setRouteBAttachEnabled(true) }
                }
            }
        }
    }

    /**
     * El usuario eligió [selection] en la UI. Persiste PRIMERO (una
     * sola fuente) y luego aplica; si la aplicación falla, la
     * selección persistida sigue siendo la deseada y el próximo tap
     * reintenta. No-op si ya está ACTIVE en esa selección.
     */
    fun select(context: Context, selection: RouteSelection) {
        val app = context.applicationContext
        val current = _state.value
        if (selection == current.selection && current.lifecycle == RouteLifecycle.ACTIVE) {
            Log.i(TAG, "select($selection) no-op: ya ACTIVE")
            return
        }
        runCatching { ParameterStore(app).setRouteSelection(RouteSelection.serialize(selection)) }
            .onFailure { Log.w(TAG, "No se pudo persistir la selección $selection: ${it.message}") }
        _state.value = current.copy(
            selection = selection,
            lifecycle = RouteLifecycle.STARTING,
            detail = "Aplicando $selection…",
            lastError = null
        )
        // Un apply nuevo cancela el anterior: el motor relee las
        // puertas, así que no hay dos applies solapados.
        applyJob?.cancel()
        applyJob = scope.launch {
            mutex.withLock {
                try {
                    _state.value = RouteSelectorEngine.applySelection(
                        desired = selection,
                        current = _state.value,
                        gates = gates(app),
                        sleep = { ms -> delay(ms) }
                    )
                } catch (e: CancellationException) {
                    // Un select() nuevo canceló este apply: NO es un
                    // fallo (runCatching lo tragaría y pintaría ERROR).
                    // El apply superviviente reescribe el estado.
                    throw e
                } catch (t: Throwable) {
                    Log.w(TAG, "applySelection($selection) falló: ${t.message}")
                    _state.value = _state.value.copy(
                        lifecycle = RouteLifecycle.ERROR,
                        lastError = "apply_failed",
                        detail = "Error aplicando $selection: ${t.message ?: "desconocido"}"
                    )
                }
            }
        }
        Log.i(TAG, "select($selection) pedido (antes ${current.selection}/${current.lifecycle})")
    }

    /**
     * Refresca las lecturas observadas (captura/beacon) sin cambiar la
     * selección ni el ciclo de vida. MainActivity lo llama cuando
     * `PlaybackCaptureService.isCapturing` cambia, para que el detalle
     * del selector no se quede rancio si el usuario usa el botón viejo
     * de captura. No toca puertas, no re-aplica nada.
     */
    fun refreshObservation(context: Context) {
        val current = _state.value
        if (current.lifecycle != RouteLifecycle.ACTIVE) return
        scope.launch {
            runCatching {
                val obs = gates(context).observe()
                // Releer el estado: si un select() cambió la selección
                // mientras este refresco volaba, no pisarlo con la copia
                // vieja (solo se refrescan lecturas de la selección viva).
                val live = _state.value
                if (live.selection != current.selection ||
                    live.lifecycle != RouteLifecycle.ACTIVE
                ) return@launch
                if (obs.captureRunning == live.captureRunning &&
                    obs.routeBProcessing == live.routeBProcessing
                ) return@launch
                _state.value = live.copy(
                    captureRunning = obs.captureRunning,
                    routeBProcessing = obs.routeBProcessing
                )
            }.onFailure { Log.w(TAG, "refreshObservation: ${it.message}") }
        }
    }
}
