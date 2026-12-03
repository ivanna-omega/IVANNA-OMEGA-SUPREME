// PortalSceneAnalyzer.cpp — PHA-6 §5: decodificador de escena
// (conservador). Análisis de L/R por bloque: energía, M/S, coherencia,
// transitorios, proporción directo/ambiente CON confianza. No separa
// stems, no inventa contenido, no altera audio (analysis-only).
// Sin alocación en analyze(). Muestras no finitas se tratan como 0 y
// bajan la confianza (fail-closed, sin propagar NaN).
#include "PortalSceneAnalyzer.hpp"

#include <cmath>

namespace portal {
namespace {
float toDb(float amp) {
    if (!(amp > 0.0f) || !std::isfinite(amp)) return -120.0f;
    return 20.0f * std::log10(amp);
}
}  // namespace

void PortalSceneAnalyzer::reset() noexcept { prevRms_ = 0.0f; }

SceneFeatures PortalSceneAnalyzer::analyze(const float* left,
                                           const float* right,
                                           uint32_t frames,
                                           float sampleRate) noexcept {
    SceneFeatures out{};
    if (left == nullptr || right == nullptr || frames == 0 ||
        !std::isfinite(sampleRate) || sampleRate <= 0.0f) {
        return out;  // valid = false
    }
    double sumL2 = 0.0;
    double sumR2 = 0.0;
    double sumLR = 0.0;
    double sumM2 = 0.0;
    double sumS2 = 0.0;
    float peak = 0.0f;
    uint32_t badSamples = 0;
    // Envolvente por sub-bloques para attack: subida máxima de RMS entre
    // la primera y la segunda mitad del bloque.
    const uint32_t half = frames / 2;
    double sumFirstHalf2 = 0.0;
    double sumSecondHalf2 = 0.0;
    for (uint32_t i = 0; i < frames; ++i) {
        float l = left[i];
        float r = right[i];
        if (!std::isfinite(l)) {
            l = 0.0f;
            ++badSamples;
        }
        if (!std::isfinite(r)) {
            r = 0.0f;
            ++badSamples;
        }
        const double dl = static_cast<double>(l);
        const double dr = static_cast<double>(r);
        sumL2 += dl * dl;
        sumR2 += dr * dr;
        sumLR += dl * dr;
        const double m = 0.5 * (dl + dr);
        const double s = 0.5 * (dl - dr);
        sumM2 += m * m;
        sumS2 += s * s;
        const float a = (l < 0.0f ? -l : l);
        const float b = (r < 0.0f ? -r : r);
        if (a > peak) peak = a;
        if (b > peak) peak = b;
        const double e = dl * dl + dr * dr;
        if (i < half) {
            sumFirstHalf2 += e;
        } else {
            sumSecondHalf2 += e;
        }
    }
    const double n = static_cast<double>(frames);
    const double meanSq = 0.5 * (sumL2 + sumR2) / n;
    const float rms = static_cast<float>(std::sqrt(meanSq));
    out.rmsDb = toDb(rms);
    out.peakDb = toDb(peak);
    const double totalMS = sumM2 + sumS2;
    out.midSideRatio =
        (totalMS > 1e-30) ? static_cast<float>(sumS2 / totalMS) : 0.0f;
    const double denom = std::sqrt(sumL2 * sumR2);
    out.lrCoherence =
        (denom > 1e-30) ? static_cast<float>(sumLR / denom) : 1.0f;
    if (out.lrCoherence > 1.0f) out.lrCoherence = 1.0f;
    if (out.lrCoherence < -1.0f) out.lrCoherence = -1.0f;
    // Attack: subida de envolvente 2ª mitad vs 1ª mitad (0 = plano,
    // 1 = transitorio fuerte). Se compara también contra la envolvente
    // del bloque anterior para no disparar en un sostenido.
    double attack = 0.0;
    if (half > 0) {
        const double e1 = sumFirstHalf2 / static_cast<double>(half);
        const double e2 =
            sumSecondHalf2 / static_cast<double>(frames - half);
        if (e1 > 1e-30 && e2 > e1) {
            attack = (e2 - e1) / e2;  // 0..1
        }
    }
    if (prevRms_ > 1e-12f && rms > prevRms_) {
        const double rel =
            static_cast<double>(rms - prevRms_) / static_cast<double>(rms);
        if (rel > attack) attack = rel;
    }
    out.attack = static_cast<float>(attack);
    // Ambiente estimado: energía Side que NO es coherente L/R. Un Side
    // grande con coherencia alta es imagen lateral (no difuso); un Side
    // grande con coherencia baja es ambiente probable. Nunca se afirma
    // separación semántica: es un ratio con confianza.
    const float cohPos = out.lrCoherence > 0.0f ? out.lrCoherence : 0.0f;
    out.ambientRatio = out.midSideRatio * (1.0f - cohPos);
    // Confianza: baja con pocos frames, nivel muy bajo, o muestras no
    // finitas. Sin evidencia suficiente no se transforma nada (el
    // compilador retrae a identidad).
    float conf = 1.0f;
    if (frames < 128) conf *= 0.5f;
    if (out.rmsDb < -60.0f) conf *= 0.3f;
    if (badSamples > 0) {
        const float frac = static_cast<float>(badSamples) /
                           static_cast<float>(2u * frames);
        conf *= (1.0f - frac);
    }
    if (conf < 0.0f) conf = 0.0f;
    if (conf > 1.0f) conf = 1.0f;
    out.confidence = conf;
    out.valid = true;
    prevRms_ = rms;
    return out;
}

}  // namespace portal
