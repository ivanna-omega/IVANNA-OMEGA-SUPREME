package com.ivanna.omega.fotoholo

/**
 * Política pura (sin Android) del llamador FotoHolo — Vía 2, 518.
 *
 * ESPEJO: cada constante y cada fórmula de este archivo tiene su gemela en
 * `app/src/main/cpp/include/fotoholo_session_policy.hpp`. Cambiar un valor
 * aquí exige cambiarlo allá y actualizar los dos tests
 * (FotoHoloCallerPolicyTest.kt y test_fotoholo_session_policy.cpp) con los
 * mismos vectores.
 *
 * ALCANCE (orden de Esse, 518): solo sala/bocinas 2.0 en adelante (Genezi
 * 2.0+sub, sala 4.0×7.0 m, escucha a 3 m). El camino de audífonos NO se
 * toca, no se verifica ni se cambia: la puerta de ruta solo abre para
 * [SPEAKERS_20_PLUS] y el demonio no modifica ninguna ruta ni ningún DSP
 * (solo mantiene viva la sesión de sensado Wi-Fi y republica el estado
 * FotoHolo que el usuario ya eligió).
 */
enum class FotoHoloRouteKind { SPEAKERS_20_PLUS, OTHER }

object FotoHoloCallerPolicy {
    /** Tope de confianza del fallback RSSI (sin CSI). */
    const val RSSI_CONFIDENCE_CEILING: Double = 0.55
    /** Cadencia de escaneo Wi-Fi (límite Android: 4 escaneos/2 min). */
    const val SCAN_INTERVAL_MS: Long = 45_000L
    /** Edad máxima de un escaneo cacheado de Android para reutilizarlo. */
    const val CACHED_SCAN_MAX_AGE_S: Long = 120L
    /** Hasta esta edad el escaneo cacheado cuenta como "fresco". */
    const val CACHED_SCAN_FRESH_S: Long = 60L
    /** Umbrales de la política de adaptación acústica. */
    const val MIN_RADIO_CONFIDENCE: Double = 0.25
    const val MIN_MOVEMENT_INDICATOR: Double = 0.25
    /** Supresión tras medir: no volver a pedir con calibración recién hecha. */
    const val RECENT_CALIBRATION_SUPPRESS_MS: Long = 5 * 60 * 1000L
    /** Enfriamiento entre intentos de arranque del demonio. */
    const val RESTART_COOLDOWN_MS: Long = 5_000L
    /** Redes que muestra la franja de FotoHolo Wi-Fi (las de mayor RSSI). */
    const val MAX_OBSERVATIONS_SHOWN: Int = 12

    /**
     * Confianza RSSI para [matchedAps] APs emparejados entre dos escaneos.
     * Espejo exacto de UniversalWifiSensingAdapter.analyzeMetadata.
     */
    fun confidenceForMatchedAps(matchedAps: Int): Double = when {
        matchedAps <= 0 -> 0.0
        matchedAps < 4 -> 0.15
        else -> minOf(RSSI_CONFIDENCE_CEILING, 0.15 + 0.05 * matchedAps)
    }

    /** ¿Un escaneo cacheado de [ageSeconds] sigue siendo utilizable? */
    fun cachedScanUsable(ageSeconds: Long): Boolean =
        ageSeconds in 0..CACHED_SCAN_MAX_AGE_S

    /** ¿Ese escaneo cacheado cuenta como fresco? */
    fun cachedScanFresh(ageSeconds: Long): Boolean =
        ageSeconds in 0..CACHED_SCAN_FRESH_S

    /**
     * ¿La escena justifica pedir una re-medición acústica de la sala?
     * Espejo de WifiSensingUniversalAdapter.evaluate +
     * WifiAcousticAdaptationPolicy: hacen falta confianza Y movimiento por
     * encima de sus mínimos; si la calibración es reciente (< 5 min), la
     * supresión manda. Que NO haya calibración NO bloquea: la política
     * pide entonces la medición acústica INICIAL. Edad null = desconocida
     * (sin supresión).
     */
    fun sceneRequestsRemeasurement(
        confidence: Double,
        movementIndicator: Double,
        calibrationAgeMs: Long?
    ): Boolean {
        if (calibrationAgeMs != null && calibrationAgeMs in 0 until RECENT_CALIBRATION_SUPPRESS_MS) {
            return false
        }
        return confidence >= MIN_RADIO_CONFIDENCE && movementIndicator >= MIN_MOVEMENT_INDICATOR
    }

    data class StartDecision(val start: Boolean, val reason: String)

    /**
     * Puerta única de arranque del demonio de sensado. El orden de los
     * chequeos es el orden en que se reporta el motivo de bloqueo.
     * [lastStartAttemptMs] = 0 si nunca se intentó (sin enfriamiento).
     * [userStoppedUntilMs] = 0 si el usuario no lo detuvo (sin supresión).
     */
    fun shouldStartSession(
        optedIn: Boolean,
        fotoholoEnabled: Boolean,
        routeKind: FotoHoloRouteKind,
        locationGranted: Boolean,
        locationEnabled: Boolean,
        serviceRunning: Boolean,
        nowMs: Long,
        lastStartAttemptMs: Long,
        userStoppedUntilMs: Long
    ): StartDecision = when {
        !optedIn -> StartDecision(false, "sin consentimiento Wi-Fi")
        !fotoholoEnabled -> StartDecision(false, "FotoHolo apagado")
        routeKind != FotoHoloRouteKind.SPEAKERS_20_PLUS ->
            StartDecision(false, "ruta sin bocinas 2.0+ (no se arranca fuera de sala)")
        !locationGranted -> StartDecision(false, "falta permiso de ubicacion precisa")
        !locationEnabled -> StartDecision(false, "ubicacion de Android desactivada")
        serviceRunning -> StartDecision(false, "demonio ya en marcha")
        userStoppedUntilMs > nowMs ->
            StartDecision(false, "detenido por el usuario desde la notificacion")
        lastStartAttemptMs > 0L && nowMs - lastStartAttemptMs < RESTART_COOLDOWN_MS ->
            StartDecision(false, "enfriamiento entre intentos de arranque")
        else -> StartDecision(true, "sala 2.0+ con FotoHolo y consentimiento Wi-Fi")
    }

    /**
     * ¿Hay que parar el demonio? Se para cuando deja de haber sala 2.0+,
     * se revoca el consentimiento o se apaga FotoHolo. No se para por
     * Bluetooth ambiguo por sí solo: eso ya lo cubre el cambio de ruta
     * (BLUETOOTH es OTHER y dispara esta misma parada).
     */
    fun shouldStopSession(
        optedIn: Boolean,
        fotoholoEnabled: Boolean,
        routeKind: FotoHoloRouteKind
    ): Boolean = !optedIn || !fotoholoEnabled || routeKind != FotoHoloRouteKind.SPEAKERS_20_PLUS
}
