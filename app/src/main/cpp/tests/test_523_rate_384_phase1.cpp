// test_523_rate_384_phase1.cpp — 2.5.523 Fase 1 (384 kHz): abatimiento de
// hard-codes a 48000.
//
// Criterio de aceptación (auditoría Gemini, ítem 4): host-test que
// inicialice la cadena a 44.1k / 48k / 96k / 192k sin asserts ni
// desbordes. Se añade 384k (la tasa objetivo de Esse).
//
// Qué fija:
//   1. FusedChain::prepare + process a 44100 / 48000 / 96000 / 192000 /
//      384000: salida finita y acotada (sin NaN/Inf, sin desborde).
//   2. Polo Laguerre a 384k: loadGeneziVolterra deriva el polo de
//      sampleRate_ (exp(-1/(0.0125·fs)) = 0.99979 @384k) y el clamp de
//      loadKlippelH2H3 ya NO lo capa (tope viejo 0.9995 lo capaba — mismo
//      patrón que el bug de la 482). A 48k el polo sigue 0.9983.
//   3. El ASRC (omega_effect.cpp) ya no lleva literal 48000: pasa
//      lastConfiguredSr validado. Ese archivo está BLOQUEADO para host
//      (Android-only); su verificación es el build APK de CI, no este
//      test. Aquí solo se fija el contrato de tasa del motor (cadena +
//      polo), que sí compila en host.
//
// Los prepare(48000.0) de constructores y fallbacks perezosos NO se
// tocan: son defaults fail-closed (la cadena siempre prepara a la tasa
// real vía FusedChain::prepare antes de procesar).

#include <cmath>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/new_physics_engine.hpp"

namespace {

void fillSine(std::vector<double>& v, double fs, double freq, double amp) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        v[i] = amp * std::sin(2.0 * 3.14159265358979323846 * freq *
                              static_cast<double>(i) / fs);
    }
}

bool allFiniteBounded(const std::vector<double>& v, double bound) {
    for (double x : v) {
        if (!std::isfinite(x) || std::fabs(x) > bound) return false;
    }
    return true;
}

}  // namespace

// 1. Cadena multi-tasa: prepare + process sin asserts ni desbordes.
TEST(Rate384Phase1, ChainMultiRateFinite) {
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0, 384000.0}) {
        ivanna::fused::FusedChain chain;
        chain.prepare(sr);
        chain.setNeutral();
        const std::size_t n = 8192;
        std::vector<double> l(n), r(n);
        fillSine(l, sr, 1000.0, 0.5);
        fillSine(r, sr, 1000.0, 0.5);
        chain.process(l.data(), r.data(), static_cast<int>(n));
        EXPECT_TRUE(allFiniteBounded(l, 10.0))
            << "cadena a " << sr << " Hz: salida L no finita o desbordada";
        EXPECT_TRUE(allFiniteBounded(r, 10.0))
            << "cadena a " << sr << " Hz: salida R no finita o desbordada";
    }
}

// 2. Polo Laguerre: a 384k NO se capa (0.99979, no 0.9995); a 48k 0.9983.
TEST(Rate384Phase1, LaguerrePoleNotCappedAt384k) {
    float tri[21] = {};
    tri[0] = 0.02f;  // Σ|k| = 0.02 ≤ 0.35 (puerta IVK1)
    const float expected384 = std::exp(-1.0f / (0.0125f * 384000.0f));
    const float expected48 = std::exp(-1.0f / (0.0125f * 48000.0f));
    ASSERT_GT(expected384, 0.9995f) << "el polo 384k debe estar sobre el tope viejo";
    ASSERT_LT(expected384, 0.9999f) << "el polo 384k debe estar bajo el tope nuevo";

    ivanna::newphys::NewPhysicsEngine eng384;
    eng384.prepare(384000.0f);
    ASSERT_TRUE(eng384.loadGeneziVolterra(tri, tri));
    EXPECT_NEAR(eng384.lagPole(), expected384, 1e-5f)
        << "polo @384k: si fuera 0.9995, el clamp viejo lo estaría capando";
    EXPECT_GT(eng384.lagPole(), 0.9995f)
        << "polo @384k debe superar el tope viejo 0.9995";

    ivanna::newphys::NewPhysicsEngine eng48;
    eng48.prepare(48000.0f);
    ASSERT_TRUE(eng48.loadGeneziVolterra(tri, tri));
    EXPECT_NEAR(eng48.lagPole(), expected48, 1e-5f)
        << "polo @48k debe seguir 0.9983 (sin regresión)";
}
