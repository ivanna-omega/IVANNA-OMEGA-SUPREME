// test_route_b_perceptual_state.cpp — Regresión Ruta B neutra (2026-11-14).
//
// CAUSA RAÍZ: la app envía ORBE/HOLOS SOLO por SET_PERCEPTUAL_STATE al
// socket @omega_daemon_socket (PersistedStateRestorer.kt), pero el daemon
// v2 respondía {"ok":false,"error":"unsupported"} a todo SET_* (la 440
// repuso solo HELLO/GET_STATUS y el CommandServer viejo no se compila en
// v2). El daemon republicaba makeDefault() (ORBE 0 / HOLOS 0) 20 veces por
// segundo: el efecto se acoplaba y el beacon crecía, pero la salida era
// ≈ la entrada. Este test fija el contrato que lo repone
// (control/perceptual_state.h + control/daemon_command_responder.h):
//   1. SET_PERCEPTUAL_STATE (ORBE, valores de PersistedStateRestorer) ->
//      ok:true, accepted_pending_consumer, generation 1; al aplicar a un
//      makeDefault(), orbe_amount == 1.0 exacto y holos_amount sigue 0.
//   2. SET_PERCEPTUAL_STATE (HOLOS) -> generation 2; al aplicar, el merge
//      conserva ORBE 1.0 y pone holos_amount == 0.5.
//   3. Alias SEND_PERCEPTUAL_STATE funciona igual.
//   4. Valores fuera de rango se clampan (orbeAmount 5 -> 1.0,
//      orbeDistanceM 99 -> 2.0, holosGamma 0.1 -> 0.5, bandCount 12/24).
//   5. Alias de claves (exciterReduction, highCut, loudnessTargetLuFS,
//      antiDolbyIntensity) mapean al mismo campo.
//   6. Comando sin campos -> ok:true, no_fields, sin incrementar gen.
//   7. 0044: SET_INTENSITY ya es comando real (ok:true); la acción
//      desconocida (SET_NO_EXISTE) sigue -> unsupported.
//   8. takePendingPerceptual vacía: el segundo take es false.
//
// Umbrales fijados ANTES de medir: amounts exactos (1.0f / 0.5f), clamps
// exactos, generaciones 1 y 2. Sin NDK, sin red: solo el header.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "../daemon/control/daemon_command_responder.h"
#include "../daemon/control/perceptual_state.h"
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

bool contains(const std::string& s, const char* needle) {
    return s.find(needle) != std::string::npos;
}

}  // namespace

int main() {
    using namespace ivanna::daemon;

    // 1. ORBE (valores reales que envía PersistedStateRestorer).
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"orbeAmount\":1.0,"
            "\"orbeDistanceM\":0.35,\"orbeSpread\":1.0,\"orbeProximityDb\":3.0,"
            "\"orbeDiffuse\":0.5,\"orbeHeadTracking\":1.0}",
            st);
        check(contains(r, "\"ok\":true"), "orbe: ok true");
        check(contains(r, "accepted_pending_consumer"), "orbe: accepted_pending_consumer");
        check(contains(r, "\"generation\":1"), "orbe: generation 1");
        check(st.perceptualGen.load() == 1, "orbe: perceptualGen 1");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p), "orbe: take true");
        check(!takePendingPerceptual(st, p), "orbe: segundo take false (vacío)");
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        check(snap.orbe_amount == 0.f, "orbe: makeDefault neutro (0.0)");
        applyPendingPerceptual(snap, p);
        check(snap.orbe_amount == 1.0f, "orbe: amount 1.0 exacto tras apply");
        check(snap.orbe_distance_m == 0.35f, "orbe: distance 0.35");
        check(snap.orbe_spread == 1.0f, "orbe: spread 1.0");
        check(snap.orbe_proximity_db == 3.0f, "orbe: proximity 3.0");
        check(snap.orbe_diffuse == 0.5f, "orbe: diffuse 0.5");
        check(snap.orbe_head_tracking == 1u, "orbe: headTracking 1");
        check(snap.holos_amount == 0.f, "orbe: holos sigue 0 (merge parcial)");

        // 2. HOLOS: el merge conserva ORBE 1.0.
        const std::string r2 = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"holosAmount\":0.5,"
            "\"holosDistanceM\":0.35,\"holosSpread\":1.0,\"holosProximityDb\":3.0,"
            "\"holosDiffuse\":0.5,\"holosHarmonics\":0.0,\"holosWarmth\":0.5,"
            "\"holosDynamics\":1.0,\"holosWidth\":1.0,\"holosGamma\":1.0,"
            "\"holosRoomRt60\":0.34,\"holosHeadTracking\":1.0,\"holosBandCount\":24.0,"
            "\"holosEqLow\":0.0,\"holosEqMid\":0.0,\"holosEqHigh\":0.0,"
            "\"holosEqPresence\":0.0,\"holosEqTiltDb\":0.0,\"holosEqFreq\":1000.0}",
            st);
        check(contains(r2, "\"generation\":2"), "holos: generation 2");
        PendingPerceptual p2;
        check(takePendingPerceptual(st, p2), "holos: take true");
        applyPendingPerceptual(snap, p2);
        check(snap.orbe_amount == 1.0f, "holos: merge conserva orbe 1.0");
        check(snap.holos_amount == 0.5f, "holos: amount 0.5 exacto tras apply");
        check(snap.holos_harmonics == 0.0f, "holos: harmonics 0.0");
        check(snap.holos_band_count == 24u, "holos: bandCount 24");
        check(snap.holos_eq_freq == 1000.f, "holos: eqFreq 1000");
    }

    // 3. Alias SEND_PERCEPTUAL_STATE.
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SEND_PERCEPTUAL_STATE\",\"orbeAmount\":0.75}", st);
        check(contains(r, "\"ok\":true"), "alias SEND: ok true");
        check(contains(r, "\"generation\":1"), "alias SEND: generation 1");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p), "alias SEND: take true");
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        applyPendingPerceptual(snap, p);
        check(snap.orbe_amount == 0.75f, "alias SEND: orbe 0.75 aplicado");
    }

    // 4. Clamps (mismos que el servidor viejo).
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"orbeAmount\":5.0,"
            "\"orbeDistanceM\":99.0,\"holosGamma\":0.1,\"holosBandCount\":12.0,"
            "\"holosEqLow\":-99.0,\"holosEqFreq\":1.0}",
            st);
        check(contains(r, "\"ok\":true"), "clamp: ok true (no se rechaza)");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p), "clamp: take true");
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        applyPendingPerceptual(snap, p);
        check(snap.orbe_amount == 1.0f, "clamp: orbeAmount 5 -> 1.0");
        check(snap.orbe_distance_m == 2.0f, "clamp: orbeDistance 99 -> 2.0");
        check(snap.holos_gamma == 0.5f, "clamp: holosGamma 0.1 -> 0.5");
        check(snap.holos_band_count == 12u, "clamp: bandCount 12 -> 12");
        check(snap.holos_eq_low == -12.f, "clamp: eqLow -99 -> -12");
        check(snap.holos_eq_freq == 20.f, "clamp: eqFreq 1 -> 20");
    }

    // 5. Alias de claves del servidor viejo. Las 4 claves son campos del
    // cerebro, así que el comando va con sender "brain": en AUTO la R1
    // las rechazaría de cualquier otro remitente, y lo que se prueba aquí
    // es el MAPEO de alias, no la R1.
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"sender\":\"brain\",\"exciterReduction\":0.3,"
            "\"highCut\":18000.0,\"loudnessTargetLuFS\":-14.0,"
            "\"antiDolbyIntensity\":0.9,\"upmixingEnabled\":1.0,"
            "\"upmixingImmersivity\":0.8}",
            st);
        check(contains(r, "\"ok\":true"), "alias claves: ok true");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p), "alias claves: take true");
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        applyPendingPerceptual(snap, p);
        check(snap.exciter_reduction == 0.3f, "alias: exciterReduction -> exciter_reduction");
        check(snap.high_cut_hz == 18000.f, "alias: highCut -> high_cut_hz");
        check(snap.loudness_target == -14.f, "alias: loudnessTargetLuFS -> loudness_target");
        check(snap.anti_dolby == 0.9f, "alias: antiDolbyIntensity -> anti_dolby");
        check(snap.upmixing_enabled == 1u, "alias: upmixingEnabled 1");
        check(snap.upmixing_immersivity == 0.8f, "alias: upmixingImmersivity 0.8");
    }

    // 6. Comando sin campos: no_fields, sin incrementar generación.
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\"}", st);
        check(contains(r, "\"ok\":true"), "vacio: ok true");
        check(contains(r, "no_fields"), "vacio: no_fields");
        check(contains(r, "\"generation\":0"), "vacio: generation sigue 0");
        check(st.perceptualGen.load() == 0, "vacio: perceptualGen 0");
        PendingPerceptual p;
        check(!takePendingPerceptual(st, p), "vacio: take false");
    }

    // 7. 0044 (Fallo 1): SET_INTENSITY YA es comando real (antes
    // unsupported por el contrato de la 440). Ahora se acepta y toca
    // perceptualGen; la acción desconocida pasa a ser SET_NO_EXISTE.
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SET_INTENSITY\",\"intensity\":0.5}", st);
        check(contains(r, "\"ok\":true"), "SET_INTENSITY: ok true (0044: comando real)");
        check(contains(r, "accepted_pending_consumer"), "SET_INTENSITY: accepted_pending_consumer");
        check(st.perceptualGen.load() == 1, "SET_INTENSITY: toca perceptualGen (1)");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p) && !std::isnan(p.intensity) && p.intensity == 0.5f,
              "SET_INTENSITY: intensity 0.5 stasheado");
        const std::string u = handleCommand("{\"action\":\"SET_NO_EXISTE\",\"x\":1}", st);
        check(contains(u, "\"ok\":false") && contains(u, "unsupported"),
              "SET_NO_EXISTE: ok false unsupported");
        check(st.perceptualGen.load() == 1, "SET_NO_EXISTE: no toca perceptualGen");
    }

    // 9. Φ + Volterra (ABI v13, 0038+0040): paridad Ruta B. El snapshot
    // transporta hyper_amount/preset/xtc y volterra_enabled; el daemon
    // sincroniza el bit OMEGA_FLAG_VOLTERRA_ON en flags (el efecto lo lee
    // en omega_process para gobernar ctx->volterraEngine).
    {
        CommandPlaneState st;
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeNeutral();
        check(snap.hyper_amount == 0.f, "v13: neutro hyper_amount 0");
        check(snap.volterra_enabled == 0u, "v13: neutro volterra_enabled 0");
        check((snap.flags & ivanna::OMEGA_FLAG_VOLTERRA_ON) == 0u, "v13: neutro sin flag VOLTERRA_ON");
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"hyperAmount\":0.5,\"hyperPreset\":1,\"hyperXtcEnabled\":1,\"volterraEnabled\":1}", st);
        check(contains(r, "\"ok\":true"), "v13: SET_PERCEPTUAL_STATE hyper/volterra ok");
        ivanna::daemon::PendingPerceptual p;
        check(takePendingPerceptual(st, p), "v13: take true");
        applyPendingPerceptual(snap, p);
        check(snap.hyper_amount == 0.5f, "v13: hyper_amount == 0.5");
        check(snap.hyper_preset == 1, "v13: hyper_preset == 1");
        check(snap.hyper_xtc_enabled == 1u, "v13: hyper_xtc_enabled == 1");
        check(snap.volterra_enabled == 1u, "v13: volterra_enabled == 1");
        check((snap.flags & ivanna::OMEGA_FLAG_VOLTERRA_ON) != 0u, "v13: flag VOLTERRA_ON puesto");
        // Apagar Volterra limpia el bit (y el campo).
        const std::string r2 = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"volterraEnabled\":0}", st);
        check(contains(r2, "\"ok\":true"), "v13: volterraEnabled 0 ok");
        ivanna::daemon::PendingPerceptual p2;
        check(takePendingPerceptual(st, p2), "v13: segundo take true");
        applyPendingPerceptual(snap, p2);
        check(snap.volterra_enabled == 0u, "v13: volterra_enabled == 0 tras apagar");
        check((snap.flags & ivanna::OMEGA_FLAG_VOLTERRA_ON) == 0u, "v13: flag VOLTERRA_ON limpio tras apagar");
        // Clamps: hyperAmount 5 -> 1.0, hyperPreset 9 -> 2.
        const std::string r3 = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"hyperAmount\":5,\"hyperPreset\":9}", st);
        check(contains(r3, "\"ok\":true"), "v13: clamp ok");
        ivanna::daemon::PendingPerceptual p3;
        check(takePendingPerceptual(st, p3), "v13: tercer take true");
        applyPendingPerceptual(snap, p3);
        check(snap.hyper_amount == 1.0f, "v13: hyperAmount 5 clamp a 1.0");
        check(snap.hyper_preset == 2, "v13: hyperPreset 9 clamp a 2");
        check(snap.volterra_enabled == 0u, "v13: volterra_enabled intacto (ausente no se toca)");
    }

    // 10. FUSIÓN v2.5.469: los sliders de FUSIÓN llegan a Ruta B.
    // CAUSA RAÍZ: FusedControlsBridge.safeSetFusedControls solo escribía
    // g_fusedChainRouteA (Ruta A, app); nunca mandaba SET_PERCEPTUAL_STATE
    // al daemon, así que la Ruta B no se enteraba y mover sliders no
    // cambiaba el sonido. El fix (Kotlin, buildFusedPerceptualFields)
    // empuja los valores fusionados por el mismo canal legacy. Este test
    // fija el contrato del lado daemon: el JSON exacto que el puente
    // Kotlin construye (un FusedControls con valores distintivos) se
    // parsea, hace merge y deja los campos en el snapshot. Si el Kotlin
    // cambia un nombre de clave, este test falla (el campo queda en
    // default) — el contrato Kotlin ↔ daemon queda fijado aquí.
    // Además: los campos legacy que la pantalla fusionada NO controla
    // (orbeProximityDb, holosDistanceM) se conservan (merge parcial).
    // MODO (M1, auditoría 39, 2026-12-01): el JSON lleva outputMode 3.0
    // (GENEZI, el dispositivo real de Esse — la app estampa el modo al
    // dispositivo RESUELTO, no al spatial.mode; con spatial.mode=
    // SPEAKERS el push devolvería el daemon a SPEAKERS aunque el
    // dispositivo fuera el Genezi). En GENEZI la puerta M1 deja pasar
    // orbe/holos/spatialWidth/harmonicGain (el holograma del Genezi) y
    // neutraliza solo lo general (compressor, upmixing, holosEq_*).
    // El outputMode 2.0 (SPEAKERS, bocina plana) neutralizaría TODO
    // (16 claves) — ese caso lo cubre test_route_b_output_mode §4-5.
    {
        CommandPlaneState st;
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeNeutral();
        // Siembra valores legacy que la pantalla fusionada no controla.
        {
            const std::string rl = handleCommand(
                "{\"action\":\"SET_PERCEPTUAL_STATE\",\"orbeProximityDb\":3.0,"
                "\"holosDistanceM\":0.35}",
                st);
            check(contains(rl, "\"ok\":true"), "fusion: siembra legacy ok");
            PendingPerceptual pl;
            check(takePendingPerceptual(st, pl), "fusion: siembra legacy take");
            applyPendingPerceptual(snap, pl);
            check(snap.orbe_proximity_db == 3.0f, "fusion: siembra orbeProximity 3.0");
            check(snap.holos_distance_m == 0.35f, "fusion: siembra holosDistance 0.35");
        }
        // JSON exacto de buildFusedPerceptualFields (FusedControls con
        // valores distintivos; modo GENEZI = outputMode 3 — ver M1 arriba).
        // Nota: holosGamma va a 0.75 (el daemon lo clampa a [0.5, 1.0] en
        // applyPendingPerceptual; el slider fusionado es 0..2, así que en
        // Ruta B gamma solo es efectivo en [0.5, 1.0] — límite del canal
        // legacy, no del fix).
        // 2.5.531 (R1): el JSON trae las 3 claves de solape panel-cerebro
        // (spatialWidth, compressor, harmonicGain); la app solo las manda
        // en MANUAL (en AUTO buildFusedPerceptualFields las quita del mapa
        // y el cerebro es el único escritor). El test declara MANUAL para
        // probar el contrato del puente, no la R1.
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"brainMode\":\"manual\","
            "\"orbeAmount\":1.0,\"orbeDistanceM\":1.0,\"orbeSpread\":1.5,"
            "\"orbeHeadTracking\":0.0,\"outputMode\":3.0,"
            "\"upmixingEnabled\":0.0,\"upmixingImmersivity\":1.25,"
            "\"holosAmount\":0.5,\"holosHarmonics\":0.001,\"holosWarmth\":0.3,"
            "\"holosDynamics\":0.8,\"holosGamma\":0.75,\"holosRoomRt60\":0.5,"
            "\"hyperAmount\":0.5,\"hyperPreset\":1.0,\"hyperXtcEnabled\":1.0,"
            "\"volterraEnabled\":1.0,"
            "\"holosEqLow\":2.0,\"holosEqMid\":-1.0,\"holosEqHigh\":1.0,"
            "\"spatialWidth\":1.2,\"compressor\":-12.0,\"harmonicGain\":0.4}",
            st);
        check(contains(r, "\"ok\":true"), "fusion: SET_PERCEPTUAL_STATE ok");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p), "fusion: take true");
        applyPendingPerceptual(snap, p);
        check(snap.orbe_amount == 1.0f, "fusion: orbe_amount 1.0");
        check(snap.orbe_distance_m == 1.0f, "fusion: orbe_distance 1.0");
        check(snap.orbe_spread == 1.5f, "fusion: orbe_spread 1.5");
        check(snap.orbe_head_tracking == 0u, "fusion: orbeHeadTracking 0");
        check(ivanna::omega_output_mode_decode(snap.temporal_field) ==
                  ivanna::OmegaOutputMode::GENEZI,
              "fusion: outputMode GENEZI (bits 18..19)");
        check(snap.upmixing_enabled == 0u, "fusion: upmixingEnabled 0");
        // M1 GENEZI: lo general se neutraliza (upmixing, holosEq_*, compressor).
        check(snap.upmixing_immersivity == 0.0f, "fusion: upmixingImmersivity 0 (M1 GENEZI)");
        check(snap.holos_amount == 0.5f, "fusion: holos_amount 0.5");
        check(snap.holos_harmonics == 0.001f, "fusion: holos_harmonics 0.001");
        check(snap.holos_warmth == 0.3f, "fusion: holos_warmth 0.3");
        check(snap.holos_dynamics == 0.8f, "fusion: holos_dynamics 0.8");
        check(snap.holos_gamma == 0.75f, "fusion: holos_gamma 0.75");
        check(snap.holos_room_rt60 == 0.5f, "fusion: holos_room_rt60 0.5");
        check(snap.hyper_amount == 0.5f, "fusion: hyper_amount 0.5");
        check(snap.hyper_preset == 1, "fusion: hyper_preset 1");
        check(snap.hyper_xtc_enabled == 1u, "fusion: hyper_xtc_enabled 1");
        check(snap.volterra_enabled == 1u, "fusion: volterra_enabled 1");
        check((snap.flags & ivanna::OMEGA_FLAG_VOLTERRA_ON) != 0u,
              "fusion: flag VOLTERRA_ON puesto");
        check(snap.holos_eq_low == 0.0f, "fusion: holos_eq_low 0 (M1 GENEZI)");
        check(snap.holos_eq_mid == 0.0f, "fusion: holos_eq_mid 0 (M1 GENEZI)");
        check(snap.holos_eq_high == 0.0f, "fusion: holos_eq_high 0 (M1 GENEZI)");
        check(snap.spatial_width == 1.2f, "fusion: spatial_width 1.2");
        check(snap.compressor == 0.0f, "fusion: compressor 0 (M1 GENEZI)");
        check(snap.harmonic_gain == 0.4f, "fusion: harmonic_gain 0.4");
        // Merge parcial: los legacy no controlados por la pantalla
        // fusionada se conservan.
        check(snap.orbe_proximity_db == 3.0f,
              "fusion: merge conserva orbeProximity 3.0");
        check(snap.holos_distance_m == 0.35f,
              "fusion: merge conserva holosDistance 0.35");
        // Clamp documentado: el daemon limita holos_gamma a [0.5, 1.0]
        // (applyPendingPerceptual); el slider fusionado (0..2) solo es
        // efectivo en ese rango en Ruta B.
        {
            const std::string rc = handleCommand(
                "{\"action\":\"SET_PERCEPTUAL_STATE\",\"holosGamma\":2.0}",
                st);
            check(contains(rc, "\"ok\":true"), "fusion: gamma clamp ok");
            PendingPerceptual pc;
            check(takePendingPerceptual(st, pc), "fusion: gamma clamp take");
            applyPendingPerceptual(snap, pc);
            check(snap.holos_gamma == 1.0f,
                  "fusion: holosGamma 2.0 clampa a 1.0");
        }
    }

    // 11. REORG 524 (DUP-01): PF ya NO deriva la EQ de 4 bandas.
    // PF[8..11] (low/mid/high/presence de DSPState) era un segundo
    // escritor de holos_eq_*: cada pushToNative() re-escribía la EQ de
    // ARMONÍA. Dueño único desde la 524: ARMONÍA (FusedControls.tonal),
    // vía SET_PERCEPTUAL_STATE holosEq* (los perfiles también escriben
    // el tonal fusionado). El array PF y el slot único solo se guardan
    // en pf_params (telemetría / EQ global legacy); holos_eq_* solo se
    // mueve por SET_PERCEPTUAL_STATE. PF[12] (maestro) sigue sin
    // derivarse a ningún slot de ganancia.
    {
        CommandPlaneState st;
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        check(snap.holos_eq_low == 0.f, "pf-eq: makeDefault holos_eq_low 0");
        check(snap.pf_params[8] == 2.2f, "pf-eq: makeDefault pf low 2.2 (Magistral)");
        // 11a. Re-emitir el array PF idéntico a los defaults: pf_params
        // se guarda, holos_eq_* no se toca.
        {
            const std::string r = handleCommand(
                "{\"action\":\"SET_PF_PARAMS\",\"params\":[0.48,0.38,0.72,0.35,0.08,0.72,1000.0,0.707,2.2,0.8,1.8,1.6,0.8]}",
                st);
            check(contains(r, "\"ok\":true"), "pf-eq: SET_PF_PARAMS identico ok");
            PendingPerceptual p;
            check(takePendingPerceptual(st, p), "pf-eq: identico take");
            applyPendingPerceptual(snap, p);
            check(snap.holos_eq_low == 0.f, "pf-eq: array identico NO toca low (sigue 0)");
            check(snap.holos_eq_mid == 0.f, "pf-eq: array identico NO toca mid (sigue 0)");
            check(snap.holos_eq_high == 0.f, "pf-eq: array identico NO toca high (sigue 0)");
            check(snap.holos_eq_presence == 0.f, "pf-eq: array identico NO toca presence (sigue 0)");
        }
        // 11b. Cambiar solo low (2.2 -> 5.0) en PF: se guarda en
        // pf_params[8] pero holos_eq_low NO se mueve. El dueño (ARMONÍA)
        // sí lo mueve por SET_PERCEPTUAL_STATE.
        {
            const std::string r = handleCommand(
                "{\"action\":\"SET_PF_PARAMS\",\"params\":[0.48,0.38,0.72,0.35,0.08,0.72,1000.0,0.707,5.0,0.8,1.8,1.6,0.8]}",
                st);
            check(contains(r, "\"ok\":true"), "pf-eq: SET_PF_PARAMS low 5.0 ok");
            PendingPerceptual p;
            check(takePendingPerceptual(st, p), "pf-eq: low 5.0 take");
            applyPendingPerceptual(snap, p);
            check(snap.pf_params[8] == 5.0f, "pf-eq: pf low guardado 5.0");
            check(snap.holos_eq_low == 0.f, "pf-eq: PF low 5.0 NO mueve holos_eq_low (sigue 0)");
            check(snap.holos_eq_mid == 0.f, "pf-eq: mid intacto tras cambiar low por PF");
            const std::string r2 = handleCommand(
                "{\"action\":\"SET_PERCEPTUAL_STATE\",\"holosEqLow\":5.0}",
                st);
            check(contains(r2, "\"ok\":true"), "pf-eq: SET_PERCEPTUAL_STATE holosEqLow 5.0 ok");
            PendingPerceptual p2;
            check(takePendingPerceptual(st, p2), "pf-eq: holosEqLow take");
            applyPendingPerceptual(snap, p2);
            check(snap.holos_eq_low == 5.0f, "pf-eq: ARMONIA holosEqLow 5.0 SI mueve holos_eq_low");
        }
        // 11c. Presence 20.0 por PF: NO se deriva (ni clampa) a holos_eq.
        {
            const std::string r = handleCommand(
                "{\"action\":\"SET_PF_PARAMS\",\"params\":[0.48,0.38,0.72,0.35,0.08,0.72,1000.0,0.707,5.0,0.8,1.8,20.0,0.8]}",
                st);
            check(contains(r, "\"ok\":true"), "pf-eq: SET_PF_PARAMS presence 20 ok");
            PendingPerceptual p;
            check(takePendingPerceptual(st, p), "pf-eq: presence 20 take");
            applyPendingPerceptual(snap, p);
            check(snap.holos_eq_presence == 0.f, "pf-eq: PF presence 20 NO mueve holos_eq_presence (sigue 0)");
            check(snap.holos_eq_low == 5.0f, "pf-eq: low conserva 5.0 (lo puso ARMONIA)");
        }
        // 11d. Mover solo el drive NO toca la EQ.
        {
            const std::string r = handleCommand(
                "{\"action\":\"SET_PF_PARAMS\",\"params\":[1.0,0.38,0.72,0.35,0.08,0.72,1000.0,0.707,5.0,0.8,1.8,20.0,0.8]}",
                st);
            check(contains(r, "\"ok\":true"), "pf-eq: SET_PF_PARAMS drive 1.0 ok");
            PendingPerceptual p;
            check(takePendingPerceptual(st, p), "pf-eq: drive 1.0 take");
            applyPendingPerceptual(snap, p);
            check(snap.holos_eq_low == 5.0f, "pf-eq: drive no toca low (5.0)");
            check(snap.holos_eq_presence == 0.f, "pf-eq: drive no toca presence (0)");
        }
        // 11e. Un solo slot (texto SET_PF_MID) solo se guarda en
        // pf_params[9]; holos_eq_mid NO se mueve.
        {
            const std::string r = handleTextCommand("SET_PF_MID:4.0", st);
            check(contains(r, "\"ok\":true"), "pf-eq: SET_PF_MID:4.0 ok");
            PendingPerceptual p;
            check(takePendingPerceptual(st, p), "pf-eq: single MID take");
            applyPendingPerceptual(snap, p);
            check(snap.pf_params[9] == 4.0f, "pf-eq: pf mid guardado 4.0");
            check(snap.holos_eq_mid == 0.f, "pf-eq: single MID NO mueve holos_eq_mid (sigue 0)");
            check(snap.holos_eq_low == 5.0f, "pf-eq: single MID no toca low");
        }
        // 11f. PF[12] (maestro) NO se deriva a ningún slot de ganancia.
        {
            const std::string r = handleTextCommand("SET_PF_MASTER:6.0", st);
            check(contains(r, "\"ok\":true"), "pf-eq: SET_PF_MASTER:6.0 ok");
            PendingPerceptual p;
            check(takePendingPerceptual(st, p), "pf-eq: single MASTER take");
            applyPendingPerceptual(snap, p);
            check(snap.pf_params[12] == 6.0f, "pf-eq: pf master guardado 6.0");
            check(snap.fused_trim_db == 0.f, "pf-eq: master NO secuestra fused_trim_db (sigue 0)");
            check(snap.holos_eq_low == 5.0f, "pf-eq: master no toca low");
        }
    }

    // 12. v2.5.522 (D5, ABI v20): amount propio de OmniField en Ruta B.
    {
        CommandPlaneState st;
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        check(snap.omni_amount == 1.0f, "omni: makeDefault omni_amount 1.0");
        ivanna::OmegaDspSnapshot neut = ivanna::OmegaDspSnapshot::makeNeutral();
        check(neut.omni_amount == 0.0f, "omni: makeNeutral omni_amount 0.0");
        const std::string r = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"omniAmount\":0.5}", st);
        check(contains(r, "\"ok\":true"), "omni: SET omniAmount 0.5 ok");
        PendingPerceptual p;
        check(takePendingPerceptual(st, p), "omni: take true");
        check(!std::isnan(p.omniAmount) && p.omniAmount == 0.5f, "omni: parseado 0.5");
        applyPendingPerceptual(snap, p);
        check(snap.omni_amount == 0.5f, "omni: snapshot omni_amount 0.5");
        // Clamp 0..1.
        const std::string r2 = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"omniAmount\":5.0}", st);
        check(contains(r2, "\"ok\":true"), "omni: clamp ok");
        PendingPerceptual p2;
        check(takePendingPerceptual(st, p2), "omni: clamp take");
        applyPendingPerceptual(snap, p2);
        check(snap.omni_amount == 1.0f, "omni: 5.0 clampa a 1.0");
        // Ausente = se conserva (merge parcial).
        const std::string r3 = handleCommand(
            "{\"action\":\"SET_PERCEPTUAL_STATE\",\"orbeAmount\":0.25}", st);
        check(contains(r3, "\"ok\":true"), "omni: merge parcial ok");
        PendingPerceptual p3;
        check(takePendingPerceptual(st, p3), "omni: merge parcial take");
        applyPendingPerceptual(snap, p3);
        check(snap.omni_amount == 1.0f, "omni: ausente conserva 1.0");
        check(snap.orbe_amount == 0.25f, "omni: orbe 0.25 aplicado");
    }

    std::printf("test_route_b_perceptual_state: %d pasan, %d fallan\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
