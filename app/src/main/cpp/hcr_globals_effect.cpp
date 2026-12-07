// hcr_globals_effect.cpp — stub de los símbolos HCR para libomega_effect.so
//
// POR QUE EXISTE (build roto, verificado en CI job 146489467748):
//   portal/hcr/RoomSweepAnalyzer.cpp (2.5.531, barrido frente 10) declara
//   g_hcrMutex / g_hcrAtlas con `extern` y entra a AMBOS targets vía
//   IVANNA_HCR_SOURCES. La definición real vive en jni/ivanna_omega_jni.cpp,
//   que entra SOLO al target ivanna_omega (proceso app).
//   libomega_effect.so corre en el proceso audioserver — address-space
//   separado — así que el linker con --no-undefined no puede resolverlos
//   y el build moría con:
//     ld.lld: error: undefined symbol: g_hcrMutex
//     ld.lld: error: undefined symbol: g_hcrAtlas
//
//   Mismo patrón ya usado para g_wfs_* en wfs_globals_effect.cpp,
//   g_orbe_* en orbe_globals_effect.cpp y g_hrtf_wet_dry en
//   hrtf_globals_effect.cpp (ver sus comentarios): stub independiente
//   con los mismos valores iniciales, definido solo para ESTE target.
//   NO añadir a ivanna_omega: generaría ODR violation con
//   ivanna_omega_jni.cpp.
//
// Valores iniciales idénticos a ivanna_omega_jni.cpp: mutex por defecto,
// atlas vacío (sin trayectorias ni modos medidos). En audioserver el
// atlas se queda vacío: los JNI del barrido (nativeAnalyzeSweep /
// nativeSaveMeasuredProfile) no se llaman ahí (no hay JVM) y nada del
// efecto lee el atlas — el stub solo existe para que enlace. La instancia
// VIVA es la del proceso app, que el barrido llena por JNI.
#include <mutex>

#include "portal/hcr/BoundaryMemoryAtlas.hpp"

std::mutex g_hcrMutex;
portal::hcr::BoundaryMemoryAtlas g_hcrAtlas{};
