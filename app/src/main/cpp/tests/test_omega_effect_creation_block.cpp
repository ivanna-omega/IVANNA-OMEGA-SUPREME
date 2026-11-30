// test_omega_effect_creation_block.cpp — F1 (v2.5.512): passthrough del
// bloque de creación del FusionEngine en omega_process().
//
// omega_effect.cpp está BLOQUEADO para host (REPORT 0021: IvannaFusionCore
// no enlaza en host), así que el test fija la decisión pura en el header
// include/omega_effect_creation_block.hpp (mismo patrón que
// test_effect_sample_rate / test_no_effect_rearm / test_omega_pcm_format)
// y verifica el cableado con un test ESTRUCTURAL sobre el .cpp real
// (precedente: MasterBypass.GuardPlacement):
//
//   1. creationBlockDisposition: tabla de verdad completa — bloque de
//      espera = passthrough; bloque de creación exitosa = passthrough
//      (sin DSP); siguiente bloque con engine listo = procesa; creación
//      fallida / null = passthrough seguro.
//   2. Cableado en omega_process(): el flag createdThisBlock se marca en
//      la rama de creación exitosa; el gate va DESPUÉS del chequeo de fc
//      null y ANTES de fc->processStereo; el gate hace passthrough con el
//      mismo patrón memmove que el resto de salidas tempranas.
//   3. Decisión R1 documentada en el gate: OPCIÓN B (PCM post-ASRC).
//
// Lo que NO se verifica en host es el comportamiento en el callback real
// de AudioFlinger (xrun/tronido al enganchar): se verifica en el
// teléfono (primera activación sin pop/click inaceptable).
#include <gtest/gtest.h>

#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>

#include "../include/omega_effect_creation_block.hpp"

using ivanna::CreationBlockDisposition;
using ivanna::creationBlockDisposition;
using ivanna::shouldPassthroughCreationBlock;

TEST(omega_effect_creation_block, WaitBlockIsPassthrough) {
    // Aún sin crear (espera de tasa / 200 ms, intento no hecho): passthrough.
    const auto d = creationBlockDisposition(/*hadEngine=*/false,
                                            /*createdThisBlock=*/false,
                                            /*engineNull=*/true,
                                            /*creationAttempted=*/false);
    EXPECT_EQ(d, CreationBlockDisposition::kPassthroughWait);
    EXPECT_TRUE(shouldPassthroughCreationBlock(d));
}

TEST(omega_effect_creation_block, CreationBlockIsPassthrough) {
    // Creado con éxito EN ESTE bloque: passthrough PURO (F1), sin DSP.
    const auto d = creationBlockDisposition(/*hadEngine=*/false,
                                            /*createdThisBlock=*/true,
                                            /*engineNull=*/false,
                                            /*creationAttempted=*/true);
    EXPECT_EQ(d, CreationBlockDisposition::kPassthroughCreated);
    EXPECT_TRUE(shouldPassthroughCreationBlock(d));
}

TEST(omega_effect_creation_block, NextBlockProcessesWithReadyEngine) {
    // Siguiente bloque, engine ya existía de antes: procesa con DSP.
    const auto d = creationBlockDisposition(/*hadEngine=*/true,
                                            /*createdThisBlock=*/false,
                                            /*engineNull=*/false,
                                            /*creationAttempted=*/true);
    EXPECT_EQ(d, CreationBlockDisposition::kProcess);
    EXPECT_FALSE(shouldPassthroughCreationBlock(d));
}

TEST(omega_effect_creation_block, FailedCreationIsSafePassthrough) {
    // Creación fallida / engine null tras intento: passthrough seguro, nunca DSP.
    const auto d = creationBlockDisposition(/*hadEngine=*/false,
                                            /*createdThisBlock=*/false,
                                            /*engineNull=*/true,
                                            /*creationAttempted=*/true);
    EXPECT_EQ(d, CreationBlockDisposition::kPassthroughCreateFailed);
    EXPECT_TRUE(shouldPassthroughCreationBlock(d));
    // Aunque el flag de creación estuviera marcado, null manda: sin DSP.
    const auto d2 = creationBlockDisposition(/*hadEngine=*/false,
                                             /*createdThisBlock=*/true,
                                             /*engineNull=*/true,
                                             /*creationAttempted=*/true);
    EXPECT_EQ(d2, CreationBlockDisposition::kPassthroughCreateFailed);
    EXPECT_TRUE(shouldPassthroughCreationBlock(d2));
}

TEST(omega_effect_creation_block, OnlyReadyEngineProcesses) {
    // Tabla de verdad exhaustiva: de las 16 combinaciones, solo
    // (hadEngine=true, createdThisBlock=false, engineNull=false) procesa
    // (creationAttempted es irrelevante para esa decisión).
    for (int had = 0; had <= 1; ++had) {
        for (int created = 0; created <= 1; ++created) {
            for (int nullEngine = 0; nullEngine <= 1; ++nullEngine) {
                for (int attempted = 0; attempted <= 1; ++attempted) {
                    const auto d = creationBlockDisposition(
                        had != 0, created != 0, nullEngine != 0, attempted != 0);
                    const bool expectProcess =
                        (had != 0) && (created == 0) && (nullEngine == 0);
                    EXPECT_EQ(shouldPassthroughCreationBlock(d), !expectProcess)
                        << "had=" << had << " created=" << created
                        << " null=" << nullEngine << " attempted=" << attempted;
                }
            }
        }
    }
}

TEST(omega_effect_creation_block, WiringInOmegaProcess) {
    // Test ESTRUCTURAL (no de comportamiento): lee el .cpp REAL de
    // omega_effect.cpp y verifica el ORDEN del gate F1 dentro de
    // omega_process(): el flag se marca en la creación exitosa, el gate va
    // DESPUÉS del chequeo de fc null y ANTES de fc->processStereo, y hace
    // passthrough con memmove. Si el archivo no se abre, el test FALLA
    // (fail-closed): un test que no puede leer no es un test que pasa.
#ifndef IVANNA_OMEGA_EFFECT_PATH
    FAIL() << "IVANNA_OMEGA_EFFECT_PATH no definido en CMake";
#else
    std::ifstream in(IVANNA_OMEGA_EFFECT_PATH);
    ASSERT_TRUE(in.is_open()) << "no se pudo abrir " << IVANNA_OMEGA_EFFECT_PATH;
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string src = ss.str();

    const auto posProcess = src.find("static int32_t omega_process(");
    ASSERT_NE(posProcess, std::string::npos) << "omega_process no encontrado";

    // El flag se marca en la rama de creación exitosa (tras initSpatial).
    const auto posFlag = src.find("createdThisBlock = true;", posProcess);
    ASSERT_NE(posFlag, std::string::npos)
        << "createdThisBlock = true no encontrado en omega_process";
    const auto posNew = src.find("new (std::nothrow) IvannaFusionEngine", posProcess);
    ASSERT_NE(posNew, std::string::npos) << "creación lazy no encontrada";
    ASSERT_LT(posNew, posFlag)
        << "el flag debe marcarse DESPUÉS del new del FusionEngine";

    // El gate usa la decisión pura del header.
    const auto posGate = src.find(
        "shouldPassthroughCreationBlock(ivanna::creationBlockDisposition(",
        posProcess);
    ASSERT_NE(posGate, std::string::npos)
        << "gate F1 (shouldPassthroughCreationBlock) no encontrado";

    // El gate va DESPUÉS del passthrough de fc null...
    const auto posNullCheck = src.find("PassthroughReason::kFusionCoreNull", posProcess);
    ASSERT_NE(posNullCheck, std::string::npos)
        << "passthrough de fc null no encontrado";
    ASSERT_LT(posNullCheck, posGate)
        << "el gate F1 debe ir DESPUÉS del chequeo de fc null";
    // ...y ANTES del procesado DSP del bloque.
    const auto posDsp = src.find("fc->processStereo(", posProcess);
    ASSERT_NE(posDsp, std::string::npos) << "fc->processStereo no encontrado";
    ASSERT_LT(posGate, posDsp)
        << "el gate F1 debe ir ANTES de fc->processStereo";
    // El gate hace passthrough con memmove antes de retornar.
    const auto posMemmove = src.find("memmove(outBuf->raw, inBuf->raw,", posGate);
    ASSERT_NE(posMemmove, std::string::npos)
        << "memmove de passthrough no encontrado tras el gate F1";
    ASSERT_LT(posMemmove, posDsp)
        << "el memmove del gate F1 debe ir ANTES del DSP";

    // Decisión R1 documentada en el comentario del gate: OPCIÓN B, PCM
    // post-ASRC (va justo antes del gate, después del chequeo de fc null).
    const auto posR1 = src.find("OPCIÓN B", posNullCheck);
    ASSERT_NE(posR1, std::string::npos)
        << "decisión R1 (OPCIÓN B) no documentada junto al gate F1";
    ASSERT_LT(posR1, posGate)
        << "la decisión R1 debe estar documentada antes del gate F1";
    ASSERT_LT(posR1, posDsp)
        << "la decisión R1 debe estar documentada antes del DSP";
#endif
}
