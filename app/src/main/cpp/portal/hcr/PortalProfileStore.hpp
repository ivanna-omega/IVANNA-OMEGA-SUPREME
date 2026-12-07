// PortalProfileStore.hpp — PHA-6 V2 §5.4: perfil local versionado.
// Frente 9 (§17 PASO 3): persistencia del perfil HCR fuera de RT.
//
// Archivo: portal_hcr_profile.json con TODAS las claves de §5.4
// (schema_version, profile_id, output_device_id, layout_type,
// sample_rate, channel_count, speaker_positions, directivity,
// driver_limits, measurement_grid, H, Sigma_H, impulse_responses,
// modal_frequencies, modal_damping, A_modal, B_modal, C_measurement,
// Wc_horizons, Wo_horizons, xi_by_band, curvature_map, flux_map,
// flux_confidence, room_decay_by_band, boundary_paths,
// boundary_confidence, transducer_nonlinearity_profile,
// validation_holdout, measurement_mic_profile,
// relative/absolute_level_flag, calibration_timestamp,
// profile_generation, checksum) + profile_level (nivel N0–N4).
//
// Validación fail-closed en load(): checksum FNV-1a por campos,
// dimensiones, rangos, NaN/Inf, sample rate, layout y versiones. Un
// perfil inválido NO sustituye al actual. loadForDevice() además exige
// que output_device_id coincida con el hash del dispositivo: NUNCA se
// reutiliza un perfil de otro dispositivo/sala sin verificar (§5.4).
//
// 2.5.531 (frente 10, barrido): el perfil MEDIDO añade los campos de
// medición (H por banda, headroom, decaimiento, trayectorias, puntos
// medidos) DESPUÉS del checksum legacy, con su propio checksum medido
// (measuredChecksum). El checksum legacy NO cambia de campos — el test
// del APROX fija su valor exacto (2773710903) y un perfil viejo sin
// campos medidos sigue cargando igual. Un perfil medido
// (calibrationTimestamp != 0) exige además measuredChecksum válido,
// holdout superado (holdoutPassed == 1, holdoutPoints >= 1) y
// measuredPoints >= 4: sin holdout no hay N2 medido.
//
// Niveles: N0 sin perfil (plan N0 activo, M2); N1 topología Genezi
// precargada (M4, sin H medida); N2+ exigen medición (holdout). Sin
// perfil medido en la 520, validation_holdout queda vacío y
// holdoutPending() es true: la medición en el G85 queda pendiente (T033).
// Lectura/escritura FUERA de RT (usan FILE* y std::string: nunca llamar
// desde process()).
//
// API fijada por este frente (documentada aquí, no en otro archivo):
//   PortalProfileStore()               // arranca en N0
//   bool load(path)                    // valida; false ⇒ conserva actual
//   bool loadForDevice(path, hash)     // load + ligadura de dispositivo
//   bool save(path) const              // escribe el perfil actual
//   const HcrProfile& current() const
//   uint32_t currentLevel() const      // N0..N4 del perfil actual
//   bool hasProfile() const            // level > 0 y válido
//   bool holdoutPending() const        // sin puntos holdout medidos
//   bool setCurrent(profile)           // valida antes de aceptar
//   void clearToN0(sampleRate)
//   static HcrProfile makeN0(sampleRate)
//   static HcrProfile makeGeneziN1(sampleRate)         // M4 precargado
//   static HcrProfile makeGeneziN1ForDevice(sr, hash)
//   static HcrProfile makeMeasuredN2(input)            // frente 10: barrido
//   static bool validate(profile, expectedDeviceHashOrNull)
//   static void newProfileId(out, outSize)  // "hcr-" + 32 hex aleatorios
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "PortalHcrTypes.hpp"  // hcrFnv1a, SpeakerLimit, geneziN1Layout()

namespace portal::hcr {

// Ruta instalada del perfil HCR (Magisk; la app solo LEE: el fichero es
// ivanna_data_file 0644 y untrusted_app tiene read — verificado en vivo
// 2026-12-04; la app NUNCA escribe aquí). La auto-carga (C4, 2.5.523)
// lee este archivo al arrancar; si no existe o no valida, fallback N1.
inline constexpr const char* kHcrProfilePath =
    "/data/adb/ivanna_omega/portal_hcr_profile.json";

// FNV-1a incremental (para el checksum por campos de HcrProfile).
[[nodiscard]] inline uint32_t hcrFnv1aUpdate(uint32_t h, const void* p,
                                             size_t n) noexcept {
    const auto* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}

// Perfil HCR persistido (POD, sin std::string). El checksum es FNV-1a
// POR CAMPOS (no sobre la memoria cruda): el struct tiene 6 bytes de
// padding (tras deviceHash y tras layout.kind) que `HcrProfile{}` no
// pone a cero — un checksum raw-memory cambiaría entre dos structs con
// los mismos campos y rompería el round-trip (verificado en host).
// Los arrays de medición grandes (H, IRs, A/B/C, mallas) se guardan como
// arrays JSON vacíos en la 520: sin medición no se fingen (M2/M4). Los
// campos con datos reales en N1 son layout + límites de transductor
// por defecto (NO medidos) + xi/modal vacíos.
struct HcrProfile {
    uint32_t schemaVersion = kHcrSchemaVersion;
    char profileId[40] = {};    // "hcr-" + 32 hex aleatorios, no personal
    char deviceHash[33] = {};   // hash local/efímero; "" = sin ligar
    uint32_t profileLevel = 0;  // N0..N4 (HcrProfileLevel)
    uint32_t generation = 0;
    portal::PortalLayout layout{};
    float sampleRate = 48000.0f;
    uint32_t channelCount = 2;
    float modalFrequencies[kHcrMaxModes] = {};
    float modalDamping[kHcrMaxModes] = {};
    uint32_t modalCount = 0;
    float xiByBand[8] = {};
    uint32_t xiBandCount = 0;
    float curvatureMap[8] = {};
    float fluxMap[8] = {};
    float fluxConfidence = 0.0f;
    float boundaryConfidence = 0.0f;
    float roomDecayByBand[8] = {};
    SpeakerLimit transducerLimits[portal::kMaxSpeakers] = {};
    uint32_t transducerCount = 0;
    // Holdout espacial (§12 T033): puntos no usados en el fit.
    float holdoutErrorDb = 0.0f;
    uint32_t holdoutPoints = 0;
    uint32_t holdoutPassed = 0;  // 0/1
    uint64_t calibrationTimestamp = 0;  // 0 = sin medición
    uint32_t checksum = 0;              // FNV-1a, al final como HcrPlan

    // ── Campos medidos (frente 10, barrido; 0/vacíos sin medición) ───────
    // Niveles RELATIVOS (el micrófono del teléfono no está calibrado en
    // absoluto: la forma de H es lo que corrige, no su nivel absoluto).
    // Bandas: 8, bordes 31.5/63/125/250/500/1k/2k/4k/16k Hz (mismos
    // que RoomSweepAnalyzer::kRoomSweepBandEdgesHz).
    float hDbByBand[8] = {};         // H por banda, dB relativa a la mediana
    float headroomDbByBand[8] = {};  // margen limpio medido por banda, 0..3 dB
    float decayDbPerSecByBand[8] = {};  // decaimiento por banda, dB/s (≤ 0)
    float trajectoryConfidence = 0.0f;  // β_R agregada al guardar (atlas)
    float curvatureConfidence = 0.0f;   // confianza del mapa de curvatura
    float maxExcursionProxy = 0.0f;     // excursión máx. relativa (proxy, 0..10)
    uint32_t measuredPoints = 0;        // puntos medidos (fit + holdout)
    uint32_t earlyPathCount = 0;        // trayectorias guardadas (≤ 16)
    float earlyPathEnergy[16] = {};
    float earlyPathDelaySpreadS[16] = {};
    float earlyPathPhaseSpreadRad[16] = {};
    float earlyPathConfidence[16] = {};
    // Checksum SOLO de los campos medidos (FNV-1a por campos, mismo
    // orden que computeMeasuredChecksum). 0 = sin campos medidos.
    uint32_t measuredChecksum = 0;

    // Checksum FNV-1a POR CAMPOS (excluye el padding del struct; ver
    // nota arriba). El orden de los campos es parte del formato.
    [[nodiscard]] uint32_t computeChecksum() const noexcept {
        uint32_t h = 2166136261u;
        const auto feed = [&h](const void* p, size_t n) noexcept {
            h = hcrFnv1aUpdate(h, p, n);
        };
        feed(&schemaVersion, sizeof(schemaVersion));
        feed(profileId, sizeof(profileId));
        feed(deviceHash, sizeof(deviceHash));
        feed(&profileLevel, sizeof(profileLevel));
        feed(&generation, sizeof(generation));
        const uint32_t kind = static_cast<uint32_t>(layout.kind);
        feed(&kind, sizeof(kind));
        feed(&layout.inputChannels, sizeof(layout.inputChannels));
        feed(&layout.outputChannels, sizeof(layout.outputChannels));
        feed(&layout.speakerCount, sizeof(layout.speakerCount));
        feed(layout.speakers.data(), sizeof(layout.speakers));
        feed(&sampleRate, sizeof(sampleRate));
        feed(&channelCount, sizeof(channelCount));
        feed(modalFrequencies, sizeof(modalFrequencies));
        feed(modalDamping, sizeof(modalDamping));
        feed(&modalCount, sizeof(modalCount));
        feed(xiByBand, sizeof(xiByBand));
        feed(&xiBandCount, sizeof(xiBandCount));
        feed(curvatureMap, sizeof(curvatureMap));
        feed(fluxMap, sizeof(fluxMap));
        feed(&fluxConfidence, sizeof(fluxConfidence));
        feed(&boundaryConfidence, sizeof(boundaryConfidence));
        feed(roomDecayByBand, sizeof(roomDecayByBand));
        feed(transducerLimits, sizeof(transducerLimits));
        feed(&transducerCount, sizeof(transducerCount));
        feed(&holdoutErrorDb, sizeof(holdoutErrorDb));
        feed(&holdoutPoints, sizeof(holdoutPoints));
        feed(&holdoutPassed, sizeof(holdoutPassed));
        feed(&calibrationTimestamp, sizeof(calibrationTimestamp));
        return h;
    }
    void seal() noexcept { checksum = computeChecksum(); }
    [[nodiscard]] bool checksumOk() const noexcept {
        return checksum == computeChecksum();
    }
    // Checksum de los campos medidos (frente 10). NO toca el checksum
    // legacy: un perfil viejo (sin medición) tiene estos campos en 0 y
    // measuredChecksum en 0. Un perfil medido se sella con sealMeasured()
    // y validate() exige measuredChecksumOk() cuando hay medición.
    [[nodiscard]] uint32_t computeMeasuredChecksum() const noexcept {
        uint32_t h = 2166136261u;
        const auto feed = [&h](const void* p, size_t n) noexcept {
            h = hcrFnv1aUpdate(h, p, n);
        };
        feed(hDbByBand, sizeof(hDbByBand));
        feed(headroomDbByBand, sizeof(headroomDbByBand));
        feed(decayDbPerSecByBand, sizeof(decayDbPerSecByBand));
        feed(&trajectoryConfidence, sizeof(trajectoryConfidence));
        feed(&curvatureConfidence, sizeof(curvatureConfidence));
        feed(&maxExcursionProxy, sizeof(maxExcursionProxy));
        feed(&measuredPoints, sizeof(measuredPoints));
        feed(&earlyPathCount, sizeof(earlyPathCount));
        feed(earlyPathEnergy, sizeof(earlyPathEnergy));
        feed(earlyPathDelaySpreadS, sizeof(earlyPathDelaySpreadS));
        feed(earlyPathPhaseSpreadRad, sizeof(earlyPathPhaseSpreadRad));
        feed(earlyPathConfidence, sizeof(earlyPathConfidence));
        return h;
    }
    void sealMeasured() noexcept {
        seal();
        measuredChecksum = computeMeasuredChecksum();
    }
    [[nodiscard]] bool measuredChecksumOk() const noexcept {
        return measuredChecksum == computeMeasuredChecksum();
    }
    // True si el perfil trae medición real (barrido): es lo que distingue
    // el N2 MEDIDO del N2 APROX (que tiene calibrationTimestamp == 0).
    [[nodiscard]] bool isMeasured() const noexcept {
        return calibrationTimestamp != 0;
    }
};

// Entrada del constructor de perfil medido (frente 10). La sesión de
// barrido (RoomSweepSession, app) agrega los puntos y llama al JNI de
// guardado con estos números; el N3 NO se construye aquí: exige flujo
// medido (sensor de intensidad, fluxConfidence >= 0.65) y el barrido
// con un solo micrófono no lo mide — el nivel queda en N2 aunque la
// curvatura sí se haya medido (queda guardada para el futuro N3).
struct MeasuredProfileInput {
    float sampleRate = 48000.0f;
    char deviceHash[33] = {};  // "" = sin ligar (igual que el APROX)
    uint32_t generation = 1;
    float hDbByBand[8] = {};
    float roomDecayDbPerSecByBand[8] = {};
    float xiByBand[8] = {};
    float headroomDbByBand[8] = {};
    uint32_t bandCount = 0;  // 8 con barrido completo
    float modalFrequencies[kHcrMaxModes] = {};
    float modalDamping[kHcrMaxModes] = {};
    uint32_t modalCount = 0;
    float curvatureMap[8] = {};
    float curvatureConfidence = 0.0f;
    float fluxMap[8] = {};        // ceros sin sensor de intensidad
    float fluxConfidence = 0.0f;  // 0 sin sensor de intensidad (N3 no)
    float boundaryConfidence = 0.0f;  // β_R del atlas al guardar
    float trajectoryConfidence = 0.0f;  // β_R agregada (misma que boundary)
    float maxExcursionProxy = 0.0f;
    float reserveDbPerSpeaker[3] = {};  // headroom mín por altavoz (L/R/sub)
    float holdoutErrorDb = 0.0f;
    uint32_t holdoutPoints = 0;
    uint32_t measuredPoints = 0;  // fit + holdout, >= 4 para N2 medido
    uint64_t calibrationTimestampMs = 0;  // != 0: hay medición real
    float pathEnergy[16] = {};
    float pathDelaySpreadS[16] = {};
    float pathPhaseSpreadRad[16] = {};
    float pathConfidence[16] = {};
    uint32_t pathCount = 0;  // ≤ 16, por energía desc.
};

class PortalProfileStore {
public:
    PortalProfileStore() noexcept;

    // Carga y valida; false ⇒ el perfil actual NO cambia. Off-RT.
    bool load(const char* path) noexcept;
    // load() + exige deviceHash == output_device_id del archivo; un
    // archivo sin ligar (hash vacío) se RECHAZA por esta vía (fail-closed).
    bool loadForDevice(const char* path, const char* deviceHash) noexcept;
    // Escribe el perfil actual como JSON §5.4. Off-RT.
    bool save(const char* path) const noexcept;

    [[nodiscard]] const HcrProfile& current() const noexcept;
    [[nodiscard]] uint32_t currentLevel() const noexcept;
    [[nodiscard]] bool hasProfile() const noexcept;
    // True si no hay puntos holdout medidos (N0/N1 en la 520).
    [[nodiscard]] bool holdoutPending() const noexcept;
    // Acepta el perfil solo si validate() pasa. Off-RT.
    bool setCurrent(const HcrProfile& profile) noexcept;
    void clearToN0(float sampleRate = 48000.0f) noexcept;

    [[nodiscard]] static HcrProfile makeN0(float sampleRate) noexcept;
    // N1 Genezi precargado (M4): topología medida, sin H, sin holdout.
    [[nodiscard]] static HcrProfile makeGeneziN1(float sampleRate) noexcept;
    [[nodiscard]] static HcrProfile makeGeneziN1ForDevice(
        float sampleRate, const char* deviceHash) noexcept;
    // N2 MEDIDO (frente 10): construye el perfil desde la agregación del
    // barrido. profileId nuevo "hcr-..." (NO "hcr-aprox-": eso es lo que
    // distingue medido de APROX en el JNI/autoLoad). Nivel siempre 2:
    // N3 exige flujo medido y el barrido no lo mide. El llamador debe
    // haber validado el holdout antes (aquí solo se re-exige en
    // validate(): timestamp != 0 ⇒ holdout superado + >= 4 puntos).
    [[nodiscard]] static HcrProfile makeMeasuredN2(
        const MeasuredProfileInput& in) noexcept;
    // Validación completa (checksum, dims, rangos, NaN/Inf, sample
    // rate, layout, versiones, coherencia de nivel). expectedDeviceHash
    // == nullptr ⇒ no se comprueba la ligadura de dispositivo.
    [[nodiscard]] static bool validate(
        const HcrProfile& p, const char* expectedDeviceHash) noexcept;
    static void newProfileId(char* out, size_t outSize) noexcept;

private:
    HcrProfile current_{};
    bool hasProfile_ = false;
};

}  // namespace portal::hcr
