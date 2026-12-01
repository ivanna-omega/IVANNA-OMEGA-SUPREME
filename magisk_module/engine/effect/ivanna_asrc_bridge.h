// ============================================================================
// ivanna_asrc_bridge.h — LA MANO, tal como se enchufa al efecto existente.
// v2.5.396
//
// Punto de integración ÚNICO. En `omega_effect.cpp`, dentro de omega_process()
// (el callback de audio), en la PRIMERA línea, y UNA sola vez, se llama:
//
//     ivanna_asrc_bridge::process(buf_interleaved, frames, /*channels=*/2, /*rate=*/48000);
//
// REGLAS QUE ESTE BRIDGE CUMPLE POR CONSTRUCCIÓN (§5 y §4.4):
//   * Nada se inicializa en dlopen ni en omega_create_effect: la init es lazy,
//     en el primer bloque de audio, `not (std::nothrow)`, UN solo intento,
//     flag `attempted_`. Si falla -> passthrough para siempre. audioserver vivo.
//   * Sin I/O pesado: no se mapea nada (pread), no se abren HRTF, no hay mmap.
//   * Fail-closed: sin daemon, sin canal, bloque viejo, CRC malo, kill switch,
//     ratio fuera de riel o NaN -> ratio 1.0 -> memcpy bit-exacto.
//   * Todo acotado en tiempo: el Reader hace como máximo 3 pread de 64 B.
// ============================================================================
#ifndef IVANNA_ASRC_BRIDGE_H
#define IVANNA_ASRC_BRIDGE_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace ivanna_asrc_bridge {

// Telemetría que el efecto publica hacia el daemon (canal inverso).
struct Telemetry {
    int64_t frames_written = 0;
    int64_t last_call_ns = 0;
    double applied_ratio = 1.0;
    bool passthrough = true;
    uint32_t ratio_updates = 0;
    uint32_t fallback_events = 0;   // cuántas veces no hubo ratio válido
    // 518 — prueba de que el actuador corre en el camino FLOAT (el vivo):
    uint32_t float_blocks = 0;      // bloques procesados por processF32
    uint32_t underflow_frames = 0;  // frames rellenados por falta de datos: 0
    bool kill_switch = false;       // pal_asrc.off presente en el último bloque
};

// Procesa un bloque in-place. Devuelve los frames de salida producidos.
// `frames` es el número de frames de entrada disponibles en `buf`.
size_t process(int16_t* buf, size_t frames, int channels, int rate);

// 518 — EL ACTUADOR EN EL CAMINO VIVO. El efecto recibe FLOAT
// (AudioFlinger mezcla en float; kOmegaDefaultFormat = PCM_FLOAT), así que
// process() (solo int16) jamás se invocaba y el ratio convergido del daemon
// nunca tocaba el PCM: la deriva se medía pero no se corregía. processF32
// es el espejo exacto de process() en float (mismo Core polifásico de
// bloque fijo, mismo fail-closed, mismo conteo de frames): lo llama
// omega_process() cuando el formato es PCM_FLOAT estéreo. In-place seguro:
// el Core empuja la entrada al FIFO antes de emitir (ver Core::emitFixed).
size_t processF32(float* buf, size_t frames, int channels, int rate);

// FIX 2.5.475 — Telemetría de frames sin resamplear. El efecto recibe el
// buffer en FLOAT (AudioFlinger mezcla en float; kOmegaDefaultFormat =
// PCM_FLOAT), así que process() (solo int16) jamás se invoca y el asrcd
// nunca recibía telemetría de frames (ratio pegado en 1.0, asrc_frames.shm
// en 0 bytes). Esta función publica el conteo de frames procesados para
// que el asrcd mida la deriva de reloj, SIN tocar el audio (no resamplea,
// no convierte, no aloca). Se llama desde omega_process en cada bloque,
// sea cual sea el formato del buffer.
void reportFrames(int64_t frames);

// Para la app / health_check: estado sin efectos secundarios.
Telemetry telemetry();
const char* lastReason();
void shutdown();          // cierre limpio (uninstall / kill switch)

// Sobrecarga de configuración para tests y para el daemon de pruebas.
void configure(const std::string& ratio_path,
               const std::string& frames_path,
               const std::string& kill_switch_path);

}  // namespace ivanna_asrc_bridge

#endif  // IVANNA_ASRC_BRIDGE_H
