// ─────────────────────────────────────────────────────────────────────────────
// resonator_globals_effect.cpp — stub de los atomics g_resonator_* para el
// proceso audioserver (libomega_effect.so). Mismo patrón que
// holos_globals_effect.cpp: la definición real está en
// resonator_controls_bridge.cpp (target ivanna_omega). NO añadir a
// ivanna_omega: ODR violation. Valores iniciales = defaults del contrato
// (amount 0 = bypass bit-exacto; el cuerpo no suena hasta que la app
// restaure estado o llegue un snapshot).
// ─────────────────────────────────────────────────────────────────────────────
#include <atomic>

std::atomic<float> g_resonator_amount{0.0f};
std::atomic<int> g_resonator_material{1};
std::atomic<float> g_resonator_resonance{0.5f};
std::atomic<float> g_resonator_brightness{0.5f};
std::atomic<float> g_resonator_body_hz{120.0f};
std::atomic<float> g_resonator_mix{0.5f};
