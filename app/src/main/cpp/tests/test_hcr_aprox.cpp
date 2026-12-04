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
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "../portal/hcr/PortalHcrTypes.hpp"
#include "../portal/hcr/PortalProfileStore.hpp"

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
    EXPECT_FLOAT_EQ(c.roomCorrection, 50.0f)
        << "APROX: la corrección (cortes) sigue permitida";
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
