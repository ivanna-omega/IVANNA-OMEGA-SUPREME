// ─────────────────────────────────────────────────────────────────────────────
// resonator_controls_bridge.cpp — atomics del CUERPO RESONANTE (2.5.532)
// para el proceso app (libivanna_omega.so). Mismo patrón que
// holos_controls_bridge.cpp: el estado escrito desde la UI/JNI vive aquí y
// IvannaFusionCore::process() lo lee cada bloque. El lado audioserver
// (libomega_effect.so) tiene su propio stub en resonator_globals_effect.cpp;
// NO duplicar en un mismo target (ODR).
// Apagado solo como valor inicial del atomic (amount=0 = bypass
// bit-exacto): la app lo pone al restaurar estado (ParameterStore,
// defaults del contrato: amount 0, material 1 membrana, resonance 0.5,
// brightness 0.5, bodyHz 120, mix 0.5). Ruta B: sin snapshot ABI (mismo
// precedente que hyper/Omni); el audioserver arranca en estos mismos
// valores iniciales hasta que llegue un snapshot que los lleve.
// ─────────────────────────────────────────────────────────────────────────────
#include <atomic>

std::atomic<float> g_resonator_amount{0.0f};
std::atomic<int> g_resonator_material{1};
std::atomic<float> g_resonator_resonance{0.5f};
std::atomic<float> g_resonator_brightness{0.5f};
std::atomic<float> g_resonator_body_hz{120.0f};
std::atomic<float> g_resonator_mix{0.5f};
