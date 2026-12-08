// PortalHcrTypes.hpp — PHA-6 V2 Holografía Causal Resonante (spec §9.1, §9.2).
//
// PASO 1 (§17): tipos, snapshot versionado propio y plan N0 activo.
// Fuente de verdad: PHA-6 V2 + mejoras V2.1 (M1–M8), orden de Esse 2026-12-03
// 06:44 CST: la V2 REEMPLAZA a la v1.0 para la 520 y el portal queda ACTIVO
// para altavoces 2.0 (su Genezi), bien cableado. El spec dice OFF por defecto;
// LA ORDEN DE ESSE MANDA (M2/M8).
//
// Decisiones fijadas (V2.1 M3): NO se toca OmegaDspSnapshot v1 (version == 1).
// HCR viaja en HcrSnapshotV2 propio (schemaVersion 1) con handshake propio:
// Route B lo lee solo si productor y consumidor coinciden; si discrepan,
// HCR OFF y la ruta legacy sigue intacta (T029/T038).
//
// Adaptación del contrato propuesto (§9.2): el namespace del spec es
// ivanna::portal::hcr; el repo usa portal:: (v1.0), así que es portal::hcr.
// Los tipos que cruzan proceso/hilo son POD de ancho fijo, sin bool nativo,
// sin punteros, sin std::string. RT: sin alloc/lock/IO/JNI en process().

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include "../PortalTypes.hpp"  // portal::PortalLayout / SpeakerPosition (reuso v1.0)

namespace portal::hcr {

// ── Versiones y constantes duras ─────────────────────────────────────────────
inline constexpr uint32_t kHcrSchemaVersion = 1;    // HcrControlsV2 / HcrSnapshotV2
inline constexpr uint32_t kHcrMaxModes = 16;        // modos del modelo modal (§6.3: 6–16)
inline constexpr uint32_t kHcrMaxInputs = 8;        // entradas físicas (2 en 2.0)
inline constexpr uint32_t kHcrMaxFirTaps = 64;      // FIR causal 2×2, plan N0
inline constexpr uint32_t kHcrExperimental = 1;     // build 520 experimental (M8)
inline constexpr float kHcrReachabilityThreshold = 0.65f;  // §7.08 / M2
inline constexpr float kHcrN0Mix = 0.35f;           // mezcla HCR inicial N0 (M2)
inline constexpr float kHcrOrbitMinTrajectoryConfidence = 0.65f;  // M7
inline constexpr uint32_t kHcrOrbitMinProfileLevel = 2;           // M7: N2

// ── Tope APROX para curvatura/flujo (2.5.528 ítem 1, orden de Esse
// 2026-12-05) ─────────────────────────────────────────────────────────────
// Con perfil APROX N2 la curvatura/flujo son ESTIMADOS (modelo
// image-source, sin malla medida ni sensor de intensidad), así que no
// viajan en 0..100 libres: el tope es 50. Justificación: (1) acota la
// modulación del plan a un rango sutil — tap retardado ≤ 0.5·0.10·0.83
// ≈ 0.042 (con peso 100; 0.0083 con el peso neutro 20), crossfeed ≤
// 0.5·0.20·0.47·1.5 ≈ 0.070, ganancia de mezcla ≤ 1+0.5·0.5·1·0.83 ≈
// 1.21 —, nunca dominante; (2) deja el 50..100 para un futuro N3 MEDIDO; (3) el slider sigue siendo útil en todo su
// rango efectivo. El tope vive aquí (fuente única) y lo aplican el
// sanitize nativo y su espejo Kotlin (PortalControlCard.kt).
inline constexpr float kAproxWavefrontCurvatureCap = 50.0f;
inline constexpr float kAproxEnergyFlowCap = 50.0f;

// Magic "HCR2" como bytes: 'H' 'C' 'R' '2' en orden de memoria.
inline constexpr uint32_t kHcrSnapshotMagic =
    (static_cast<uint32_t>('2') << 24) | (static_cast<uint32_t>('R') << 16) |
    (static_cast<uint32_t>('C') << 8) | static_cast<uint32_t>('H');

// ── Layout / modo / nivel de perfil (§7, §9.2; uint32_t, sin bool) ──────────
enum class HcrLayout : uint32_t {
    kAuto = 0,
    kStereo2_0 = 1,
    kStereo2_1 = 2,
    kSurround5_1 = 3,
    kSurround7_1 = 4,
    kImmersive7_1_4 = 5,
    kArrayN = 6,
};

enum class HcrMode : uint32_t {
    kReference = 0,
    kFocus = 1,
    kHalo = 2,
    kOrbit = 3,  // GATED: confianza de trayectoria + N2 (M7)
    kImpact = 4,
    kCinema = 5,
    kLiveArray = 6,  // exige N3/N4 + perfil de array; no en móvil 2.0
};

enum class HcrProfileLevel : uint32_t {
    kN0 = 0,  // sin perfil: plan N0 activo (M2), sin curvatura/flujo
    kN1 = 1,  // topología conocida (Genezi precargado, M4), sin H medida
    kN2 = 2,  // transferencia medida; ORBIT desbloqueable (M7)
    kN3 = 3,  // modelo modal observable; curvatura/flujo con sensores
    kN4 = 4,  // firma de transductor medida
};

// Mapeo id de perfil → nivel (2.5.523 C9.5). Función pura (sin JNIEnv,
// sin I/O, sin std::string): la carga del archivo APROX la valida
// nativeLoadHcrProfile por separado (PortalProfileStore::load); este
// mapeo solo dice qué nivel RECLAMA el id. Devuelve -1 si el id es
// desconocido (fail-closed). Allowlist explícita: un futuro N3 solo entra
// con su propia rama justificada.
[[nodiscard]] inline int hcrLevelForProfileId(const char* id) noexcept {
    if (id == nullptr) return -1;
    if (std::strcmp(id, "genezi-aprox-n2") == 0)
        return static_cast<int>(HcrProfileLevel::kN2);
    if (std::strcmp(id, "genezi-n1") == 0)
        return static_cast<int>(HcrProfileLevel::kN1);
    if (std::strcmp(id, "n0") == 0 || std::strcmp(id, "none") == 0)
        return static_cast<int>(HcrProfileLevel::kN0);
    return -1;
}

enum class HcrBassManagement : uint32_t { kAuto = 0, kOff = 1, kManual = 2 };

// ── Gestión de graves resuelta (control 24, 2.5.531) ───────────────────────
// UN SOLO DUEÑO DEL CRUCE. El equipo de Esse es el Genezi 2.1: el Genezi
// hace su propio reparto de graves (recibe estéreo completo y parte él).
// El teléfono renderiza 2 salidas (FIR 2×2, sin tercera salida DSP —
// T025) y NO puede partir la señal sin quitarle al sub lo que el Genezi
// espera: si el teléfono filtrara los graves, el sub del Genezi no
// recibiría nada por debajo del cruce (doble reparto al revés). Por eso:
//   · AUTO (0) + topología 2.1 → sub PRESENTE, cruce ACTIVO en el cruce
//     medido (control 25, 80 Hz por defecto), dueño = EL GENEZI.
//   · AUTO (0) + 2.0/AUTO sin sub → sin sub, sin cruce.
//   · OFF (1) → el teléfono declara que no gestiona graves (el Genezi
//     sigue haciendo su propio reparto con su perilla física; OFF no
//     puede apagar el sub del Genezi).
//   · MANUAL (2) → fija el cruce que el sistema asume para el Genezi;
//     el dueño sigue siendo el Genezi (el teléfono no puede girar su
//     perilla ni renderizar un canal de sub).
// `resolveBassManagement()` es la función única que decide esto (el
// planificador la aplica al compilar; la app la espeja en Kotlin solo
// para mostrar el estado). El resultado viaja en el HcrPlan (campos
// bassSubPresent/bassCrossoverHz/bassCrossoverOwner): el renderer lo
// porta como estado resuelto y lo expone por bassResolution(). El
// teléfono NUNCA parte la señal en esta build: phoneSplit no existe
// como estado porque no hay salida de sub que alimentar.
enum class HcrBassCrossoverOwner : uint32_t {
    kNone = 0,    // sin sub / sin cruce activo
    kGenezi = 1,  // el Genezi 2.1 hace el reparto (único dueño)
};

struct HcrBassResolution {
    uint32_t subPresent = 0;       // 1 = la topología tiene sub real
    uint32_t crossoverOwner = 0;   // HcrBassCrossoverOwner
    float crossoverHz = 80.0f;     // cruce activo (Hz), control 25
};

[[nodiscard]] inline HcrBassResolution resolveBassManagement(
    uint32_t bassManagement, uint32_t layoutKind, float crossoverHz) noexcept {
    HcrBassResolution r{};
    // Cruce: 40–160 Hz; no finito o fuera de rango ⇒ 80 Hz (partida).
    if (!std::isfinite(crossoverHz) || crossoverHz < 40.0f ||
        crossoverHz > 160.0f)
        crossoverHz = 80.0f;
    r.crossoverHz = crossoverHz;
    // La topología instalada es la Genezi N1 (kStereo2_1). Un layout AUTO
    // se resuelve a esa topología: AUTO declara lo que el sistema
    // entrega de verdad, y lo que entrega es 2.1 con sub.
    const bool hasSub =
        layoutKind == static_cast<uint32_t>(HcrLayout::kStereo2_1) ||
        layoutKind == static_cast<uint32_t>(HcrLayout::kAuto);
    switch (bassManagement) {
        case static_cast<uint32_t>(HcrBassManagement::kOff):
            r.subPresent = 0;
            r.crossoverOwner =
                static_cast<uint32_t>(HcrBassCrossoverOwner::kNone);
            break;
        case static_cast<uint32_t>(HcrBassManagement::kManual):
        case static_cast<uint32_t>(HcrBassManagement::kAuto):
        default:  // valor inválido ⇒ AUTO (fail-closed, nunca OFF inventado)
            r.subPresent = hasSub ? 1u : 0u;
            r.crossoverOwner =
                hasSub
                    ? static_cast<uint32_t>(HcrBassCrossoverOwner::kGenezi)
                    : static_cast<uint32_t>(HcrBassCrossoverOwner::kNone);
            break;
    }
    return r;
}

// ── Límites de transductor por altavoz (§9.2) ───────────────────────────────
struct SpeakerLimit {
    float maxPeakDbfs = 0.0f;
    float maxRmsDbfs = -6.0f;
    float excursionProxyMax = 1.0f;
    float thermalMaxC = 85.0f;
    float thdMax = 0.01f;
    float reserveDb = 3.0f;
};

// ── Checksum FNV-1a 32 bits (determinista, sin dependencias) ────────────────
// Se usa para HcrSnapshotV2 y HcrPlan: productor y consumidor son el mismo
// build (app + audioserver), así que el layout es idéntico en ambos lados.
[[nodiscard]] constexpr uint32_t hcrFnv1a(const uint8_t* p, size_t n) noexcept {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

// ── HcrControlsV2 (§9.2, orden de campos verbatim del spec) ────────────────
struct HcrControlsV2 {
    uint32_t schemaVersion = 1;
    uint32_t enabled = 0;  // struct default = spec (OFF); ver defaultsActive20()
    uint32_t layout = static_cast<uint32_t>(HcrLayout::kAuto);
    uint32_t mode = static_cast<uint32_t>(HcrMode::kReference);
    float focus = 65.0f;               // §7.04
    float zoneWidth = 35.0f;           // §7.05
    float temporalApertureMs = 60.0f;  // §7.06, 20–200 ms
    float temporalMix = 0.0f;          // §7.07, 0–100
    float reachabilityThreshold = 0.65f;  // §7.08
    float boundaryMemory = 0.0f;       // §7.09
    float wavefrontCurvature = 0.0f;   // §7.10
    float curvatureWeight = 20.0f;     // §7.11
    float energyFlow = 0.0f;           // §7.12
    float flowDirection = 50.0f;       // §7.13
    float phaseTransport = 80.0f;      // §7.14
    float causalOrder = 90.0f;         // §7.15
    float depth = 35.0f;               // §7.16
    float halo = 0.0f;                 // §7.17
    float centerLock = 85.0f;          // §7.18
    float impact = 50.0f;              // §7.19
    float bassArticulation = 55.0f;    // §7.20
    float roomCorrection = 0.0f;       // §7.21
    float maxBoostDb = 0.0f;           // §7.22, 0–3 dB
    float maxCutDb = 6.0f;             // §7.23, 0–12 dB
    float crossoverHz = 80.0f;         // §7.25, 40–160 Hz
    float perceptualTransition = 0.0f;  // §7.26
    float transitionHysteresis = 50.0f;  // §7.27
    float reserveMargin = 70.0f;       // §7.30
    uint32_t bassManagement = static_cast<uint32_t>(HcrBassManagement::kAuto);
    uint32_t preferenceLearning = 0;  // OFF; solo A/B explícito y reversible
    uint32_t transducerGuard = 1;     // ON; NO desactivable en modo normal
    uint32_t profileGeneration = 0;   // generación del perfil cargado

    // Defaults del spec §7 (portal OFF). El default del STRUCT se mantiene
    // fiel al spec; la política ACTIVA vive en defaultsActive20().
    [[nodiscard]] static HcrControlsV2 defaults() noexcept { return HcrControlsV2{}; }

    // Plan activo N0 (M2, orden de Esse): ACTIVO para el Genezi 2.1, modo
    // FOCUS, mezcla HCR inicial 35, sin curvatura/flujo, sin boost, sin
    // corrección de sala. Es lo primero que Esse va a probar en la 520.
    // 2.5.531 — sistema 2.1 (topología Genezi kStereo2_1): 2 canales de
    // salida + sub. «2.0» = 2 canales de salida; «2.1» = sistema de
    // bocinas con sub. El nombre defaultsActive20 es LEGACY (venía de
    // 2.0); la política ACTIVA es 2.1. RESUELTO en la 531: el gate de
    // FusedChain::refreshHcrPlan ya acepta kStereo2_1 (fused_chain.cpp),
    // así que la 531 suena en Ruta A con layout 2.1 (el renderer y el
    // JNI también lo aceptan).
    [[nodiscard]] static HcrControlsV2 defaultsActive20() noexcept {
        HcrControlsV2 c{};
        c.enabled = 1;
        c.layout = static_cast<uint32_t>(HcrLayout::kStereo2_1);
        c.mode = static_cast<uint32_t>(HcrMode::kFocus);
        c.temporalMix = 35.0f;
        c.temporalApertureMs = 60.0f;
        c.boundaryMemory = 0.0f;
        c.roomCorrection = 0.0f;
        c.maxBoostDb = 0.0f;
        c.wavefrontCurvature = 0.0f;
        c.energyFlow = 0.0f;
        return c;
    }

    // sanitize(): fail-closed. Recorta rangos, fuerza TransducerGuard=1,
    // aplica el gate de ORBIT (M7) y apaga lo que exige medición que no
    // existe: curvatura/flujo sin N3, roomCorrection sin N2, boost sin
    // N2, y temporalAperture bloqueado en 60 ms en N0. Nunca sube un
    // límite. 2.5.531 — preferenceLearning YA NO se fuerza a 0: el
    // control 28 existe (comparaciones A/B explícitas y reversibles,
    // PreferenceLearningController en la app); sanitize solo normaliza
    // el valor a 0/1 y es isValid() quien rechaza > 1. El daemon sigue
    // fijando learning=0 por contrato hasta que su responder lo cambie
    // (otro agente); la app ya envía el campo `learning` en el JSON HCR.
    // 2.5.523 — aproxProfile: un perfil APROX (sintético, sin medición)
    // solo puede CORREGIR POR CORTE: maxBoostDb se fuerza a 0 (ninguna
    // ganancia positiva, por pequeña que sea); los cortes siguen
    // permitidos hasta maxCutDb. El tope global ≤ +3 dB sigue vigente
    // para los perfiles medidos (clamp de abajo).
    // 2.5.528 ítem 1 — aproxCurvatureAllowed: con perfil APROX N2 Y
    // autorización explícita (orden de Esse 2026-12-05), la curvatura y
    // el flujo SOBREVIVEN como ESTIMADOS (modelo image-source del APROX,
    // sin malla medida ni sensor) con el TOPE APROX (50, no 0..100
    // libres). Sin autorización, el gate N3 sigue intacto: nivel < 3
    // sin APROX autorizado ⇒ curvatura/flujo a 0. El 4º parámetro es la
    // autorización y su default es false (fail-closed): cada llamador
    // que deja pasar curvatura APROX lo dice explícito en su call site.
    // Los huérfanos 11/13 (curvatureWeight default 20, flowDirection
    // default 50) NUNCA se fuerzan a 0: son moduladores neutros del
    // efecto una vez cableado el consumo (compile() los lee), no drivers.
    void sanitize(uint32_t profileLevel, float trajectoryConfidence,
                  bool aproxProfile = false,
                  bool aproxCurvatureAllowed = false) noexcept {
        auto clamp = [](float v, float lo, float hi) {
            if (!std::isfinite(v)) return lo;
            return v < lo ? lo : (v > hi ? hi : v);
        };
        focus = clamp(focus, 0.0f, 100.0f);
        zoneWidth = clamp(zoneWidth, 0.0f, 100.0f);
        temporalApertureMs = clamp(temporalApertureMs, 20.0f, 200.0f);
        if (profileLevel == 0) temporalApertureMs = 60.0f;  // N0: bloqueado
        temporalMix = clamp(temporalMix, 0.0f, 100.0f);
        reachabilityThreshold = clamp(reachabilityThreshold, 0.0f, 1.0f);
        boundaryMemory = clamp(boundaryMemory, 0.0f, 100.0f);
        wavefrontCurvature = clamp(wavefrontCurvature, 0.0f, 100.0f);
        curvatureWeight = clamp(curvatureWeight, 0.0f, 100.0f);
        energyFlow = clamp(energyFlow, 0.0f, 100.0f);
        flowDirection = clamp(flowDirection, 0.0f, 100.0f);
        phaseTransport = clamp(phaseTransport, 0.0f, 100.0f);
        causalOrder = clamp(causalOrder, 0.0f, 100.0f);
        depth = clamp(depth, 0.0f, 100.0f);
        halo = clamp(halo, 0.0f, 100.0f);
        centerLock = clamp(centerLock, 0.0f, 100.0f);
        impact = clamp(impact, 0.0f, 100.0f);
        bassArticulation = clamp(bassArticulation, 0.0f, 100.0f);
        roomCorrection = clamp(roomCorrection, 0.0f, 100.0f);
        maxBoostDb = clamp(maxBoostDb, 0.0f, 3.0f);
        maxCutDb = clamp(maxCutDb, 0.0f, 12.0f);
        crossoverHz = clamp(crossoverHz, 40.0f, 160.0f);
        perceptualTransition = clamp(perceptualTransition, 0.0f, 100.0f);
        transitionHysteresis = clamp(transitionHysteresis, 0.0f, 100.0f);
        reserveMargin = clamp(reserveMargin, 0.0f, 100.0f);
        if (layout > static_cast<uint32_t>(HcrLayout::kArrayN))
            layout = static_cast<uint32_t>(HcrLayout::kAuto);
        if (mode > static_cast<uint32_t>(HcrMode::kLiveArray))
            mode = static_cast<uint32_t>(HcrMode::kReference);
        if (bassManagement > static_cast<uint32_t>(HcrBassManagement::kManual))
            bassManagement = static_cast<uint32_t>(HcrBassManagement::kAuto);
        // Guardas que no se negocian (M8 / §8):
        transducerGuard = 1;
        // 2.5.531 (control 28): el aprendizaje ya no se fuerza a OFF.
        // Solo se normaliza a 0/1; un valor > 1 lo rechaza isValid().
        preferenceLearning = (preferenceLearning == 0u) ? 0u : 1u;
        if (profileLevel < 3) {  // sin malla/sensor: no se finge curvatura/flujo
            if (aproxProfile && aproxCurvatureAllowed) {
                // 2.5.528 ítem 1: APROX N2 autorizado — sobreviven como
                // ESTIMADOS con el tope de seguridad (no 0..100 libres).
                // Nunca se presentan como N3/medidos: el nivel sigue
                // siendo 2 y el plan estampa aproxEstimated=1 (ver
                // HcrPlanCompiler). Sin autorización, el gate no cambia.
                wavefrontCurvature =
                    clamp(wavefrontCurvature, 0.0f, kAproxWavefrontCurvatureCap);
                energyFlow =
                    clamp(energyFlow, 0.0f, kAproxEnergyFlowCap);
            } else {
                wavefrontCurvature = 0.0f;
                energyFlow = 0.0f;
            }
        }
        if (profileLevel < 2) {  // sin H medida: sin corrección ni boost
            roomCorrection = 0.0f;
            maxBoostDb = 0.0f;
        }
        if (aproxProfile) {  // 2.5.523: APROX = solo corte, nunca refuerzo
            maxBoostDb = 0.0f;
            // 2.5.537 (control 21): APROX no es una respuesta medida: la
            // corrección de sala exige H medida (hDbByBand) de un perfil
            // N2 medido, no estimado. Sin ella el control queda en 0 con
            // su motivo en pantalla (igual que ORBIT hasta medir). La
            // etapa EQ de 10 bandas llega con el perfil medido; no se
            // finge una corrección con datos sintéticos.
            roomCorrection = 0.0f;
        }
        // ORBIT gated (M7): sin N2 o sin confianza de trayectoria → FOCUS.
        if (mode == static_cast<uint32_t>(HcrMode::kOrbit) &&
            (profileLevel < kHcrOrbitMinProfileLevel ||
             !(trajectoryConfidence >= kHcrOrbitMinTrajectoryConfidence)))
            mode = static_cast<uint32_t>(HcrMode::kFocus);
        // LIVE_ARRAY exige N3/N4 + perfil de array; en la 520 cae a FOCUS.
        if (mode == static_cast<uint32_t>(HcrMode::kLiveArray) && profileLevel < 3)
            mode = static_cast<uint32_t>(HcrMode::kFocus);
    }

    [[nodiscard]] bool isValid() const noexcept {
        if (schemaVersion != kHcrSchemaVersion) return false;
        if (enabled > 1 || transducerGuard != 1 || preferenceLearning > 1) return false;
        if (layout > static_cast<uint32_t>(HcrLayout::kArrayN)) return false;
        if (mode > static_cast<uint32_t>(HcrMode::kLiveArray)) return false;
        if (bassManagement > static_cast<uint32_t>(HcrBassManagement::kManual)) return false;
        const float f[] = {focus, zoneWidth, temporalApertureMs, temporalMix,
                           reachabilityThreshold, boundaryMemory, wavefrontCurvature,
                           curvatureWeight, energyFlow, flowDirection, phaseTransport,
                           causalOrder, depth, halo, centerLock, impact,
                           bassArticulation, roomCorrection, maxBoostDb, maxCutDb,
                           crossoverHz, perceptualTransition, transitionHysteresis,
                           reserveMargin};
        for (float v : f)
            if (!std::isfinite(v)) return false;
        return temporalApertureMs >= 20.0f && temporalApertureMs <= 200.0f &&
               reachabilityThreshold >= 0.0f && reachabilityThreshold <= 1.0f &&
               maxBoostDb >= 0.0f && maxBoostDb <= 3.0f &&
               maxCutDb >= 0.0f && maxCutDb <= 12.0f &&
               crossoverHz >= 40.0f && crossoverHz <= 160.0f;
    }
};

// ── HcrTelemetryV2 (§9.2 + extensiones 520) ─────────────────────────────────
struct HcrTelemetryV2 {
    float xiMean = 0.0f;
    float xiMin = 0.0f;
    float controllabilityRank = 0.0f;
    float observabilityRank = 0.0f;
    float minControlEnergy = 0.0f;
    float unreachableResidual = 0.0f;
    float boundaryReliability = 0.0f;
    float pressureErrorDb = 0.0f;
    float fluxError = 0.0f;
    float curvatureError = 0.0f;
    float phaseTransportError = 0.0f;
    float minReserveDb = 0.0f;
    float distortionEstimate = 0.0f;
    float perceptualState = 0.0f;
    float callbackMeanMs = 0.0f;
    float callbackP95Ms = 0.0f;
    float callbackP99Ms = 0.0f;
    uint32_t activeOutputs = 0;
    uint32_t profileLevel = 0;
    uint32_t thermalTier = 0;
    uint64_t xruns = 0;
    // Extensiones 520 (M8): el build es experimental y la telemetría dice
    // si HCR está renderizando de verdad (no solo "enabled" pedido por UI).
    uint32_t experimental = kHcrExperimental;
    uint32_t hcrActive = 0;
};

// ── HcrSnapshotV2 — snapshot propio HCR (M3) ────────────────────────────────
// Cruza app ↔ audioserver. OmegaDspSnapshot v1 NO se toca. El consumidor
// (Route B) solo lo lee si magic + schemaVersion + checksum coinciden;
// cualquier discrepancia ⇒ HCR OFF, ruta legacy intacta (T029/T038).
struct HcrSnapshotV2 {
    uint32_t magic = kHcrSnapshotMagic;
    uint32_t schemaVersion = kHcrSchemaVersion;
    uint32_t generation = 0;  // crece en cada publicación válida
    HcrControlsV2 controls{};

    uint32_t checksum = 0;  // FNV-1a sobre [magic .. controls]

    [[nodiscard]] uint32_t computeChecksum() const noexcept {
        return hcrFnv1a(reinterpret_cast<const uint8_t*>(this),
                        offsetof(HcrSnapshotV2, checksum));
    }
    void seal() noexcept { checksum = computeChecksum(); }
    [[nodiscard]] bool isValid() const noexcept {
        if (magic != kHcrSnapshotMagic) return false;
        if (schemaVersion != kHcrSchemaVersion) return false;
        if (!controls.isValid()) return false;
        return checksum == computeChecksum();
    }
};

// ── HcrPlan — plan compilado inmutable (doble slot, §9.8) ───────────────────
// FIR 2×2 causal + mezcla HCR. El plan N0 (M2) es identidad de base con
// mezcla 0.35 y transporte de fase; la validación del compilador es el
// cerrojo (lección v1.0: el ajuste FIR sin H medida cae a identidad).
struct HcrPlan {
    uint64_t generation = 0;
    uint32_t profileLevel = 0;
    uint32_t taps = 1;
    float mix = 0.0f;  // 0 = referencia/identidad, 1 = HCR pleno
    float xi = 0.0f;   // apertura temporal dual del plan (0..1)
    float fir[2][2][kHcrMaxFirTaps] = {};  // [out][in][tap], causal

    // 2.5.528 ítem 1: 1 = la curvatura/flujo de este plan son ESTIMADOS
    // APROX (modelo image-source, sin malla medida ni sensor), nunca
    // medidos/N3. Lo pone compile() cuando la modulación de curvatura/
    // flujo se aplicó con estimaciones APROX; 0 en N0, en planes sin
    // curvatura/flujo y con estimaciones medidas (futuro N3). El nivel
    // del plan sigue siendo el del perfil (2 con APROX N2): el 2 + este
    // flag es el registro de "estimado, no medido". Cubre el checksum
    // (está antes de él) y no cambia el layout ABI del snapshot HCR
    // (HcrPlan no cruza proceso: vive en el doble slot interno).
    uint32_t aproxEstimated = 0;

    // 2.5.531 (control 24): gestión de graves RESUELTA por el
    // planificador (resolveBassManagement): estado, no parámetros DSP.
    // El teléfono renderiza 2 salidas; el Genezi parte los graves.
    // subPresent/crossoverOwner/crossoverHz dicen qué resolvió AUTO/OFF/
    // MANUAL con la topología; el renderer los porta y los expone por
    // bassResolution(). Cubiertos por el checksum (están antes de él).
    uint32_t bassSubPresent = 0;
    float bassCrossoverHz = 80.0f;
    uint32_t bassCrossoverOwner = 0;  // HcrBassCrossoverOwner

    // 2.5.537 — consumo de los controles 23/26/27/30 (antes muertos, el
    // plan no los portaba y nadie los leía en el camino de audio).
    // roomCutCapDb: tope de corte (control 23) que el compilador aplica
    // a la corrección FIR (a+b ≤ 1-10^(-cap/20)). bifurcationTransition /
    // bifurcationHysteresis: controles 26/27 (0..1) que el renderer usa
    // para la máquina Focus↔Halo. reserveMargin: control 30 (0..100)
    // para el modelo de reserva del transductor. Están antes del
    // checksum (lo cubre, como bass*) y no cruzan proceso (el plan vive
    // en el doble slot interno): no cambian ningún ABI.
    float roomCutCapDb = 6.0f;
    float bifurcationTransition = 0.0f;
    float bifurcationHysteresis = 0.5f;
    float reserveMargin = 70.0f;

    uint32_t checksum = 0;  // FNV-1a sobre [generation .. reserveMargin]

    void setIdentity(float mixValue = 0.0f, float xiValue = 0.0f) noexcept {
        for (uint32_t o = 0; o < 2; ++o)
            for (uint32_t i = 0; i < 2; ++i)
                for (uint32_t t = 0; t < kHcrMaxFirTaps; ++t)
                    fir[o][i][t] = (o == i && t == 0) ? 1.0f : 0.0f;
        taps = 1;
        mix = mixValue;
        xi = xiValue;
    }
    [[nodiscard]] uint32_t computeChecksum() const noexcept {
        return hcrFnv1a(reinterpret_cast<const uint8_t*>(this),
                        offsetof(HcrPlan, checksum));
    }
    void seal() noexcept { checksum = computeChecksum(); }
    [[nodiscard]] bool isValid() const noexcept {
        if (taps < 1 || taps > kHcrMaxFirTaps) return false;
        if (!std::isfinite(mix) || mix < 0.0f || mix > 1.0f) return false;
        if (!std::isfinite(xi) || xi < 0.0f || xi > 1.0f) return false;
        // 2.5.531 (control 24): la resolución de graves estampada por el
        // planificador también debe ser válida (cruce 40–160 Hz, dueño
        // conocido, subPresent 0/1). Un plan sin resolver trae los
        // defaults (sin sub, 80 Hz, dueño ninguno) y sigue siendo válido.
        if (bassSubPresent > 1u) return false;
        if (bassCrossoverOwner >
            static_cast<uint32_t>(HcrBassCrossoverOwner::kGenezi))
            return false;
        if (!std::isfinite(bassCrossoverHz) || bassCrossoverHz < 40.0f ||
            bassCrossoverHz > 160.0f)
            return false;
        // 2.5.537: los campos de consumo 23/26/27/30, en rango.
        if (!std::isfinite(roomCutCapDb) || roomCutCapDb < 0.0f ||
            roomCutCapDb > 12.0f)
            return false;
        if (!std::isfinite(bifurcationTransition) ||
            bifurcationTransition < 0.0f || bifurcationTransition > 1.0f)
            return false;
        if (!std::isfinite(bifurcationHysteresis) ||
            bifurcationHysteresis < 0.0f || bifurcationHysteresis > 1.0f)
            return false;
        if (!std::isfinite(reserveMargin) || reserveMargin < 0.0f ||
            reserveMargin > 100.0f)
            return false;
        for (uint32_t o = 0; o < 2; ++o)
            for (uint32_t i = 0; i < 2; ++i)
                for (uint32_t t = 0; t < taps; ++t)
                    if (!std::isfinite(fir[o][i][t])) return false;
        return checksum == computeChecksum();
    }
};

// ── Modelo sintético §10 — prior del plan N0 (M1/M2) ────────────────────────
// f, ζ, G verbatim del spec. Simulación sintética, NO medición real: la
// verificación prueba la matemática, no el sonido.
inline constexpr uint32_t kS10Modes = 6;
inline constexpr uint32_t kS10Inputs = 2;
inline constexpr double kS10FreqHz[kS10Modes] = {72.0, 117.0, 183.0, 266.0, 391.0, 557.0};
inline constexpr double kS10Zeta[kS10Modes] = {0.025, 0.030, 0.040, 0.035, 0.050, 0.060};
inline constexpr double kS10G[kS10Modes][kS10Inputs] = {
    {1.00, 0.82}, {0.92, -0.78}, {0.80, 0.91},
    {1.00, -0.66}, {0.71, 0.85}, {0.88, -0.90},
};
inline constexpr double kS10DtS = 0.00025;  // ZOH exacto, Δt = 0.25 ms
inline constexpr double kS10HorizonsS[3] = {0.020, 0.050, 0.120};
// λ_min/λ_max reproducidos (M1, numpy 1.26.4/scipy 1.11.4, idénticos a 8 decimales).
inline constexpr double kS10Ratio[3] = {0.11858475, 0.06569729, 0.04845157};
// Valores singulares del Gramiano Wc, descendentes, fijados como asserts
// (M1; tolerancia relativa 1e-6 en T005/T009 — no solo rango booleano).
inline constexpr double kS10SingularValues[3][2 * kS10Modes] = {
    {3.494462e-06, 3.346140e-06, 2.511244e-06, 2.354910e-06, 1.681894e-06,
     1.595615e-06, 1.370141e-06, 1.310529e-06, 5.953414e-07, 5.679531e-07,
     4.364376e-07, 4.143899e-07},
    {6.389205e-06, 6.177160e-06, 3.691456e-06, 3.654438e-06, 1.982513e-06,
     1.929845e-06, 1.513652e-06, 1.471879e-06, 6.012660e-07, 5.800727e-07,
     4.373980e-07, 4.197535e-07},
    {8.673266e-06, 8.605026e-06, 4.119095e-06, 4.090439e-06, 2.004410e-06,
     1.965401e-06, 1.519794e-06, 1.482349e-06, 6.014363e-07, 5.814565e-07,
     4.374733e-07, 4.202333e-07},
};

// ── Topología Genezi N1 precargada (M4) ─────────────────────────────────────
// Geometría de Esse YA medida y registrada: sala 4.0 × 7.0 m; bocinas a 2.60 m
// entre sí (x 0.70 y 3.30 m), 1.10 m de altura, toe-in ~23°; sub en el piso
// a x = 1.42 m; escucha centrado a 3.00 m. Marco: origen en el punto de
// escucha (igual que v1.0 PortalTypes); x lateral, y frontal, z sobre oído.
// Altura de oído supuesta = 1.10 m (igual que los frontales, sentado); la
// altura de la sala NO está medida (M-0b pendiente) → 0.0 = desconocida.
// El sub es topología N1, no una salida DSP en la 520 (se renderizan 2).
inline constexpr float kGeneziRoomWidthM = 4.0f;
inline constexpr float kGeneziRoomDepthM = 7.0f;
inline constexpr float kGeneziRoomHeightM = 0.0f;  // sin medir (M-0b)
inline constexpr float kGeneziToeInDeg = 23.0f;
inline constexpr float kGeneziListenerEarHeightM = 1.10f;  // supuesto sentado

[[nodiscard]] inline PortalLayout geneziN1Layout() noexcept {
    PortalLayout layout{};
    layout.kind = PortalLayoutKind::kStereo2_1;
    layout.inputChannels = 2;
    layout.outputChannels = 2;  // la 520 renderiza 2 salidas (FIR 2×2)
    layout.speakerCount = 3;    // L, R + sub (topología, no salida DSP)
    layout.speakers[0] = SpeakerPosition{-1.30f, 3.00f, 0.00f, 3.27f};   // L
    layout.speakers[1] = SpeakerPosition{1.30f, 3.00f, 0.00f, 3.27f};    // R
    layout.speakers[2] = SpeakerPosition{-0.58f, 3.00f, -1.10f, 3.25f};  // sub
    return layout;
}

static_assert(sizeof(uint32_t) == 4, "uint32_t debe ser 4 bytes");
static_assert(sizeof(HcrControlsV2) == 128, "HcrControlsV2: 4+4+4+4 + 24*4 + 4*4");
static_assert(alignof(HcrControlsV2) >= alignof(float), "alineación float");
static_assert(sizeof(HcrSnapshotV2) == 144, "HcrSnapshotV2: 4+4+4+128+4");
static_assert(sizeof(HcrSnapshotV2) % 16 == 0, "snapshot múltiplo de 16");
static_assert(offsetof(HcrSnapshotV2, checksum) == 140, "checksum al final");
static_assert(std::is_standard_layout_v<HcrControlsV2>, "HcrControlsV2 POD");
static_assert(std::is_standard_layout_v<HcrSnapshotV2>, "HcrSnapshotV2 POD");
static_assert(std::is_standard_layout_v<HcrPlan>, "HcrPlan POD");
static_assert(std::is_trivially_copyable_v<HcrControlsV2>, "HcrControlsV2 copiable");
static_assert(std::is_trivially_copyable_v<HcrSnapshotV2>, "HcrSnapshotV2 copiable");
static_assert(std::is_trivially_copyable_v<HcrPlan>, "HcrPlan copiable");

}  // namespace portal::hcr
