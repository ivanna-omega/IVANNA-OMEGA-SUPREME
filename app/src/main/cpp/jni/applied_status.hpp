// applied_status.hpp — BUG #2 release 513 (FÉLIX, 2026-11-30).
//
// Por qué existe: la UI mostraba "Applied: N%" donde N era el contador
// g_lastAdaptiveApplied (estados ADE consumidos por nativeProcess, Ruta A)
// — un contador, no un porcentaje — y "Adaptive active 0.0" derivado de él
// (nativeGetUnifiedPipelineStatus()[7] = started && applied > 0). En Ruta B
// ese contador es 0 POR CONSTRUCCIÓN (el único consumidor vive en el
// proceso de la app; el ADE per-instance de omega_effect corre en
// audioserver y no hay campo applied en el snapshot), así que la UI decía
// 0% muda aunque los 4 conmutadores ATLAS estuvieran ON y la música sonara.
//
// Este header es la parte PURA del fix (sin JNI, sin <jni.h>, solo
// <cstdint>): dado el estado observable del pipeline, resuelve UN motivo
// explícito para Applied == 0, o APPLYING si el contador avanza. La UI
// deja de mostrar un falso porcentaje y muestra "N aplicaciones · motivo".
// Sin cambio audible: solo telemetría y texto.
//
// Precedencia (el primer caso que casa gana; ver test_applied_status.cpp):
//   1. appliedCount > 0              → kApplying (el pipeline aplica)
//   2. motor no arrancado            → kAdeNotStarted
//   3. ruta activa == Ruta B         → kRouteBNoConsumer (sin consumidor
//                                       en este proceso; el contador no
//                                       puede moverse aquí)
//   4. sin ruta activa              → kNoRoute
//   5. motor sin publicar estados    → kAdeNoPublish
//   6. resto                         → kRouteAIdle (estados publicados
//                                       pero nativeProcess no los consume:
//                                       no corre, o corre la captura, que
//                                       no consume estados ADE)
#pragma once

#include <cstdint>

namespace ivanna::applied {

// Motivo por el que Applied es 0 (o kApplying si el contador avanza).
// Los valores son estables (contrato JNI/Kotlin): no reordenar.
enum class AppliedReason : int {
    kApplying = 0,        // el contador avanza: el pipeline aplica
    kAdeNotStarted = 1,   // motor adaptativo no arrancado (OFF o DSP sin init)
    kAdeNoPublish = 2,    // arrancado pero sin publicar estados (sin métricas)
    kRouteAIdle = 3,      // estados publicados pero Ruta A no los consume
    kRouteBNoConsumer = 4,  // ruta activa B: sin consumidor en este proceso
    kNoRoute = 5,         // sin ruta de audio activa
};

struct AppliedStatusInput {
    bool engineStarted = false;   // g_adaptiveEngineStarted
    bool engineRunning = false;   // g_adaptiveEngine.running()
    bool publishedEver = false;   // sonda pasiva: algún publish() visto
    std::uint64_t appliedCount = 0;  // g_lastAdaptiveApplied
    int activeRoute = 0;          // 0 NONE, 1 Route A, 2 Route B
    // Edad del último bloque de nativeProcess; UINT64_MAX = nunca corrió.
    std::uint64_t routeALastProcessAgeMs = UINT64_MAX;
    int rmsSource = 0;            // 0 desconocido, 1 Ruta A, 2 Ruta B, 3 captura
    // Edad del último RMS publicado; UINT64_MAX = sin dato.
    std::uint64_t rmsAgeMs = UINT64_MAX;
    int fusedActiveOps = 0;       // operadores FusedChain activos último bloque
    std::uint64_t fusedTotalBlocks = 0;  // bloques procesados por FusedChain
};

struct AppliedStatus {
    std::uint64_t appliedCount = 0;
    AppliedReason reason = AppliedReason::kNoRoute;
    int fusedActiveOps = 0;
    std::uint64_t fusedTotalBlocks = 0;
    int rmsSource = 0;
    std::uint64_t rmsAgeMs = UINT64_MAX;
};

inline AppliedStatus resolveAppliedStatus(const AppliedStatusInput& in) noexcept {
    AppliedStatus out;
    out.appliedCount = in.appliedCount;
    out.fusedActiveOps = in.fusedActiveOps;
    out.fusedTotalBlocks = in.fusedTotalBlocks;
    out.rmsSource = in.rmsSource;
    out.rmsAgeMs = in.rmsAgeMs;
    if (in.appliedCount > 0) {
        out.reason = AppliedReason::kApplying;
        return out;
    }
    if (!in.engineStarted && !in.engineRunning) {
        out.reason = AppliedReason::kAdeNotStarted;
        return out;
    }
    if (in.activeRoute == 2) {
        out.reason = AppliedReason::kRouteBNoConsumer;
        return out;
    }
    if (in.activeRoute == 0) {
        out.reason = AppliedReason::kNoRoute;
        return out;
    }
    if (!in.publishedEver) {
        out.reason = AppliedReason::kAdeNoPublish;
        return out;
    }
    out.reason = AppliedReason::kRouteAIdle;
    return out;
}

// Texto corto para la UI (español, sin formato). Estable por código.
inline const char* appliedReasonText(AppliedReason r) noexcept {
    switch (r) {
        case AppliedReason::kApplying: return "Aplicando en Ruta A";
        case AppliedReason::kAdeNotStarted: return "Motor adaptativo sin arrancar";
        case AppliedReason::kAdeNoPublish: return "Motor arrancado, sin estados publicados";
        case AppliedReason::kRouteAIdle: return "Estados publicados; Ruta A no los consume";
        case AppliedReason::kRouteBNoConsumer: return "Ruta B: sin consumidor en este proceso";
        case AppliedReason::kNoRoute: return "Sin ruta de audio activa";
        default: return "Motivo desconocido";
    }
}

inline const char* appliedRmsSourceText(int source) noexcept {
    switch (source) {
        case 1: return "Ruta A";
        case 2: return "Ruta B";
        case 3: return "Captura";
        default: return "Sin fuente";
    }
}

}  // namespace ivanna::applied
