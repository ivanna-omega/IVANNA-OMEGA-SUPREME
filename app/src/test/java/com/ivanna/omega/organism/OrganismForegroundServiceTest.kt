package com.ivanna.omega.organism

import android.app.Notification
import android.app.NotificationManager
import android.app.Service
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.Shadows.shadowOf
import org.robolectric.RobolectricTestRunner

/**
 * Tests del foreground service del Organismo (v2.5.510, fix del «nada»
 * de la 509). Robolectric: lee el Manifest real y ejecuta el servicio
 * sin dispositivo.
 *
 * QUÉ CUBRE:
 *   * El servicio está declarado en el Manifest con
 *     foregroundServiceType="microphone", exported=false, y el permiso
 *     FOREGROUND_SERVICE_MICROPHONE está declarado.
 *   * onStartCommand() llama a startForeground() con una notificación
 *     ongoing (persistente) que lleva la acción «Detener organismo»,
 *     y el canal de notificación existe.
 *   * El ID de notificación no colisiona con los servicios existentes
 *     (2 y 3: PlaybackCaptureService; 4: BridgePlaybackService).
 *   * La acción de detener apaga el interruptor maestro (la preferencia
 *     organism_enabled queda en OFF, no solo se para el servicio).
 *   * P0/511 — start() es idempotente y seguro al repetirse: MainActivity
 *     .onResume() lo llama en cada vuelta a primer plano para re-asegurar
 *     el FGS tras un arranque en segundo plano denegado por Android 12+.
 *
 * QUÉ NO CUBRE (queda para la CI y para el G85):
 *   * Que OrganismController.start()/stop() arranquen/detengan el
 *     servicio: el cableado se verifica por construcción (grep, ver
 *     informe de la 510) y el arranque real del controlador exige
 *     AudioRecord + red, fuera de un unit test.
 *   * Que Android no congele el proceso ni silencie el mic con la app
 *     en segundo plano: solo lo cierra la verificación en vivo en el
 *     G85 (app en segundo plano con música sonando → las sesiones
 *     siguen llegando).
 */
@RunWith(RobolectricTestRunner::class)
class OrganismForegroundServiceTest {

    private val app: Context = ApplicationProvider.getApplicationContext()

    private fun serviceInfo(): ServiceInfo {
        val pm = app.packageManager
        return pm.getServiceInfo(
            ComponentName(app, OrganismForegroundService::class.java),
            PackageManager.GET_META_DATA
        )
    }

    @Test
    fun `servicio declarado con tipo microphone y no exportado`() {
        val info = serviceInfo()
        assertEquals(
            ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
            info.foregroundServiceType
        )
        assertFalse(info.exported)
    }

    @Test
    fun `permiso FOREGROUND_SERVICE_MICROPHONE declarado en el Manifest`() {
        val pm = app.packageManager
        val pkg = pm.getPackageInfo(app.packageName, PackageManager.GET_PERMISSIONS)
        assertTrue(
            pkg.requestedPermissions?.contains(
                "android.permission.FOREGROUND_SERVICE_MICROPHONE"
            ) == true
        )
    }

    @Test
    fun `id de notificacion sin colision con los demas servicios`() {
        assertEquals(5, OrganismForegroundService.NOTIFICATION_ID)
        assertTrue(
            OrganismForegroundService.NOTIFICATION_ID !in setOf(2, 3, 4)
        )
    }

    @Test
    fun `onStartCommand entra en primer plano con notificacion ongoing`() {
        val service = Robolectric.buildService(OrganismForegroundService::class.java)
            .create().get()
        val result = service.onStartCommand(null, 0, 0)

        assertEquals(Service.START_NOT_STICKY, result)
        val notification = shadowOf(service).lastForegroundNotification
        assertNotNull(notification)
        assertTrue(
            notification!!.flags and Notification.FLAG_ONGOING_EVENT != 0
        )
        // El canal propio existe (IMPORTANCE_LOW, sin sonido ni vibración).
        val nm = app.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        assertNotNull(nm.getNotificationChannel(OrganismForegroundService.CHANNEL_ID))
        // La notificación lleva la acción para detener el organismo.
        val titles = notification.actions?.map { it.title.toString() } ?: emptyList()
        assertTrue(titles.contains("Detener organismo"))
    }

    @Test
    fun `start es idempotente y seguro al repetirse (P0-511, re-aseguro en onResume)`() {
        // MainActivity.onResume() re-asegura el FGS en cada vuelta a primer
        // plano llamando a OrganismController.start(), que a su vez llama a
        // start() aquí. Repetirlo nunca debe lanzar ni arrancar un segundo
        // servicio: con el servicio ya vivo es no-op (isRunning), sin el
        // permiso RECORD_AUDIO es fail-closed con log, y sin FGS previo
        // intenta el arranque con runCatching. El test falla si alguna
        // llamada lanza.
        repeat(3) { OrganismForegroundService.start(app) }
    }

    @Test
    fun `accion de detener apaga el interruptor maestro`() {
        assertTrue(OrganismController.isEnabled(app))
        val service = Robolectric.buildService(OrganismForegroundService::class.java)
            .create().get()
        val stopIntent = Intent(app, OrganismForegroundService::class.java).apply {
            action = OrganismForegroundService.ACTION_STOP_ORGANISM
        }
        val result = service.onStartCommand(stopIntent, 0, 0)

        assertEquals(Service.START_NOT_STICKY, result)
        assertFalse(OrganismController.isEnabled(app))
    }

    @Test
    fun `start en segundo plano no crea servicio ni lanza`() {
        // Guarda de primer plano (fix FGS, crash del G85 tras
        // BOOT_COMPLETED): si el proceso está en segundo plano, start()
        // ni siquiera intenta el arranque — no crea servicio y no lanza.
        // Se concede RECORD_AUDIO para que el arranque llegue hasta la
        // guarda de primer plano (sin el permiso, start() retorna antes
        // y el test no ejercería la guarda). Se simula el segundo plano
        // poniendo la importance del proceso en BACKGROUND vía el shadow
        // de ActivityManager.
        org.robolectric.Shadows.shadowOf(app as android.app.Application)
            .grantPermissions(android.Manifest.permission.RECORD_AUDIO)
        val am = app.getSystemService(Context.ACTIVITY_SERVICE) as android.app.ActivityManager
        val shadowAm = org.robolectric.Shadows.shadowOf(am)
        val procState = android.app.ActivityManager.RunningAppProcessInfo()
        procState.pid = android.os.Process.myPid()
        procState.processName = app.packageName
        procState.importance = android.app.ActivityManager.RunningAppProcessInfo.IMPORTANCE_BACKGROUND
        shadowAm.setProcesses(listOf(procState))
        // El test falla si start() lanza; y no debe arrancar ningún
        // servicio (el shadow no registra ningún startForegroundService).
        OrganismForegroundService.start(app)
        assertEquals(null, shadowOf(app).nextStartedService)
    }

    @Test
    fun `onStartCommand con promocion rechazada retorna START_NOT_STICKY sin propagar`() {
        // Subclase que lanza ForegroundServiceStartNotAllowedException
        // en promoteToForeground() (como hace Android 14+ al rechazar
        // un FGS microphone arrancado desde segundo plano). El
        // onStartCommand debe tragarse la excepción, parar el servicio
        // y retornar START_NOT_STICKY sin propagarla (antes era FATAL).
        val service = Robolectric.buildService(RejectingForegroundService::class.java)
            .create().get()
        val result = service.onStartCommand(null, 0, 0)
        assertEquals(Service.START_NOT_STICKY, result)
    }

    /** Subclase de test: promoteToForeground() siempre rechazada. */
    class RejectingForegroundService : OrganismForegroundService() {
        override fun promoteToForeground() {
            throw android.app.ForegroundServiceStartNotAllowedException(
                "FGS type microphone not allowed to start from BOOT_COMPLETED (test)"
            )
        }
    }
}
