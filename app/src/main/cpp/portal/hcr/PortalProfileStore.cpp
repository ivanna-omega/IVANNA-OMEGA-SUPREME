// PortalProfileStore.cpp — PHA-6 V2 §5.4: JSON del perfil local.
// Escritura/lectura FUERA de RT (FILE*, std::string, random_device).
// El lector es un parser mínimo del subconjunto JSON que escribe el
// escritor: objeto plano con strings, números y arrays de números /
// objetos de altavoz / objetos de límites. Claves desconocidas se
// ignoran; claves obligatorias ausentes ⇒ load() false.
//
// Round-trip exacto de float32: el escritor usa %.9g (9 dígitos
// significativos bastan para round-trip float) y el lector strtof.
#include "PortalProfileStore.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

namespace portal::hcr {
namespace {

// ── Parser mínimo (solo lo que escribe el escritor) ────────────────────────
const char* findKey(const std::string& s, const char* key) noexcept {
    std::string pat = "\"";
    pat += key;
    pat += "\"";
    const size_t pos = s.find(pat);
    if (pos == std::string::npos) return nullptr;
    const char* p = s.c_str() + pos + pat.size();
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    if (*p != ':') return nullptr;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    return p;
}

bool parseString(const char* p, char* out, size_t outSize) noexcept {
    if (p == nullptr || *p != '"' || outSize == 0) return false;
    ++p;
    size_t i = 0;
    while (*p != '\0' && *p != '"') {
        if (*p == '\\' && p[1] != '\0') ++p;  // escape: toma el char literal
        if (i + 1 < outSize) out[i++] = *p;
        ++p;
    }
    if (*p != '"') return false;
    out[i] = '\0';
    return true;
}

bool parseFloat(const char* p, float& out) noexcept {
    if (p == nullptr) return false;
    char* end = nullptr;
    out = std::strtof(p, &end);
    return end != p;
}

bool parseUint(const char* p, uint32_t& out) noexcept {
    if (p == nullptr) return false;
    char* end = nullptr;
    const unsigned long v = std::strtoul(p, &end, 10);
    if (end == p || v > 0xFFFFFFFFul) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

bool parseUint64(const char* p, uint64_t& out) noexcept {
    if (p == nullptr) return false;
    char* end = nullptr;
    out = std::strtoull(p, &end, 10);
    return end != p;
}

// Lee un array JSON de números en out[0..max); devuelve el nº leído
// (0 si el array está vacío). -1 si el texto no es un array.
int parseFloatArray(const char* p, float* out, size_t max) noexcept {
    if (p == nullptr || *p != '[') return -1;
    ++p;
    size_t n = 0;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' ||
               *p == ',')
            ++p;
        if (*p == ']') return static_cast<int>(n);
        if (*p == '\0') return -1;
        char* end = nullptr;
        const float v = std::strtof(p, &end);
        if (end == p) return -1;
        if (n < max) out[n] = v;
        ++n;
        p = end;
    }
    return -1;
}

// Busca "key" dentro de [begin, end) y parsea su float.
bool parseFloatIn(const char* begin, const char* end, const char* key,
                  float& out) noexcept {
    const std::string pat = std::string("\"") + key + "\"";
    const std::string hay(begin, end == nullptr ? 0 : static_cast<size_t>(end - begin));
    const size_t pos = hay.find(pat);
    if (pos == std::string::npos) return false;
    const char* p = begin + pos + pat.size();
    while (p < end && (*p == ' ' || *p == '\t' || *p == ':')) ++p;
    return parseFloat(p, out);
}

bool finiteIn(float v, float lo, float hi) noexcept {
    return std::isfinite(v) && v >= lo && v <= hi;
}

void appendFloat(std::string& s, float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(v));
    s += buf;
}

void appendFloatArray(std::string& s, const float* a, uint32_t n) {
    s += "[";
    for (uint32_t i = 0; i < n; ++i) {
        if (i != 0) s += ", ";
        appendFloat(s, a[i]);
    }
    s += "]";
}

}  // namespace

PortalProfileStore::PortalProfileStore() noexcept {
    current_ = makeN0(48000.0f);
    hasProfile_ = false;
}

void PortalProfileStore::newProfileId(char* out, size_t outSize) noexcept {
    static uint64_t counter = 0;
    if (out == nullptr || outSize < 37) {
        if (out != nullptr && outSize > 0) out[0] = '\0';
        return;
    }
    std::random_device rd;
    const uint64_t a = (static_cast<uint64_t>(rd()) << 32) | rd();
    const uint64_t b =
        ((static_cast<uint64_t>(rd()) << 32) | rd()) ^ (++counter);
    std::snprintf(out, outSize, "hcr-%016llx%016llx",
                  static_cast<unsigned long long>(a),
                  static_cast<unsigned long long>(b));
}

HcrProfile PortalProfileStore::makeN0(float sampleRate) noexcept {
    HcrProfile p{};
    p.schemaVersion = kHcrSchemaVersion;
    newProfileId(p.profileId, sizeof(p.profileId));
    p.deviceHash[0] = '\0';
    p.profileLevel = 0;
    p.generation = 0;
    p.layout = portal::PortalLayout{};
    p.layout.kind = portal::PortalLayoutKind::kAuto;
    p.layout.inputChannels = 2;
    p.layout.outputChannels = 2;
    p.layout.speakerCount = 2;
    p.sampleRate = std::isfinite(sampleRate) ? sampleRate : 48000.0f;
    p.channelCount = 2;
    p.modalCount = 0;
    p.xiBandCount = 0;
    p.fluxConfidence = 0.0f;
    p.boundaryConfidence = 0.0f;
    p.transducerCount = 0;
    p.holdoutPoints = 0;
    p.holdoutPassed = 0;
    p.calibrationTimestamp = 0;
    p.seal();
    return p;
}

HcrProfile PortalProfileStore::makeGeneziN1(float sampleRate) noexcept {
    HcrProfile p{};
    p.schemaVersion = kHcrSchemaVersion;
    newProfileId(p.profileId, sizeof(p.profileId));
    p.deviceHash[0] = '\0';
    p.profileLevel = 1;
    p.generation = 1;
    p.layout = geneziN1Layout();  // M4: topología medida de Esse
    p.sampleRate = std::isfinite(sampleRate) ? sampleRate : 48000.0f;
    p.channelCount = 2;
    p.modalCount = 0;   // sin H medida: modal vacío, no se finge
    p.xiBandCount = 0;
    p.fluxConfidence = 0.0f;      // sin sonda P-U / array: flujo OFF
    p.boundaryConfidence = 0.0f;  // sin medición de frontera
    p.transducerCount = 3;        // L, R + sub: límites POR DEFECTO, no medidos
    for (uint32_t i = 0; i < 3; ++i) p.transducerLimits[i] = SpeakerLimit{};
    p.holdoutPoints = 0;  // sin medición: holdout pendiente (T033)
    p.holdoutPassed = 0;
    p.calibrationTimestamp = 0;
    p.seal();
    return p;
}

HcrProfile PortalProfileStore::makeGeneziN1ForDevice(
    float sampleRate, const char* deviceHash) noexcept {
    HcrProfile p = makeGeneziN1(sampleRate);
    if (deviceHash != nullptr) {
        std::snprintf(p.deviceHash, sizeof(p.deviceHash), "%s", deviceHash);
    }
    p.seal();
    return p;
}

HcrProfile PortalProfileStore::makeMeasuredN2(
    const MeasuredProfileInput& in) noexcept {
    HcrProfile p{};
    p.schemaVersion = kHcrSchemaVersion;
    newProfileId(p.profileId, sizeof(p.profileId));
    if (in.deviceHash[0] != '\0') {
        std::snprintf(p.deviceHash, sizeof(p.deviceHash), "%s", in.deviceHash);
    }
    p.profileLevel = static_cast<uint32_t>(HcrProfileLevel::kN2);
    p.generation = in.generation;
    p.layout = geneziN1Layout();  // misma topología medida de Esse (M4)
    p.sampleRate = std::isfinite(in.sampleRate) ? in.sampleRate : 48000.0f;
    p.channelCount = 2;
    // Modos medidos (el barrido los saca de los picos de |H| < 300 Hz).
    p.modalCount = in.modalCount > kHcrMaxModes ? kHcrMaxModes : in.modalCount;
    for (uint32_t i = 0; i < p.modalCount; ++i) {
        p.modalFrequencies[i] = in.modalFrequencies[i];
        p.modalDamping[i] = in.modalDamping[i];
    }
    // Bandas medidas (8 con barrido completo; menos solo si el análisis
    // falló en alguna banda — validate() exige xiBandCount <= 8).
    p.xiBandCount = in.bandCount > 8 ? 8 : in.bandCount;
    for (uint32_t i = 0; i < p.xiBandCount; ++i) {
        p.xiByBand[i] = in.xiByBand[i];
        p.curvatureMap[i] = in.curvatureMap[i];
        p.fluxMap[i] = in.fluxMap[i];
        p.roomDecayByBand[i] = 0.0f;  // decaimiento en dB/s va aparte
        p.hDbByBand[i] = in.hDbByBand[i];
        p.headroomDbByBand[i] = in.headroomDbByBand[i];
        p.decayDbPerSecByBand[i] = in.roomDecayDbPerSecByBand[i];
    }
    p.fluxConfidence = in.fluxConfidence;      // 0 sin sensor (N3 no)
    p.boundaryConfidence = in.boundaryConfidence;  // β_R del atlas
    p.trajectoryConfidence = in.trajectoryConfidence;
    p.curvatureConfidence = in.curvatureConfidence;
    p.maxExcursionProxy = in.maxExcursionProxy;
    // Límites por altavoz: por defecto, salvo lo MEDIDO — reserva
    // (headroom mín por altavoz) y excursión máxima. El resto (pico/RMS/
    // térmico/THD) sigue sin medirse y queda en default, no se finge.
    p.transducerCount = 3;  // L, R + sub
    for (uint32_t i = 0; i < 3; ++i) {
        p.transducerLimits[i] = SpeakerLimit{};
        p.transducerLimits[i].reserveDb = in.reserveDbPerSpeaker[i];
        p.transducerLimits[i].excursionProxyMax = in.maxExcursionProxy;
    }
    p.holdoutErrorDb = in.holdoutErrorDb;
    p.holdoutPoints = in.holdoutPoints;
    p.holdoutPassed = (in.holdoutPoints >= 1 && in.holdoutErrorDb >= 0.0f &&
                       in.holdoutErrorDb <= 3.0f)
                          ? 1
                          : 0;
    p.measuredPoints = in.measuredPoints;
    p.earlyPathCount = in.pathCount > 16 ? 16 : in.pathCount;
    for (uint32_t i = 0; i < p.earlyPathCount; ++i) {
        p.earlyPathEnergy[i] = in.pathEnergy[i];
        p.earlyPathDelaySpreadS[i] = in.pathDelaySpreadS[i];
        p.earlyPathPhaseSpreadRad[i] = in.pathPhaseSpreadRad[i];
        p.earlyPathConfidence[i] = in.pathConfidence[i];
    }
    p.calibrationTimestamp = in.calibrationTimestampMs;
    p.sealMeasured();  // checksum legacy + checksum medido
    return p;
}

bool PortalProfileStore::validate(const HcrProfile& p,
                                  const char* expectedDeviceHash) noexcept {
    if (p.schemaVersion != kHcrSchemaVersion) return false;
    if (!p.checksumOk()) return false;
    if (p.profileId[0] == '\0' ||
        std::strlen(p.profileId) < 8) return false;
    if (p.profileLevel > static_cast<uint32_t>(HcrProfileLevel::kN4)) return false;
    if (!finiteIn(p.sampleRate, 8000.0f, 192000.0f)) return false;
    if (p.channelCount < 1 || p.channelCount > 8) return false;
    if (p.layout.inputChannels < 1 || p.layout.inputChannels > 8) return false;
    if (p.layout.outputChannels < 1 ||
        p.layout.outputChannels > portal::kMaxSpeakers) return false;
    if (p.layout.speakerCount > portal::kMaxSpeakers) return false;
    if (static_cast<uint32_t>(p.layout.kind) >
        static_cast<uint32_t>(portal::PortalLayoutKind::kArrayN)) return false;
    for (uint32_t i = 0; i < p.layout.speakerCount; ++i) {
        const portal::SpeakerPosition& s = p.layout.speakers[i];
        if (!std::isfinite(s.x_m) || !std::isfinite(s.y_m) ||
            !std::isfinite(s.z_m) || !std::isfinite(s.distance_m)) return false;
        if (s.distance_m < 0.0f || s.distance_m > 100.0f) return false;
        const float norm = std::sqrt(s.x_m * s.x_m + s.y_m * s.y_m +
                                     s.z_m * s.z_m);
        if (std::fabs(norm - s.distance_m) > 0.05f) return false;
    }
    if (p.modalCount > kHcrMaxModes) return false;
    if (p.xiBandCount > 8) return false;
    for (uint32_t i = 0; i < p.modalCount; ++i) {
        if (!finiteIn(p.modalFrequencies[i], 20.0f, 20000.0f)) return false;
        if (!finiteIn(p.modalDamping[i], 0.0001f, 1.0f)) return false;
    }
    for (uint32_t i = 0; i < p.xiBandCount; ++i) {
        if (!finiteIn(p.xiByBand[i], 0.0f, 1.0f)) return false;
        if (!std::isfinite(p.curvatureMap[i])) return false;
        if (!std::isfinite(p.fluxMap[i])) return false;
        if (!finiteIn(p.roomDecayByBand[i], -120.0f, 0.0f)) return false;
    }
    if (!finiteIn(p.fluxConfidence, 0.0f, 1.0f)) return false;
    if (!finiteIn(p.boundaryConfidence, 0.0f, 1.0f)) return false;
    if (p.transducerCount > portal::kMaxSpeakers) return false;
    for (uint32_t i = 0; i < p.transducerCount; ++i) {
        const SpeakerLimit& l = p.transducerLimits[i];
        if (!finiteIn(l.maxPeakDbfs, -60.0f, 0.0f)) return false;
        if (!finiteIn(l.maxRmsDbfs, -60.0f, 0.0f)) return false;
        if (!finiteIn(l.excursionProxyMax, 0.0f, 10.0f)) return false;
        if (!finiteIn(l.thermalMaxC, 20.0f, 150.0f)) return false;
        if (!finiteIn(l.thdMax, 0.0f, 1.0f)) return false;
        if (!finiteIn(l.reserveDb, 0.0f, 20.0f)) return false;
    }
    if (!finiteIn(p.holdoutErrorDb, -120.0f, 120.0f)) return false;
    if (p.holdoutPoints > 64) return false;
    if (p.holdoutPassed > 1) return false;
    // Campos medidos (frente 10): rangos siempre (los ceros de un perfil
    // viejo pasan); las reglas de N2 MEDIDO solo con medición real.
    for (uint32_t i = 0; i < 8; ++i) {
        if (!finiteIn(p.hDbByBand[i], -60.0f, 60.0f)) return false;
        if (!finiteIn(p.headroomDbByBand[i], 0.0f, 3.0f)) return false;
        if (!finiteIn(p.decayDbPerSecByBand[i], -120.0f, 0.0f)) return false;
    }
    if (!finiteIn(p.trajectoryConfidence, 0.0f, 1.0f)) return false;
    if (!finiteIn(p.curvatureConfidence, 0.0f, 1.0f)) return false;
    if (!finiteIn(p.maxExcursionProxy, 0.0f, 10.0f)) return false;
    if (p.measuredPoints > 64) return false;
    if (p.earlyPathCount > 16) return false;
    for (uint32_t i = 0; i < p.earlyPathCount; ++i) {
        if (!std::isfinite(p.earlyPathEnergy[i]) || p.earlyPathEnergy[i] < 0.0f)
            return false;
        if (!std::isfinite(p.earlyPathDelaySpreadS[i]) ||
            p.earlyPathDelaySpreadS[i] < 0.0f)
            return false;
        if (!finiteIn(p.earlyPathPhaseSpreadRad[i], 0.0f, 3.2f)) return false;
        if (!finiteIn(p.earlyPathConfidence[i], 0.0f, 1.0f)) return false;
    }
    // N2 MEDIDO (timestamp != 0): sin holdout superado no hay N2 — el
    // perfil no se da por bueno sin probarse contra puntos que no usó
    // para ajustarse. El APROX tiene timestamp 0 y no entra aquí.
    if (p.calibrationTimestamp != 0) {
        if (!p.measuredChecksumOk()) return false;
        if (p.holdoutPoints < 1 || p.holdoutPassed != 1) return false;
        if (p.measuredPoints < 4) return false;
        if (p.profileLevel < 2) return false;
    }
    // Coherencia de nivel: N2+ exige modos medidos; N4 exige transductor.
    if (p.profileLevel >= 2 && p.modalCount == 0) return false;
    if (p.profileLevel >= 4 && p.transducerCount == 0) return false;
    if (p.profileLevel == 0 && p.modalCount != 0) return false;
    // Ligadura de dispositivo/sala (§5.4): si el llamador exige un
    // dispositivo, el perfil DEBE traer ese hash; un perfil sin ligar
    // no se acepta como perfil de ese dispositivo (usar load() para
    // perfiles sin ligar, p. ej. el N1 precargado sin dispositivo).
    if (expectedDeviceHash != nullptr && expectedDeviceHash[0] != '\0' &&
        (p.deviceHash[0] == '\0' ||
         std::strcmp(p.deviceHash, expectedDeviceHash) != 0)) return false;
    return true;
}

const HcrProfile& PortalProfileStore::current() const noexcept {
    return current_;
}

uint32_t PortalProfileStore::currentLevel() const noexcept {
    return current_.profileLevel;
}

bool PortalProfileStore::hasProfile() const noexcept {
    return hasProfile_ && current_.profileLevel > 0;
}

bool PortalProfileStore::holdoutPending() const noexcept {
    return current_.holdoutPoints == 0;
}

bool PortalProfileStore::setCurrent(const HcrProfile& profile) noexcept {
    if (!validate(profile, nullptr)) return false;
    current_ = profile;
    hasProfile_ = profile.profileLevel > 0;
    return true;
}

void PortalProfileStore::clearToN0(float sampleRate) noexcept {
    current_ = makeN0(sampleRate);
    hasProfile_ = false;
}

bool PortalProfileStore::save(const char* path) const noexcept {
    if (path == nullptr || path[0] == '\0') return false;
    const HcrProfile& p = current_;
    std::string s;
    s += "{\n";
    s += "  \"schema_version\": ";
    s += std::to_string(p.schemaVersion);
    s += ",\n  \"profile_id\": \"";
    s += p.profileId;
    s += "\",\n  \"output_device_id\": \"";
    s += p.deviceHash;
    s += "\",\n  \"profile_level\": ";
    s += std::to_string(p.profileLevel);
    s += ",\n  \"profile_generation\": ";
    s += std::to_string(p.generation);
    s += ",\n  \"layout_type\": ";
    s += std::to_string(static_cast<uint32_t>(p.layout.kind));
    s += ",\n  \"sample_rate\": ";
    appendFloat(s, p.sampleRate);
    s += ",\n  \"channel_count\": ";
    s += std::to_string(p.channelCount);
    s += ",\n  \"speaker_positions\": [";
    for (uint32_t i = 0; i < p.layout.speakerCount; ++i) {
        if (i != 0) s += ", ";
        const portal::SpeakerPosition& sp = p.layout.speakers[i];
        s += "{\"x_m\": ";
        appendFloat(s, sp.x_m);
        s += ", \"y_m\": ";
        appendFloat(s, sp.y_m);
        s += ", \"z_m\": ";
        appendFloat(s, sp.z_m);
        s += ", \"distance_m\": ";
        appendFloat(s, sp.distance_m);
        s += "}";
    }
    s += "],\n  \"directivity\": [],\n  \"driver_limits\": [";
    for (uint32_t i = 0; i < p.transducerCount; ++i) {
        if (i != 0) s += ", ";
        const SpeakerLimit& l = p.transducerLimits[i];
        s += "{\"max_peak_dbfs\": ";
        appendFloat(s, l.maxPeakDbfs);
        s += ", \"max_rms_dbfs\": ";
        appendFloat(s, l.maxRmsDbfs);
        s += ", \"excursion_proxy_max\": ";
        appendFloat(s, l.excursionProxyMax);
        s += ", \"thermal_max_c\": ";
        appendFloat(s, l.thermalMaxC);
        s += ", \"thd_max\": ";
        appendFloat(s, l.thdMax);
        s += ", \"reserve_db\": ";
        appendFloat(s, l.reserveDb);
        s += "}";
    }
    s += "],\n  \"measurement_grid\": [],\n  \"H\": [],\n  \"Sigma_H\": [],\n";
    s += "  \"impulse_responses\": [],\n  \"modal_frequencies\": ";
    appendFloatArray(s, p.modalFrequencies, p.modalCount);
    s += ",\n  \"modal_damping\": ";
    appendFloatArray(s, p.modalDamping, p.modalCount);
    s += ",\n  \"A_modal\": [],\n  \"B_modal\": [],\n  \"C_measurement\": [],\n";
    s += "  \"Wc_horizons\": [],\n  \"Wo_horizons\": [],\n  \"xi_by_band\": ";
    appendFloatArray(s, p.xiByBand, p.xiBandCount);
    s += ",\n  \"curvature_map\": ";
    appendFloatArray(s, p.curvatureMap, p.xiBandCount);
    s += ",\n  \"flux_map\": ";
    appendFloatArray(s, p.fluxMap, p.xiBandCount);
    s += ",\n  \"flux_confidence\": ";
    appendFloat(s, p.fluxConfidence);
    s += ",\n  \"room_decay_by_band\": ";
    appendFloatArray(s, p.roomDecayByBand, p.xiBandCount);
    // Trayectorias tempranas medidas (frente 10): objetos reales; [] sin
    // medición (igual que antes). El atlas en vivo se reconstruye desde
    // aquí (otro frente: autoLoad aún no lo hace — ver reporte 531).
    s += ",\n  \"boundary_paths\": [";
    for (uint32_t i = 0; i < p.earlyPathCount; ++i) {
        if (i != 0) s += ", ";
        s += "{\"energy\": ";
        appendFloat(s, p.earlyPathEnergy[i]);
        s += ", \"delay_spread_s\": ";
        appendFloat(s, p.earlyPathDelaySpreadS[i]);
        s += ", \"phase_spread_rad\": ";
        appendFloat(s, p.earlyPathPhaseSpreadRad[i]);
        s += ", \"confidence\": ";
        appendFloat(s, p.earlyPathConfidence[i]);
        s += "}";
    }
    s += "],\n  \"boundary_confidence\": ";
    appendFloat(s, p.boundaryConfidence);
    // Campos medidos (frente 10): H, headroom y decaimiento por banda.
    s += ",\n  \"h_db_by_band\": ";
    appendFloatArray(s, p.hDbByBand, p.xiBandCount);
    s += ",\n  \"headroom_db_by_band\": ";
    appendFloatArray(s, p.headroomDbByBand, p.xiBandCount);
    s += ",\n  \"decay_db_per_sec_by_band\": ";
    appendFloatArray(s, p.decayDbPerSecByBand, p.xiBandCount);
    s += ",\n  \"trajectory_confidence\": ";
    appendFloat(s, p.trajectoryConfidence);
    s += ",\n  \"curvature_confidence\": ";
    appendFloat(s, p.curvatureConfidence);
    s += ",\n  \"max_excursion_proxy\": ";
    appendFloat(s, p.maxExcursionProxy);
    s += ",\n  \"measured_points\": ";
    s += std::to_string(p.measuredPoints);
    s += ",\n  \"measured_checksum\": ";
    s += std::to_string(p.measuredChecksum);
    s += ",\n  \"transducer_nonlinearity_profile\": [],\n";
    s += "  \"validation_holdout\": {\"error_db\": ";
    appendFloat(s, p.holdoutErrorDb);
    s += ", \"points\": ";
    s += std::to_string(p.holdoutPoints);
    s += ", \"passed\": ";
    s += std::to_string(p.holdoutPassed);
    s += "},\n  \"measurement_mic_profile\": \"\",\n";
    s += "  \"relative_level_flag\": 0,\n  \"calibration_timestamp\": ";
    s += std::to_string(p.calibrationTimestamp);
    s += ",\n  \"checksum\": ";
    s += std::to_string(p.checksum);
    s += "\n}\n";

    std::FILE* f = std::fopen(path, "wb");
    if (f == nullptr) return false;
    const size_t written = std::fwrite(s.data(), 1, s.size(), f);
    const int closed = std::fclose(f);  // un solo fclose, siempre
    return written == s.size() && closed == 0;
}

namespace {

bool parseProfileJson(const std::string& text, HcrProfile& out) noexcept {
    HcrProfile p{};
    const char* q = nullptr;
    uint32_t u = 0;
    float f = 0.0f;
    // Obligatorias: schema_version, profile_id, checksum.
    q = findKey(text, "schema_version");
    if (q == nullptr || !parseUint(q, u)) return false;
    p.schemaVersion = u;
    q = findKey(text, "profile_id");
    if (q == nullptr || !parseString(q, p.profileId, sizeof(p.profileId)))
        return false;
    q = findKey(text, "checksum");
    if (q == nullptr || !parseUint(q, u)) return false;
    p.checksum = u;
    // Opcionales con default sano.
    q = findKey(text, "output_device_id");
    if (q != nullptr) parseString(q, p.deviceHash, sizeof(p.deviceHash));
    q = findKey(text, "profile_level");
    if (q != nullptr && parseUint(q, u)) p.profileLevel = u;
    q = findKey(text, "profile_generation");
    if (q != nullptr && parseUint(q, u)) p.generation = u;
    q = findKey(text, "layout_type");
    if (q != nullptr && parseUint(q, u))
        p.layout.kind = static_cast<portal::PortalLayoutKind>(u);
    q = findKey(text, "sample_rate");
    if (q != nullptr && parseFloat(q, f)) p.sampleRate = f;
    q = findKey(text, "channel_count");
    if (q != nullptr && parseUint(q, u)) p.channelCount = u;
    q = findKey(text, "calibration_timestamp");
    if (q != nullptr) {
        uint64_t t = 0;
        if (parseUint64(q, t)) p.calibrationTimestamp = t;
    }
    // speaker_positions: array de objetos {x_m,y_m,z_m,distance_m}.
    q = findKey(text, "speaker_positions");
    if (q != nullptr && *q == '[') {
        const char* arrEnd = std::strchr(q, ']');  // sin ']' anidados
        if (arrEnd == nullptr) return false;
        const char* cur = q + 1;
        uint32_t n = 0;
        while (*cur != '\0' && cur < arrEnd && n < portal::kMaxSpeakers) {
            const char* open = std::strchr(cur, '{');
            if (open == nullptr || open >= arrEnd) break;
            const char* close = std::strchr(open, '}');
            if (close == nullptr || close > arrEnd) return false;
            portal::SpeakerPosition sp{};
            if (!parseFloatIn(open, close, "x_m", sp.x_m) ||
                !parseFloatIn(open, close, "y_m", sp.y_m) ||
                !parseFloatIn(open, close, "z_m", sp.z_m) ||
                !parseFloatIn(open, close, "distance_m", sp.distance_m))
                return false;
            p.layout.speakers[n++] = sp;
            cur = close + 1;
            if (*cur == ',') ++cur;
            if (*cur == ']') break;
        }
        p.layout.speakerCount = n;
    }
    // driver_limits: array de objetos de límites por altavoz.
    q = findKey(text, "driver_limits");
    if (q != nullptr && *q == '[') {
        const char* arrEnd = std::strchr(q, ']');  // sin ']' anidados
        if (arrEnd == nullptr) return false;
        const char* cur = q + 1;
        uint32_t n = 0;
        while (*cur != '\0' && cur < arrEnd && n < portal::kMaxSpeakers) {
            const char* open = std::strchr(cur, '{');
            if (open == nullptr || open >= arrEnd) break;
            const char* close = std::strchr(open, '}');
            if (close == nullptr || close > arrEnd) return false;
            SpeakerLimit l{};
            if (!parseFloatIn(open, close, "max_peak_dbfs", l.maxPeakDbfs) ||
                !parseFloatIn(open, close, "max_rms_dbfs", l.maxRmsDbfs) ||
                !parseFloatIn(open, close, "excursion_proxy_max",
                              l.excursionProxyMax) ||
                !parseFloatIn(open, close, "thermal_max_c", l.thermalMaxC) ||
                !parseFloatIn(open, close, "thd_max", l.thdMax) ||
                !parseFloatIn(open, close, "reserve_db", l.reserveDb))
                return false;
            p.transducerLimits[n++] = l;
            cur = close + 1;
            if (*cur == ',') ++cur;
            if (*cur == ']') break;
        }
        p.transducerCount = n;
    }
    // Arrays numéricos.
    q = findKey(text, "modal_frequencies");
    if (q != nullptr) {
        const int n = parseFloatArray(q, p.modalFrequencies, kHcrMaxModes);
        if (n < 0) return false;
        p.modalCount = static_cast<uint32_t>(n);
    }
    q = findKey(text, "modal_damping");
    if (q != nullptr) {
        const int n = parseFloatArray(q, p.modalDamping, kHcrMaxModes);
        if (n < 0) return false;
        if (static_cast<uint32_t>(n) != p.modalCount) return false;
    }
    q = findKey(text, "xi_by_band");
    if (q != nullptr) {
        const int n = parseFloatArray(q, p.xiByBand, 8);
        if (n < 0) return false;
        p.xiBandCount = static_cast<uint32_t>(n);
        q = findKey(text, "curvature_map");
        if (q != nullptr) {
            if (parseFloatArray(q, p.curvatureMap, 8) != n) return false;
        }
        q = findKey(text, "flux_map");
        if (q != nullptr) {
            if (parseFloatArray(q, p.fluxMap, 8) != n) return false;
        }
        q = findKey(text, "room_decay_by_band");
        if (q != nullptr) {
            if (parseFloatArray(q, p.roomDecayByBand, 8) != n) return false;
        }
    }
    q = findKey(text, "flux_confidence");
    if (q != nullptr && parseFloat(q, f)) p.fluxConfidence = f;
    q = findKey(text, "boundary_confidence");
    if (q != nullptr && parseFloat(q, f)) p.boundaryConfidence = f;
    // Campos medidos (frente 10): opcionales (un perfil viejo no los
    // trae y queda en 0). Los arrays por banda deben medir lo mismo que
    // xi_by_band cuando hay bandas.
    q = findKey(text, "h_db_by_band");
    if (q != nullptr) {
        const int n = parseFloatArray(q, p.hDbByBand, 8);
        if (n < 0 || (p.xiBandCount > 0 && static_cast<uint32_t>(n) != p.xiBandCount))
            return false;
    }
    q = findKey(text, "headroom_db_by_band");
    if (q != nullptr) {
        const int n = parseFloatArray(q, p.headroomDbByBand, 8);
        if (n < 0 || (p.xiBandCount > 0 && static_cast<uint32_t>(n) != p.xiBandCount))
            return false;
    }
    q = findKey(text, "decay_db_per_sec_by_band");
    if (q != nullptr) {
        const int n = parseFloatArray(q, p.decayDbPerSecByBand, 8);
        if (n < 0 || (p.xiBandCount > 0 && static_cast<uint32_t>(n) != p.xiBandCount))
            return false;
    }
    q = findKey(text, "trajectory_confidence");
    if (q != nullptr && parseFloat(q, f)) p.trajectoryConfidence = f;
    q = findKey(text, "curvature_confidence");
    if (q != nullptr && parseFloat(q, f)) p.curvatureConfidence = f;
    q = findKey(text, "max_excursion_proxy");
    if (q != nullptr && parseFloat(q, f)) p.maxExcursionProxy = f;
    q = findKey(text, "measured_points");
    if (q != nullptr && parseUint(q, u)) p.measuredPoints = u;
    q = findKey(text, "measured_checksum");
    if (q != nullptr && parseUint(q, u)) p.measuredChecksum = u;
    // boundary_paths: array de objetos {energy, delay_spread_s,
    // phase_spread_rad, confidence}; [] sin medición.
    q = findKey(text, "boundary_paths");
    if (q != nullptr && *q == '[') {
        const char* arrEnd = std::strchr(q, ']');
        if (arrEnd == nullptr) return false;
        const char* cur = q + 1;
        uint32_t n = 0;
        while (*cur != '\0' && cur < arrEnd && n < 16) {
            const char* open = std::strchr(cur, '{');
            if (open == nullptr || open >= arrEnd) break;
            const char* close = std::strchr(open, '}');
            if (close == nullptr || close > arrEnd) return false;
            float e = 0.0f, ds = 0.0f, ps = 0.0f, cf = 0.0f;
            if (!parseFloatIn(open, close, "energy", e) ||
                !parseFloatIn(open, close, "delay_spread_s", ds) ||
                !parseFloatIn(open, close, "phase_spread_rad", ps) ||
                !parseFloatIn(open, close, "confidence", cf))
                return false;
            p.earlyPathEnergy[n] = e;
            p.earlyPathDelaySpreadS[n] = ds;
            p.earlyPathPhaseSpreadRad[n] = ps;
            p.earlyPathConfidence[n] = cf;
            ++n;
            cur = close + 1;
            if (*cur == ',') ++cur;
            if (*cur == ']') break;
        }
        p.earlyPathCount = n;
    }
    // validation_holdout: objeto {error_db, points, passed}.
    q = findKey(text, "validation_holdout");
    if (q != nullptr && *q == '{') {
        const char* close = std::strchr(q, '}');
        if (close == nullptr) return false;
        if (!parseFloatIn(q, close, "error_db", p.holdoutErrorDb)) return false;
        const char* pq = std::strstr(q, "\"points\"");
        if (pq != nullptr && pq < close) {
            const char* colon = std::strchr(pq, ':');
            if (colon != nullptr && parseUint(colon + 1, u))
                p.holdoutPoints = u;
        }
        pq = std::strstr(q, "\"passed\"");
        if (pq != nullptr && pq < close) {
            const char* colon = std::strchr(pq, ':');
            if (colon != nullptr && parseUint(colon + 1, u))
                p.holdoutPassed = u;
        }
    }
    // Canales del layout: derivar de channel_count si no hay más datos.
    p.layout.inputChannels = p.channelCount;
    p.layout.outputChannels = p.channelCount;
    out = p;
    return true;
}

bool readWholeFile(const char* path, std::string& out) noexcept {
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size < 0 || size > 1048576) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    const size_t read = std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    if (read != out.size()) return false;
    return true;
}

}  // namespace

bool PortalProfileStore::load(const char* path) noexcept {
    return loadForDevice(path, nullptr);
}

bool PortalProfileStore::loadForDevice(const char* path,
                                       const char* deviceHash) noexcept {
    if (path == nullptr || path[0] == '\0') return false;
    std::string text;
    if (!readWholeFile(path, text)) return false;
    HcrProfile p{};
    if (!parseProfileJson(text, p)) return false;
    if (!validate(p, deviceHash)) return false;
    current_ = p;
    hasProfile_ = p.profileLevel > 0;
    return true;
}

}  // namespace portal::hcr
