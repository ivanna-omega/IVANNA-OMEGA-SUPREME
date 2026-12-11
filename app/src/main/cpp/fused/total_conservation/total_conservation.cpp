// total_conservation.cpp — P7.1 + P7.2 (ver header para el contrato).
//
// Regla de implementación: un término sin medir devuelve estimated=false.
// Solo dos casos devuelven un número medido hoy:
//   · formato sin pérdida (WAV/FLAC) → Δfuente = 0 por definición;
//   · decodificación bit-exacta → Δdecodificación = 0 por definición;
//   · DSP con los 7 amounts en 0 → Δdsp = 0 (nada activo, nada altera).
// Todo lo demás es "sin estimar" hasta P2 audible / P3 calibrado / P10.
//
// Incremento 2026-12-11: desglose 9x6 por familia (celda desconocida
// explícita, nunca sumada), totales/validez por familia en el
// certificado, sello timestamp+profileId inyectado por el caller y
// formatCertificate() pura (una línea de log estable, sin I/O).
#include "total_conservation.hpp"

#include <cmath>
#include <cstdio>

namespace ivanna::fused::total_conservation {

namespace {

// Confianza del gemelo acústico (P3) a 2026-11-24: ~0.46, por debajo del
// umbral 0.80 de Luna. Mientras no llegue a 0.80, ninguna etapa que
// dependa de P3 puede estimarse. La constante documenta el bloqueo; no
// es un número que el certificado use como si fuera una medición.
inline constexpr double kTwinConfidenceGlobal = 0.46;
inline constexpr double kTwinConfidenceThreshold = 0.80;

// Cierra los invariantes del desglose 9x6: una celda estimada con
// valor no finito o negativo se degrada a desconocida (fail-closed,
// nunca se suma); deltaDb = suma de celdas estimadas; estimated solo
// si las 6 celdas están estimadas, y si no, confidence = 0.
StageDelta finalize(StageDelta d) noexcept {
    double sum = 0.0;
    bool complete = true;
    for (std::size_t f = 0; f < kNumFamilies; ++f) {
        if (d.familyEstimated[f] &&
            (!std::isfinite(d.familyDb[f]) || d.familyDb[f] < 0.0)) {
            d.familyEstimated[f] = false;
        }
        if (d.familyEstimated[f]) {
            sum += d.familyDb[f];
        } else {
            d.familyDb[f] = 0.0;  // sin dato, no un cero medido
            complete = false;
        }
    }
    d.deltaDb = sum;
    d.estimated = complete;
    if (!complete) {
        d.confidence = 0.0;
    }
    return d;
}

// Etapa desconocida: las 6 celdas explícitamente sin estimar.
StageDelta unestimated(const char* reason) noexcept {
    StageDelta d;
    d.reason = reason;
    return finalize(d);
}

// Cero medido por definición: 6 ceros ESTIMADOS (no celdas vacías).
StageDelta zeroMeasured(const char* reason) noexcept {
    StageDelta d;
    d.confidence = 1.0;
    d.reason = reason;
    for (std::size_t f = 0; f < kNumFamilies; ++f) {
        d.familyDb[f] = 0.0;
        d.familyEstimated[f] = true;
    }
    return finalize(d);
}

// profileId corto y seguro para una línea de log: truncado a
// kProfileIdMaxChars, fuera de [A-Za-z0-9._-] se sustituye por '_'
// (un espacio o un salto de línea rompería el formato estable).
void copyProfileId(PlaybackCertificate& cert, const char* profileId) noexcept {
    cert.profileId.fill('\0');
    if (profileId == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < PlaybackCertificate::kProfileIdMaxChars &&
                            profileId[i] != '\0';
         ++i) {
        const char c = profileId[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                        c == '-';
        cert.profileId[i] = ok ? c : '_';
    }
}

}  // namespace

StageDelta estimateDelta(Stage stage, const StageInput& input) noexcept {
    switch (stage) {
        case Stage::kSource:
            switch (input.codec) {
                case Codec::kWav:
                case Codec::kFlac:
                    return zeroMeasured("sin perdida: formato sin perdida");
                case Codec::kMp3:
                case Codec::kAac:
                case Codec::kOpus:
                    return unestimated(
                        "sin estimar: perdida del codec con perdida no "
                        "medida en esta cadena");
                case Codec::kUnknown:
                default:
                    return unestimated(
                        "sin estimar: formato no identificado");
            }
        case Stage::kDecode:
            if (input.decodeBitExact) {
                return zeroMeasured(
                    "bit-exacto: sin resampling ni cambio de sample rate");
            }
            return unestimated(
                "sin estimar: resampling/cambio de sample rate no medido "
                "en host");
        case Stage::kDsp: {
            bool anyActive = false;
            for (double a : input.operatorAmounts) {
                if (!std::isfinite(a)) {
                    // Fail-closed: un amount no finito (NaN/inf) no
                    // permite afirmar que nada altera.
                    return unestimated(
                        "sin estimar: amount de operador no finito");
                }
                if (a < 0.0) {
                    // Amount fuera de [0,1]: entrada inválida, no se
                    // afirma el cero (fail-closed).
                    return unestimated(
                        "sin estimar: amount de operador fuera de rango");
                }
                if (a > 0.0) {
                    anyActive = true;
                }
            }
            if (input.conservationActive) {
                // La conservación P2 activa aplica ganancia: altera la
                // señal y esa alteración no está medida por familia.
                // Antes este flag se ignoraba y se afirmaba Δ=0 con la
                // conservación encendida; eso era un cero inventado.
                return unestimated(
                    "sin estimar: conservacion P2 activa, alteracion no "
                    "medida en el banco adversarial (P1/P2 audible "
                    "pendiente)");
            }
            if (!anyActive) {
                return zeroMeasured(
                    "sin DSP activo: amounts en 0, nada altera");
            }
            return unestimated(
                "sin estimar: alteracion por operador no medida en el "
                "banco adversarial (P1/P2 audible pendiente)");
        }
        case Stage::kConversion:
            return unestimated(
                "sin estimar: ruido y linealidad del DAC JieLi sin medir "
                "(P3, gemelo 0.46 < 0.80)");
        case Stage::kAmplification:
            return unestimated(
                "sin estimar: ganancia/compresion/ruido del Genezi sin "
                "medir (P3; potencia y sensibilidad SIN MEDIR)");
        case Stage::kTransducer:
            return unestimated(
                "sin estimar: respuesta de las bocinas del Genezi sin "
                "medir (P3; sensibilidad SIN MEDIR)");
        case Stage::kRoom:
            return unestimated(
                "sin estimar: modos y RT60 de la sala 4.0x7.0 sin medir "
                "(P3, gemelo 0.46 < 0.80)");
        case Stage::kPosition:
            return unestimated(
                "sin estimar: delta por distancia/desplazamiento sin "
                "calibrar (P3)");
        case Stage::kPerception:
            return unestimated(
                "sin estimar: fatiga/atencion sin modelo (P10 no existe)");
    }
    return unestimated("sin estimar: etapa desconocida");
}

PlaybackCertificate buildCertificate(const StageInput& input,
                                     std::uint64_t trackIndex,
                                     std::uint32_t ivannaVersionCode) noexcept {
    return buildCertificate(input, trackIndex, ivannaVersionCode, 0, nullptr);
}

PlaybackCertificate buildCertificate(const StageInput& input,
                                     std::uint64_t trackIndex,
                                     std::uint32_t ivannaVersionCode,
                                     std::int64_t timestampUnixMs,
                                     const char* profileId) noexcept {
    PlaybackCertificate cert;
    cert.trackIndex = trackIndex;
    cert.ivannaVersionCode = ivannaVersionCode;
    cert.timestampUnixMs = timestampUnixMs > 0 ? timestampUnixMs : 0;
    copyProfileId(cert, profileId);
    cert.totalDb = 0.0;
    cert.estimatedStages = 0;
    cert.confidence = 1.0;
    cert.familyTotalsDb.fill(0.0);
    cert.familyValid.fill(true);
    for (std::size_t s = 0; s < kNumStages; ++s) {
        Stage stage = static_cast<Stage>(s);
        cert.stages[s] = estimateDelta(stage, input);
        const StageDelta& d = cert.stages[s];
        // Agregación celda a celda (9x6): la celda desconocida no suma
        // e invalida su familia; una celda estimada con valor inválido
        // (no finito/negativo) tampoco suma (fail-closed).
        bool stageComplete = true;
        for (std::size_t f = 0; f < kNumFamilies; ++f) {
            if (d.familyEstimated[f] && std::isfinite(d.familyDb[f]) &&
                d.familyDb[f] >= 0.0) {
                cert.familyTotalsDb[f] += d.familyDb[f];
            } else {
                cert.familyValid[f] = false;
                stageComplete = false;
            }
        }
        if (stageComplete && d.estimated) {
            ++cert.estimatedStages;
            if (d.confidence < cert.confidence) {
                cert.confidence = d.confidence;
            }
        }
    }
    for (std::size_t f = 0; f < kNumFamilies; ++f) {
        cert.totalDb += cert.familyTotalsDb[f];
    }
    bool allFamiliesValid = true;
    for (bool v : cert.familyValid) {
        allFamiliesValid = allFamiliesValid && v;
    }
    cert.totalValid =
        (cert.estimatedStages == kNumStages) && allFamiliesValid;
    if (!cert.totalValid) {
        // Con celdas sin estimar, el total y los totales por familia
        // son pisos y la confianza es 0: el certificado no finge saber
        // lo que no sabe.
        cert.confidence = 0.0;
    }
    // Suprimir el warning de variable sin uso si el umbral cambia: el
    // bloqueo P3 está documentado arriba y en el README.
    (void)kTwinConfidenceGlobal;
    (void)kTwinConfidenceThreshold;
    return cert;
}

namespace {

// dB para el log: 3 decimales fijos; no finito/negativo = sin-estimar.
std::string fmtDb(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return "sin-estimar";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}

std::string fmtConf(double v) {
    if (!std::isfinite(v) || v < 0.0 || v > 1.0) {
        return "sin-estimar";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}

}  // namespace

std::string formatCertificate(const PlaybackCertificate& cert) {
    // profileId acotado y saneado también aquí: un certificado armado
    // a mano sin NUL o con espacios no rompe la línea de log.
    std::string profile;
    for (char c : cert.profileId) {
        if (c == '\0') {
            break;
        }
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                        c == '-';
        profile += ok ? c : '_';
    }
    if (profile.empty()) {
        profile = "-";
    }
    char head[256];
    std::snprintf(head, sizeof(head),
                  "p7_cert v=%u track=%llu ts_ms=%lld profile=%s "
                  "stages=%zu/%zu total_db=%s total_valid=%d conf=%s",
                  static_cast<unsigned>(cert.ivannaVersionCode),
                  static_cast<unsigned long long>(cert.trackIndex),
                  static_cast<long long>(cert.timestampUnixMs), profile.c_str(),
                  cert.estimatedStages, kNumStages,
                  fmtDb(cert.totalDb).c_str(), cert.totalValid ? 1 : 0,
                  fmtConf(cert.confidence).c_str());
    std::string out(head);
    out += " fam_db[";
    for (std::size_t f = 0; f < kNumFamilies; ++f) {
        if (f > 0) {
            out += ',';
        }
        out += familyName(static_cast<Family>(f));
        out += '=';
        out += fmtDb(cert.familyTotalsDb[f]);
    }
    out += "] fam_valid=";
    for (bool v : cert.familyValid) {
        out += v ? '1' : '0';
    }
    out += " stage_est=";
    for (const StageDelta& d : cert.stages) {
        out += d.estimated ? '1' : '0';
    }
    out += " xi10=";
    if (cert.hasTenthDimension &&
        std::isfinite(cert.tenthDimensionAction)) {
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%.6f", cert.tenthDimensionAction);
        out += buf;
    } else {
        out += "sin-estimar";
    }
    return out;
}

const char* stageName(Stage stage) noexcept {
    switch (stage) {
        case Stage::kSource: return "fuente";
        case Stage::kDecode: return "decodificacion";
        case Stage::kDsp: return "dsp";
        case Stage::kConversion: return "conversion";
        case Stage::kAmplification: return "amplificacion";
        case Stage::kTransducer: return "transductor";
        case Stage::kRoom: return "sala";
        case Stage::kPosition: return "posicion";
        case Stage::kPerception: return "percepcion";
    }
    return "desconocida";
}

const char* familyName(Family family) noexcept {
    switch (family) {
        case Family::kTimbre: return "timbre";
        case Family::kTime: return "tiempo";
        case Family::kSpace: return "espacio";
        case Family::kDynamics: return "dinamica";
        case Family::kTexture: return "textura";
        case Family::kAttention: return "atencion";
    }
    return "desconocida";
}

}  // namespace ivanna::fused::total_conservation
