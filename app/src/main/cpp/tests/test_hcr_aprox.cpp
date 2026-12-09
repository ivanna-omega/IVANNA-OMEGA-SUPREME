// test_hcr_aprox.cpp — 2.5.523: cableado del perfil HCR APROX N2.
//
// Verifica en host lo que el ítem 523 exige del cableado:
//   1. El perfil instalado (fixture = copia byte a byte del archivo del
//      teléfono /data/adb/ivanna_omega/portal_hcr_profile.json) CARGA con
//      PortalProfileStore::load() y el nivel sube a 2 (checksum FNV-1a
//      2773710903, id "hcr-aprox-20261204-genezi-n2").
//   2. El perfil es honesto APROX: sin holdout medido (holdoutPending),
//      sin medición (calibrationTimestamp 0), reserva 6 dB.
//   3. La guarda de corte: sanitize(..., aprox=true) fuerza maxBoostDb a
//      0 (corrección solo de corte); con aprox=false el N2 medido conserva
//      el tope global ≤ +3 dB.
//   4. Fail-closed: un perfil corrupto (nivel cambiado sin re-sellar) NO
//      carga y no sustituye al actual.
// El JNI (nativeLoadHcrProfile + nativeGetHcrProfileId) NO se prueba aquí
// (exige JVM); se verifica por la build Android de la CI y en vivo por Esse.
// N3 no se prueba: no existe ningún perfil APROX N3 (sin malla medida).
//
// 2.5.528 ítem 1 — puerta APROX + consumo de 10–13:
//   5. sanitize(2, 0, aprox=true, allowed=true) conserva curvatura/flujo
//      con el TOPE APROX (50); sin allowed, o sin aprox, sigue a 0
//      (regresión del gate N3); N3 medido no lleva tope APROX.
//   6. compile(): con curvatura/flujo en 0 el plan es BIT-IDÉNTICO al
//      anterior (identidad, taps=1, mix/ξ de la fórmula M2); con
//      curvatura/flujo > 0, mix/ξ se mueven con deltas numéricos
//      aseverados y el FIR deja de ser identidad (tap retardado +
//      crossfeed), con plan.aproxEstimated=1. Sin APROX no hay consumo.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "../portal/hcr/HcrPlanCompiler.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"
#include "../portal/hcr/PortalProfileStore.hpp"
#include "../portal/hcr/RoomModalStateSpace.hpp"

using namespace portal::hcr;

namespace {

#ifndef IVANNA_HCR_APROX_PROFILE
#error "IVANNA_HCR_APROX_PROFILE no definido: el fixture del perfil APROX falta en CMake"
#endif

const char* kAproxFixture = IVANNA_HCR_APROX_PROFILE;

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool writeFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << content;
    return static_cast<bool>(out);
}

std::string tempPath(const char* name) {
    return (std::filesystem::temp_directory_path() / name).string();
}

}  // namespace

// 1+2. El perfil APROX instalado carga y el nivel es 2; es APROX honesto.
TEST(HcrAprox, LoadInstalledProfileRisesToN2) {
    PortalProfileStore store;
    ASSERT_EQ(store.currentLevel(), 0u) << "el store arranca en N0";
    ASSERT_TRUE(store.load(kAproxFixture)) << "el perfil APROX debe cargar";
    EXPECT_EQ(store.currentLevel(), 2u);
    const HcrProfile& p = store.current();
    EXPECT_EQ(std::string(p.profileId), "hcr-aprox-20261204-genezi-n2");
    EXPECT_TRUE(p.checksumOk()) << "checksum FNV-1a 2773710903";
    EXPECT_EQ(p.checksum, 2773710903u);
    EXPECT_TRUE(store.hasProfile());
    EXPECT_TRUE(store.holdoutPending())
        << "APROX: sin puntos holdout medidos (honesto, no medido)";
    EXPECT_EQ(p.calibrationTimestamp, 0u) << "APROX: sin medición (timestamp 0)";
    EXPECT_EQ(p.holdoutPassed, 0u);
    // Reserva 6 dB en todos los límites de transductor (no 3).
    ASSERT_GT(p.transducerCount, 0u);
    for (uint32_t i = 0; i < p.transducerCount; ++i) {
        EXPECT_FLOAT_EQ(p.transducerLimits[i].reserveDb, 6.0f);
    }
    // N3 no existe: el nivel es 2, no 3.
    EXPECT_NE(store.currentLevel(), 3u);
}

// 3. Guarda de corte: APROX fuerza maxBoostDb a 0; N2 medido conserva ≤3 dB.
TEST(HcrAprox, SanitizeCutOnly) {
    HcrControlsV2 c{};
    c.roomCorrection = 50.0f;
    c.maxBoostDb = 3.0f;
    c.maxCutDb = 6.0f;
    c.sanitize(2, 0.0f, /*aproxProfile=*/true);
    EXPECT_FLOAT_EQ(c.maxBoostDb, 0.0f)
        << "APROX: corrección solo de corte, nunca refuerzo";
    // 2.5.537: con perfil APROX la corrección de sala queda en 0 (el
    // control 21 exige respuesta H medida; APROX no es una respuesta
    // medida). Antes sobrevivía en 50 como "corte"; la decisión 537 es
    // bloquearla en 0 igual que el control 22 en 0 dB.
    EXPECT_FLOAT_EQ(c.roomCorrection, 0.0f)
        << "APROX 537: sin H medida no hay corrección de sala";
    EXPECT_FLOAT_EQ(c.maxCutDb, 6.0f);
    EXPECT_TRUE(c.isValid());

    HcrControlsV2 m{};
    m.roomCorrection = 50.0f;
    m.maxBoostDb = 3.0f;
    m.sanitize(2, 0.0f, /*aproxProfile=*/false);
    EXPECT_FLOAT_EQ(m.maxBoostDb, 3.0f)
        << "N2 medido: el tope global ≤ +3 dB sigue vigente";
    EXPECT_TRUE(m.isValid());

    // Sin el flag, el comportamiento anterior no cambia (default false).
    HcrControlsV2 d{};
    d.maxBoostDb = 3.0f;
    d.sanitize(2, 0.0f);
    EXPECT_FLOAT_EQ(d.maxBoostDb, 3.0f);
}

// 4. Fail-closed: perfil corrupto (nivel 2→3 sin re-sellar) no carga.
TEST(HcrAprox, CorruptProfileRejected) {
    const std::string raw = readFile(kAproxFixture);
    ASSERT_FALSE(raw.empty());
    std::string tampered = raw;
    const std::string from = "\"profile_level\": 2";
    const size_t pos = tampered.find(from);
    ASSERT_NE(pos, std::string::npos);
    tampered.replace(pos, from.size(), "\"profile_level\": 3");

    const std::string tmp = tempPath("ivanna_hcr_aprox_tampered.json");
    ASSERT_TRUE(writeFile(tmp, tampered));
    PortalProfileStore store;
    EXPECT_FALSE(store.load(tmp.c_str()))
        << "checksum roto: el perfil corrupto no debe cargar";
    EXPECT_EQ(store.currentLevel(), 0u) << "el actual no se sustituye";
    std::filesystem::remove(tmp);

    // Truncado también se rechaza.
    const std::string tmp2 = tempPath("ivanna_hcr_aprox_trunc.json");
    ASSERT_TRUE(writeFile(tmp2, raw.substr(0, raw.size() - 5)));
    PortalProfileStore store2;
    EXPECT_FALSE(store2.load(tmp2.c_str()));
    std::filesystem::remove(tmp2);
}

// ── 2.5.528 ítem 1: puerta APROX para 10–13 ─────────────────────────────

namespace {

// Controles activos 2.0 (N0 activo) listos para compile(): enabled=1,
// FOCUS, mezcla 35, apertura 60 ms, umbral 0.65.
HcrControlsV2 activeControls() {
    return HcrControlsV2::defaultsActive20();
}

RoomModalStateSpace syntheticModel() {
    return RoomModalStateSpace::syntheticPrior();
}

}  // namespace

// 5a. APROX autorizado: curvatura/flujo sobreviven con el TOPE 50.
TEST(HcrAprox528, SanitizeAproxCurvatureSurvivesCapped) {
    HcrControlsV2 c{};
    c.wavefrontCurvature = 80.0f;
    c.curvatureWeight = 20.0f;  // huérfano 11: neutro, nunca se fuerza a 0
    c.energyFlow = 90.0f;
    c.flowDirection = 50.0f;  // huérfano 13: neutro, nunca se fuerza a 0
    c.sanitize(2, 0.0f, /*aproxProfile=*/true, /*aproxCurvatureAllowed=*/true);
    EXPECT_FLOAT_EQ(c.wavefrontCurvature, 50.0f) << "tope APROX, no 0..100 libres";
    EXPECT_FLOAT_EQ(c.energyFlow, 50.0f) << "tope APROX, no 0..100 libres";
    EXPECT_FLOAT_EQ(c.curvatureWeight, 20.0f) << "11 neutro sobrevive";
    EXPECT_FLOAT_EQ(c.flowDirection, 50.0f) << "13 neutro sobrevive";
    EXPECT_TRUE(c.isValid());

    // Por debajo del tope no se recorta nada.
    HcrControlsV2 d{};
    d.wavefrontCurvature = 30.0f;
    d.energyFlow = 20.0f;
    d.sanitize(2, 0.0f, true, true);
    EXPECT_FLOAT_EQ(d.wavefrontCurvature, 30.0f);
    EXPECT_FLOAT_EQ(d.energyFlow, 20.0f);
}

// 5b. APROX sin autorización explícita: el gate N3 sigue intacto.
TEST(HcrAprox528, SanitizeAproxNeedsAllowed) {
    HcrControlsV2 c{};
    c.wavefrontCurvature = 40.0f;
    c.energyFlow = 30.0f;
    c.sanitize(2, 0.0f, /*aproxProfile=*/true, /*aproxCurvatureAllowed=*/false);
    EXPECT_FLOAT_EQ(c.wavefrontCurvature, 0.0f)
        << "aprox sin allowed: el flag es la autorización";
    EXPECT_FLOAT_EQ(c.energyFlow, 0.0f);
}

// 5c. Sin APROX: la puerta N3 no se mueve (regresión).
TEST(HcrAprox528, SanitizeNonAproxStillZero) {
    HcrControlsV2 c{};
    c.wavefrontCurvature = 40.0f;
    c.energyFlow = 30.0f;
    c.sanitize(2, 0.0f, /*aproxProfile=*/false, /*aproxCurvatureAllowed=*/false);
    EXPECT_FLOAT_EQ(c.wavefrontCurvature, 0.0f);
    EXPECT_FLOAT_EQ(c.energyFlow, 0.0f);

    HcrControlsV2 d{};
    d.wavefrontCurvature = 40.0f;
    d.energyFlow = 30.0f;
    d.sanitize(1, 0.0f, false, false);
    EXPECT_FLOAT_EQ(d.wavefrontCurvature, 0.0f);
    EXPECT_FLOAT_EQ(d.energyFlow, 0.0f);

    // El default del 4º parámetro es false (fail-closed): una llamada
    // vieja de 3 argumentos con aprox=true NO abre la puerta.
    HcrControlsV2 e{};
    e.wavefrontCurvature = 40.0f;
    e.energyFlow = 30.0f;
    e.sanitize(2, 0.0f, true);
    EXPECT_FLOAT_EQ(e.wavefrontCurvature, 0.0f);
    EXPECT_FLOAT_EQ(e.energyFlow, 0.0f);
}

// 5d. N3 medido: sin tope APROX (el tope es solo para estimados).
TEST(HcrAprox528, SanitizeN3Uncapped) {
    HcrControlsV2 c{};
    c.wavefrontCurvature = 80.0f;
    c.energyFlow = 90.0f;
    c.sanitize(3, 0.0f, /*aproxProfile=*/false, /*aproxCurvatureAllowed=*/false);
    EXPECT_FLOAT_EQ(c.wavefrontCurvature, 80.0f);
    EXPECT_FLOAT_EQ(c.energyFlow, 90.0f);
}

// ── 2.5.528 ítem 1: consumo de 10–13 en compile() ────────────────────────

// 6a. Controles en 0 ⇒ plan BIT-IDÉNTICO al anterior: identidad, taps=1,
// mix/ξ de la fórmula M2, aproxEstimated=0. Es el cerrojo contra
// "cambiar el sonido por defecto al cablear el consumo".
TEST(HcrAprox528, CompileCurvatureZeroIsBitIdentical) {
    const RoomModalStateSpace model = syntheticModel();
    ASSERT_TRUE(model.isValid());
    const double xi0 = computePlanXi(model, 0.060);  // apertura 60 ms
    ASSERT_GT(xi0, 0.0);
    ASSERT_LT(xi0, 0.65);  // la degradación M2 aplica
    const double expectedMix = 0.35 * xi0 / 0.65;

    HcrControlsV2 c = activeControls();  // curvatura/flujo en 0
    HcrPlan plan{};
    ASSERT_TRUE(compile(c, model, 48000.0f, plan));
    EXPECT_EQ(plan.taps, 1u);
    EXPECT_FLOAT_EQ(plan.mix, static_cast<float>(expectedMix));
    EXPECT_FLOAT_EQ(plan.xi, static_cast<float>(xi0));
    EXPECT_EQ(plan.aproxEstimated, 0u);
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i)
            for (uint32_t t = 0; t < kHcrMaxFirTaps; ++t)
                EXPECT_FLOAT_EQ(plan.fir[o][i][t], (o == i && t == 0) ? 1.0f : 0.0f);
    EXPECT_TRUE(validatePlan(plan, 48000.0f));

    // Determinista salvo la generación (cada compile() toma una nueva del
    // contador global sNextGeneration, igual que antes — por eso el
    // checksum cambia): mix/ξ/FIR/aproxEstimated son idénticos y el
    // checksum de cada uno es autoconsistente (sello válido).
    HcrPlan plan2{};
    ASSERT_TRUE(compile(c, model, 48000.0f, plan2));
    EXPECT_FLOAT_EQ(plan2.mix, plan.mix);
    EXPECT_FLOAT_EQ(plan2.xi, plan.xi);
    EXPECT_EQ(plan2.taps, plan.taps);
    EXPECT_EQ(plan2.aproxEstimated, plan.aproxEstimated);
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i)
            for (uint32_t t = 0; t < kHcrMaxFirTaps; ++t)
                EXPECT_FLOAT_EQ(plan2.fir[o][i][t], plan.fir[o][i][t]);
    EXPECT_NE(plan2.generation, plan.generation) << "cada compile toma su generación";
    EXPECT_TRUE(plan.isValid());
    EXPECT_TRUE(plan2.isValid());
    std::printf("[528] xi0=%.6f mix0=%.6f (base M2, curvatura 0)\n", xi0, expectedMix);
}

// 6b. Curvatura > 0 mueve la mezcla con el delta exacto y pone el tap
// retardado (1.0 ms ⇒ tap 48 a 48 kHz), con aproxEstimated=1.
TEST(HcrAprox528, CompileCurvatureModulatesMixAndFir) {
    const RoomModalStateSpace model = syntheticModel();
    HcrControlsV2 base = activeControls();
    HcrPlan p0{};
    ASSERT_TRUE(compile(base, model, 48000.0f, p0));
    const double mix0 = p0.mix;

    HcrControlsV2 c = activeControls();
    c.wavefrontCurvature = 50.0f;  // tope APROX
    c.curvatureWeight = 20.0f;
    HcrPlan p{};
    ASSERT_TRUE(compile(c, model, 48000.0f, p));
    const double kappaHat = static_cast<double>(HcrAproxEstimates{}.curvatureMean);
    const double expectedGain =
        1.0 + kAproxCurvatureMixGain * 0.5 * 0.2 * kappaHat;
    EXPECT_NEAR(p.mix, mix0 * expectedGain, 1e-6)
        << "mix' = mix·(1+0.5·c·w·κ̂)";
    EXPECT_GT(p.mix, mix0);
    EXPECT_FLOAT_EQ(p.xi, p0.xi) << "la curvatura no toca ξ";
    EXPECT_EQ(p.taps, 49u) << "tap retardado a 1.0 ms (tap 48)";
    EXPECT_NEAR(p.fir[0][0][48], 0.10 * 0.5 * 0.2 * kappaHat, 1e-6)
        << "a = 0.10·c·w·κ̂ (el peso 11 modula el tap)";
    EXPECT_NEAR(p.fir[1][1][48], 0.10 * 0.5 * 0.2 * kappaHat, 1e-6);
    EXPECT_NEAR(p.fir[0][0][0], 1.0 - 0.10 * 0.5 * 0.2 * kappaHat, 1e-6);
    EXPECT_EQ(p.aproxEstimated, 1u) << "estimado APROX, nunca N3/medido";
    EXPECT_TRUE(validatePlan(p, 48000.0f));
    std::printf("[528] curvatura 50: mix %.6f -> %.6f, tap48=%.6f\n",
                mix0, static_cast<double>(p.mix),
                static_cast<double>(p.fir[0][0][48]));
}

// 6c. Flujo > 0 sube ξ con el delta exacto y pone crossfeed simétrico
// (dirección 50 = neutro).
TEST(HcrAprox528, CompileFlowModulatesXiAndCrossfeed) {
    const RoomModalStateSpace model = syntheticModel();
    HcrControlsV2 base = activeControls();
    HcrPlan p0{};
    ASSERT_TRUE(compile(base, model, 48000.0f, p0));
    const double xi0 = p0.xi;

    HcrControlsV2 c = activeControls();
    c.energyFlow = 50.0f;  // tope APROX
    c.flowDirection = 50.0f;
    HcrPlan p{};
    ASSERT_TRUE(compile(c, model, 48000.0f, p));
    const double phi = static_cast<double>(HcrAproxEstimates{}.fluxMean);
    const double expectedXi = xi0 + 0.5 * phi * (1.0 - xi0);
    EXPECT_NEAR(p.xi, expectedXi, 1e-6) << "ξ' = ξ + e·φ·(1−ξ)";
    EXPECT_GT(p.xi, xi0);
    EXPECT_GT(p.mix, p0.mix) << "el flujo sostiene la mezcla vía M2";
    EXPECT_EQ(p.taps, 1u) << "sin curvatura no hay tap retardado";
    EXPECT_NEAR(p.fir[0][1][0], 0.20 * 0.5 * phi, 1e-6)
        << "b = 0.20·e·φ (R->L)";
    EXPECT_NEAR(p.fir[1][0][0], 0.20 * 0.5 * phi, 1e-6)
        << "b simétrico (L->R) con dirección 50";
    EXPECT_NEAR(p.fir[0][0][0], 1.0 - 0.20 * 0.5 * phi, 1e-6);
    EXPECT_EQ(p.aproxEstimated, 1u);
    EXPECT_TRUE(validatePlan(p, 48000.0f));
    std::printf("[528] flujo 50: xi %.6f -> %.6f, mix %.6f -> %.6f, b=%.6f\n",
                xi0, static_cast<double>(p.xi), static_cast<double>(p0.mix),
                static_cast<double>(p.mix),
                static_cast<double>(p.fir[0][1][0]));
}

// 6d. La dirección del flujo asimetriza el crossfeed (0 tira a L, 100 a R).
TEST(HcrAprox528, CompileFlowDirectionIsAsymmetric) {
    const RoomModalStateSpace model = syntheticModel();
    const double phi = static_cast<double>(HcrAproxEstimates{}.fluxMean);
    const double bBase = 0.20 * 0.5 * phi;
    HcrControlsV2 cl = activeControls();
    cl.energyFlow = 50.0f;
    cl.flowDirection = 0.0f;
    HcrPlan pl{};
    ASSERT_TRUE(compile(cl, model, 48000.0f, pl));
    EXPECT_GT(pl.fir[0][1][0], pl.fir[1][0][0]) << "dirección 0: más R->L";
    EXPECT_NEAR(pl.fir[0][1][0], bBase * 1.5, 1e-6);
    EXPECT_NEAR(pl.fir[1][0][0], bBase * 0.5, 1e-6);

    HcrControlsV2 cr = activeControls();
    cr.energyFlow = 50.0f;
    cr.flowDirection = 100.0f;
    HcrPlan pr{};
    ASSERT_TRUE(compile(cr, model, 48000.0f, pr));
    EXPECT_LT(pr.fir[0][1][0], pr.fir[1][0][0]) << "dirección 100: más L->R";
    EXPECT_NEAR(pr.fir[0][1][0], bBase * 0.5, 1e-6);
    EXPECT_NEAR(pr.fir[1][0][0], bBase * 1.5, 1e-6);
    EXPECT_TRUE(validatePlan(pl, 48000.0f));
    EXPECT_TRUE(validatePlan(pr, 48000.0f));
}

// 6e. Monótono: más curvatura ⇒ más mezcla y más tap; más flujo ⇒ más ξ.
TEST(HcrAprox528, CompileModulationIsMonotone) {
    const RoomModalStateSpace model = syntheticModel();
    HcrControlsV2 c25 = activeControls();
    c25.wavefrontCurvature = 25.0f;
    HcrPlan p25{};
    ASSERT_TRUE(compile(c25, model, 48000.0f, p25));
    HcrControlsV2 c50 = activeControls();
    c50.wavefrontCurvature = 50.0f;
    HcrPlan p50{};
    ASSERT_TRUE(compile(c50, model, 48000.0f, p50));
    EXPECT_GT(p50.mix, p25.mix);
    EXPECT_GT(p50.fir[0][0][48], p25.fir[0][0][48]);

    HcrControlsV2 e25 = activeControls();
    e25.energyFlow = 25.0f;
    HcrPlan q25{};
    ASSERT_TRUE(compile(e25, model, 48000.0f, q25));
    HcrControlsV2 e50 = activeControls();
    e50.energyFlow = 50.0f;
    HcrPlan q50{};
    ASSERT_TRUE(compile(e50, model, 48000.0f, q50));
    EXPECT_GT(q50.xi, q25.xi);
    EXPECT_GT(q50.fir[0][1][0], q25.fir[0][1][0]);
}

// 6f. Estimaciones medidas (futuro N3) no marcan aproxEstimated, pero la
// modulación es la misma matemática (el flag es procedencia, no sonido).
TEST(HcrAprox528, CompileMeasuredEstimatesClearAproxFlag) {
    const RoomModalStateSpace model = syntheticModel();
    HcrControlsV2 c = activeControls();
    c.wavefrontCurvature = 50.0f;
    c.energyFlow = 50.0f;
    HcrAproxEstimates measured{};
    measured.curvatureMean = 0.8323f;
    measured.fluxMean = 0.4679f;
    measured.aproxEstimated = false;
    HcrPlan pm{};
    ASSERT_TRUE(compileWithEstimates(c, model, 48000.0f, measured, pm));
    HcrPlan pa{};
    ASSERT_TRUE(compile(c, model, 48000.0f, pa));
    EXPECT_EQ(pm.aproxEstimated, 0u);
    EXPECT_EQ(pa.aproxEstimated, 1u);
    EXPECT_FLOAT_EQ(pm.mix, pa.mix);
    EXPECT_FLOAT_EQ(pm.xi, pa.xi);
    EXPECT_FLOAT_EQ(pm.fir[0][0][48], pa.fir[0][0][48]);
}
