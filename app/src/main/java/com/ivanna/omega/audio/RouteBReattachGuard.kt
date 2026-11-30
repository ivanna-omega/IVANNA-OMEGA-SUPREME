/*
 * © 2026 Luis Uriel Pimentel Pérez — IVANNA N-P-E
 * RouteBReattachGuard.kt — Guardas de re-attach de Ruta B (F5, v2.5.512, Lote 7).
 *
 * Puro y determinista para poder probarlo en host (JVM/Robolectric, sin
 * Android): ninguna de estas funciones toca binder, sockets ni hilos.
 *
 * PROBLEMA (P5, verificado): Qobuz rota la sesión de audio por pista
 * (1697→1969) y el re-enganche vive solo en el proceso de la app
 * (watchdog ivanna-fx-watchdog, ciclo 3 s). Sin FGS que ancle el proceso,
 * Android lo congela en segundo plano (CEM) y el watchdog se detiene; el
 * backoff de attach (tope 30 s) se heredaba del session ID anterior y la
 * guarda de huérfano (60 s) solo se disparaba en el huérfano congelado.
 *
 * ESTE ARCHIVO CUBRE TRES COSAS, Y SOLO TRES:
 *   1. Validación de sesión viva (F5b): la sesión descubierta por el
 *      daemon debe ser la ACTUAL y ACTIVA antes de re-enganchar — nunca
 *      un ID antiguo ni una sesión stale. La identidad es paquete/UID/
 *      sessionId/generación (epoch del daemon), no el session ID solo.
 *   2. Sesión recién descubierta (F5c): rotación por pista = reintento
 *      inmediato en el siguiente ciclo de 3 s, sin heredar el backoff
 *      del session ID anterior. El tope de 30 s se mantiene SOLO para
 *      sesiones que fallan repetidamente.
 *   3. Guardas anti-loop (condición 4 del consejo, Rol 3, OBLIGATORIAS):
 *      el re-attach agresivo NO debe convertir el watchdog en un bucle
 *      de attach/detach que sature el binder. Topes (valores del consejo
 *      + topes existentes del código, documentados abajo):
 *        - 1 attach por sesión por ciclo (máximo).
 *        - Tope global 2 attaches por ciclo de 3 s en toda la Ruta B
 *          (el consejo fija "1-2 attaches por 3 s"; se usa el tope
 *          superior, 2, porque en un mismo ciclo pueden coincidir el
 *          attach a la sesión descubierta y el reintento de otra
 *          sesión viva sin efecto; 1 sería el tope si solo hubiera
 *          una sesión viva, que es el caso habitual).
 *        - Corte duro (circuit breaker) por N=3 fallos consecutivos
 *          por la misma sesión/paquete — N es el tope existente de 3
 *          intentos del doctor (RouteBDoctor.MAX_REPAIR_ATTEMPTS), no
 *          un umbral inventado — con apertura de 60 s (el cooldown
 *          existente del doctor, REPAIR_COOLDOWN_MS).
 *        - Se conservan los topes existentes: backoff 30 s
 *          (OmegaAttachBackoff), cooldown del doctor 60 s y guarda
 *          de huérfano 60 s (ORPHAN_GUARD_TIMEOUT_MS).
 *
 * DECISIÓN DOCUMENTADA (paquete): la validación NO exige que el paquete
 * descubierto "huela a música" (packageLooksLikeMusic): la lista de
 * indicios no cubre todos los reproductores reales (p. ej. Amazon Music
 * es com.amazon.mp3, sin "music"/"audio" en el nombre) y el daemon ya
 * filtra la sesión de música en selectMusicSessionId. El mismatch de
 * paquete se detecta por la vía existente — sesión rancia
 * (isStaleDiscoveredSession: foreground de música ≠ paquete descubierto)
 * — no por un gate de hints aquí. Un paquete desconocido ("") es el
 * daemon viejo: no bloquea (fail-open documentado, como antes).
 *
 * DECISIÓN DOCUMENTADA (generación): discoveredSessionGen es el epoch
 * del descubrimiento (incrementa solo cuando la sesión descubierta
 * cambia). Un gen MENOR que el anterior con gen > 0 indica dato stale
 * (p. ej. el daemon reinició y su contador volvió a empezar): se
 * rechaza ese ciclo. Como lastDiscoveredGen se actualiza con cada
 * evidencia, un reinicio del daemon retrasa el attach UN ciclo (3 s)
 * como mucho; nunca lo bloquea. gen == 0 es el daemon viejo sin el
 * campo: se admite (no se puede validar epoch sin dato).
 */
package com.ivanna.omega.audio

// ── Topes anti-loop (F5, condición 4 del consejo) ────────────────────────────

/** Máximo de attaches por ciclo de watchdog (3 s) en toda la Ruta B (consejo: 1-2). */
internal const val ROUTE_B_MAX_ATTACHES_PER_CYCLE: Int = 2

/** Máximo de attaches a la MISMA sesión en un ciclo (consejo: 1). */
internal const val ROUTE_B_MAX_ATTACHES_PER_SESSION_PER_CYCLE: Int = 1

/**
 * Fallos consecutivos de attach a la misma sesión que abren el circuito
 * (consejo: "corte duro por N fallos consecutivos"; N = tope existente
 * de 3 intentos del doctor, RouteBDoctor.MAX_REPAIR_ATTEMPTS).
 */
internal const val ROUTE_B_MAX_CONSECUTIVE_ATTACH_FAILURES: Int = 3

/**
 * Tiempo que el circuito permanece abierto tras N fallos consecutivos
 * (cooldown existente del doctor, RouteBDoctor.REPAIR_COOLDOWN_MS).
 */
internal const val ROUTE_B_ATTACH_CIRCUIT_OPEN_MS: Long = 60_000L

/**
 * Guarda anti-loop del re-attach de Ruta B (F5, Rol 3).
 *
 * Un solo coordinador (IvannaGlobalEffectManager) la posee; el ciclo del
 * watchdog la abre con [beginCycle] al empezar cada pase de 3 s y cada
 * intento real de creación de efecto pasa por [tryReserveAttach] ANTES
 * de tocar el binder. Sin reserva no hay attach: así ni el camino de
 * sesión descubierta ni el reintento de sesiones vivas ni el doctor
 * pueden convertir el ciclo en un bucle de attach/detach.
 *
 * El circuit breaker es por sesión: una sesión que falla 3 veces seguidas
 * deja de intentarse 60 s (mientras la música siga en esa sesión, el
 * backoff de 30 s ya la espaciaba; el circuito la CORTA). Una sesión
 * NUEVA (rotación por pista) no hereda el circuito de la anterior: el
 * manager limpia el estado de la sesión nueva al descubrirla (F5c).
 */
internal class RouteBAttachGuard {
    private var attachesThisCycle: Int = 0
    private val attachedSessionsThisCycle: MutableSet<Int> = mutableSetOf()
    private val consecutiveFailures: MutableMap<Int, Int> = mutableMapOf()
    private val circuitOpenUntilMs: MutableMap<Int, Long> = mutableMapOf()

    /** Abre un ciclo nuevo: resetea los contadores por ciclo (no los fallos ni los circuitos). */
    @Synchronized
    fun beginCycle(@Suppress("UNUSED_PARAMETER") nowMs: Long) {
        attachesThisCycle = 0
        attachedSessionsThisCycle.clear()
    }

    /** Attaches reservados en el ciclo actual (para tests/telemetría). */
    @get:Synchronized
    val reservedThisCycle: Int
        get() = attachesThisCycle

    /** Fallos consecutivos acumulados para una sesión (para tests/telemetría). */
    @Synchronized
    fun consecutiveFailures(sessionId: Int): Int = consecutiveFailures[sessionId] ?: 0

    /** ¿Está abierto el circuito para esta sesión (corte duro tras N fallos)? */
    @Synchronized
    fun isCircuitOpen(sessionId: Int, nowMs: Long): Boolean {
        val until = circuitOpenUntilMs[sessionId] ?: return false
        if (nowMs >= until) {
            // Circuito expirado: se cierra y los fallos se resetean para
            // que la sesión pueda reintentarse limpia (no hereda el
            // historial: el próximo fallo vuelve a contar desde 1).
            circuitOpenUntilMs.remove(sessionId)
            consecutiveFailures.remove(sessionId)
            return false
        }
        return true
    }

    /**
     * Reserva un attach para [sessionId] en el ciclo actual.
     * false = no se puede intentar ahora (tope por sesión, tope global o
     * circuito abierto). El llamador NO debe tocar el binder en ese caso.
     */
    @Synchronized
    fun tryReserveAttach(sessionId: Int, nowMs: Long): Boolean {
        if (!isUsableSessionId(sessionId)) return false
        if (isCircuitOpen(sessionId, nowMs)) return false
        if (attachedSessionsThisCycle.contains(sessionId)) return false
        if (attachesThisCycle >= ROUTE_B_MAX_ATTACHES_PER_CYCLE) return false
        attachedSessionsThisCycle.add(sessionId)
        attachesThisCycle++
        return true
    }

    /** Un attach tuvo éxito: la sesión queda limpia (fallos y circuito reseteados). */
    @Synchronized
    fun noteAttachSuccess(sessionId: Int) {
        consecutiveFailures.remove(sessionId)
        circuitOpenUntilMs.remove(sessionId)
    }

    /**
     * Un attach falló: acumula el fallo; al llegar a
     * [ROUTE_B_MAX_CONSECUTIVE_ATTACH_FAILURES] abre el circuito 60 s.
     * @return true si este fallo ABRIÓ el circuito (corte duro), false si no.
     */
    @Synchronized
    fun noteAttachFailure(sessionId: Int, nowMs: Long): Boolean {
        val failures = (consecutiveFailures[sessionId] ?: 0) + 1
        consecutiveFailures[sessionId] = failures
        if (failures < ROUTE_B_MAX_CONSECUTIVE_ATTACH_FAILURES) return false
        circuitOpenUntilMs[sessionId] = nowMs + ROUTE_B_ATTACH_CIRCUIT_OPEN_MS
        return true
    }

    /** Limpia todo el estado de una sesión (rotación: la nueva no hereda fallos ni circuito). */
    @Synchronized
    fun clearSession(sessionId: Int) {
        consecutiveFailures.remove(sessionId)
        circuitOpenUntilMs.remove(sessionId)
        attachedSessionsThisCycle.remove(sessionId)
    }

    /** Limpia todo el estado (teardown de Ruta B: el selector desmonta y el próximo arranque es limpio). */
    @Synchronized
    fun reset() {
        attachesThisCycle = 0
        attachedSessionsThisCycle.clear()
        consecutiveFailures.clear()
        circuitOpenUntilMs.clear()
    }
}

// ── Validación de sesión viva (F5b) ──────────────────────────────────────────

/**
 * ¿Es la sesión descubierta la ACTUAL y ACTIVA (paquete/UID/sessionId/
 * epoch vigentes)? Nunca un ID antiguo ni una sesión stale.
 *
 *   - sessionId inutilizable (<= 0): no.
 *   - Sesión rancia (isStaleDiscoveredSession: el daemon aún publica la
 *     sesión de la app de fondo mientras otra app de música está en
 *     foreground): no.
 *   - Generación que retrocede (gen > 0 y menor que la anterior con la
 *     anterior > 0): dato stale (daemon reiniciado); no este ciclo — el
 *     siguiente ciclo ya trae la generación nueva como línea base y
 *     pasa (retraso máximo 3 s, nunca bloqueo).
 *   - gen == 0 o sin generación anterior: daemon viejo sin el campo;
 *     no se puede validar epoch, se admite (fail-open documentado).
 *   - Paquete desconocido (""): daemon viejo; no bloquea.
 *
 * La música en pausa NO invalida la sesión: acoplarse en pausa es
 * válido (el bucle de huérfano ya distingue pausa de orfandad con
 * isMusicActive); lo que se valida aquí es identidad/actualidad, no
 * que esté sonando en este instante.
 */
internal fun isLiveDiscoveredSession(
    discoveredSessionId: Int,
    discoveredSessionGen: Long,
    lastDiscoveredGen: Long,
    discoveredPackage: String,
    foregroundPackage: String
): Boolean {
    if (!isUsableSessionId(discoveredSessionId)) return false
    if (isStaleDiscoveredSession(foregroundPackage, discoveredPackage)) return false
    if (discoveredSessionGen > 0L && lastDiscoveredGen > 0L &&
        discoveredSessionGen < lastDiscoveredGen) return false
    return true
}

/**
 * ¿Es una sesión RECIÉN descubierta (rotación por pista, F5c)?
 * Sí si el session ID cambió respecto al anterior, o si el ID es el
 * mismo pero la generación del daemon cambió (Qobuz reutiliza el ID al
 * reabrir el player en la misma pista: el epoch es lo que delata la
 * rotación). Una sesión recién descubierta entra con reintento
 * inmediato en el siguiente ciclo de 3 s, sin esperar el backoff
 * heredado del session ID anterior (tope 30 s solo para fallos
 * repetidos de la MISMA sesión).
 */
internal fun isFreshDiscoveredSession(
    discoveredSessionId: Int,
    discoveredSessionGen: Long,
    lastDiscoveredSessionId: Int,
    lastDiscoveredGen: Long
): Boolean {
    if (!isUsableSessionId(discoveredSessionId)) return false
    if (discoveredSessionId != lastDiscoveredSessionId) return true
    return discoveredSessionGen > 0L && lastDiscoveredGen > 0L &&
        discoveredSessionGen != lastDiscoveredGen
}

/**
 * ¿Rotó la sesión mientras el efecto sigue acoplado a la vieja (F5b,
 * disparo del doctor en la rotación por pista, no solo en el huérfano
 * congelado)? El doctor (runRouteBDoctorCycle) suelta la sesión vieja
 * cuando esto es true: retenerla ocupa la cadena sin procesar y el
 * próximo ciclo re-acopla la viva con reintento inmediato (F5c).
 */
internal fun isSessionRotated(attachedSessionId: Int, discoveredSessionId: Int): Boolean =
    attachedSessionId > 0 && discoveredSessionId > 0 &&
        attachedSessionId != discoveredSessionId
