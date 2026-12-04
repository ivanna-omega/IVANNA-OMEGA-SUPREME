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
