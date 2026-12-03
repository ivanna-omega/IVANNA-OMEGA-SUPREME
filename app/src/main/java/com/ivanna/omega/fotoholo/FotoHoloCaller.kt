package com.ivanna.omega.fotoholo

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.location.LocationManager
import android.os.Build
import android.util.Log
import androidx.core.content.ContextCompat
import com.ivanna.omega.audio.OutputRoute
import com.ivanna.omega.magisk.OmegaEngineBridge
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch

/**
 * FotoHoloCaller — LLAMADOR dedicado de FotoHolo (Vía 2, 518).
 *
 * ANTES (auditoría 518): no existía un llamador. Los disparos estaban
 * dispersos y todos condicionados a UI visible:
 * - FotoHoloEngine.start() solo en IVANNAApplication (lazo DSP, no Wi-Fi).
 * - WifiSensingAutoStart: arranca en ON_RESUME si hay opt-in y PARA en
 *   ON_PAUSE — al salir de la app el sensado Wi-Fi moría (mismo defecto
 *   que el Organismo antes de la 510).
 * - FotoHoloRouteB reintentaba SET_FOTOHOLO_STATE cada 1,5 s, pero solo
 *   si la publicación anterior había fallado: si el daemon reiniciaba
 *   DESPUÉS de un publish correcto, el estado se perdía en el daemon y
 *   nadie lo republicaba (el keepalive del socket solo re-publicaba
 *   DSPState y ejes supremos, nunca FotoHolo).
 *
 * AHORA: un solo objeto, idempotente, con cuatro disparadores:
 * 1. Arranque de la app ([init] desde IVANNAApplication, junto a
 *    FotoHoloEngine.start()).
 * 2. Cambio de ruta de salida ([onOutputRouteChanged], desde
 *    AudioRouteManager.applyRoute, junto a RouteDspCalibrator).
 * 3. Reconexión del socket al daemon ([onDaemonReconnected], vía el
 *    gancho genérico OmegaEngineBridge.onReconnect): republica el estado
 *    FotoHolo que el usuario ya eligió y re-arranca el sensado si toca.
 * 4. Lectura de read-back ([refreshDaemonStatus], desde la tarjeta
 *    FotoHolo con VERIFICAR RUTA B): GET_FOTOHOLO_STATUS, el comando
 *    nuevo del daemon (antes SET era solo-escritura).
 *
 * ALCANCE: solo sala/bocinas 2.0 en adelante. La puerta de ruta abre
 * para USB (cadena Genezi: DAC USB-C → AUX RCA) y SPEAKER (bocina del
 * teléfono). NO abre para BLUETOOTH, WIRED_AUX ni UNKNOWN. WIRED_AUX se
 * excluye a propósito aunque el Genezi entre por AUX: la categoría
 * WIRED_AUX no distingue AUX-línea de audífonos cableados
 * (OutputRoutePolicy.select los agrupa), y la orden es no tocar nada del
 * camino de audífonos. Límite residual honesto: USB tampoco distingue
 * DAC de audífono USB (el propio repo lo constata en
 * AudioRouteManager.applyRoute); el demonio NO modifica ninguna ruta ni
 * ningún DSP — solo mantiene vivo el sensado Wi-Fi y republica el estado
 * FotoHolo ya elegido por el usuario — así que ni en ese caso cambia
 * nada audible del camino de audífonos.
 */
object FotoHoloCaller {
    private const val TAG = "FotoHoloCaller"
    private const val CONSENT_PREFS = "acoustic_consent_v1"
    private const val CONSENT_KEY = "wifi_sensing_opt_in"
    private const val CALLER_PREFS = "ivanna_fotoholo_caller"
    private const val KEY_LAST_START_MS = "last_start_ms"
    private const val KEY_USER_STOPPED_UNTIL_MS = "user_stopped_until_ms"
    /** Supresión tras "Detener" desde la notificación del demonio. */
    const val USER_STOP_SUPPRESS_MS: Long = 30 * 60 * 1000L

    private val _daemonStatus = MutableStateFlow<OmegaEngineBridge.FotoHoloDaemonStatus?>(null)
    /** Último read-back GET_FOTOHOLO_STATUS (null = aún sin lectura). */
    val daemonStatus: StateFlow<OmegaEngineBridge.FotoHoloDaemonStatus?> = _daemonStatus

    @Volatile private var initialized = false
    @Volatile private var scope: CoroutineScope? = null

    /** Arranque de la app: registra el gancho de reconexión y evalúa el arranque. */
    fun init(context: Context, appScope: CoroutineScope) {
        val ctx = context.applicationContext
        scope = appScope
        // Gancho genérico del puente (sin ciclo de paquetes: magisk no
        // importa fotoholo; el llamador se registra desde aquí).
        OmegaEngineBridge.onReconnect = { onDaemonReconnected(ctx) }
        if (!initialized) {
            initialized = true
            onAppStarted(ctx)
        }
    }

    /** Disparador 1: arranque en frío. Idempotente (la puerta decide). */
    fun onAppStarted(context: Context) {
        evaluateAndApply(context.applicationContext, "arranque")
    }

    /** Disparador 2: cambio de ruta de salida (Genezi conectado / retirado). */
    fun onOutputRouteChanged(context: Context, route: OutputRoute) {
        evaluateAndApply(context.applicationContext, "ruta $route")
    }

    /**
     * Disparador 3: el socket al daemon se reconectó (daemon reiniciado o
     * módulo reinstalado). El daemon nuevo parte sin el estado FotoHolo:
     * se republica el estado que el usuario ya eligió (mismo payload que
     * FotoHoloRouteB.setFotoHoloState) y se re-evalúa el sensado.
     */
    fun onDaemonReconnected(context: Context) {
        val ctx = context.applicationContext
        runCatching {
            // 520 ítem 1 (P0): re-derivar de prefs persistidas, no del
            // estado en memoria: un bypass publicado antes no debe
            // congelar el daemon en OFF si la intención guardada es ON.
            FotoHoloEngine.resyncDesiredState(ctx)
            Log.i(TAG, "Daemon reconectado: estado FotoHolo republicado")
        }.onFailure { Log.w(TAG, "No se pudo republicar FotoHolo tras reconexion", it) }
        refreshDaemonStatus(ctx)
        evaluateAndApply(ctx, "reconexion daemon")
    }

    /** Disparador 4: lectura explícita del read-back del daemon. */
    fun refreshDaemonStatus(context: Context) {
        val s = scope ?: CoroutineScope(Dispatchers.IO)
        s.launch(Dispatchers.IO) {
            val status = runCatching { OmegaEngineBridge.getFotoHoloStatus() }.getOrNull()
            if (status != null) _daemonStatus.value = status
            else Log.w(TAG, "GET_FOTOHOLO_STATUS sin respuesta (daemon no disponible o viejo)")
        }
    }

    /** "Detener" desde la notificación del demonio: para 30 min, sin revocar el consentimiento. */
    fun noteUserStopped(context: Context) {
        runCatching {
            context.applicationContext.getSharedPreferences(CALLER_PREFS, Context.MODE_PRIVATE)
                .edit()
                .putLong(KEY_USER_STOPPED_UNTIL_MS, System.currentTimeMillis() + USER_STOP_SUPPRESS_MS)
                .apply()
        }
        FotoHoloSensingService.stop(context.applicationContext)
        Log.i(TAG, "Demonio FotoHolo detenido por el usuario (suprimido 30 min)")
    }

    private fun evaluateAndApply(ctx: Context, trigger: String) {
        runCatching {
            val decision = evaluateDecision(ctx)
            if (decision.start) {
                markStartAttempt(ctx)
                FotoHoloSensingService.start(ctx)
                Log.i(TAG, "Demonio FotoHolo arrancado ($trigger): ${decision.reason}")
            } else if (FotoHoloSensingService.isRunning &&
                FotoHoloCallerPolicy.shouldStopSession(
                    optedIn = isWifiOptedIn(ctx),
                    fotoholoEnabled = FotoHoloEngine.enabled,
                    routeKind = routeKindFor(currentRoute())
                )
            ) {
                FotoHoloSensingService.stop(ctx)
                Log.i(TAG, "Demonio FotoHolo parado ($trigger): ${decision.reason}")
            } else {
                Log.d(TAG, "Demonio FotoHolo sin arranque ($trigger): ${decision.reason}")
            }
        }.onFailure { Log.w(TAG, "FotoHoloCaller.evaluate fallo ($trigger)", it) }
    }

    private fun evaluateDecision(ctx: Context): FotoHoloCallerPolicy.StartDecision =
        FotoHoloCallerPolicy.shouldStartSession(
            optedIn = isWifiOptedIn(ctx),
            fotoholoEnabled = FotoHoloEngine.enabled,
            routeKind = routeKindFor(currentRoute()),
            locationGranted = isLocationGranted(ctx),
            locationEnabled = isLocationEnabled(ctx),
            serviceRunning = FotoHoloSensingService.isRunning,
            nowMs = System.currentTimeMillis(),
            lastStartAttemptMs = lastStartAttemptMs(ctx),
            userStoppedUntilMs = userStoppedUntilMs(ctx)
        )

    /**
     * Evaluación pura (sin efectos): ¿arrancaría el demonio ahora mismo?
     * La franja la usa ANTES de abrir su sesión propia para no crear una
     * segunda sesión mientras el demonio arranca (startForegroundService
     * es asíncrono: isRunning aún es false justo después de pedirlo).
     */
    fun wouldStartDemonio(context: Context): Boolean =
        runCatching { evaluateDecision(context.applicationContext).start }.getOrDefault(false)

    /** Ruta vigente según AudioRouteManager (UNKNOWN si aún no arrancó). */
    private fun currentRoute(): OutputRoute {
        return runCatching {
            com.ivanna.omega.audio.AudioRouteManager.detectOutputRoute()
        }.getOrDefault(OutputRoute.UNKNOWN)
    }

    /** USB (cadena Genezi) y SPEAKER son sala 2.0+. El resto, no. */
    internal fun routeKindFor(route: OutputRoute): FotoHoloRouteKind = when (route) {
        OutputRoute.USB, OutputRoute.SPEAKER -> FotoHoloRouteKind.SPEAKERS_20_PLUS
        OutputRoute.BLUETOOTH, OutputRoute.WIRED_AUX, OutputRoute.UNKNOWN ->
            FotoHoloRouteKind.OTHER
    }

    /**
     * 520 ítem 1 (P0) — consentimiento Wi-Fi desde la tarjeta FotoHolo.
     *
     * Vía elegida: PEDIRLO EN LA UI, no desacoplarlo. El sensado Wi-Fi
     * mide presencia/movimiento (también de otras personas en la sala) y
     * exige opt-in explícito + ubicación: desacoplar el demonio del
     * consentimiento convertiría un sensado con opt-in en uno silencioso.
     * El interruptor de FotoHolo (estado DSP, SET_FOTOHOLO_STATE) NUNCA
     * dependió de este consentimiento: publica con o sin él. Lo que
     * estaba acoplado era solo el arranque del demonio de sensado, y eso
     * se queda así por diseño; lo que faltaba era un sitio visible para
     * dar/revocar el consentimiento después del gate de primer arranque
     * (AcousticConsentGate solo se muestra una vez). Este setter es ese
     * sitio: escribe la misma pref que el gate y re-evalúa el arranque.
     */
    fun setWifiSensingOptIn(context: Context, optedIn: Boolean) {
        context.applicationContext.getSharedPreferences(CONSENT_PREFS, Context.MODE_PRIVATE)
            .edit().putBoolean(CONSENT_KEY, optedIn).apply()
        Log.i(TAG, "Consentimiento sensado Wi-Fi ${if (optedIn) "dado" else "revocado"} desde FotoHoloCard")
        onAppStarted(context.applicationContext)
    }

    fun isWifiSensingOptedIn(context: Context): Boolean =
        isWifiOptedIn(context.applicationContext)

    internal fun isWifiOptedIn(context: Context): Boolean =
        context.getSharedPreferences(CONSENT_PREFS, Context.MODE_PRIVATE)
            .getBoolean(CONSENT_KEY, false)

    private fun isLocationGranted(context: Context): Boolean =
        ContextCompat.checkSelfPermission(context, Manifest.permission.ACCESS_FINE_LOCATION) ==
            PackageManager.PERMISSION_GRANTED

    private fun isLocationEnabled(context: Context): Boolean = try {
        val lm = context.getSystemService(Context.LOCATION_SERVICE) as? LocationManager
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) lm?.isLocationEnabled == true
        else {
            @Suppress("DEPRECATION")
            lm?.isProviderEnabled(LocationManager.GPS_PROVIDER) == true ||
                lm?.isProviderEnabled(LocationManager.NETWORK_PROVIDER) == true
        }
    } catch (_: Exception) { false }

    private fun lastStartAttemptMs(context: Context): Long =
        context.getSharedPreferences(CALLER_PREFS, Context.MODE_PRIVATE)
            .getLong(KEY_LAST_START_MS, 0L)

    private fun userStoppedUntilMs(context: Context): Long =
        context.getSharedPreferences(CALLER_PREFS, Context.MODE_PRIVATE)
            .getLong(KEY_USER_STOPPED_UNTIL_MS, 0L)

    private fun markStartAttempt(context: Context) {
        runCatching {
            context.getSharedPreferences(CALLER_PREFS, Context.MODE_PRIVATE)
                .edit().putLong(KEY_LAST_START_MS, System.currentTimeMillis()).apply()
        }
    }
}
