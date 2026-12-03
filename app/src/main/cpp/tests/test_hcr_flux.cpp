// test_hcr_flux.cpp — PHA-6 V2, LEY IV (LCFE), tests T015–T017 (§12).
//
// Sintéticos, con p/v ANALÍTICOS (fasores pico, e^{+iωt}):
//   T015 FluxPlane:      onda plana progresiva => F_ac -> 1.
//   T016 FluxStanding:   onda estacionaria ideal => flujo activo neto ~0.
//   T017 FluxUnavailable: sin datos de v => LCFE apagada (se declara, no estima).
//
// Constantes esperadas calculadas de forma independiente en Python
// (numpy no necesario: aritmética analítica; rho0=1.204, c=343):
//   plana P0=1 Pa: v=2.421471673624362e-3 m/s, E=3.529842089831432e-6 J/m³,
//                  I_x=1.210735836812181e-3 W/m², F=0.9999999991740558.
//   estacionaria kx=π/4: E=1.764921044915716e-6 J/m³,
//                  I_reac_x=-6.053679184060905e-4 W/m², I_ac=0, F=0.
// El test imprime los valores medidos (T015/T016/T017) para verificación
// cruzada por script; las aserciones son contra estos literales.
// No se toca ningún CMakeLists: el frente 12 registra este test.

#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>

#include <gtest/gtest.h>

#include "../portal/hcr/AcousticEnergyFlux.hpp"

namespace portal::hcr {
namespace {

constexpr double kRho0 = 1.204;  // kg/m³
constexpr double kC = 343.0;     // m/s

// Onda plana progresiva +x, P0 pico: v = p/(rho0*c) x̂, en fase con p.
[[nodiscard]] std::array<std::complex<double>, 3> planeV(double p0, double sign) {
    return {std::complex<double>(sign * p0 / (kRho0 * kC), 0.0),
            std::complex<double>(0.0, 0.0), std::complex<double>(0.0, 0.0)};
}

// T015 — FluxPlane: onda plana progresiva => F_ac -> 1 con convención válida.
TEST(HcrFlux, T015_FluxPlane) {
    const std::complex<double> p(1.0, 0.0);  // P0 = 1 Pa pico
    const AcousticFlux f = fluxFromPV(p, planeV(1.0, +1.0), kRho0, kC);
    ASSERT_TRUE(f.available);
    std::printf("T015 F_ac=%.15g I_x=%.15g E=%.15g\n", f.flowIndex,
                f.activeIntensityWm2[0], f.energyDensityJm3);
    // Valores analíticos independientes (ver cabecera).
    EXPECT_NEAR(f.activeIntensityWm2[0], 1.210735836812181e-3, 1e-12);
    EXPECT_NEAR(f.activeIntensityWm2[1], 0.0, 1e-15);
    EXPECT_NEAR(f.activeIntensityWm2[2], 0.0, 1e-15);
    EXPECT_NEAR(f.reactiveIntensityWm2[0], 0.0, 1e-15);
    EXPECT_NEAR(f.energyDensityJm3, 3.529842089831432e-6, 1e-15);
    EXPECT_GT(f.flowIndex, 0.999999);  // F_ac -> 1
    EXPECT_LE(f.flowIndex, 1.0);       // recorte [0, 1]
    EXPECT_NEAR(f.flowIndex, 0.9999999991740558, 1e-9);

    // Dirección -x: el flujo activo invierte el signo, |F| sigue -> 1.
    const AcousticFlux back = fluxFromPV(p, planeV(1.0, -1.0), kRho0, kC);
    ASSERT_TRUE(back.available);
    EXPECT_NEAR(back.activeIntensityWm2[0], -1.210735836812181e-3, 1e-12);
    EXPECT_NEAR(back.flowIndex, 0.9999999991740558, 1e-9);
}

// T016 — FluxStanding: onda estacionaria ideal => flujo activo neto bajo.
TEST(HcrFlux, T016_FluxStanding) {
    // kx = π/4: p = cos(kx) real, v = i·sin(kx)/(rho0*c) x̂ (cuadratura).
    // p·v* es imaginario puro => Re = 0 => I_ac = 0; la energía reactiva no es 0.
    const double kx = M_PI / 4.0;
    const std::complex<double> p(std::cos(kx), 0.0);
    const std::array<std::complex<double>, 3> v = {
        std::complex<double>(0.0, std::sin(kx) / (kRho0 * kC)),
        std::complex<double>(0.0, 0.0), std::complex<double>(0.0, 0.0)};
    const AcousticFlux f = fluxFromPV(p, v, kRho0, kC);
    ASSERT_TRUE(f.available);
    std::printf("T016 F_ac=%.15g I_x=%.15g Ireac_x=%.15g E=%.15g\n", f.flowIndex,
                f.activeIntensityWm2[0], f.reactiveIntensityWm2[0],
                f.energyDensityJm3);
    EXPECT_NEAR(f.activeIntensityWm2[0], 0.0, 1e-15);
    EXPECT_NEAR(f.activeIntensityWm2[1], 0.0, 1e-15);
    EXPECT_NEAR(f.activeIntensityWm2[2], 0.0, 1e-15);
    EXPECT_LT(f.flowIndex, 1e-9);  // flujo activo neto ~0
    EXPECT_GE(f.flowIndex, 0.0);
    EXPECT_NEAR(f.energyDensityJm3, 1.764921044915716e-6, 1e-15);  // E > 0
    EXPECT_NEAR(f.reactiveIntensityWm2[0], -6.053679184060905e-4, 1e-12);

    // Antinodo (kx=0): v=0, E = |p|²/(4 rho0 c²) > 0, F = 0.
    const AcousticFlux anti =
        fluxFromPV(std::complex<double>(1.0, 0.0),
                   std::array<std::complex<double>, 3>{}, kRho0, kC);
    ASSERT_TRUE(anti.available);
    EXPECT_NEAR(anti.activeIntensityWm2[0], 0.0, 1e-15);
    EXPECT_NEAR(anti.energyDensityJm3, 1.764921044915716e-6, 1e-15);
    EXPECT_EQ(anti.flowIndex, 0.0);
}

// T017 — FluxUnavailable: sin datos de v, LCFE permanece apagada.
TEST(HcrFlux, T017_FluxUnavailable) {
    // La función lo DECLARA: available=false, todo cero, flujo = 0. No estima.
    const AcousticFlux f = fluxUnavailable();
    EXPECT_FALSE(f.available);
    EXPECT_EQ(f.flowIndex, 0.0);
    EXPECT_EQ(f.energyDensityJm3, 0.0);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(f.activeIntensityWm2[i], 0.0);
        EXPECT_EQ(f.reactiveIntensityWm2[i], 0.0);
    }
    std::printf("T017 available=%d F_ac=%.15g\n", static_cast<int>(f.available),
                f.flowIndex);

    // Gate de observabilidad: umbral 0.65 (§7.08 / M7); NaN no es observable.
    EXPECT_FALSE(isObservable(0.0f));
    EXPECT_FALSE(isObservable(0.64f));
    EXPECT_TRUE(isObservable(0.65f));
    EXPECT_TRUE(isObservable(1.0f));
    EXPECT_FALSE(isObservable(std::numeric_limits<float>::quiet_NaN()));
    EXPECT_FALSE(isObservable(1.5f));  // fuera de [0, 1]: dato corrupto

    // Gate de activación: N0–N2 => flujo 0 aunque la confianza sea 1;
    // N3+ con confianza => permitido. N0 es el plan activo de la 520 (M2).
    for (uint32_t level = 0; level <= 2; ++level) {
        EXPECT_FALSE(flowEnabled(level, 1.0f)) << "nivel N" << level;
    }
    EXPECT_FALSE(flowEnabled(3, 0.5f));  // N3 sin confianza: apagado
    EXPECT_TRUE(flowEnabled(3, 0.65f));
    EXPECT_TRUE(flowEnabled(4, 1.0f));

    // Fail-closed: entradas no finitas nunca producen NaN/Inf hacia fuera.
    const AcousticFlux nan = fluxFromPV(
        std::complex<double>(std::numeric_limits<double>::quiet_NaN(), 0.0),
        planeV(1.0, +1.0), kRho0, kC);
    EXPECT_FALSE(nan.available);
    EXPECT_TRUE(std::isfinite(nan.flowIndex));
    EXPECT_TRUE(std::isfinite(nan.energyDensityJm3));
    const AcousticFlux badParams = fluxFromPV(std::complex<double>(1.0, 0.0),
                                              planeV(1.0, +1.0), -1.0, kC);
    EXPECT_FALSE(badParams.available);
}

// Recorte [0, 1]: ni con v inconsistente (10× la de onda plana) F_ac pasa de 1.
TEST(HcrFlux, FlowIndexClampedToUnitInterval) {
    const std::complex<double> p(1.0, 0.0);
    std::array<std::complex<double>, 3> v = planeV(1.0, +1.0);
    v[0] *= 10.0;
    const AcousticFlux f = fluxFromPV(p, v, kRho0, kC);
    ASSERT_TRUE(f.available);
    EXPECT_GE(f.flowIndex, 0.0);
    EXPECT_LE(f.flowIndex, 1.0);
    EXPECT_NEAR(f.flowIndex, 0.19801980197695931, 1e-12);
}

}  // namespace
}  // namespace portal::hcr
