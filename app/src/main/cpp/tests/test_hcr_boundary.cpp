// test_hcr_boundary.cpp — PHA-6 V2 T011 (§12): BoundaryMemory.
//
// "Pérdida de rutas / inestabilidad reduce β_R."
// Valores de referencia calculados de forma independiente en Python
// (numpy 1.26.4, fórmulas verbatim del spec §2) — ver /tmp/hcr_t011_ref.py:
//   r_estable  (σ_τ=0.1 ms, σ_φ=0.05 rad, c=1)   = 0.9801986733
//   r_inestable(σ_τ=5 ms,   σ_φ=2.0 rad,  c=0.1) = 1.562882e-19
//   β 4 estables = 0.9801986733 | β 4 inestables = 1.562882e-19
//   β 1E estable + 3E inestable = 0.2450496683
//   β 3E estable + 1E inestable = 0.7351490050
//   β 2E estable + 2E inestable = 0.4900993367
//   τ_m §10: (72 Hz, ζ .025) = 0.0884194128 s; (557 Hz, ζ .06) = 0.0047622664 s
//
// Estilo: gtest, como el resto de test_*.cpp del árbol. El frente 12
// registra este test en tests/CMakeLists.txt; aquí solo se compila y corre.

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

#include "../portal/hcr/BoundaryMemoryAtlas.hpp"

using namespace portal::hcr;

namespace {

// Trayectoria estable: poca variación de retardo/fase, confianza plena.
constexpr HcrEarlyPath kStable{1.0f, 0.0001f, 0.05f, 1.0f};
// Trayectoria inestable: σ grandes, confianza baja.
constexpr HcrEarlyPath kUnstable{1.0f, 0.005f, 2.0f, 0.1f};

BoundaryMemoryAtlas atlasWith(std::initializer_list<HcrEarlyPath> paths) {
    BoundaryMemoryAtlas a;
    for (const auto& p : paths) EXPECT_TRUE(a.addPath(p));
    return a;
}

}  // namespace

// T011-1: sin trayectorias medidas, β_R = 0 (regla N0/N1: no se inventa cola).
TEST(HcrBoundary, EmptyAtlasBetaIsZero) {
    BoundaryMemoryAtlas a;
    EXPECT_TRUE(a.empty());
    EXPECT_EQ(a.pathCount(), 0u);
    EXPECT_FLOAT_EQ(a.boundaryReliability(), 0.0f);
    EXPECT_FLOAT_EQ(a.totalEnergy(), 0.0f);
    EXPECT_FLOAT_EQ(a.usableEnergy(), 0.0f);
    EXPECT_FLOAT_EQ(a.appliedMemory(1.0f), 0.0f);
    // Ni siquiera con el control de UI al máximo aparece memoria.
    EXPECT_FLOAT_EQ(a.appliedMemory(100.0f), 0.0f);
}

// T011-2: rutas estables suben β_R (valor de referencia Python).
TEST(HcrBoundary, StablePathsRaiseBeta) {
    auto a = atlasWith({kStable, kStable, kStable, kStable});
    EXPECT_NEAR(a.pathReliability(0), 0.9801986733, 1e-6);
    EXPECT_NEAR(a.boundaryReliability(), 0.9801986733, 1e-6);
    EXPECT_GT(a.boundaryReliability(), 0.95f);
    EXPECT_NEAR(a.totalEnergy(), 4.0, 1e-6);
    EXPECT_NEAR(a.usableEnergy(), 4.0 * 0.9801986733, 1e-5);
}

// T011-3: inestabilidad (σ grandes, confianza baja) desploma β_R.
TEST(HcrBoundary, UnstablePathsCollapseBeta) {
    auto a = atlasWith({kUnstable, kUnstable, kUnstable, kUnstable});
    EXPECT_NEAR(a.pathReliability(0), 1.562882e-19, 1e-18);
    EXPECT_LT(a.boundaryReliability(), 1e-6f);
    EXPECT_GE(a.boundaryReliability(), 0.0f);
}

// T011-4: β_R es ponderado por energía: la energía inestable manda.
TEST(HcrBoundary, BetaIsEnergyWeighted) {
    // 1 unidad estable + 3 inestables: β ≈ 0.2450.
    auto low = atlasWith({kStable, kUnstable, kUnstable, kUnstable});
    EXPECT_NEAR(low.boundaryReliability(), 0.2450496683, 1e-6);
    // 3 estables + 1 inestable: β ≈ 0.7351.
    auto high = atlasWith({kStable, kStable, kStable, kUnstable});
    EXPECT_NEAR(high.boundaryReliability(), 0.7351490050, 1e-6);
    // Mitad y mitad: β ≈ 0.4901.
    auto mid = atlasWith({kStable, kStable, kUnstable, kUnstable});
    EXPECT_NEAR(mid.boundaryReliability(), 0.4900993367, 1e-6);
    EXPECT_LT(low.boundaryReliability(), mid.boundaryReliability());
    EXPECT_LT(mid.boundaryReliability(), high.boundaryReliability());
}

// T011-5: pérdida de rutas estables reduce β_R; perderlas todas ⇒ 0.
TEST(HcrBoundary, PathLossReducesBeta) {
    auto a = atlasWith({kStable, kStable, kStable, kStable});
    const float before = a.boundaryReliability();
    EXPECT_TRUE(a.removePath(0));
    EXPECT_TRUE(a.removePath(0));
    EXPECT_TRUE(a.removePath(0));
    EXPECT_EQ(a.pathCount(), 1u);
    EXPECT_NEAR(a.boundaryReliability(), before, 1e-6);  // queda 1 estable
    EXPECT_TRUE(a.removePath(0));
    EXPECT_TRUE(a.empty());
    EXPECT_FLOAT_EQ(a.boundaryReliability(), 0.0f);
    EXPECT_FALSE(a.removePath(0));  // fuera de rango, sin efecto
}

// T011-6: degradar la estabilidad de una ruta existente baja β_R.
// (Se modela quitando la estable y añadiendo su versión inestable.)
TEST(HcrBoundary, DegradingStabilityLowersBeta) {
    auto a = atlasWith({kStable, kStable});
    const float stableBeta = a.boundaryReliability();
    EXPECT_TRUE(a.removePath(0));
    EXPECT_TRUE(a.addPath(kUnstable));
    EXPECT_LT(a.boundaryReliability(), stableBeta);
    EXPECT_NEAR(a.boundaryReliability(), 0.4900993367, 1e-6);
}

// T011-7: entradas inválidas se rechazan sin corromper el atlas.
TEST(HcrBoundary, InvalidPathsRejected) {
    BoundaryMemoryAtlas a;
    EXPECT_TRUE(a.addPath(kStable));
    EXPECT_FALSE(a.addPath(-1.0f, 0.0001f, 0.05f, 1.0f));   // energía negativa
    EXPECT_FALSE(a.addPath(1.0f, -0.001f, 0.05f, 1.0f));    // σ_τ negativo
    EXPECT_FALSE(a.addPath(1.0f, 0.0001f, -0.5f, 1.0f));    // σ_φ negativo
    EXPECT_FALSE(a.addPath(std::numeric_limits<float>::quiet_NaN(), 0.0001f, 0.05f, 1.0f));
    EXPECT_FALSE(a.addPath(1.0f, std::numeric_limits<float>::infinity(), 0.05f, 1.0f));
    EXPECT_EQ(a.pathCount(), 1u);
    EXPECT_NEAR(a.boundaryReliability(), 0.9801986733, 1e-6);
    // Confianza fuera de [0, 1] se recorta, no se rechaza.
    EXPECT_TRUE(a.addPath(1.0f, 0.0001f, 0.05f, 5.0f));
    EXPECT_FLOAT_EQ(a.pathReliability(1), a.pathReliability(0));
    // Energía cero no aporta ni rompe β_R.
    BoundaryMemoryAtlas zero;
    EXPECT_TRUE(zero.addPath(0.0f, 0.0001f, 0.05f, 1.0f));
    EXPECT_FLOAT_EQ(zero.boundaryReliability(), 0.0f);
}

// T011-8: capacidad fija (64) sin alloc; el exceso se rechaza.
TEST(HcrBoundary, FixedCapacity) {
    BoundaryMemoryAtlas a;
    for (uint32_t i = 0; i < kHcrMaxEarlyPaths; ++i) EXPECT_TRUE(a.addPath(kStable));
    EXPECT_EQ(a.pathCount(), kHcrMaxEarlyPaths);
    EXPECT_FALSE(a.addPath(kStable));
    EXPECT_EQ(a.pathCount(), kHcrMaxEarlyPaths);
    EXPECT_NEAR(a.boundaryReliability(), 0.9801986733, 1e-6);
}

// T011-9: τ_m = 1/(ζ·ω) por modo, valores §10 verificados en Python.
// Tolerancia 1e-7 absoluta (≈1e-6 relativa): las entradas son float y el
// redondeo de ζ en float32 ya desplaza τ ~1e-9; no es error de la fórmula.
TEST(HcrBoundary, ModalTauMatchesSection10) {
    EXPECT_NEAR(BoundaryMemoryAtlas::modalTauS(72.0f, 0.025f), 0.0884194128, 1e-7);
    EXPECT_NEAR(BoundaryMemoryAtlas::modalTauS(117.0f, 0.030f), 0.0453432886, 1e-7);
    EXPECT_NEAR(BoundaryMemoryAtlas::modalTauS(183.0f, 0.040f), 0.0217424786, 1e-7);
    EXPECT_NEAR(BoundaryMemoryAtlas::modalTauS(266.0f, 0.035f), 0.0170950530, 1e-7);
    EXPECT_NEAR(BoundaryMemoryAtlas::modalTauS(391.0f, 0.050f), 0.0081409178, 1e-7);
    EXPECT_NEAR(BoundaryMemoryAtlas::modalTauS(557.0f, 0.060f), 0.0047622664, 1e-7);
    // Más amortiguamiento ⇒ decaimiento más rápido (τ menor).
    EXPECT_GT(BoundaryMemoryAtlas::modalTauS(72.0f, 0.025f),
              BoundaryMemoryAtlas::modalTauS(72.0f, 0.050f));
    // Modos inválidos ⇒ τ = 0, nunca NaN/Inf.
    EXPECT_DOUBLE_EQ(BoundaryMemoryAtlas::modalTauS(0.0f, 0.025f), 0.0);
    EXPECT_DOUBLE_EQ(BoundaryMemoryAtlas::modalTauS(72.0f, 0.0f), 0.0);
    EXPECT_DOUBLE_EQ(BoundaryMemoryAtlas::modalTauS(72.0f, -0.025f), 0.0);
    EXPECT_DOUBLE_EQ(BoundaryMemoryAtlas::modalTauS(
                         std::numeric_limits<float>::quiet_NaN(), 0.025f),
                     0.0);
}

// T011-10: decaimiento modal exp(−t/τ_m): en t = τ la amplitud es 1/e.
TEST(HcrBoundary, ModalAmplitudeDecay) {
    BoundaryMemoryAtlas a;
    EXPECT_TRUE(a.addMode(72.0f, 0.025f));
    EXPECT_TRUE(a.addMode(557.0f, 0.060f));
    EXPECT_EQ(a.modeCount(), 2u);
    const double tau0 = a.modalTauS(0);
    EXPECT_NEAR(a.modalAmplitudeFactor(0, tau0), 0.3678794412, 1e-9);
    EXPECT_NEAR(a.modalAmplitudeFactor(0, 0.0), 1.0, 1e-12);
    EXPECT_LT(a.modalAmplitudeFactor(0, 10.0 * tau0), 1e-4);
    // El modo agudo decae antes: a t = τ del modo grave, el agudo ya cayó más.
    EXPECT_LT(a.modalAmplitudeFactor(1, tau0), a.modalAmplitudeFactor(0, tau0));
    // Índice fuera de rango ⇒ 0; modo inválido no entra.
    EXPECT_DOUBLE_EQ(a.modalAmplitudeFactor(7, 0.1), 0.0);
    EXPECT_FALSE(a.addMode(0.0f, 0.025f));
    EXPECT_FALSE(a.addMode(72.0f, 0.0f));
    EXPECT_EQ(a.modeCount(), 2u);
    // clear() vacía atlas y modos: β_R vuelve a 0.
    a.clear();
    EXPECT_TRUE(a.empty());
    EXPECT_EQ(a.modeCount(), 0u);
    EXPECT_FLOAT_EQ(a.boundaryReliability(), 0.0f);
}

// T011-11: β_R siempre en [0, 1] y appliedMemory respeta el control de UI.
TEST(HcrBoundary, BetaBoundedAndAppliedMemory) {
    auto a = atlasWith({kStable, kUnstable});
    const float beta = a.boundaryReliability();
    EXPECT_GE(beta, 0.0f);
    EXPECT_LE(beta, 1.0f);
    EXPECT_NEAR(a.appliedMemory(0.0f), 0.0f, 1e-7);
    EXPECT_NEAR(a.appliedMemory(0.5f), 0.5f * beta, 1e-7);
    EXPECT_NEAR(a.appliedMemory(1.0f), beta, 1e-7);
    // Control fuera de rango se recorta, no amplifica β_R.
    EXPECT_NEAR(a.appliedMemory(5.0f), beta, 1e-7);
    EXPECT_NEAR(a.appliedMemory(-1.0f), 0.0f, 1e-7);
}

// T011-12: referencias de calibración validan y re-escalan r_q.
TEST(HcrBoundary, ReferencesRescaleReliability) {
    BoundaryMemoryAtlas a;
    EXPECT_TRUE(a.addPath(kStable));
    EXPECT_FALSE(a.setReferences(0.0f, 0.5f));
    EXPECT_FALSE(a.setReferences(0.001f, -0.5f));
    EXPECT_FLOAT_EQ(a.tauRefS(), kHcrDefaultTauRefS);  // sin cambio
    // τ_ref mayor ⇒ la misma σ_τ pesa menos ⇒ r_q sube.
    const float before = a.pathReliability(0);
    EXPECT_TRUE(a.setReferences(0.01f, 0.5f));
    EXPECT_GT(a.pathReliability(0), before);
}
