package com.ivanna.omega.demo

/**
 * DEMO (v2.5.529) — reloj de la demostración, lógica pura.
 *
 * Sin dependencias de Android: testeable en la JVM sin Robolectric.
 * La demo dura 24 horas desde el primer arranque (ver [DemoGate],
 * que guarda ese arranque, y [DemoStore]).
 *
 * Reglas (las 4 del encargo, con el reloj inyectado):
 *   sin inicio guardado  → activa, 24 h restantes
 *   inicio + 23 h        → activa, 1 h restante
 *   inicio + 24 h        → vencida
 *   inicio + 25 h        → vencida
 *
 * Las horas restantes son horas ENTERAS (suelo): a falta de 30 minutos
 * quedan 0 horas y la pantalla muestra "menos de 1 hora".
 */
object DemoClock {

    /** Una hora, en milisegundos. */
    const val HOUR_MILLIS: Long = 60L * 60L * 1000L

    /** La ventana de la demo: 24 horas exactas. */
    const val WINDOW_MILLIS: Long = 24L * HOUR_MILLIS

    /**
     * Estado de la demo en este momento.
     *
     * `firstRunMillis` null = la demo nunca se ha abierto: activa con
     * las 24 h completas (el primer arranque la registra, ver
     * [DemoGate]). Si el reloj del teléfono va hacia atrás
     * (`nowMillis` antes del inicio guardado), no se castiga al
     * usuario: se trata como demo recién empezada.
     */
    fun status(firstRunMillis: Long?, nowMillis: Long): DemoStatus {
        if (firstRunMillis == null) return DemoStatus.Active(24)
        val elapsed = nowMillis - firstRunMillis
        if (elapsed < 0) return DemoStatus.Active(24)
        if (elapsed >= WINDOW_MILLIS) return DemoStatus.Expired
        val remainingMillis = WINDOW_MILLIS - elapsed
        val hoursRemaining = (remainingMillis / HOUR_MILLIS).toInt()
        return DemoStatus.Active(hoursRemaining)
    }
}

/** Estado de la demo. */
sealed interface DemoStatus {

    /** La demo sigue viva; `hoursRemaining` son horas enteras (0..24). */
    data class Active(val hoursRemaining: Int) : DemoStatus

    /** Las 24 horas se acabaron. */
    data object Expired : DemoStatus

    /**
     * La demo venció PERO hay una licencia válida guardada: acceso
     * completo, sin bloqueo y sin tira de demo. La licencia es la
     * compra: quien la activa en demo no tiene que reinstalar nada.
     * Si el servidor luego la revoca o caduca, el estado vuelve a
     * [Expired] (la puerta vuelve a mirar el reloj).
     */
    data object Licensed : DemoStatus

    /** No es la versión demo: no hay reloj ni bloqueo que aplicar. */
    data object NotADemo : DemoStatus
}

/**
 * Texto pequeño de la pantalla principal mientras la demo está viva
 * (solo sabor demo). Función pura para poder probarla sin Compose.
 */
fun demoBannerText(status: DemoStatus.Active): String = when (status.hoursRemaining) {
    0 -> "Demo: te queda menos de 1 hora"
    1 -> "Demo: te queda 1 hora"
    else -> "Demo: te quedan ${status.hoursRemaining} horas"
}
