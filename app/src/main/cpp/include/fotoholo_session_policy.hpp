// © 2026 GORE TNS — IVANNA OMEGA SUPREME. All rights reserved.
//
// fotoholo_session_policy.hpp — Contrato numérico del sensado Wi-Fi FotoHolo.
//
// ESPEJO: cada constante y cada fórmula de este archivo tiene su gemela en
// `app/src/main/java/com/ivanna/omega/fotoholo/FotoHoloCallerPolicy.kt`.
// Cambiar un valor aquí exige cambiarlo allá y actualizar los dos tests
// (test_fotoholo_session_policy.cpp y FotoHoloCallerPolicyTest.kt) con los
// mismos vectores. La divergencia silenciosa entre ambos lados es el
// defecto que este archivo existe para impedir.
//
// LÍMITES HONESTOS (no se negocian en este archivo):
// - Sin CSI, la confianza es solo conteo de APs emparejados entre escaneos
//   y se capa en 0.55 por diseño. 45-55% es el rango NORMAL con 6-8+ APs.
// - RSSI es metadato de señal, no CSI: nunca estima personas, anatomía,
//   distancia exacta ni plano de habitación.
// - La sala de referencia es la del Genezi 2.0+sub (4.0 x 7.0 m, escucha
//   a 3 m). El camino de audífonos no se toca, no se verifica ni se cambia.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ivanna::fotoholo {

// Tope de confianza del fallback RSSI (sin CSI). Ver
// UniversalWifiSensingAdapter.RSSI_CONFIDENCE_CEILING (Kotlin).
inline constexpr double kRssiConfidenceCeiling = 0.55;

// Cadencia de escaneo Wi-Fi (Android limita a 4 escaneos/2 min en primer
// plano; el demonio en segundo plano NO multiplica ese límite: solo
// mantiene la sesión viva entre escaneos).
inline constexpr std::int64_t kScanIntervalMs = 45'000;

// Edad máxima de un escaneo cacheado de Android para reutilizarlo.
inline constexpr std::int64_t kCachedScanMaxAgeS = 120;
// Hasta esta edad el escaneo cacheado cuenta como "fresco".
inline constexpr std::int64_t kCachedScanFreshS = 60;

// Umbrales de la política de adaptación acústica: por debajo de estos
// valores el cambio de señal NO pide re-medición de la sala.
inline constexpr double kMinRadioConfidence = 0.25;
inline constexpr double kMinMovementIndicator = 0.25;

// Supresión tras medir: con una calibración acústica más reciente que
// esto, un cambio de señal no vuelve a pedir medición.
inline constexpr std::int64_t kRecentCalibrationSuppressMs = 5 * 60 * 1000;

// Enfriamiento entre intentos de arranque del demonio (evita reintentos
// en bucle si el sistema rechaza el foreground service).
inline constexpr std::int64_t kRestartCooldownMs = 5'000;

// Redes que muestra la franja de FotoHolo Wi-Fi (las de mayor RSSI).
inline constexpr std::size_t kMaxObservationsShown = 12;

// Confianza RSSI para `matchedAps` APs emparejados entre dos escaneos.
// Espejo exacto de UniversalWifiSensingAdapter.analyzeMetadata:
//   0 APs -> 0.0 (sin referencia); 1..3 -> 0.15; >= 4 ->
//   min(0.55, 0.15 + 0.05 * n). Nunca supera el techo RSSI.
inline double confidenceForMatchedAps(int matchedAps) noexcept {
    if (matchedAps <= 0) return 0.0;
    if (matchedAps < 4) return 0.15;
    const double c = 0.15 + 0.05 * static_cast<double>(matchedAps);
    return c < kRssiConfidenceCeiling ? c : kRssiConfidenceCeiling;
}

// ¿Un escaneo cacheado de `ageSeconds` sigue siendo utilizable?
inline bool cachedScanUsable(std::int64_t ageSeconds) noexcept {
    return ageSeconds >= 0 && ageSeconds <= kCachedScanMaxAgeS;
}

// ¿Ese escaneo cacheado cuenta como fresco?
inline bool cachedScanFresh(std::int64_t ageSeconds) noexcept {
    return ageSeconds >= 0 && ageSeconds <= kCachedScanFreshS;
}

// ¿La escena justifica pedir una re-medición acústica de la sala?
// Espejo de WifiSensingUniversalAdapter.evaluate + WifiAcousticAdaptationPolicy:
// hacen falta confianza Y movimiento por encima de sus mínimos; si la
// calibración es reciente (< 5 min), la supresión manda aunque la señal
// haya cambiado. Que NO haya calibración NO bloquea: la política pide
// entonces la medición acústica INICIAL ("solicitar medición acústica
// inicial"). `calibrationAgeMs < 0` = edad desconocida (sin supresión).
inline bool sceneRequestsRemeasurement(double confidence, double movementIndicator,
                                       std::int64_t calibrationAgeMs) noexcept {
    if (calibrationAgeMs >= 0 && calibrationAgeMs < kRecentCalibrationSuppressMs) {
        return false;
    }
    return confidence >= kMinRadioConfidence &&
           movementIndicator >= kMinMovementIndicator;
}

}  // namespace ivanna::fotoholo
