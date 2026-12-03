// WavefrontCurvature.hpp — PHA-6 V2 Ley III (LCF), spec §2, §7.10–7.11, §12 T012–T014.
// Curvatura local del frente de fase desde una malla de fase muestreada.
//
//   p(r,ω) = A(r,ω)·exp(jφ(r,ω))
//   k_loc  = ∇φ ;  n = k_loc / (|k_loc| + ε) ;  κ_f = ∇·n   [m⁻¹]
//   Onda esférica ideal, lejos de la fuente: |κ_f| ≈ 2/r ; onda plana: κ_f ≈ 0.
//   Q_κ = Q_SNR · Q_gradient · Q_phase · Q_model ; si Q_κ cae bajo el umbral,
//   w_curv = 0 y el renderer vuelve a presión/tiempo.
//
// Puntos duros del spec, hechos contrato aquí:
//  - κ_f es una divergencia 3D. La entrada es un VOLUMEN de fase (nx×ny×nz,
//    ≥3 por eje). Una malla plana 2D solo mide la divergencia en el plano
//    (1/r para un frente esférico en el plano de simetría, no 2/r) y NO se
//    usa: no se multiplica por 2 ni se finge el término fuera del plano.
//  - Nunca se reconstruye curvatura desde un micrófono único sin
//    desplazamiento espacial: nx, ny o nz < 3 ⇒ computeCurvature false.
//  - En N0–N2 curvatura = 0 (sin malla espacial medida no se finge):
//    computeCurvature devuelve false y pone todas las salidas a cero.
//    Curvatura/flujo exigen perfil N3 (spec §5.1, §7.10–7.11).
//  - Estimación fuera del hilo RT (planificador/calibración, §6.1): este
//    módulo no asigna, no hace IO y no tira; el llamador aporta los buffers.
//
// La matemática vive en el .cpp; este header fija el contrato que usan el
// compilador del plan, el renderer y los tests T012–T014.

#pragma once

#include <cstddef>
#include <cstdint>

namespace portal::hcr {

// Volumen de fase muestreada en una malla regular de paso uniforme h.
// Layout lineal: índice = (z * ny + y) * nx + x. Fase en radianes
// (envuelta a (-π, π] o sin envolver: cada salto se des-envuelve antes de
// diferenciar, así que ambas valen). Amplitud lineal ≥ 0 en el mismo layout;
// nullptr = amplitud 1 en todo punto (Q_SNR = 1).
struct PhaseVolume {
    const float* phase = nullptr;
    const float* amplitude = nullptr;
    uint32_t nx = 0;
    uint32_t ny = 0;
    uint32_t nz = 0;
    float spacingM = 0.0f;  // h > 0, uniforme en los 3 ejes
};

// Parámetros de estimación. Los defaults son los del spec §7:
// control 10 portal_wavefront_curvature = 0 (apagado sin N3) y control 11
// portal_curvature_weight = 20 tras N3 → 0.20 en escala 0..1.
struct CurvatureParams {
    float noiseAmplitude = 1e-3f;       // a_ruido: amplitud a la que Q_SNR = 0.5
    float confidenceThreshold = 0.25f;  // Q_κ bajo esto ⇒ w_curv = 0
    float curvatureWeight = 0.20f;      // control 11, escala 0..1 (20 = 0.20)
    float frequencyHz = 0.0f;           // 0 = sin modelo de frecuencia (Q_model = 1)
    float speedOfSoundMps = 343.0f;     // c para Q_model (|k| medido vs ω/c)
};

// Un punto de salida por cada punto de la malla de entrada (mismo layout).
struct CurvaturePoint {
    float kappa = 0.0f;       // κ_f [m⁻¹]; 0 = frente plano local
    float confidence = 0.0f;  // Q_κ ∈ [0,1]
    float weight = 0.0f;      // w_curv efectivo ∈ [0,1]
    float kMag = 0.0f;        // |k_loc| [rad/m], para diagnóstico/telemetría
    float nx = 0.0f;          // dirección local del frente (unitario)
    float ny = 0.0f;
    float nz = 0.0f;
};

class WavefrontCurvature {
public:
    // N3 mínimo: curvatura solo con malla espacial medida (spec §5.1/§7.10).
    // N0–N2 ⇒ false (computeCurvature pone las salidas a cero).
    [[nodiscard]] static constexpr bool curvatureAvailable(uint32_t profileLevel) noexcept {
        return profileLevel >= 3;
    }

    // Q_SNR = A² / (A² + a_ruido²). A = 0 ⇒ 0 exacto (nulo de presión:
    // T014). a_ruido = 0 ⇒ 1 si A > 0, 0 si A = 0. Nunca NaN.
    [[nodiscard]] static float snrConfidence(float amplitude, float noiseAmplitude) noexcept;

    // Peso efectivo: 0 si Q_κ < umbral; si no, pesoDeUsuario · Q_κ.
    // pesoDeUsuario y umbral en [0,1]; fuera de rango se recortan.
    [[nodiscard]] static float effectiveWeight(float confidence, float userWeight01,
                                               float threshold) noexcept;

    // Radio de curvatura local r ≈ 2/|κ| (solo interpretación geométrica
    // bajo hipótesis de frente esférico; en campo reverberante o cerca de
    // un nulo NO es distancia física real). |κ| < 1e-6 ⇒ +infinito
    // (frente plano). El signo de κ se ignora: divergente/convergente
    // comparten |κ|; la dirección la da n.
    [[nodiscard]] static float radiusFromCurvature(float kappa) noexcept;

    // Estima κ_f, Q_κ y w_curv en cada punto del volumen.
    // out: buffer del llamador con capacidad ≥ nx·ny·nz puntos.
    // Devuelve false (y pone TODA la salida a cero) si:
    //   - profileLevel < 3 (N0–N2: sin malla no se finge curvatura);
    //   - el volumen es inválido (punteros nulos, nx/ny/nz < 3, h ≤ 0 o
    //     no finito, amplitud negativa o no finita, fase no finita);
    //   - los parámetros son inválidos (a_ruido < 0, umbral o peso fuera
    //     de [0,1], frecuencia < 0, c ≤ 0) o el buffer de salida es nulo
    //     o corto.
    // Nunca asigna, no hace IO, no tira. Matemática interna en doble
    // precisión; las salidas son float.
    static bool computeCurvature(const PhaseVolume& volume, const CurvatureParams& params,
                                 uint32_t profileLevel, CurvaturePoint* out,
                                 size_t outCount) noexcept;

    // Piso numérico del denominador de n = k/(|k| + ε) (§2: ε).
    static constexpr double kEpsilon = 1e-6;
    // Piso de |k| para Q_gradient (dirección definida): 1 rad/m.
    static constexpr double kGradientFloorRadPerM = 1.0;
    // Factor de confianza en bordes (diferencias unilaterales, orden 1).
    static constexpr float kBorderGradientFactor = 0.5f;
};

}  // namespace portal::hcr
