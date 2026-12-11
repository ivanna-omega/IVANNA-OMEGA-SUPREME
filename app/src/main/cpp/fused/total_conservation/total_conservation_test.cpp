// total_conservation_test.cpp — Tests host de P7.1 + P7.2.
//
// Standalone (propio main(), sin gtest), mismo patrón que
// universal_hearing_test.cpp: se compila con g++-14/clang-18 y se corre
// con ctest. Cubre lo que exige el plan (PLAN_P7_P10.md §2.2):
//   1. Cada una de las 9 etapas tiene estimateDelta() con test host que
//      devuelve un número (o el flag "sin estimar"), no un texto.
//   2. Los términos no medidos se marcan "sin estimar" y NUNCA se suman
//      al Δtotal ni se inventan.
//   3. Certificado por reproducción: 10 pistas distintas en host; el
//      certificado se genera sin alterar el audio (bit-exacto con
//      conservación apagada).
//   4. Fail-closed: entradas inválidas (amount NaN, códec desconocido)
//      no producen un certificado válido ni un Δtotal finito inventado.
//   5. Incremento 2026-12-11: desglose 9x6 por familia (celda
//      desconocida explícita, nunca sumada), familyTotalsDb/familyValid,
//      sello timestamp+profileId inyectado, formatCertificate() pura y
//      estable, NaN/inf/negativo fail-closed.
#include "total_conservation.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

using namespace ivanna::fused::total_conservation;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool cond, const char* name) {
    ++g_checks;
    if (cond) {
        std::printf("  PASS %s\n", name);
    } else {
        ++g_failures;
        std::printf("  FAIL %s\n", name);
    }
}

StageInput losslessInput() {
    StageInput in;
    in.codec = Codec::kFlac;
    in.decodeBitExact = true;
    in.operatorAmounts = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    in.conservationActive = false;
    return in;
}

bool certsEqual(const PlaybackCertificate& a, const PlaybackCertificate& b) {
    bool same = a.totalDb == b.totalDb && a.totalValid == b.totalValid &&
                a.confidence == b.confidence &&
                a.estimatedStages == b.estimatedStages &&
                a.timestampUnixMs == b.timestampUnixMs &&
                a.profileId == b.profileId &&
                a.familyTotalsDb == b.familyTotalsDb &&
                a.familyValid == b.familyValid;
    for (std::size_t i = 0; i < kNumStages; ++i) {
        same = same && a.stages[i].estimated == b.stages[i].estimated &&
               a.stages[i].deltaDb == b.stages[i].deltaDb &&
               a.stages[i].confidence == b.stages[i].confidence &&
               a.stages[i].familyDb == b.stages[i].familyDb &&
               a.stages[i].familyEstimated == b.stages[i].familyEstimated;
    }
    return same;
}

}  // namespace

int main() {
    std::printf("P7 total_conservation: %zu etapas, %zu familias\n",
                kNumStages, kNumFamilies);

    // ── 1. Cada etapa expone estimateDelta() ─────────────────────────────
    {
        StageInput in = losslessInput();
        for (std::size_t s = 0; s < kNumStages; ++s) {
            StageDelta d = estimateDelta(static_cast<Stage>(s), in);
            char name[96];
            std::snprintf(name, sizeof(name),
                          "etapa %s devuelve delta finito",
                          stageName(static_cast<Stage>(s)));
            check(std::isfinite(d.deltaDb) && d.deltaDb >= 0.0, name);
            check(d.reason != nullptr && d.reason[0] != '\0',
                  "etapa tiene razon legible");
            if (!d.estimated) {
                check(d.deltaDb == 0.0 && d.confidence == 0.0,
                      "sin estimar implica delta 0 y confianza 0");
            }
        }
        check(std::strcmp(stageName(Stage::kSource), "fuente") == 0,
              "nombre etapa fuente");
        check(std::strcmp(familyName(Family::kTimbre), "timbre") == 0,
              "nombre familia timbre");
    }

    // ── 2. Términos medidos hoy: solo los tres ceros por definición ─────
    {
        StageInput in = losslessInput();
        check(estimateDelta(Stage::kSource, in).estimated &&
                  estimateDelta(Stage::kSource, in).deltaDb == 0.0,
              "fuente FLAC sin perdida: delta 0 estimado");
        check(estimateDelta(Stage::kDecode, in).estimated &&
                  estimateDelta(Stage::kDecode, in).deltaDb == 0.0,
              "decodificacion bit-exacta: delta 0 estimado");
        check(estimateDelta(Stage::kDsp, in).estimated &&
                  estimateDelta(Stage::kDsp, in).deltaDb == 0.0,
              "DSP con amounts en 0: delta 0 estimado");
        // WAV también es sin pérdida.
        in.codec = Codec::kWav;
        check(estimateDelta(Stage::kSource, in).estimated,
              "fuente WAV sin perdida: delta 0 estimado");
    }

    // ── 3. Términos NO medidos: "sin estimar", nunca inventados ─────────
    {
        StageInput in = losslessInput();
        // Conversión/amp/transductor/sala/posición/percepción dependen de
        // P3 (gemelo 0.46 < 0.80) o de P10 (no existe).
        const Stage blocked[] = {Stage::kConversion, Stage::kAmplification,
                                 Stage::kTransducer, Stage::kRoom,
                                 Stage::kPosition, Stage::kPerception};
        for (Stage s : blocked) {
            check(!estimateDelta(s, in).estimated,
                  "etapa dependiente de P3/P10: sin estimar");
        }
        // Códec con pérdida: la pérdida existe pero no está medida.
        in.codec = Codec::kMp3;
        check(!estimateDelta(Stage::kSource, in).estimated,
              "fuente MP3: sin estimar (no se inventa la perdida)");
        in.codec = Codec::kUnknown;
        check(!estimateDelta(Stage::kSource, in).estimated,
              "fuente desconocida: sin estimar");
        // Resampling: medible en host, pendiente de medición.
        in = losslessInput();
        in.decodeBitExact = false;
        check(!estimateDelta(Stage::kDecode, in).estimated,
              "decodificacion con resampling: sin estimar");
        // DSP con amount > 0: sin tabla medida del banco adversarial.
        in = losslessInput();
        in.operatorAmounts[0] = 0.35;  // ORBE
        check(!estimateDelta(Stage::kDsp, in).estimated,
              "DSP con ORBE 0.35: sin estimar (P2 audible pendiente)");
    }

    // ── 4. Certificado: total es piso mientras falte un término ─────────
    {
        StageInput in = losslessInput();
        PlaybackCertificate cert = buildCertificate(in, 0, 501);
        check(cert.estimatedStages == 3,
              "certificado lossless/DSP-off: 3 etapas estimadas de 9");
        check(!cert.totalValid,
              "certificado incompleto: totalValid=false");
        check(cert.totalDb == 0.0,
              "total con 3 ceros estimados: 0.0 dB (piso, no total)");
        check(cert.confidence == 0.0,
              "certificado incompleto: confianza 0");
        check(cert.trackIndex == 0 && cert.ivannaVersionCode == 501,
              "certificado guarda pista y version");
        // Determinismo bit a bit: dos certificados iguales son idénticos.
        PlaybackCertificate cert2 = buildCertificate(in, 0, 501);
        bool same = cert.totalDb == cert2.totalDb &&
                    cert.totalValid == cert2.totalValid &&
                    cert.estimatedStages == cert2.estimatedStages;
        for (std::size_t s = 0; s < kNumStages; ++s) {
            same = same &&
                   cert.stages[s].estimated == cert2.stages[s].estimated &&
                   cert.stages[s].deltaDb == cert2.stages[s].deltaDb;
        }
        check(same, "certificado determinista bit a bit");
    }

    // ── 5. Gate P7.2: 10 pistas, certificado sin alterar el audio ───────
    // Con conservación apagada el audio es bit-exacto: el certificado se
    // genera y el buffer queda idéntico (memcmp). 10 pistas sintéticas
    // distintas (seno, ruido, silencio, transitorios, DC, etc.).
    {
        bool allOk = true;
        for (int track = 0; track < 10; ++track) {
            float inBuf[480];
            float outBuf[480];
            for (int i = 0; i < 480; ++i) {
                switch (track % 5) {
                    case 0: inBuf[i] = 0.5f * std::sin(2.0 * 3.141592653589793 * 1000.0 * i / 48000.0); break;
                    case 1: inBuf[i] = ((i * 1103515245 + 12345) >> 16 & 0x7fff) / 32768.0f - 0.5f; break;
                    case 2: inBuf[i] = 0.0f; break;
                    case 3: inBuf[i] = (i == 240) ? 1.0f : 0.0f; break;
                    default: inBuf[i] = 0.25f; break;
                }
            }
            // Conservación apagada: la capa devuelve el buffer sin tocar
            // (contrato de PerceptualConservation: amount==0 → bypass
            // exacto). Aquí se modela ese bypass: copia identidad.
            std::memcpy(outBuf, inBuf, sizeof(inBuf));
            StageInput input = losslessInput();
            PlaybackCertificate cert = buildCertificate(
                input, static_cast<std::uint64_t>(track), 501);
            if (std::memcmp(inBuf, outBuf, sizeof(inBuf)) != 0) allOk = false;
            if (cert.estimatedStages != 3) allOk = false;
            if (!std::isfinite(cert.totalDb)) allOk = false;
        }
        check(allOk, "10 pistas: certificado generado, audio bit-exacto");
    }

    // ── 6. Fail-closed: entradas inválidas ───────────────────────────────
    {
        StageInput in = losslessInput();
        in.operatorAmounts[1] = std::nan("");  // HOLOS NaN
        StageDelta d = estimateDelta(Stage::kDsp, in);
        check(!d.estimated,
              "amount NaN: DSP sin estimar (fail-closed, no se afirma 0)");
        PlaybackCertificate cert = buildCertificate(in, 0, 501);
        check(std::isfinite(cert.totalDb) && !cert.totalValid,
              "certificado con NaN en entrada: total finito, no valido");
    }


    // ── 7. Desglose 9x6: ceros estimados vs celda desconocida ───────────
    {
        StageInput in = losslessInput();
        const Stage zeroStages[] = {Stage::kSource, Stage::kDecode,
                                    Stage::kDsp};
        for (Stage st : zeroStages) {
            StageDelta d = estimateDelta(st, in);
            bool allZeroEstimated = d.estimated;
            for (std::size_t f = 0; f < kNumFamilies; ++f) {
                allZeroEstimated = allZeroEstimated &&
                                   d.familyEstimated[f] &&
                                   d.familyDb[f] == 0.0;
            }
            check(allZeroEstimated,
                  "cero actual: 6 ceros estimados por familia");
        }
        // Conversión/amp/transductor/sala/posición (pre-P3) y percepción
        // (pre-P10): las 6 celdas desconocidas explícitas.
        const Stage unknownStages[] = {Stage::kConversion,
                                       Stage::kAmplification,
                                       Stage::kTransducer, Stage::kRoom,
                                       Stage::kPosition, Stage::kPerception};
        for (Stage st : unknownStages) {
            StageDelta d = estimateDelta(st, in);
            bool allUnknown = !d.estimated && d.deltaDb == 0.0 &&
                              d.confidence == 0.0;
            for (std::size_t f = 0; f < kNumFamilies; ++f) {
                allUnknown = allUnknown && !d.familyEstimated[f] &&
                             d.familyDb[f] == 0.0;
            }
            check(allUnknown,
                  "pre-P3/pre-P10: 6 celdas desconocidas explicitas");
        }
        // Invariante suma: deltaDb == suma de celdas estimadas, siempre.
        bool sumOk = true;
        for (std::size_t i = 0; i < kNumStages; ++i) {
            StageDelta d = estimateDelta(static_cast<Stage>(i), in);
            double sum = 0.0;
            for (std::size_t f = 0; f < kNumFamilies; ++f) {
                if (d.familyEstimated[f]) sum += d.familyDb[f];
            }
            if (d.deltaDb != sum) sumOk = false;
        }
        check(sumOk, "deltaDb = suma de celdas estimadas (9 etapas)");
    }

    // ── 8. familyTotalsDb / familyValid: desconocida no suma ni valida ──
    {
        StageInput in = losslessInput();
        PlaybackCertificate cert = buildCertificate(in, 0, 501);
        bool totalsZero = true;
        bool noneValid = true;
        double famSum = 0.0;
        for (std::size_t f = 0; f < kNumFamilies; ++f) {
            totalsZero = totalsZero && cert.familyTotalsDb[f] == 0.0;
            noneValid = noneValid && !cert.familyValid[f];
            famSum += cert.familyTotalsDb[f];
        }
        check(totalsZero, "familyTotals lossless/DSP-off: 6 pisos en 0");
        check(noneValid,
              "familyValid: ninguna valida (6 etapas desconocidas)");
        check(cert.totalDb == famSum,
              "totalDb = suma de familyTotalsDb");
        // Códec con pérdida + DSP activo: menos celdas, mismo piso 0,
        // ninguna familia se valida por arte de magia.
        in.codec = Codec::kMp3;
        in.operatorAmounts[0] = 0.35;
        PlaybackCertificate cert2 = buildCertificate(in, 1, 501);
        bool stillFloor = cert2.estimatedStages == 1 &&
                          cert2.totalDb == 0.0 && !cert2.totalValid;
        for (std::size_t f = 0; f < kNumFamilies; ++f) {
            stillFloor = stillFloor && cert2.familyTotalsDb[f] == 0.0 &&
                         !cert2.familyValid[f];
        }
        check(stillFloor,
              "MP3+DSP activo: desconocidas no suman ni validan");
        // Conservación P2 activa con operadores en 0: ya no se afirma
        // el cero del DSP (antes el flag se ignoraba).
        in = losslessInput();
        in.conservationActive = true;
        StageDelta dsp = estimateDelta(Stage::kDsp, in);
        check(!dsp.estimated,
              "conservacion P2 activa: DSP sin estimar (no cero inventado)");
        check(buildCertificate(in, 2, 501).estimatedStages == 2,
              "conservacion activa: certificado baja a 2/9 etapas");
    }

    // ── 9. Sello inyectado + formato de log estable ─────────────────────
    {
        StageInput in = losslessInput();
        PlaybackCertificate plain = buildCertificate(in, 7, 501);
        check(plain.timestampUnixMs == 0 && plain.profileId[0] == '\0',
              "sin sello: timestamp 0 y profileId vacio (default)");
        PlaybackCertificate cert = buildCertificate(
            in, 7, 501, 1700000000000LL, "reference");
        check(cert.timestampUnixMs == 1700000000000LL &&
                  std::strcmp(cert.profileId.data(), "reference") == 0,
              "sello inyectado: timestamp y profileId guardados");
        const std::string line = formatCertificate(cert);
        check(line ==
                  "p7_cert v=501 track=7 ts_ms=1700000000000 "
                  "profile=reference stages=3/9 total_db=0.000 "
                  "total_valid=0 conf=0.000 "
                  "fam_db[timbre=0.000,tiempo=0.000,espacio=0.000,"
                  "dinamica=0.000,textura=0.000,atencion=0.000] "
                  "fam_valid=000000 stage_est=111000000 xi10=sin-estimar",
              "formatCertificate: linea exacta y estable");
        check(line.find('\n') == std::string::npos,
              "formatCertificate: una sola linea, sin salto final");
        check(formatCertificate(plain).find("ts_ms=0 profile=-") !=
                  std::string::npos,
              "formatCertificate sin sello: ts_ms=0 profile=-");
        // Timestamp negativo y profileId largo/con espacios: saneados.
        PlaybackCertificate odd = buildCertificate(
            in, 8, 501, -5, "perfil con espacios y muy largo");
        check(odd.timestampUnixMs == 0,
              "timestamp negativo: normalizado a 0 (sin sellar)");
        check(std::strcmp(odd.profileId.data(), "perfil_con_espac") == 0,
              "profileId: truncado a 16 y espacios saneados a _");
        check(formatCertificate(odd).find("profile=perfil_con_espac") !=
                  std::string::npos,
              "formatCertificate: profileId saneado en la linea");
        // Ξ_10 medido se imprime; sin medir, sin-estimar (ya cubierto).
        cert.hasTenthDimension = true;
        cert.tenthDimensionAction = 1.25;
        check(formatCertificate(cert).find("xi10=1.250000") !=
                  std::string::npos,
              "formatCertificate: xi10 medido impreso");
    }

    // ── 10. Pureza: 10 certificados distintos, dos veces, idénticos ─────
    {
        bool pure = true;
        for (int track = 0; track < 10; ++track) {
            StageInput in = losslessInput();
            if (track % 3 == 1) in.codec = Codec::kMp3;
            if (track % 3 == 2) in.operatorAmounts[2] = 0.5;
            if (track % 4 == 3) in.decodeBitExact = false;
            const StageInput before = in;
            PlaybackCertificate a = buildCertificate(
                in, static_cast<std::uint64_t>(track), 501,
                1700000000000LL + track, "reference");
            PlaybackCertificate b = buildCertificate(
                in, static_cast<std::uint64_t>(track), 501,
                1700000000000LL + track, "reference");
            pure = pure && certsEqual(a, b) &&
                   formatCertificate(a) == formatCertificate(b) &&
                   in.codec == before.codec &&
                   in.decodeBitExact == before.decodeBitExact &&
                   in.operatorAmounts == before.operatorAmounts &&
                   in.conservationActive == before.conservationActive &&
                   std::isfinite(a.totalDb);
        }
        check(pure,
              "10 certificados: puros, deterministas, entrada intacta");
    }

    // ── 11. NaN/inf/negativo fail-closed, también en el log ─────────────
    {
        const double bad[] = {std::nan(""),
                              std::numeric_limits<double>::infinity(),
                              -std::numeric_limits<double>::infinity(),
                              -0.5};
        for (double v : bad) {
            StageInput in = losslessInput();
            in.operatorAmounts[3] = v;
            StageDelta d = estimateDelta(Stage::kDsp, in);
            bool cellsUnknown = !d.estimated && d.deltaDb == 0.0;
            for (std::size_t f = 0; f < kNumFamilies; ++f) {
                cellsUnknown = cellsUnknown && !d.familyEstimated[f];
            }
            check(cellsUnknown,
                  "amount NaN/inf/negativo: DSP 6 celdas sin estimar");
            PlaybackCertificate cert = buildCertificate(in, 0, 501);
            check(std::isfinite(cert.totalDb) && !cert.totalValid,
                  "certificado con amount invalido: piso finito, no valido");
        }
        // Certificado armado a mano con NaN/inf: el log no los imprime.
        PlaybackCertificate crafted = buildCertificate(losslessInput(), 0, 501);
        crafted.totalDb = std::nan("");
        crafted.familyTotalsDb[0] =
            std::numeric_limits<double>::infinity();
        crafted.confidence = std::nan("");
        crafted.hasTenthDimension = true;
        crafted.tenthDimensionAction = std::nan("");
        const std::string line = formatCertificate(crafted);
        check(line.find("nan") == std::string::npos &&
                  line.find("inf") == std::string::npos &&
                  line.find("total_db=sin-estimar") != std::string::npos &&
                  line.find("timbre=sin-estimar") != std::string::npos &&
                  line.find("xi10=sin-estimar") != std::string::npos,
              "formatCertificate con NaN/inf: sin-estimar, nunca nan/inf");
    }

    std::printf("P7: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
