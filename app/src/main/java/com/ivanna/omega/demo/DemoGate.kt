package com.ivanna.omega.demo

import android.content.Context
import com.ivanna.omega.BuildConfig

/**
 * DEMO (v2.5.529) — la puerta de la demostración.
 *
 * Junta el sabor ([BuildConfig.IS_DEMO]), el inicio guardado
 * ([DemoStore]) y el reloj ([DemoClock]):
 *
 *   sabor full  → [DemoStatus.NotADemo] SIEMPRE: nunca se bloquea,
 *                 aunque en el teléfono queden datos de una demo
 *                 anterior (al instalar la versión completa encima
 *                 de la demo, la llave de licencia guardada y todo
 *                 lo demás sobreviven: mismo applicationId).
 *   sabor demo  → el primer arranque guarda la hora y a partir de
 *                 ahí corren las 24 horas.
 *   licencia válida → [DemoStatus.Licensed]: la compra levanta el
 *                 bloqueo sin reinstalar. Se mira el estado guardado
 *                 de la licencia (caché VALID / VALID_OFFLINE, sin
 *                 red): si el servidor luego la revoca o caduca, el
 *                 bloqueo vuelve.
 *
 * La comprobación se hace en cada arranque y en cada vuelta a primer
 * plano (MainActivity + OmegaApp). El bloqueo sobrevive a reinicios
 * del proceso porque el inicio vive en SharedPreferences, no en
 * memoria.
 *
 * Sin fail-open: cuando la demo está vencida, el estado es [DemoStatus.Expired]
 * y MainActivity NO enciende el audio. Que se acabe es el punto.
 *
 * LIMITACIÓN HONESTA v1 (ver [DemoStore]): borrar los datos de la app
 * reinicia la demo. No hay anti-trampas en v1.
 */
class DemoGate(
    private val isDemo: Boolean,
    private val store: DemoStore,
    private val nowMillis: () -> Long = { System.currentTimeMillis() },
    /**
     * true si hay una licencia válida guardada (estado en caché
     * VALID o VALID_OFFLINE, sin red). Por defecto false (tests
     * puros y sabor full). La app lo conecta a LicenseManager.
     */
    private val hasValidLicense: () -> Boolean = { false },
) {
    companion object {
        /** Entrada para la app: sabor desde BuildConfig, datos del teléfono. */
        fun fromContext(context: Context): DemoGate =
            DemoGate(
                isDemo = BuildConfig.IS_DEMO,
                store = SharedPreferencesDemoStore(context.applicationContext),
                hasValidLicense = {
                    runCatching {
                        com.ivanna.omega.licensing.LicenseManager(
                            context.applicationContext,
                        ).currentState().hasFullAccess
                    }.getOrDefault(false)
                },
            )
    }

    /**
     * Estado actual. En demo, el primer arranque queda registrado
     * aquí (solo si no había ninguno guardado: nunca se reescribe).
     * Si el reloj dice vencida pero hay licencia válida, el estado
     * es [DemoStatus.Licensed] (desbloqueada por la compra).
     */
    fun status(): DemoStatus {
        if (!isDemo) return DemoStatus.NotADemo
        val now = nowMillis()
        val firstRun = store.getFirstRunMillis()
        if (firstRun == null) {
            store.setFirstRunMillis(now)
            return DemoStatus.Active(24)
        }
        val clock = DemoClock.status(firstRun, now)
        if (clock is DemoStatus.Expired && hasValidLicense()) {
            return DemoStatus.Licensed
        }
        return clock
    }

    /** true solo en el sabor demo Y con las 24 horas ya cumplidas. */
    fun isExpired(): Boolean = status() is DemoStatus.Expired

    /**
     * Mirada sin escribir: true solo si YA hay un inicio guardado,
     * el reloj dice vencida y no hay licencia válida. NO registra
     * el primer arranque (para no echar a andar el reloj de 24 h
     * desde un arranque en segundo plano, p. ej. el restore de
     * boot). Para el receptor de boot.
     */
    fun peekExpired(): Boolean {
        if (!isDemo) return false
        val firstRun = store.getFirstRunMillis() ?: return false
        if (DemoClock.status(firstRun, nowMillis()) !is DemoStatus.Expired) return false
        return !hasValidLicense()
    }
}
