// test_abi_v18_fused_snapshot.cpp — ABI v20: fused_* (v18) + hmac[32] (H6)
// + omni_amount (D5) + attack/release del compresor y split HPSS (FORMATO .ivanna).
//
// ABI v18 añade al FINAL del snapshot (antes de crc32) 12 campos
// (fused_azimuth_deg, fused_field_pumping, fused_field_coherence,
// fused_room_size_m, fused_hearing_profile, fused_tonal_curve,
// fused_trim_db, fused_loudness_comp, fused_dyn_safety, fused_dyn_voice,
// fused_transducer_correction, fused_hrtf_wet) — 48 bytes (12×4):
// sizeof 808 -> 856, crc32 804 -> 852, OMEGA_CTRL_VERSION 17 -> 18.
// Ningún campo v17 ni anterior se mueve: la compatibilidad es de prefijo
// (un lector v17 puede leer los primeros 808 bytes de un snapshot v18 y
// seguir viendo sus campos en su sitio; solo ignora la cola fused_* y
// rechaza la versión).
//
// ABI v19 (auditoría 39 H6, 2026-12-01; reconcilia la ABI v18 colisionada:
// 512-audit = HMAC 840 B sin fused_* vs 517 = fused_* 856 B sin HMAC)
// añade DESPUÉS de crc32 hmac[32] (HMAC-SHA256 de [magic .. hmac)):
// sizeof 856 -> 888, OMEGA_CTRL_VERSION 18 -> 19, crc32 se queda en 852,
// hmac en 856. Ningún campo v18 ni anterior se mueve: v19 preserva
// íntegro el layout v18 (fused_* 804..852) y solo añade la cola HMAC.
//
// ABI v20 (2026-12-03/04, v2.5.522, D5 + FORMATO .ivanna, ítems 11-12 de
// la auditoría 521): añade al FINAL (antes de crc32) 5 campos:
// `omni_amount` (amount propio de OmniField en Ruta B), fused_comp_attack_ms,
// fused_comp_release_ms (attack/release del compresor, antes fijos 5/100
// ms sin slot) y fused_split_transient_amount / fused_split_tonal_amount
// (split estructural HPSS, antes validado pero nunca aplicado). 20 bytes:
// sizeof 888 -> 912, crc32 852 -> 872, hmac 856..887 -> 876..907,
// OMEGA_CTRL_VERSION 19 -> 20. Ningún campo v19 ni anterior se mueve
// salvo crc32/hmac (que se desplazan 20 B con la cola): la compatibilidad
// es de prefijo hasta el byte 852.
//
// ABI v21 (2026-12-04, v2.5.525, NEURO en Ruta B): añade al FINAL
// (antes de crc32) 1 campo: `neuro_adaptation` (adaptación del cerebro
// neural 0..1 — antes solo vivía en Ruta A por JNI slot 43; en Ruta B
// brain.adaptation quedaba en m_intensityTarget_, la intensidad maestra
// 0.92, y el perfil .ivanna nunca llegaba). 4 bytes: sizeof SIGUE en 912
// (v20 tenía 908 útiles + 4 de tail padding; el campo nuevo ocupa justo
// ese padding), crc32 872 -> 876, hmac 876..907 -> 880..911 (sin tail
// padding), OMEGA_CTRL_VERSION 20 -> 21. Ningún campo v20 ni anterior se
// mueve salvo crc32/hmac (que se desplazan 4 B con la cola): la
// compatibilidad es de prefijo hasta el byte 872.
//
// Este test fija el contrato completo de ABI v21 (hereda todo el contrato
// v18 de los fused_* — verificado aquí — y añade el hmac, omni_amount,
// los 4 campos comp/split y neuro_adaptation):
//   1. Versión 21 y tamaño exacto 912 (igual que v20: el campo nuevo
//      ocupa el tail padding).
//   2. Offset exacto de cada uno de los 12 campos fused_* y de los 5
//      campos v20 + neuro_adaptation (v21), más crc32 (876) y hmac en
//      880 (32 B, termina en 912 = sizeof, sin tail padding).
//   3. makeDefault(): los 12 campos con sus defaults (iguales que
//      FusedControls en Kotlin) + omni_amount 1.0 (campo pleno), los 4
//      campos comp/split con sus defaults y neuro_adaptation 1.0
//      (adaptación plena, valor vivo de Ruta A); snapshot válido
//      (magic+versión+CRC).
//   4. makeNeutral(): espejo de FusedControls.setNeutral() + omni_amount 0,
//      split en bypass y neuro_adaptation 0.0; snapshot válido.
//   5. Round-trip con CRC: valores no-default en los 12 campos + los 5
//      v20 + neuro_adaptation sobreviven a una copia byte a byte (memcpy)
//      y el CRC sigue válido; corromper un byte de un campo fused_* (o
//      de neuro_adaptation) invalida el CRC (están dentro del área
//      cubierta por el CRC, [magic .. crc32)).
//   6. Compatibilidad de prefijo: los offsets de los campos v17 y
//      anteriores NO se movieron.
//
// Sin NDK, sin red: solo el header. Escrito contra ABI v21 (OMEGA_CTRL_VERSION
// 21, sizeof 912); el layout fused_* es el de v18, preservado íntegro.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../include/omega_control_bus.h"

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool ok, const char* name) {
    if (ok) {
        ++g_pass;
        std::printf("  PASS: %s\n", name);
    } else {
        ++g_fail;
        std::printf("  FALLA: %s\n", name);
    }
}

bool near(float a, float b, float eps = 1e-6f) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

int main() {
    using namespace ivanna;

    // 1. Versión y tamaño exactos de ABI v21.
    check(OMEGA_CTRL_VERSION == 21u, "v21: OMEGA_CTRL_VERSION == 21");
    check(sizeof(OmegaDspSnapshot) == 912u, "v21: sizeof(OmegaDspSnapshot) == 912 (igual que v20: el campo nuevo ocupa el tail padding)");

    // 2. Offsets exactos de los 12 campos fused_* (en el orden del struct) y crc32.
    check(offsetof(OmegaDspSnapshot, fused_azimuth_deg) == 804u, "v18: fused_azimuth_deg @804");
    check(offsetof(OmegaDspSnapshot, fused_field_pumping) == 808u, "v18: fused_field_pumping @808");
    check(offsetof(OmegaDspSnapshot, fused_field_coherence) == 812u, "v18: fused_field_coherence @812");
    check(offsetof(OmegaDspSnapshot, fused_room_size_m) == 816u, "v18: fused_room_size_m @816");
    check(offsetof(OmegaDspSnapshot, fused_hearing_profile) == 820u, "v18: fused_hearing_profile @820");
    check(offsetof(OmegaDspSnapshot, fused_tonal_curve) == 824u, "v18: fused_tonal_curve @824");
    check(offsetof(OmegaDspSnapshot, fused_trim_db) == 828u, "v18: fused_trim_db @828");
    check(offsetof(OmegaDspSnapshot, fused_loudness_comp) == 832u, "v18: fused_loudness_comp @832");
    check(offsetof(OmegaDspSnapshot, fused_dyn_safety) == 836u, "v18: fused_dyn_safety @836");
    check(offsetof(OmegaDspSnapshot, fused_dyn_voice) == 840u, "v18: fused_dyn_voice @840");
    check(offsetof(OmegaDspSnapshot, fused_transducer_correction) == 844u, "v18: fused_transducer_correction @844");
    check(offsetof(OmegaDspSnapshot, fused_hrtf_wet) == 848u, "v18: fused_hrtf_wet @848");
    // 5 campos v20: omni_amount (D5) + attack/release + split HPSS (.ivanna).
    check(offsetof(OmegaDspSnapshot, omni_amount) == 852u, "v20: omni_amount @852");
    check(offsetof(OmegaDspSnapshot, fused_comp_attack_ms) == 856u, "v20: fused_comp_attack_ms @856");
    check(offsetof(OmegaDspSnapshot, fused_comp_release_ms) == 860u, "v20: fused_comp_release_ms @860");
    check(offsetof(OmegaDspSnapshot, fused_split_transient_amount) == 864u, "v20: fused_split_transient_amount @864");
    check(offsetof(OmegaDspSnapshot, fused_split_tonal_amount) == 868u, "v20: fused_split_tonal_amount @868");
    // 1 campo v21: neuro_adaptation (NEURO en Ruta B).
    check(offsetof(OmegaDspSnapshot, neuro_adaptation) == 872u, "v21: neuro_adaptation @872");
    check(offsetof(OmegaDspSnapshot, crc32) == 876u, "v21: crc32 @876");
    // Los 12 campos fused_* son contiguos y ocupan exactamente [804, 852);
    // tras ellos va omni_amount (v20, [852, 856)), luego los 4 campos
    // comp/split [856, 872), luego neuro_adaptation (v21, [872, 876)),
    // luego crc32, y tras crc32 el hmac[32] de v19 ([880, 912)).
    check(offsetof(OmegaDspSnapshot, consv_inertia) + sizeof(float) ==
              offsetof(OmegaDspSnapshot, fused_azimuth_deg),
          "v18: bloque consv_* contiguo, termina justo en fused_azimuth_deg");
    check(offsetof(OmegaDspSnapshot, fused_hrtf_wet) + sizeof(float) ==
              offsetof(OmegaDspSnapshot, omni_amount),
          "v20: bloque fused_* contiguo, termina justo en omni_amount");
    check(offsetof(OmegaDspSnapshot, omni_amount) + sizeof(float) ==
              offsetof(OmegaDspSnapshot, fused_comp_attack_ms),
          "v20: omni_amount contiguo, termina justo en fused_comp_attack_ms");
    check(offsetof(OmegaDspSnapshot, fused_split_tonal_amount) + sizeof(float) ==
              offsetof(OmegaDspSnapshot, neuro_adaptation),
          "v21: bloque v20 contiguo, termina justo en neuro_adaptation");
    check(offsetof(OmegaDspSnapshot, neuro_adaptation) + sizeof(float) ==
              offsetof(OmegaDspSnapshot, crc32),
          "v21: neuro_adaptation contiguo, termina justo en crc32");
    check(offsetof(OmegaDspSnapshot, hmac) == 880u, "v21: hmac @880");
    check(offsetof(OmegaDspSnapshot, crc32) + sizeof(uint32_t) ==
              offsetof(OmegaDspSnapshot, hmac),
          "v21: crc32 contiguo, termina justo en hmac");
    check(offsetof(OmegaDspSnapshot, hmac) + 32u == 912u,
          "v21: hmac[32] contiguo, termina en 912 == sizeof (sin tail padding)");
    check(offsetof(OmegaDspSnapshot, hmac) + 32u == sizeof(OmegaDspSnapshot),
          "v21: hmac termina justo en sizeof");

    // 3. makeDefault(): los 12 campos con sus defaults (iguales que
    // FusedControls en Kotlin); snapshot válido.
    const OmegaDspSnapshot d = OmegaDspSnapshot::makeDefault();
    check(d.isValid(), "default: snapshot valido (magic/version/CRC)");
    check(near(d.fused_azimuth_deg, 0.0f), "default: fused_azimuth_deg 0.0");
    check(near(d.fused_field_pumping, 0.0f), "default: fused_field_pumping 0.0");
    check(near(d.fused_field_coherence, 0.8f), "default: fused_field_coherence 0.8");
    check(near(d.fused_room_size_m, 5.0f), "default: fused_room_size_m 5.0");
    check(d.fused_hearing_profile == 0, "default: fused_hearing_profile 0 (plano)");
    check(d.fused_tonal_curve == 1, "default: fused_tonal_curve 1 (Harman)");
    check(near(d.fused_trim_db, 0.0f), "default: fused_trim_db 0.0");
    check(d.fused_loudness_comp == 1u, "default: fused_loudness_comp 1");
    check(near(d.fused_dyn_safety, 1.0f), "default: fused_dyn_safety 1.0");
    check(near(d.fused_dyn_voice, 0.0f), "default: fused_dyn_voice 0.0");
    check(near(d.fused_transducer_correction, 1.0f), "default: fused_transducer_correction 1.0");
    check(near(d.fused_hrtf_wet, 1.0f), "default: fused_hrtf_wet 1.0");
    // v20 (D5): OmniField a campo pleno por defecto.
    check(near(d.omni_amount, 1.0f), "default: omni_amount 1.0 (campo pleno)");
    // v2.5.522 (D4): defaults HOLOS en ATREVIDA (antes 1.0/3.0/0.5, que
    // no importaban porque el sync no los leía; ahora son el sonido vivo
    // pre-push y deben ser los del preset).
    check(near(d.holos_spread, 1.2f), "default: holos_spread 1.2 (ATREVIDA)");
    check(near(d.holos_proximity_db, 6.0f), "default: holos_proximity_db 6.0 (ATREVIDA)");
    check(near(d.holos_diffuse, 0.85f), "default: holos_diffuse 0.85 (ATREVIDA)");
    // v20: attack/release con los fijos de la 521; split en bypass.
    check(near(d.fused_comp_attack_ms, 5.0f), "default: fused_comp_attack_ms 5.0");
    check(near(d.fused_comp_release_ms, 100.0f), "default: fused_comp_release_ms 100.0");
    check(near(d.fused_split_transient_amount, 0.0f), "default: fused_split_transient_amount 0.0");
    check(near(d.fused_split_tonal_amount, 1.0f), "default: fused_split_tonal_amount 1.0");
    // v21: NEURO con adaptación plena (valor vivo de Ruta A).
    check(near(d.neuro_adaptation, 1.0f), "default: neuro_adaptation 1.0 (adaptacion plena)");

    // 4. makeNeutral(): espejo de FusedControls.setNeutral().
    const OmegaDspSnapshot n = OmegaDspSnapshot::makeNeutral();
    check(n.isValid(), "neutral: snapshot valido (magic/version/CRC)");
    check(near(n.fused_azimuth_deg, 0.0f), "neutral: fused_azimuth_deg 0.0");
    check(near(n.fused_field_pumping, 0.0f), "neutral: fused_field_pumping 0.0");
    check(near(n.fused_field_coherence, 0.8f), "neutral: fused_field_coherence 0.8");
    check(near(n.fused_room_size_m, 5.0f), "neutral: fused_room_size_m 5.0");
    check(n.fused_hearing_profile == 0, "neutral: fused_hearing_profile 0");
    check(n.fused_tonal_curve == 0, "neutral: fused_tonal_curve 0 (plana)");
    check(near(n.fused_trim_db, 0.0f), "neutral: fused_trim_db 0.0");
    check(n.fused_loudness_comp == 0u, "neutral: fused_loudness_comp 0");
    check(near(n.fused_dyn_safety, 0.0f), "neutral: fused_dyn_safety 0.0");
    check(near(n.fused_dyn_voice, 0.0f), "neutral: fused_dyn_voice 0.0");
    check(near(n.fused_transducer_correction, 0.0f), "neutral: fused_transducer_correction 0.0");
    check(near(n.fused_hrtf_wet, 0.0f), "neutral: fused_hrtf_wet 0.0");
    // v20 (D5): neutro = OmniField apagado (espejo de setNeutral()).
    check(near(n.omni_amount, 0.0f), "neutral: omni_amount 0.0");
    // v20: neutro = split en bypass; attack/release en sus defaults.
    check(near(n.fused_comp_attack_ms, 5.0f), "neutral: fused_comp_attack_ms 5.0");
    check(near(n.fused_comp_release_ms, 100.0f), "neutral: fused_comp_release_ms 100.0");
    check(near(n.fused_split_transient_amount, 0.0f), "neutral: fused_split_transient_amount 0.0");
    check(near(n.fused_split_tonal_amount, 1.0f), "neutral: fused_split_tonal_amount 1.0");
    // v21: neutro = NEURO apagado (espejo de FusedControls.setNeutral()).
    check(near(n.neuro_adaptation, 0.0f), "neutral: neuro_adaptation 0.0");

    // 5. Round-trip con CRC: valores no-default en los 12 campos sobreviven
    // a una copia byte a byte y el CRC sigue válido; corromper un byte de un
    // campo fused_* invalida el CRC.
    {
        OmegaDspSnapshot s = OmegaDspSnapshot::makeDefault();
        s.fused_azimuth_deg = -45.0f;
        s.fused_field_pumping = 0.25f;
        s.fused_field_coherence = 0.6f;
        s.fused_room_size_m = 7.0f;  // sala de Esse: 4.0 x 7.0 m
        s.fused_hearing_profile = 2;
        s.fused_tonal_curve = 2;
        s.fused_trim_db = 3.5f;  // prioridad F-6: ganancia neta
        s.fused_loudness_comp = 0u;
        s.fused_dyn_safety = 0.5f;
        s.fused_dyn_voice = 0.75f;
        s.fused_transducer_correction = 0.4f;
        s.fused_hrtf_wet = 0.3f;
        s.fused_comp_attack_ms = 10.0f;   // voodoo_child.ivanna.json
        s.fused_comp_release_ms = 120.0f;
        s.fused_split_transient_amount = 0.46f;
        s.fused_split_tonal_amount = 1.0f;
        s.neuro_adaptation = 0.3f;  // 2112.ivanna.json (re-afinado)
        s.stampCrc();
        check(s.isValid(), "round-trip: snapshot con fused_* no-default valido tras stampCrc()");

        OmegaDspSnapshot copy{};
        std::memcpy(&copy, &s, sizeof(OmegaDspSnapshot));
        check(copy.isValid(), "round-trip: copia memcpy sigue valida (CRC)");
        check(near(copy.fused_azimuth_deg, -45.0f), "round-trip: fused_azimuth_deg -45 sobrevive");
        check(near(copy.fused_field_pumping, 0.25f), "round-trip: fused_field_pumping 0.25 sobrevive");
        check(near(copy.fused_field_coherence, 0.6f), "round-trip: fused_field_coherence 0.6 sobrevive");
        check(near(copy.fused_room_size_m, 7.0f), "round-trip: fused_room_size_m 7.0 sobrevive");
        check(copy.fused_hearing_profile == 2, "round-trip: fused_hearing_profile 2 sobrevive");
        check(copy.fused_tonal_curve == 2, "round-trip: fused_tonal_curve 2 sobrevive");
        check(near(copy.fused_trim_db, 3.5f), "round-trip: fused_trim_db 3.5 sobrevive");
        check(copy.fused_loudness_comp == 0u, "round-trip: fused_loudness_comp 0 sobrevive");
        check(near(copy.fused_dyn_safety, 0.5f), "round-trip: fused_dyn_safety 0.5 sobrevive");
        check(near(copy.fused_dyn_voice, 0.75f), "round-trip: fused_dyn_voice 0.75 sobrevive");
        check(near(copy.fused_transducer_correction, 0.4f), "round-trip: fused_transducer_correction 0.4 sobrevive");
        check(near(copy.fused_hrtf_wet, 0.3f), "round-trip: fused_hrtf_wet 0.3 sobrevive");
        check(near(copy.fused_comp_attack_ms, 10.0f), "round-trip: fused_comp_attack_ms 10.0 sobrevive");
        check(near(copy.fused_comp_release_ms, 120.0f), "round-trip: fused_comp_release_ms 120.0 sobrevive");
        check(near(copy.fused_split_transient_amount, 0.46f), "round-trip: fused_split_transient_amount 0.46 sobrevive");
        check(near(copy.fused_split_tonal_amount, 1.0f), "round-trip: fused_split_tonal_amount 1.0 sobrevive");
        check(near(copy.neuro_adaptation, 0.3f), "round-trip: neuro_adaptation 0.3 sobrevive");

        // Corromper UN byte dentro de un campo fused_* (sin re-estampar) debe
        // invalidar el CRC: prueba que los fused_* están dentro del área CRC.
        OmegaDspSnapshot corrupted{};
        std::memcpy(&corrupted, &s, sizeof(OmegaDspSnapshot));
        reinterpret_cast<char*>(&corrupted)[offsetof(OmegaDspSnapshot, fused_trim_db)] ^= 0xFF;
        check(!corrupted.isValid(), "crc: corromper 1 byte de fused_trim_db invalida el CRC");
        std::memcpy(&corrupted, &s, sizeof(OmegaDspSnapshot));
        reinterpret_cast<char*>(&corrupted)[offsetof(OmegaDspSnapshot, fused_azimuth_deg) + 3] ^= 0x80;
        check(!corrupted.isValid(), "crc: corromper 1 byte de fused_azimuth_deg invalida el CRC");
        std::memcpy(&corrupted, &s, sizeof(OmegaDspSnapshot));
        reinterpret_cast<char*>(&corrupted)[offsetof(OmegaDspSnapshot, fused_hrtf_wet)] ^= 0x01;
        check(!corrupted.isValid(), "crc: corromper 1 byte de fused_hrtf_wet invalida el CRC");
        std::memcpy(&corrupted, &s, sizeof(OmegaDspSnapshot));
        reinterpret_cast<char*>(&corrupted)[offsetof(OmegaDspSnapshot, fused_comp_attack_ms)] ^= 0x01;
        check(!corrupted.isValid(), "crc: corromper 1 byte de fused_comp_attack_ms invalida el CRC");
        std::memcpy(&corrupted, &s, sizeof(OmegaDspSnapshot));
        reinterpret_cast<char*>(&corrupted)[offsetof(OmegaDspSnapshot, fused_split_transient_amount)] ^= 0x01;
        check(!corrupted.isValid(), "crc: corromper 1 byte de fused_split_transient_amount invalida el CRC");
        std::memcpy(&corrupted, &s, sizeof(OmegaDspSnapshot));
        reinterpret_cast<char*>(&corrupted)[offsetof(OmegaDspSnapshot, neuro_adaptation)] ^= 0x01;
        check(!corrupted.isValid(), "crc: corromper 1 byte de neuro_adaptation invalida el CRC");
        // Re-estampar tras la corrupción vuelve a validar.
        corrupted.stampCrc();
        check(corrupted.isValid(), "crc: re-estampar tras corrupcion vuelve a validar");
    }

    // 6. Compatibilidad de prefijo: los offsets v17 y anteriores NO se
    // movieron — ABI v18 solo añadió al final (antes de crc32); v19 solo
    // añade hmac[32] tras crc32 (sin mover nada); v20 solo añade 5 campos
    // al final (antes de crc32: crc32/hmac se desplazan 20 B); v21 solo
    // añade neuro_adaptation al final (crc32/hmac se desplazan 4 B).
    check(offsetof(OmegaDspSnapshot, consumer_generation) == 32u,
          "prefijo: consumer_generation @32 (sin mover)");
    check(offsetof(OmegaDspSnapshot, raw_rms) == 412u,
          "prefijo: raw_rms @412 (sin mover)");
    check(offsetof(OmegaDspSnapshot, raw_peak) == 416u,
          "prefijo: raw_peak @416 (sin mover)");
    check(offsetof(OmegaDspSnapshot, effect_frames) == 440u,
          "prefijo: effect_frames @440 (sin mover)");
    check(offsetof(OmegaDspSnapshot, discovered_session_id) == 608u,
          "prefijo: discovered_session_id @608 (sin mover)");
    check(offsetof(OmegaDspSnapshot, fusion_active) == 624u,
          "prefijo: fusion_active @624 (sin mover)");
    check(offsetof(OmegaDspSnapshot, hyper_amount) == 664u,
          "prefijo: hyper_amount @664 (sin mover)");
    check(offsetof(OmegaDspSnapshot, volterra_enabled) == 676u,
          "prefijo: volterra_enabled @676 (sin mover)");
    check(offsetof(OmegaDspSnapshot, np_amount) == 680u,
          "prefijo: np_amount @680 (sin mover)");
    check(offsetof(OmegaDspSnapshot, raw_band_low) == 748u,
          "prefijo: raw_band_low @748 (sin mover)");
    check(offsetof(OmegaDspSnapshot, spsc_ring_factor) == 764u,
          "prefijo: spsc_ring_factor @764 (sin mover)");
    check(offsetof(OmegaDspSnapshot, reserved_v16) == 784u,
          "prefijo: reserved_v16 @784 (sin mover)");
    check(offsetof(OmegaDspSnapshot, consv_amount) == 788u,
          "prefijo: consv_amount @788 (sin mover)");
    check(offsetof(OmegaDspSnapshot, consv_inertia) == 800u,
          "prefijo: consv_inertia @800 (sin mover)");

    std::printf("test_abi_v18_fused_snapshot: %d PASS, %d FALLA\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
