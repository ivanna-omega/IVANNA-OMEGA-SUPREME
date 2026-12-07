// AcousticEnergyFlux.hpp — PHA-6 V2 Holografía Causal Resonante, LEY IV (LCFE).
//
// Ley de Coherencia del Flujo de Energía (§2 LCFE, spec V2):
//   E_ac   = |p|²/(4 ρ₀ c²) + ρ₀ |v|²/4          densidad media de energía
//   I_ac   = (1/2)·Re{p·v*}                     intensidad activa media
//   I_reac = (1/2)·Im{p·v*}                     intensidad reactiva media
//   F_ac   = |I_ac| / (c·E_ac + ε), recortado a [0, 1]
//
// 2.5.531 (control 03, ORBIT): la confianza de flujo (fluxConfidence,
// mismo umbral 0.65) es UNA de las dos entradas de la «confianza de
// trayectoria» que abre ORBIT. La otra es la fiabilidad de frontera del
// atlas (β_R: trayectorias tempranas medidas, ponderadas por energía y
// por fiabilidad de retardo/fase). aggregateTrajectoryConfidence()
// las junta en UN solo número (ver abajo): sin trayectorias medidas
// vale 0 — el barrido (frente 10) es quien llena el atlas; sin sensor
// de intensidad no hay flujo y la confianza es β_R sola. El daemon la
// publica por GET_HCR_STATUS y la app la consume (ya no manda 0 fijo).
//
// Convención: fasores de amplitud PICO con dependencia temporal e^{+iωt}
// (la misma que usa el spec §2). p es presión compleja [Pa]; v es velocidad
// de partícula compleja [m/s] por eje (x lateral, y frontal, z vertical,
// mismo marco que PortalTypes: origen en el punto de escucha).
//
// REGLA DURA (§2 "LÍMITE DE SENSADO", V2.1 M2): sin datos de v, LCFE
// permanece APAGADA. Un solo micrófono mide presión, no v. NUNCA se
// "calcula" v desde el RMS ni se inventa un vector de energía: hacen falta
// sonda P-U calibrada, array de micrófonos sincronizados o malla de presión
// con gradiente (y aun así con incertidumbre explícita). En N0–N2 el flujo
// es 0: fluxUnavailable() lo declara (available=false) y flowEnabled()
// lo bloquea. La función fluxFromPV() solo se llama con v MEDIDA.
//
// API:
//   fluxFromPV(p, v[, rho0, c]) -> AcousticFlux { I_ac, I_reac, E_ac, F_ac }
//   fluxUnavailable()           -> AcousticFlux con available=false, todo 0
//   isObservable(fluxConfidence) -> fluxConfidence >= 0.65 (umbral §7.08)
//   flowEnabled(profileLevel, fluxConfidence) -> N3+ y observable
//
// RT: funciones puras, sin alloc/lock/IO/JNI. Entradas no finitas o
// parámetros no físicos (rho0/c <= 0 o no finitos) => resultado fail-closed:
// available=false, todo cero finito, nunca NaN/Inf hacia fuera.

#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <cstdint>

#include "BoundaryMemoryAtlas.hpp"  // 2.5.531: aggregateTrajectoryConfidence()
#include "PortalHcrTypes.hpp"  // portal::hcr, kHcrReachabilityThreshold

namespace portal::hcr {

// ── Constantes físicas (aire, 20 °C, 1 atm) ────────────────────────────────
inline constexpr double kHcrAirDensityKgM3 = 1.204;   // ρ₀ [kg/m³]
inline constexpr double kHcrSpeedOfSoundMs = 343.0;   // c [m/s]
inline constexpr double kHcrFluxEpsilon = 1e-12;      // ε del denominador de F_ac

// Umbral de confianza de flujo: el mismo 0.65 de alcanzabilidad (§7.08) y
// del gate de ORBIT (M7). Por debajo, v no se considera observable.
inline constexpr float kHcrFluxConfidenceThreshold = kHcrReachabilityThreshold;
// Nivel de perfil mínimo para flujo: N3 (modelo modal observable, §5.3/M2).
inline constexpr uint32_t kHcrFluxMinProfileLevel =
    static_cast<uint32_t>(HcrProfileLevel::kN3);

// ── Resultado ─────────────────────────────────────────────────────────────
struct AcousticFlux {
    std::array<double, 3> activeIntensityWm2{};    // I_ac por eje [W/m²]
    std::array<double, 3> reactiveIntensityWm2{};  // I_reac por eje [W/m²]
    double energyDensityJm3 = 0.0;                 // E_ac [J/m³]
    double flowIndex = 0.0;                        // F_ac en [0, 1]
    bool available = false;  // false = sin datos de v: LCFE APAGADA, no estimar
};

// Flujo a partir de fasores p/v MEDIDOS. available=true solo si todas las
// entradas y parámetros son finitos y físicos; si no, fail-closed
// (available=false, ceros). F_ac se recorta a [0, 1] como exige el spec.
[[nodiscard]] AcousticFlux fluxFromPV(
    std::complex<double> p, const std::array<std::complex<double>, 3>& v,
    double rho0 = kHcrAirDensityKgM3, double c = kHcrSpeedOfSoundMs) noexcept;

// Sin datos de v: LCFE apagada. NO estima nada; el llamador debe usar solo
// presión/retardo/energía medida y flujo = 0.
[[nodiscard]] AcousticFlux fluxUnavailable() noexcept;

// ¿Es v observable con esta confianza de flujo? confidence en [0, 1];
// NaN/Inf o fuera de rango => false.
[[nodiscard]] inline bool isObservable(float fluxConfidence) noexcept {
    return fluxConfidence >= kHcrFluxConfidenceThreshold &&
           fluxConfidence <= 1.0f;
}

// Gate de activación de LCFE en la 520: N3+ Y confianza suficiente.
// N0–N2 => false aunque la confianza sea 1: sin malla/sensor no hay flujo.
[[nodiscard]] inline bool flowEnabled(uint32_t profileLevel,
                                      float fluxConfidence) noexcept {
    return profileLevel >= kHcrFluxMinProfileLevel && isObservable(fluxConfidence);
}

// ── Confianza de trayectoria (2.5.531, control 03 / ORBIT, M7) ───────────
// Junta en UN solo número las dos confianzas que el motor ya calcula:
//   · β_R del atlas (BoundaryMemoryAtlas::boundaryReliability): las
//     trayectorias tempranas MEDIDAS, ponderadas por energía y por su
//     fiabilidad de retardo/fase (r_q). Sin trayectorias medidas (atlas
//     vacío o sin energía) vale 0 exacto: no hay nada de lo que estar
//     seguro y ORBIT sigue bloqueado.
//   · fluxConfidence: la confianza del flujo de energía (mismo umbral
//     0.65, isObservable). Solo existe con sensor de intensidad medido
//     (N3); `fluxAvailable=false` en N0–N2 dice que no hay flujo que
//     aportar y la confianza es β_R sola.
// Regla fail-closed: con flujo disponible, la confianza es el MÍNIMO de
// las dos — ORBIT exige que AMBAS estén por encima de 0.65 (una
// trayectoria fiable con flujo no observable no abre ORBIT, ni al
// revés). Sin flujo, es β_R. El resultado está en [0, 1]; NaN/Inf o
// fuera de rango en fluxConfidence ⇒ 0 en esa pata (mínimo con β_R).
// Seam de publicación: quien cargue el perfil medido (el barrido del
// frente 10 llena el atlas; el perfil trae fluxConfidence) llama aquí
// y entrega el número a setHcrProfile()/GET_HCR_STATUS. Hoy el atlas
// no tiene dueño en producción (solo tests): hasta que el frente 10 lo
// llene, esta función devuelve 0 — correcto, no un 0 inventado.
[[nodiscard]] inline float aggregateTrajectoryConfidence(
    const BoundaryMemoryAtlas& atlas, float fluxConfidence,
    bool fluxAvailable) noexcept {
    if (atlas.empty()) return 0.0f;
    const float beta = atlas.boundaryReliability();
    if (!fluxAvailable) return beta;
    float fc = 0.0f;
    if (std::isfinite(fluxConfidence))
        fc = fluxConfidence < 0.0f ? 0.0f : (fluxConfidence > 1.0f ? 1.0f : fluxConfidence);
    return beta < fc ? beta : fc;
}

}  // namespace portal::hcr
