// test_hcr_relay.cpp — RELEVO HCR (v2.5.522): la app NO puede publicar
// directo al SHM omega_hcr_snapshot (/data/adb root:root + SELinux sin
// add_name); el productor de Ruta B es el daemon (root) por socket
// autenticado. Este test fija el contrato del relevo, sin NDK ni teléfono:
//   1. SET_HCR_CONTROLS (JSON plano, 28 escalares) -> ok:true +
//      accepted_pending_consumer, generación 1; el stash guarda los
//      valores (enabled/mode/temporalMix/focus).
//   2. Merge parcial: un segundo SET_HCR_CONTROLS con solo temporalMix
//      cambia solo ese campo (focus conserva 65).
//   3. SET_HCR_CONTROLS sin campos -> no_fields, sin stash.
//   4. H4b: con secreto configurado, un peer no autenticado recibe
//      auth_required; tras HELLO+HMAC válido, el mismo PID acepta.
//   5. GET_HCR_STATUS lee de vuelta lo aceptado (published=true).
//   6. Bus HCR: writer publica el snapshot del stash y el reader lo ve
//      con readLatest, generación creciente (1, 2), valores intactos.
//   7. Un valor no finito (NaN) no se stashea (ausente = no tocar).
//   8. (2.5.523 C9) Nivel 2 conserva roomCorrection/maxBoostDb; nivel 0
//      los ceroa (gate sanitize < 2); GET_HCR_STATUS expone profileLevel;
//      hcrLevelForProfileId mapea id -> nivel (pura); maxBoostDb 9 -> 3.0.
//
// El fichero del bus vive en argv[1] si se pasa, o en
// test_hcr_relay_snapshot.bin en el CWD (ctest corre desde el build dir
// del worktree); se borra al empezar y al terminar.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#include <unistd.h>

#include "../daemon/control/daemon_command_responder.h"
#include "include/omega_hmac_sha256.h"
#include "portal/hcr/HcrSnapshotBus.hpp"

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

// JSON completo del push de PortalControlCard (defaults activos 2.0).
std::string fullHcrJson() {
    return std::string(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"layout\":1,\"mode\":1,"
        "\"focus\":65,\"zoneWidth\":35,\"temporalApertureMs\":60,"
        "\"temporalMix\":35,\"reachabilityThreshold\":0.65,"
        "\"boundaryMemory\":0,\"wavefrontCurvature\":0,\"curvatureWeight\":20,"
        "\"energyFlow\":0,\"flowDirection\":50,\"phaseTransport\":80,"
        "\"causalOrder\":90,\"depth\":35,\"halo\":0,\"centerLock\":85,"
        "\"impact\":50,\"bassArticulation\":55,\"roomCorrection\":0,"
        "\"maxBoostDb\":0,\"maxCutDb\":6,\"crossoverHz\":80,"
        "\"perceptualTransition\":0,\"transitionHysteresis\":50,"
        "\"reserveMargin\":70,\"bassManagement\":0}");
}

}  // namespace

int main(int argc, char** argv) {
    const char* busPath = (argc > 1) ? argv[1] : "test_hcr_relay_snapshot.bin";
    ::unlink(busPath);
    std::printf("test_hcr_relay (v2.5.522)\n");

    ivanna::daemon::CommandPlaneState st;
    // Sin secreto: el gate H4b está inactivo (comportamiento 512); el
    // peer root (uid 0) pasa de todos modos. handleCommand recibe
    // peerUid/peerPid como lo hace handleCommandConnection.
    const std::string r1 = ivanna::daemon::handleCommand(fullHcrJson(), st, 0, 1);
    check(contains(r1, "\"ok\":true"), "SET_HCR_CONTROLS completo -> ok:true");
    check(contains(r1, "accepted_pending_consumer"), "SET_HCR_CONTROLS -> accepted_pending_consumer");
    check(contains(r1, "\"generation\":1"), "SET_HCR_CONTROLS -> generation 1");
    check(st.hcrGen.load() == 1, "hcrGen == 1 tras el primer envío");

    ivanna::daemon::PendingHcr taken;
    check(ivanna::daemon::takePendingHcr(st, taken), "takePendingHcr drena el pendiente");
    check(taken.controls.enabled == 1, "stash: enabled == 1");
    check(taken.controls.mode == 1, "stash: mode == 1 (FOCUS)");
    check(taken.controls.layout == 1, "stash: layout == 1 (2.0)");
    check(std::fabs(taken.controls.focus - 65.0f) < 1e-6f, "stash: focus == 65");
    check(std::fabs(taken.controls.temporalMix - 35.0f) < 1e-6f, "stash: temporalMix == 35 (mezcla N0)");
    check(std::fabs(taken.controls.reachabilityThreshold - 0.65f) < 1e-6f,
          "stash: reachabilityThreshold == 0.65");
    check(!ivanna::daemon::takePendingHcr(st, taken), "takePendingHcr vacío la segunda vez");

    // 2. Merge parcial: solo temporalMix; el resto conserva lo deseado.
    const std::string r2 = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"temporalMix\":50}", st, 0, 1);
    check(contains(r2, "\"generation\":2"), "segundo SET_HCR_CONTROLS -> generation 2");
    ivanna::daemon::PendingHcr desired;
    check(ivanna::daemon::copyDesiredHcr(st, desired), "copyDesiredHcr ve el deseado acumulado");
    check(std::fabs(desired.controls.temporalMix - 50.0f) < 1e-6f,
          "merge parcial: temporalMix == 50");
    check(std::fabs(desired.controls.focus - 65.0f) < 1e-6f,
          "merge parcial: focus conserva 65");
    check(desired.controls.mode == 1, "merge parcial: mode conserva 1");

    // 3. Sin campos -> no_fields, sin stash nuevo.
    const std::string r3 = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\"}", st, 0, 1);
    check(contains(r3, "\"status\":\"no_fields\""), "SET_HCR_CONTROLS vacío -> no_fields");
    check(st.hcrGen.load() == 2, "hcrGen sigue en 2 tras no_fields");

    // 5. Read-back del deseado.
    const std::string r5 = ivanna::daemon::handleCommand(
        "{\"action\":\"GET_HCR_STATUS\"}", st, 0, 1);
    check(contains(r5, "\"published\":true"), "GET_HCR_STATUS -> published:true");
    check(contains(r5, "\"enabled\":true"), "GET_HCR_STATUS -> enabled:true");
    check(contains(r5, "\"mode\":1"), "GET_HCR_STATUS -> mode:1");
    check(contains(r5, "\"temporalMix\":50"), "GET_HCR_STATUS -> temporalMix:50");

    // 7. NaN no se stashea (jsonNumber lo trata como ausente).
    const std::string r7 = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"temporalMix\":NaN}", st, 0, 1);
    check(contains(r7, "\"status\":\"no_fields\""), "temporalMix:NaN -> no_fields (ausente)");

    // ── 2.5.523 C9: HCR prendido sí o sí (nivel 2 APROX) ─────────────────
    // C9.1: nivel 2 conserva corrección y boost (el gate < 2 los ceroa).
    ivanna::daemon::CommandPlaneState stN2;
    const std::string rN2 = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"roomCorrection\":50,\"maxBoostDb\":2,"
        "\"profileLevel\":2,\"trajectoryConfidence\":0}", stN2, 0, 1);
    check(contains(rN2, "\"ok\":true"), "C9.1: SET_HCR_CONTROLS nivel 2 -> ok:true");
    check(stN2.hcrGen.load() == 1, "C9.1: hcrGen == 1 tras el envío nivel 2");
    ivanna::daemon::PendingHcr desiredN2;
    check(ivanna::daemon::copyDesiredHcr(stN2, desiredN2),
          "C9.1: copyDesiredHcr ve el deseado nivel 2");
    check(std::fabs(desiredN2.controls.roomCorrection - 50.0f) < 1e-6f,
          "C9.1: nivel 2 conserva roomCorrection == 50");
    check(std::fabs(desiredN2.controls.maxBoostDb - 2.0f) < 1e-6f,
          "C9.1: nivel 2 conserva maxBoostDb == 2");
    check(desiredN2.profileLevel == 2, "C9.1: stash guarda profileLevel == 2");

    // C9.2: nivel 0 los ceroa (mismo JSON, solo cambia el nivel).
    ivanna::daemon::CommandPlaneState stN0;
    const std::string rN0 = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"roomCorrection\":50,\"maxBoostDb\":3,"
        "\"profileLevel\":0,\"trajectoryConfidence\":0}", stN0, 0, 1);
    check(contains(rN0, "\"ok\":true"), "C9.2: SET_HCR_CONTROLS nivel 0 -> ok:true");
    ivanna::daemon::PendingHcr desiredN0;
    check(ivanna::daemon::copyDesiredHcr(stN0, desiredN0),
          "C9.2: copyDesiredHcr ve el deseado nivel 0");
    check(std::fabs(desiredN0.controls.roomCorrection - 0.0f) < 1e-6f,
          "C9.2: nivel 0 ceroa roomCorrection == 0 (gate < 2)");
    check(std::fabs(desiredN0.controls.maxBoostDb - 0.0f) < 1e-6f,
          "C9.2: nivel 0 ceroa maxBoostDb == 0 (gate < 2)");

    // C9.3: GET_HCR_STATUS expone el nivel (verificación de Esse).
    const std::string rN2s = ivanna::daemon::handleCommand(
        "{\"action\":\"GET_HCR_STATUS\"}", stN2, 0, 1);
    check(contains(rN2s, "\"profileLevel\":2"),
          "C9.3: GET_HCR_STATUS -> profileLevel:2 tras envío nivel 2");
    check(contains(rN2s, "\"generation\":1"),
          "C9.3: GET_HCR_STATUS -> generation:1");
    const std::string rN0s = ivanna::daemon::handleCommand(
        "{\"action\":\"GET_HCR_STATUS\"}", stN0, 0, 1);
    check(contains(rN0s, "\"profileLevel\":0"),
          "C9.3: GET_HCR_STATUS -> profileLevel:0 tras envío nivel 0");

    // C9.5: mapeo id -> nivel (función pura, sin JNI).
    check(portal::hcr::hcrLevelForProfileId("genezi-aprox-n2") == 2,
          "C9.5: hcrLevelForProfileId(\"genezi-aprox-n2\") == 2");
    check(portal::hcr::hcrLevelForProfileId("genezi-n1") == 1,
          "C9.5: hcrLevelForProfileId(\"genezi-n1\") == 1");
    check(portal::hcr::hcrLevelForProfileId("n0") == 0,
          "C9.5: hcrLevelForProfileId(\"n0\") == 0");
    check(portal::hcr::hcrLevelForProfileId("none") == 0,
          "C9.5: hcrLevelForProfileId(\"none\") == 0");
    check(portal::hcr::hcrLevelForProfileId("genezi-aprox-n3") == -1,
          "C9.5: hcrLevelForProfileId(\"genezi-aprox-n3\") == -1 (aún no justificado)");
    check(portal::hcr::hcrLevelForProfileId("foo") == -1,
          "C9.5: hcrLevelForProfileId(\"foo\") == -1 (desconocido)");
    check(portal::hcr::hcrLevelForProfileId(nullptr) == -1,
          "C9.5: hcrLevelForProfileId(nullptr) == -1");

    // C9.6: cut-only / clamp de boost: maxBoostDb 9 -> 3.0 (tope del clamp).
    ivanna::daemon::CommandPlaneState stBoost;
    const std::string rBoost = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"maxBoostDb\":9,\"profileLevel\":2,\"trajectoryConfidence\":0}",
        stBoost, 0, 1);
    check(contains(rBoost, "\"ok\":true"), "C9.6: SET_HCR_CONTROLS maxBoostDb 9 -> ok:true");
    ivanna::daemon::PendingHcr desiredBoost;
    check(ivanna::daemon::copyDesiredHcr(stBoost, desiredBoost),
          "C9.6: copyDesiredHcr ve el deseado con boost 9");
    check(std::fabs(desiredBoost.controls.maxBoostDb - 3.0f) < 1e-6f,
          "C9.6: maxBoostDb 9 -> clamp a 3.0 (nunca más de +3 dB)");

    // ── 2.5.528 ítem 1: relevo APROX de curvatura/flujo (Ruta B) ─────────
    // C10.1: con aproxProfile + aproxCurvatureAllowed, 10/12 sobreviven.
    ivanna::daemon::CommandPlaneState stAprox;
    const std::string rAprox = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"wavefrontCurvature\":40,\"energyFlow\":30,"
        "\"profileLevel\":2,\"trajectoryConfidence\":0,"
        "\"aproxProfile\":1,\"aproxCurvatureAllowed\":1}", stAprox, 0, 1);
    check(contains(rAprox, "\"ok\":true"), "C10.1: SET_HCR_CONTROLS APROX -> ok:true");
    ivanna::daemon::PendingHcr desiredAprox;
    check(ivanna::daemon::copyDesiredHcr(stAprox, desiredAprox),
          "C10.1: copyDesiredHcr ve el deseado APROX");
    check(std::fabs(desiredAprox.controls.wavefrontCurvature - 40.0f) < 1e-6f,
          "C10.1: APROX autorizado conserva wavefrontCurvature == 40");
    check(std::fabs(desiredAprox.controls.energyFlow - 30.0f) < 1e-6f,
          "C10.1: APROX autorizado conserva energyFlow == 30");
    check(desiredAprox.aproxProfile && desiredAprox.aproxCurvatureAllowed,
          "C10.1: el stash guarda los flags APROX");
    const std::string rAproxStatus = ivanna::daemon::handleCommand(
        "{\"action\":\"GET_HCR_STATUS\"}", stAprox, 0, 1);
    check(contains(rAproxStatus, "\"aproxProfile\":true"),
          "C10.1: GET_HCR_STATUS -> aproxProfile:true");
    check(contains(rAproxStatus, "\"aproxCurvatureAllowed\":true"),
          "C10.1: GET_HCR_STATUS -> aproxCurvatureAllowed:true");

    // C10.2: sin flags APROX, el daemon re-bloquea 10/12 a 0 (regresión:
    // un slider desbloqueado en la app no pasa si el JSON no trae APROX).
    ivanna::daemon::CommandPlaneState stNoAprox;
    const std::string rNoAprox = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"wavefrontCurvature\":40,\"energyFlow\":30,"
        "\"profileLevel\":2,\"trajectoryConfidence\":0}", stNoAprox, 0, 1);
    check(contains(rNoAprox, "\"ok\":true"), "C10.2: SET_HCR_CONTROLS sin APROX -> ok:true");
    ivanna::daemon::PendingHcr desiredNoAprox;
    check(ivanna::daemon::copyDesiredHcr(stNoAprox, desiredNoAprox),
          "C10.2: copyDesiredHcr ve el deseado sin APROX");
    check(std::fabs(desiredNoAprox.controls.wavefrontCurvature - 0.0f) < 1e-6f,
          "C10.2: sin APROX el daemon ceroa wavefrontCurvature == 0");
    check(std::fabs(desiredNoAprox.controls.energyFlow - 0.0f) < 1e-6f,
          "C10.2: sin APROX el daemon ceroa energyFlow == 0");
    check(!desiredNoAprox.aproxProfile && !desiredNoAprox.aproxCurvatureAllowed,
          "C10.2: sin flags el stash no marca APROX");

    // C10.3: aproxProfile SIN allowed NO autoriza (el 4º flag manda).
    ivanna::daemon::CommandPlaneState stNoAllow;
    const std::string rNoAllow = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"wavefrontCurvature\":40,\"energyFlow\":30,"
        "\"profileLevel\":2,\"trajectoryConfidence\":0,"
        "\"aproxProfile\":1,\"aproxCurvatureAllowed\":0}", stNoAllow, 0, 1);
    check(contains(rNoAllow, "\"ok\":true"), "C10.3: SET_HCR_CONTROLS APROX sin allowed -> ok:true");
    ivanna::daemon::PendingHcr desiredNoAllow;
    check(ivanna::daemon::copyDesiredHcr(stNoAllow, desiredNoAllow),
          "C10.3: copyDesiredHcr ve el deseado APROX sin allowed");
    check(std::fabs(desiredNoAllow.controls.wavefrontCurvature - 0.0f) < 1e-6f,
          "C10.3: aprox sin allowed ceroa wavefrontCurvature == 0");
    check(std::fabs(desiredNoAllow.controls.energyFlow - 0.0f) < 1e-6f,
          "C10.3: aprox sin allowed ceroa energyFlow == 0");

    // C10.4: tope APROX 50 también en el daemon (curvatura 90 -> 50).
    ivanna::daemon::CommandPlaneState stCap;
    const std::string rCap = ivanna::daemon::handleCommand(
        "{\"action\":\"SET_HCR_CONTROLS\",\"enabled\":1,\"mode\":1,"
        "\"wavefrontCurvature\":90,\"energyFlow\":80,"
        "\"profileLevel\":2,\"trajectoryConfidence\":0,"
        "\"aproxProfile\":1,\"aproxCurvatureAllowed\":1}", stCap, 0, 1);
    check(contains(rCap, "\"ok\":true"), "C10.4: SET_HCR_CONTROLS APROX tope -> ok:true");
    ivanna::daemon::PendingHcr desiredCap;
    check(ivanna::daemon::copyDesiredHcr(stCap, desiredCap),
          "C10.4: copyDesiredHcr ve el deseado con tope");
    check(std::fabs(desiredCap.controls.wavefrontCurvature - 50.0f) < 1e-6f,
          "C10.4: APROX capa wavefrontCurvature 90 -> 50");
    check(std::fabs(desiredCap.controls.energyFlow - 50.0f) < 1e-6f,
          "C10.4: APROX capa energyFlow 80 -> 50");

    // C10.5: el bucle publica 10/12 al bus (simula ivanna_daemon.cpp:
    // take + sanitize con los flags espejados + publish + readLatest).
    {
        portal::hcr::HcrSnapshotBus writer2;
        const std::string busPath2 = std::string(busPath) + ".aprox";
        ::unlink(busPath2.c_str());
        check(writer2.openWriter(busPath2.c_str()), "C10.5: bus APROX openWriter");
        portal::hcr::HcrControlsV2 lastAprox{};
        ivanna::daemon::PendingHcr takenAprox;
        check(ivanna::daemon::takePendingHcr(stAprox, takenAprox),
              "C10.5: takePendingHcr drena el pendiente APROX");
        takenAprox.applyTo(lastAprox);
        portal::hcr::HcrControlsV2 toPublish = lastAprox;
        toPublish.sanitize(takenAprox.profileLevel,
                           takenAprox.trajectoryConfidence,
                           takenAprox.aproxProfile,
                           takenAprox.aproxCurvatureAllowed);
        portal::hcr::HcrSnapshotV2 snapAprox{};
        snapAprox.controls = toPublish;
        check(writer2.publish(snapAprox), "C10.5: bus APROX publish");
        portal::hcr::HcrSnapshotBus reader2;
        check(reader2.openReader(busPath2.c_str()), "C10.5: bus APROX openReader");
        portal::hcr::HcrSnapshotV2 outAprox{};
        uint64_t lastSeenAprox = 0;
        check(reader2.readLatest(outAprox, lastSeenAprox),
              "C10.5: bus APROX readLatest ve el snapshot");
        check(outAprox.isValid(), "C10.5: snapshot APROX válido");
        check(std::fabs(outAprox.controls.wavefrontCurvature - 40.0f) < 1e-6f,
              "C10.5: el snapshot publicado lleva wavefrontCurvature == 40");
        check(std::fabs(outAprox.controls.energyFlow - 30.0f) < 1e-6f,
              "C10.5: el snapshot publicado lleva energyFlow == 30");
        writer2.close();
        reader2.close();
        ::unlink(busPath2.c_str());
    }

    // 4. H4b: con secreto configurado, el peer no autenticado se rechaza
    // y tras HELLO+HMAC válido el mismo PID acepta.
    ivanna::daemon::CommandPlaneState stAuth;
    stAuth.authSecretHex = std::string(64, 'a');  // 32 bytes 0xAA
    const std::string r4a = ivanna::daemon::handleCommand(
        fullHcrJson(), stAuth, 10001, 9999);
    check(contains(r4a, "\"error\":\"auth_required\""),
          "H4b: SET_HCR_CONTROLS sin autenticar -> auth_required");
    check(stAuth.hcrGen.load() == 0, "H4b: el rechazo no stashea nada");
    const std::string nonce = "0123456789abcdef0123456789abcdef";
    uint8_t secret[32], expected[32];
    (void)ivanna::crypto::fromHex(stAuth.authSecretHex.data(), 64, secret, 32);
    ivanna::crypto::hmacSha256(secret, 32,
        reinterpret_cast<const uint8_t*>(nonce.data()), nonce.size(), expected);
    const std::string hmacHex = ivanna::crypto::toHex(expected, 32);
    const std::string hello = std::string("{\"action\":\"HELLO\",\"proto\":3,\"nonce\":\"") +
        nonce + "\",\"hmac\":\"" + hmacHex + "\"}";
    const std::string r4b = ivanna::daemon::handleCommand(hello, stAuth, 10001, 4321);
    check(contains(r4b, "\"authenticated\":true"), "H4b: HELLO+HMAC válido autentica el PID");
    const std::string r4c = ivanna::daemon::handleCommand(fullHcrJson(), stAuth, 10001, 4321);
    check(contains(r4c, "accepted_pending_consumer"),
          "H4b: SET_HCR_CONTROLS autenticado -> aceptado");
    // Root sigue pasando sin HELLO (service.sh / ivanna_client como root).
    const std::string r4d = ivanna::daemon::handleCommand(fullHcrJson(), stAuth, 0, 1);
    check(contains(r4d, "accepted_pending_consumer"), "H4b: UID 0 pasa sin autenticar");

    // 6. Bus HCR: el bucle del daemon publica el stash; el lector
    // (efecto) lo ve con readLatest y generación creciente.
    portal::hcr::HcrSnapshotBus writer;
    check(writer.openWriter(busPath), "bus HCR: openWriter abre el fichero");
    portal::hcr::HcrControlsV2 last{};
    ivanna::daemon::PendingHcr p1;
    check(ivanna::daemon::takePendingHcr(stAuth, p1), "bus: hay pendiente HCR en stAuth");
    p1.applyTo(last);
    portal::hcr::HcrSnapshotV2 snap1{};
    snap1.controls = last;
    check(writer.publish(snap1), "bus: publish #1");
    check(writer.lastPublishedGeneration() == 1, "bus: lastPublishedGeneration == 1");
    portal::hcr::HcrSnapshotBus reader;
    check(reader.openReader(busPath), "bus: openReader abre el fichero");
    portal::hcr::HcrSnapshotV2 out{};
    uint64_t lastSeen = 0;
    check(reader.readLatest(out, lastSeen), "bus: readLatest ve el snapshot #1");
    check(out.generation == 1, "bus: generación #1 == 1");
    check(out.isValid(), "bus: snapshot #1 válido (magic/schema/checksum)");
    check(std::fabs(out.controls.temporalMix - 35.0f) < 1e-6f,
          "bus: temporalMix #1 == 35");
    check(out.controls.enabled == 1, "bus: enabled #1 == 1");
    check(!reader.readLatest(out, lastSeen), "bus: sin nada nuevo no hay lectura");
    // Segunda publicación (mezcla 50): generación 2, valores nuevos.
    ivanna::daemon::PendingHcr p2;
    p2.controls.temporalMix = 50.0f;
    p2.presentMask = (1u << static_cast<uint32_t>(ivanna::daemon::kHcrTemporalMix));
    p2.applyTo(last);
    portal::hcr::HcrSnapshotV2 snap2{};
    snap2.controls = last;
    check(writer.publish(snap2), "bus: publish #2");
    check(writer.lastPublishedGeneration() == 2, "bus: lastPublishedGeneration == 2");
    check(reader.readLatest(out, lastSeen), "bus: readLatest ve el snapshot #2");
    check(out.generation == 2, "bus: generación #2 == 2");
    check(std::fabs(out.controls.temporalMix - 50.0f) < 1e-6f,
          "bus: temporalMix #2 == 50");
    check(std::fabs(out.controls.focus - 65.0f) < 1e-6f, "bus: focus #2 conserva 65");
    writer.close();
    reader.close();
    ::unlink(busPath);

    std::printf("test_hcr_relay: %d pass, %d fallas\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
