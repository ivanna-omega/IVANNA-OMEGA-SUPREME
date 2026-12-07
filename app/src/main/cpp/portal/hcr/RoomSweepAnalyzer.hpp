// RoomSweepAnalyzer.hpp — Frente 10 (2.5.531): cálculo del barrido de
// calibración de sala. Puro C++ (sin JNI, sin Android, sin alloc en RT):
// la app graba el barrido logarítmico por altavoz y esta unidad saca de
// cada grabación la respuesta de la sala. Fuera de RT siempre (FFT,
// vectores, std::string en el seam JNI): nunca llamar desde process().
//
// Método (deconvolución ESS, estándar):
//   H(f) = conj(S)·R / (|S|² + reg)   con S = barrido conocido, R = grabación
//   IR(t) = IFFT(H)                   respuesta al impulso de la sala
// De IR y de H salen, por grabación (punto × altavoz × nivel):
//   · H por banda (8 bandas, dB RELATIVA a la mediana: el micrófono del
//     teléfono no está calibrado en absoluto — la forma es lo que corrige
//     la sala, no su nivel absoluto; relative_level_flag = 0).
//   · Modos de la sala: picos de |H| por debajo de 300 Hz, con su
//     amortiguamiento ζ por ancho a −3 dB.
//   · Decaimiento por banda: pendiente de la curva de Schroeder de la IR
//     limitada a la banda, en dB/s (≤ 0).
//   · Trayectorias tempranas: picos del envolvente de IR entre 5 y 80 ms
//     tras el directo, con energía y confianza por SNR.
//   · Headroom por banda (límite inferior conservador): se mide con DOS
//     niveles (+6 dB exactos entre lo y hi, como los ESS del Genezi). Si
//     la banda sigue lineal al subir +6 dB (ganancia medida 5–7 dB), el
//     margen limpio es lo que le queda al pico de la toma hi hasta 0 dBFS
//     menos 3 dB de seguridad, topado a 3 dB (el máximo del control 22).
//     Si la banda comprime (ganancia < 5 dB), headroom = 0 en esa banda.
//     No es el headroom absoluto del altavoz — es lo medido sin saturar.
//   · Excursión máxima (proxy relativo): pico de IR en graves / directo.
//
// La agregación entre puntos (mediana por banda, holdout, ξ por banda,
// curvatura por gradiente de retardos, clustering de trayectorias) vive
// en la app (RoomSweepSession.kt): aquí solo hay cálculo por grabación
// y el guardado del perfil agregado (seam JNI al final del .cpp).
//
// Bandas: 8, bordes 31.5/63/125/250/500/1k/2k/4k/16k Hz (la banda alta
// es 4k–16k: el perfil solo tiene 8 bandas por lado).
#pragma once

#include <cstddef>
#include <cstdint>

namespace portal::hcr {

// Bordes de las 8 bandas de análisis (Hz). Los comparte el perfil
// (PortalProfileStore: hDbByBand/headroomDbByBand/decayDbPerSecByBand).
inline constexpr float kRoomSweepBandEdgesHz[9] = {
    31.5f, 63.0f, 125.0f, 250.0f, 500.0f,
    1000.0f, 2000.0f, 4000.0f, 16000.0f,
};
inline constexpr uint32_t kRoomSweepBandCount = 8;
inline constexpr uint32_t kRoomSweepMaxModes = 16;
inline constexpr uint32_t kRoomSweepMaxPaths = 8;
// Umbral de holdout (frente 10): error medio absoluto entre el ajuste y
// los puntos guardados. ≤ 3 dB ⇒ el perfil medido se da por bueno (N2).
inline constexpr float kRoomSweepHoldoutPassDb = 3.0f;

struct RoomSweepBandResult {
    float hDb = 0.0f;           // H por banda, dB relativa a la mediana
    float peakDbfs = -120.0f;   // pico de la toma en la ventana de la banda
    float decayDbPerSec = 0.0f; // decaimiento, dB/s (≤ 0)
};

struct RoomSweepMode {
    float freqHz = 0.0f;
    float damping = 0.0f;  // ζ por ancho a −3 dB
};

struct RoomSweepPath {
    float delayMs = 0.0f;   // retardo tras el directo
    float energy = 0.0f;    // pico² del envolvente (relativo)
    float confidence = 0.0f;  // por SNR del pico, [0, 1]
    float freqHz = 0.0f;    // centro de la banda dominante (aprox.)
};

struct RoomSweepAnalysis {
    bool ok = false;
    char reason[160] = {};  // motivo en claro si ok == false
    RoomSweepBandResult bands[kRoomSweepBandCount] = {};
    RoomSweepMode modes[kRoomSweepMaxModes] = {};
    uint32_t modeCount = 0;
    RoomSweepPath paths[kRoomSweepMaxPaths] = {};
    uint32_t pathCount = 0;
    float directDelayMs = 0.0f;
    float noiseDbfs = -120.0f;  // piso de ruido del preámbulo de silencio
    float peakDbfs = -120.0f;
    float maxExcursionProxy = 0.0f;  // pico IR graves / directo, [0, 10]
};

// Analiza UNA grabación (punto × altavoz × nivel). `rec` es la toma
// completa (silencio 1 s + ráfaga + gap + barrido + cola) y `sweep` el
// barrido logarítmico exacto que sonó (mismas muestras que la app
// generó). sampleRate en Hz. No modifica los buffers. Off-RT.
[[nodiscard]] RoomSweepAnalysis analyzeSweepRecording(
    const float* rec, size_t recLen, const float* sweep, size_t sweepLen,
    float sampleRate) noexcept;

}  // namespace portal::hcr
