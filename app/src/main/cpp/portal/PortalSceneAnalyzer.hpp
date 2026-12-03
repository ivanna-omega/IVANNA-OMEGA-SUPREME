// PortalSceneAnalyzer.hpp — PHA-6 §5: decodificador de escena (conservador).
// Análisis de L/R por bloque: energía, M/S, coherencia, transitorios,
// proporción directo/ambiente CON confianza. No separa stems, no inventa
// contenido, no altera audio (analysis-only). Sin alocación en analyze().
#pragma once

#include <cstdint>

namespace portal {

// Features por bloque (todo 0..1 o dBFS salvo indicación).
struct SceneFeatures {
    float rmsDb = -120.0f;      // RMS del bloque (dBFS)
    float peakDb = -120.0f;     // pico verdadero aproximado (dBFS)
    float midSideRatio = 0.0f;  // energía Side / (Mid + Side), 0..1
    float lrCoherence = 1.0f;   // correlación L/R, -1..1
    float attack = 0.0f;        // 0..1: subida de envolvente (transitorio)
    float ambientRatio = 0.0f;  // energía difusa estimada, 0..1
    float confidence = 1.0f;    // confianza del análisis, 0..1
    bool valid = false;
};

class PortalSceneAnalyzer {
public:
    void reset() noexcept;
    // left/right: buffers planares no nulos, frames > 0, sampleRate > 0.
    // Con punteros nulos, frames == 0 o sampleRate inválido devuelve
    // features con valid = false (fail-closed, sin crash).
    SceneFeatures analyze(const float* left, const float* right,
                          uint32_t frames, float sampleRate) noexcept;

private:
    float prevRms_ = 0.0f;  // envolvente previa para attack
};

}  // namespace portal
