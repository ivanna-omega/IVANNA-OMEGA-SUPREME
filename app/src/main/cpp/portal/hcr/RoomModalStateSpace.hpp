// RoomModalStateSpace.hpp — PHA-6 V2 Holografía Causal Resonante, PASO 1 (§17).
//
// Modelo modal de la sala: estado z = [ω_m·q_m, q_dot_m] por modo, A
// block-diagonal 2×2 por modo, B desde los acoplamientos G. Fuente de
// verdad: V2 §10 (modelo sintético de 6 modos) + V2.1 M1/M2.
//
//   ż_m = [ 0    ω_m ] z_m + [0        ] u
//         [-ω_m -2ζ_m·ω_m]   [g_m1 g_m2]
//
// Estabilidad analítica: los polos de cada bloque son -ζ_m·ω_m ±
// ω_m·√(ζ_m²-1) (reales) o -ζ_m·ω_m ± i·ω_m·√(1-ζ_m²); en ambos casos
// Re(polo) = -ζ_m·ω_m < 0 ⟺ ζ_m > 0 y ω_m > 0. build() RECHAZA el plan
// (devuelve false) si algún ζ ≤ 0, f ≤ 0 o valor no finito: un modo sin
// amortiguamiento no entra en el plan (T002).
//
// Off-RT: puede alocar (std::vector). Doble precisión. Sin I/O, sin JNI.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "PortalHcrTypes.hpp"

namespace portal::hcr {

class RoomModalStateSpace {
public:
    RoomModalStateSpace() = default;

    // Construye A/B desde f [Hz], ζ y G [modes × inputs, row-major].
    // Rechaza (false, objeto queda inválido): modes==0 o > kHcrMaxModes,
    // inputs==0 o > kHcrMaxInputs, punteros nulos, valores no finitos,
    // f ≤ 0 o ζ ≤ 0 en cualquier modo.
    bool build(const double* freqHz, const double* zeta, const double* g,
               uint32_t modes, uint32_t inputs) noexcept;

    // Prior sintético §10 (V2.1 M1/M2): 6 modos, 2 entradas, constantes
    // kS10FreqHz/kS10Zeta/kS10G. Siempre válido (las constantes cumplen
    // las guardas de build()).
    [[nodiscard]] static RoomModalStateSpace syntheticPrior() noexcept;

    [[nodiscard]] bool isValid() const noexcept { return valid_; }

    // Polos con Re < 0 (analítico: ζ>0 y ω>0 en todos los modos).
    // false si el objeto es inválido o algún modo no cumple.
    [[nodiscard]] bool isStable() const noexcept;

    [[nodiscard]] uint32_t modes() const noexcept { return modes_; }
    [[nodiscard]] uint32_t inputDim() const noexcept { return inputs_; }
    [[nodiscard]] uint32_t stateDim() const noexcept { return 2 * modes_; }

    // A (stateDim × stateDim) y B (stateDim × inputDim), row-major, double.
    // Válidos solo si isValid(). La vida del puntero es la del objeto.
    [[nodiscard]] const double* a() const noexcept { return a_.data(); }
    [[nodiscard]] const double* b() const noexcept { return b_.data(); }

    [[nodiscard]] double modalFrequencyHz(uint32_t mode) const noexcept;
    [[nodiscard]] double modalZeta(uint32_t mode) const noexcept;

    // Tiempo de decaimiento modal 1/(ζ·ω) en segundos (§6.3/V2.1 M1).
    // +inf si el índice es inválido o ζ·ω == 0 (no ocurre tras build()).
    [[nodiscard]] double modalDecayTimeS(uint32_t mode) const noexcept;

private:
    std::vector<double> a_;
    std::vector<double> b_;
    std::vector<double> freqHz_;
    std::vector<double> zeta_;
    uint32_t modes_ = 0;
    uint32_t inputs_ = 0;
    bool valid_ = false;
};

}  // namespace portal::hcr
