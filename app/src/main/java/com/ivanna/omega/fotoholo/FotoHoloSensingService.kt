package com.ivanna.omega.fotoholo

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.ivanna.omega.R
import com.ivanna.omega.sensing.UniversalWifiSensingAdapter
import com.ivanna.omega.sensing.WifiScanSession
import com.ivanna.omega.sensing.WifiSurveyUpdate
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/**
 * FotoHoloSensingService — DEMONIO de FotoHolo (Vía 2, 518).
 *
 * ANTES (auditoría 518): no existía ningún demonio FotoHolo. El sensado
 * Wi-Fi vivía solo en WifiSensingAutoStart (Compose, primer plano) y se
 * detenía en ON_PAUSE por diseño documentado ("stop when its UI leaves
 * the foreground"). Con música sonando en el Genezi y la app en segundo
 * plano, Android congelaba el proceso y el sensado moría: la franja
 * "FotoHolo Wi-Fi · sesión en primer plano · 19 observaciones" se
 * congelaba y la política de re-medición dejaba de evaluar. El "demonio"
 * que citaba FotoHoloRouteB.status era ivanna_daemon (genérico, Magisk,
 * socket) — no un demonio FotoHolo y no mantenía ningún sensado.
 *
 * AHORA: servicio en primer plano que POSEE la WifiScanSession. Sigue el
 * patrón de OrganismForegroundService (510, fix del «nada» de la 509):
 * el servicio NO escanea por sí mismo — su único trabajo es mantener el
 * proceso en primer plano para que la sesión siga corriendo en segundo
 * plano. Un servicio en primer plano eleva TODO el proceso.
 *
 * Tipo `location` (Android 14+, targetSdk 35): el escaneo Wi-Fi es
 * sensible a ubicación (exige ACCESS_FINE_LOCATION + Ubicación activa);
 * ese es el tipo honesto para un FGS que escanea Wi-Fi en segundo plano.
 * Sin permiso preciso o sin Ubicación, no se arranca (fail-closed).
 *
 * START_NOT_STICKY (a propósito, igual que el Organismo): si el sistema
 * mata el proceso, el demonio muere con él y solo vuelve en el próximo
 * arranque en frío (FotoHoloCaller.init) o cambio de ruta. Un servicio
 * STICKY resucitaría un primer plano zombi con la sesión muerta.
 *
 * ARRANQUE DESDE SEGUNDO PLANO (Android 12+): arrancar un FGS desde
 * segundo plano está restringido. El camino normal es en primer plano
 * (apertura de la app / cambio de ruta con la app visible), pero
 * FotoHoloCaller también lo intenta tras reconectar el daemon. Por eso
 * start() va con runCatching: si el sistema lo rechaza se registra y se
 * reintenta en el próximo disparador; sin crash y sin regresión (el
 * sensado queda como estaba antes de la 518 hasta entonces).
 *
 * LÍMITES HONESTOS:
 * - El FGS mantiene la sesión viva; NO multiplica el límite de escaneos
 *   de Android (4/2 min, 45 s entre escaneos): la cadencia es la misma.
 * - La confianza sigue con su tope RSSI del 55% (sin CSI no se finge
 *   CSI); la notificación lo dice en cada actualización.
 * - Solo sala/bocinas 2.0+: el llamador decide; este servicio no arranca
 *   por sí solo fuera de esa puerta (además re-verifica el opt-in antes
 *   de abrir la sesión).
 */
class FotoHoloSensingService : Service() {

    companion object {
        private const val TAG = "FotoHoloSensingService"
        const val CHANNEL_ID = "ivanna_fotoholo_channel"
        /** IDs en uso: 2 y 3 (PlaybackCaptureService), 4 (BridgePlaybackService), 5 (Organismo). */
        const val NOTIFICATION_ID = 6
        const val ACTION_STOP_SENSING = "com.ivanna.omega.fotoholo.ACTION_STOP_SENSING"

        @Volatile var isRunning = false
            private set

        private val _state = MutableStateFlow<WifiSurveyUpdate?>(null)
        /** Última actualización de la sesión (null = demonio parado). La franja la observa en modo espejo. */
        val state: StateFlow<WifiSurveyUpdate?> = _state

        /** Arranca el servicio en primer plano (idempotente). */
        fun start(context: Context) {
            if (isRunning) return
            runCatching {
                val intent = Intent(context, FotoHoloSensingService::class.java)
                ContextCompat.startForegroundService(context, intent)
            }.onFailure { e ->
                Log.w(TAG, "No se pudo arrancar el demonio FotoHolo", e)
            }
        }

        /** Detiene el servicio (idempotente). */
        fun stop(context: Context) {
            if (!isRunning) return
            runCatching {
                context.stopService(Intent(context, FotoHoloSensingService::class.java))
            }.onFailure { e ->
                Log.w(TAG, "No se pudo detener el demonio FotoHolo", e)
            }
        }
    }

    private var session: WifiScanSession? = null
    @Volatile private var lastNotifiedText: String? = null

    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP_SENSING) {
            // Acción de la notificación: detiene el sensado 30 min (sin
            // revocar el consentimiento; eso sigue en la franja de la app).
            // FotoHoloCaller.noteUserStopped registra la supresión y para
            // el servicio; si solo se parara aquí, el próximo disparador
            // (ruta/reconexión) lo resucitaría de inmediato.
            runCatching { FotoHoloCaller.noteUserStopped(this) }
            stopSelf()
            return START_NOT_STICKY
        }
        // La promoción a primer plano puede ser rechazada si el servicio
        // se arrancó desde segundo plano: Android 14+ lanza
        // ForegroundServiceStartNotAllowedException para el tipo
        // location (while-in-use), mismo crash latente que el del
        // Organismo (microphone). Sin este try/catch el proceso moría
        // con FATAL EXCEPTION; con el catch, el demonio queda parado
        // hasta el próximo disparador y el proceso sigue vivo.
        try {
            startForeground(
                NOTIFICATION_ID, buildNotification("FotoHolo Wi-Fi · iniciando sensado…"),
                ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION
            )
        } catch (e: android.app.ForegroundServiceStartNotAllowedException) {
            Log.w(TAG, "Promoción a primer plano rechazada (arranque en segundo plano); demonio sin FGS hasta el próximo disparador", e)
            stopSelf()
            return START_NOT_STICKY
        } catch (e: SecurityException) {
            Log.w(TAG, "Promoción a primer plano rechazada por seguridad; demonio sin FGS hasta el próximo disparador", e)
            stopSelf()
            return START_NOT_STICKY
        }
        isRunning = true
        Log.i(TAG, "Demonio FotoHolo en primer plano (location) — el sensado Wi-Fi sigue en segundo plano")
        startSessionIfConsented()
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        runCatching { session?.stop() }
        session = null
        isRunning = false
        _state.value = null
        lastNotifiedText = null
        Log.i(TAG, "Demonio FotoHolo detenido")
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun startSessionIfConsented() {
        val optedIn = applicationContext
            .getSharedPreferences("acoustic_consent_v1", Context.MODE_PRIVATE)
            .getBoolean("wifi_sensing_opt_in", false)
        if (!optedIn) {
            Log.w(TAG, "Sin consentimiento Wi-Fi: demonio sin sesion (fail-closed)")
            stopSelf()
            return
        }
        if (session != null) return
        val s = WifiScanSession(applicationContext, ::onSurveyUpdate)
        session = s
        val started = s.start(consentGranted = true)
        if (!started) {
            Log.w(TAG, "La sesion Wi-Fi no pudo iniciarse (permiso/ubicacion); demonio sin sesion")
            stopSelf()
        }
    }

    private fun onSurveyUpdate(update: WifiSurveyUpdate) {
        _state.value = update
        val confidencePct = (update.sceneFeatures.confidence * 100).toInt()
        val level = when (update.sceneFeatures.level) {
            UniversalWifiSensingAdapter.DataLevel.CSI_VERIFIED -> "CSI verificado"
            UniversalWifiSensingAdapter.DataLevel.WIFI_METADATA_ONLY ->
                "RSSI · confianza $confidencePct% (tope 55%, sin CSI)"
            UniversalWifiSensingAdapter.DataLevel.NO_WIFI -> "sin señal Wi-Fi"
        }
        val text = "FotoHolo Wi-Fi · ${update.observations.size} observaciones · $level"
        if (text != lastNotifiedText) {
            lastNotifiedText = text
            runCatching {
                val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
                nm.notify(NOTIFICATION_ID, buildNotification(text))
            }
        }
    }

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val ch = NotificationChannel(
                CHANNEL_ID, "IVANNA FotoHolo Wi-Fi", NotificationManager.IMPORTANCE_LOW
            ).apply { setSound(null, null); enableVibration(false) }
            (getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager)
                .createNotificationChannel(ch)
        }
    }

    private fun buildNotification(text: String): Notification {
        val openApp = PendingIntent.getActivity(
            this, 0,
            Intent(this, Class.forName("com.ivanna.omega.MainActivity")),
            PendingIntent.FLAG_IMMUTABLE
        )
        val stopSensing = PendingIntent.getService(
            this, 0,
            Intent(this, FotoHoloSensingService::class.java).apply {
                action = ACTION_STOP_SENSING
            },
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setContentTitle("IVANNA OMEGA SUPREME")
            .setContentText(text)
            .setSmallIcon(R.drawable.ic_launcher_foreground)
            .setContentIntent(openApp)
            .addAction(0, "Detener sensado", stopSensing)
            .setOngoing(true)
            .build()
    }
}
