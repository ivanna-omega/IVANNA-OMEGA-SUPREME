// daemon_command_responder.h — Servidor MÍNIMO de comandos del daemon v2.
//
// CAUSA RAÍZ (v2.5.440, verificado en vivo 2026-11-13): la app acopla el
// efecto omega con tryAttachDiscoveredSession → GET_STATUS por el socket
// ABSTRACTO @omega_daemon_socket. El daemon v2 (CEREBRO) bindeaba ese
// socket en bindDaemonSocket() pero NADIE aceptaba conexiones: main()
// guardaba el fd y el bucle principal lo drenaba con accept()+close()
// inmediato ("nadie debería conectar (no hay servidor de comandos)").
// El connect de la app entraba al backlog, GET_STATUS jamás se respondía,
// la app logueaba "GET_STATUS sin respuesta/JSON inválido" cada 3 s y el
// efecto nunca se creaba en audioserver (0 mapeos, asrc_frames.bin jamás
// existió, ivanna_asrcd en ratio 1.0). La reescritura a CEREBRO v2 (2.5.401)
// eliminó el CommandServer viejo y nunca se repuso.
//
// ESTE ARCHIVO lo repone en mínimo, fail-closed, SIN resucitar el
// CommandServer viejo (que arrastra shm_manager, snapshots, user flags y
// 800+ líneas de estado que el cerebro v2 no mantiene — dos escritores del
// mismo snapshot serían un riesgo mayor que el hueco que se cierra):
//   - Un hilo propio hace accept() sobre el socket abstracto YA bindeado
//     por el daemon; el bucle de fusión (~20 Hz) nunca se bloquea.
//   - 522 — SOCKET PERSISTENTE: una conexión despacha N comandos hasta
//     que el cliente cierre, agote el idle (30 s) o el tope por conexión
//     (10000). El accept delega cada conexión a su propio hilo (antes era
//     secuencial y un cliente lento lo retenía). El camino viejo (un
//     comando por conexión + close del cliente) sigue funcionando: es una
//     conexión persistente de un solo comando.
//   - HELLO (handshake, proto >= 2) y GET_STATUS (sesión descubierta viva
//     + estado real del efecto por el beacon).
//   - SET_PERCEPTUAL_STATE (alias SEND_PERCEPTUAL_STATE): el canal
//     principal por el que la app envía sus ajustes (ORBE/HOLOS/upmixing/
//     EQ) al daemon. El hilo de comandos hace stash del comando; el bucle
//     principal lo aplica al snapshot antes de publicar.
//   - SET_HCR_CONTROLS (v2.5.522, relevo Ruta B): mismo patrón para los
//     controles HCR (HcrControlsV2): el hilo stashea, el bucle publica al
//     bus HCR propio como único escritor (la app/JNI no puede crear
//     omega_hcr_snapshot: /data/adb es root-only, EACCES verificado).
//     GET_HCR_STATUS es su read-back (recibido vs publicado).
//   - 0044: el protocolo COMPLETO del servidor viejo (Fallo 1): PING,
//     GET_CLOCK_TELEMETRY, GET_PROCESSOR_EVIDENCE, GET_TELEMETRY y los
//     SET_* (ROOM_RT60, AUX_FIELD, BYPASS, EQ_BANDS, WFS, WFS_LAYOUT, 4D,
//     PF_PARAMS, HEAD_POSE, SCENE_POSE, INTENSITY, HARMONIC_GAIN,
//     ADAPTIVE_STATE, SAF, AUDIO_FEATURES, PUNCH, SUPREME_AXES (parcial:
//     solo harmonicGain tiene slot en ABI v13), USER_FLAGS, NPE,
//     TEMPORAL_FIELD, XTC/CROSSTALK, ROOM_CORRECTION). Además los comandos
//     de TEXTO de MagiskBridge (SET_BYPASS:1, STATUS, GET_TELEMETRY,
//     SET_PF_<NOMBRE>:<v>, RELOAD_PARAMS). v2.5.486 (ABI v16): se portan
//     los 16 restantes del handler muerto (GET_AUDIO_FEATURES_STATUS,
//     GET_HEAD_POSE_STATUS, GET_HEALTH, GET_ROOM_STATUS, PUSH_YAMNET_SCORES,
//     GET_FOTOHOLO_STATUS (518: read-back del último SET_FOTOHOLO_STATE),
//     SET_COCHLEAR_INTENSITY, SET_COCHLEAR_INVERSE_ENABLED,
//     SET_FOTOHOLO_STATE, SET_HIRES, SET_PINNA_METRICS, SET_PRESET,
//     SET_REALITY_RECONSTRUCTION, SET_ROUTE_PROFILE, SET_SPSC_RING_FACTOR,
//     SET_UPMIXING, SET_YAMNET_SCORES; SET_PRESET también por texto, con
//     llamador vivo MagiskBridge.setPreset). Sin soporte queda solo
//     SET_REVERB: (texto legacy sin llamador ni handler en el servidor
//     viejo); responde {"ok":false,"error":"unsupported"} para que la app
//     no confunda "sin respuesta" con "daemon muerto".
//   - Peer auth igual que el servidor viejo (peer_auth.hpp: root, shell
//     o el UID de la app). Sin ella, cualquier app podría preguntar.
//   - Conexión silenciosa (sin datos en 150 ms): se cierra sin responder.
//     La "Modo B" (fd por SCM_RIGHTS) NUNCA se implementó en el daemon
//     (ver shm_hyperplane.cpp: "nunca hubo sendmsg en el daemon") y ningún
//     cliente vivo la espera; el SHM viaja por backing file.
//   - Si el hilo muere por cualquier motivo, el proceso NO muere: la
//     fusión y el descubrimiento siguen (ratio 1.0, fail-closed).
//
// EL SOCKET ES EL ABSTRACTO (@omega_daemon_socket). No se crea ningún
// socket de archivo. /data/adb/ivanna_omega/omega_effect_ctrl_local es OTRO
// canal (bus local de telemetría del efecto, lo escribe el efecto en
// audioserver) y no se toca aquí.
#pragma once

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <string>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <thread>  // v2.5.522: el bucle de comandos lanza std::thread por conexión (el header lo usa: debe incluirlo; en ivanna_daemon.cpp lo tapaba otro include, en los tests no)
#include <unistd.h>
#include <unordered_map>
#include <utility>

#include "../daemon_paths.h"  // ruta relativa a control/: resuelve en el
// build del daemon, de la app y de los tests host (el include pelado
// "daemon_paths.h" NO resuelve aquí: ni control/ ni -I cpp/ lo contienen;
// lo introdujo el fix H4b y el build host lo delató).
#include "include/asrc_state_bridge.hpp"
#include "include/ivanna_fusion_state.h"
#include "include/omega_effect_beacon.h"
#include "include/omega_effect_evidence.h"
#include "include/omega_hmac_sha256.h"
#include "include/write_stage_asrc_telemetry.hpp"
#include "ivanna_hires_config.hpp"
#include "peer_auth.hpp"
#include "perceptual_state.h"
#include "daemon_reengage_watchdog.h"  // 528 ítem 2: vigilante de re-enganche
// (ReengageWatchdog + ReengageState + reengageStateName). Header puro, sin
// I/O: el responder solo lee el espejo en CommandPlaneState, no la máquina.
#include "portal/hcr/PortalHcrTypes.hpp"  // HCR 522 (relevo Ruta B): HcrControlsV2 + sanitize/isValid.
// La ruta "portal/hcr/..." resuelve por el include dir cpp/ del build del
// daemon (daemon/CMakeLists.txt) y de los tests host (tests/CMakeLists.txt).

namespace ivanna::daemon {

// Versión del protocolo de comandos (HELLO). Igual que OMEGA_PROTO_VERSION
// del CommandServer viejo (command_server.h). La app exige proto >= 2
// (MIN_PROTO_VERSION en OmegaEngineBridge.kt).
inline constexpr uint32_t kDaemonProtoVersion = 3u;

// H4b (auditoría 39): autenticación por desafío. El daemon autentica el PID
// del peer (no el UID): la app es un proceso y sus conexiones son efímeras
// (una por comando). TTL 120 s; la app lo refresca con su keepalive HELLO
// cada 5 s (OmegaEngineBridge.probeSocket).
inline constexpr int kDaemonAuthTtlSeconds = 120;
// L6 (auditoría 39): límite de conexiones por UID en el hilo de comandos
// (ventana fija). La app normal hace ~1 comando por acción + HELLO cada
// 5 s: muy por debajo. Un proceso local en bucle no puede saturar el hilo
// secuencial y dejar a la app sin comandos.
inline constexpr int kControlRateLimitMax = 30;
inline constexpr int kControlRateLimitWindowSeconds = 10;

// 522 — SOCKET PERSISTENTE (auditoría 521 §7 ítem 16; orden de Esse):
// el daemon ya no cierra tras cada respuesta. Una conexión despacha N
// comandos hasta que el cliente cierre, agote el idle o el tope por
// conexión. El rate-limit L6 sigue contando CONEXIONES (una persistente
// autenticada = 1, no 30): los comandos sobre ella no re-pagan L6 y no
// inflan clientsServed. Límites de la conexión persistente:
//   - kPersistentIdleTimeoutMs (30 s): sin comandos tanto tiempo, se
//     cierra en silencio. La app manda HELLO cada 5 s / heartbeat cada
//     1,5 s / poller cada 2 s, así que una conexión viva nunca llega al
//     idle; una app muerta no retiene un hilo para siempre.
//   - kPersistentMaxCommands (10000): tope de comandos por conexión; al
//     agotarlo se cierra y el cliente reconecta (re-paga L6 y re-autentica
//     por HELLO si el TTL de 120 s venció). Acota un cliente que inunda.
//   - kMaxCommandConnections (16): tope de hilos de conexión simultáneos;
//     superarlo cierra la conexión nueva sin responder (el cliente cae al
//     camino efímero). La app normal usa 1 conexión persistente.
//   - El PRIMER comando de una conexión sigue con el contrato viejo:
//     sin datos en 150 ms se cierra sin responder (sonda silenciosa).
//     Un comando a medias se corta con el deadline de 1000 ms de antes
//     (HALLAZGO-05) y la conexión se cierra: un cliente que gotea retiene
//     UN hilo de conexión, nunca el accept (hilo por conexión).
// Compatibilidad: el camino viejo (un comando por conexión + close del
// cliente) sigue funcionando sin cambios: es una conexión persistente de
// un solo comando.
inline constexpr int kPersistentIdleTimeoutMs = 30000;
inline constexpr int kPersistentMaxCommands = 10000;
inline constexpr int kMaxCommandConnections = 16;

// ── RELEVO HCR (v2.5.522) ───────────────────────────────────────────────────
// La app NO puede publicar directo al SHM omega_hcr_snapshot: en el
// teléfono en vivo /data/adb/ivanna_omega es root:root (DAC) y SELinux
// (untrusted_app) no le da add_name. El productor de Ruta B es el daemon
// (root): la app envía los controles por SET_HCR_CONTROLS al socket
// autenticado, el hilo de comandos hace stash y el bucle principal los
// publica al bus HCR como ÚNICO escritor (misma disciplina que
// SET_PERCEPTUAL_STATE: el responder NUNCA publica directo).
//
// PendingHcr: controles HCR pendientes + máscara de presencia por campo.
// SET_HCR_CONTROLS trae casi siempre el juego COMPLETO (28 escalares,
// pushHcrToNative), pero setHcrEnabled/setHcrMode mandan un solo campo:
// ausente = no tocar (merge por bit, no por NaN: HcrControlsV2 no usa
// centinela NaN; sus defaults son valores válidos del spec). 2.5.531: los
// campos que el nativo fija son schemaVersion, transducerGuard=1 y
// profileGeneration (NO viajan por el socket y NO tienen bit: el bucle
// del daemon los fuerza al publicar). preferenceLearning SÍ viaja desde
// la 531 (bit 28, control 28 de la app): sanitize() ya no lo fuerza a 0.
// Orden de bits = orden de campos de DSPBridge.setHcrControls.
enum HcrFieldBit : uint32_t {
    kHcrEnabled = 0, kHcrLayout, kHcrMode, kHcrFocus, kHcrZoneWidth,
    kHcrTemporalApertureMs, kHcrTemporalMix, kHcrReachabilityThreshold,
    kHcrBoundaryMemory, kHcrWavefrontCurvature, kHcrCurvatureWeight,
    kHcrEnergyFlow, kHcrFlowDirection, kHcrPhaseTransport, kHcrCausalOrder,
    kHcrDepth, kHcrHalo, kHcrCenterLock, kHcrImpact, kHcrBassArticulation,
    kHcrRoomCorrection, kHcrMaxBoostDb, kHcrMaxCutDb, kHcrCrossoverHz,
    kHcrPerceptualTransition, kHcrTransitionHysteresis, kHcrReserveMargin,
    kHcrBassManagement,  // 27
    // 2.5.531 (control 28, PreferenceLearningController en la app): el
    // campo `learning` SÍ se acepta por socket (0/1, A/B explícito y
    // reversible). sanitize() ya no lo fuerza a 0 (PortalHcrTypes.hpp):
    // solo lo normaliza a 0/1; el contrato guard=1 sigue forzado.
    kHcrPreferenceLearning,  // 28; 29 bits en total
};

struct PendingHcr {
    portal::hcr::HcrControlsV2 controls{};
    uint32_t presentMask = 0;  // bit i = campo i presente en algún envío
    uint64_t gen = 0;
    // Entradas de sanitize(): último profileLevel (0..4) y
    // trajectoryConfidence (0..1) recibidos con un SET_HCR_CONTROLS.
    // No son controles (no tienen bit): viajan con el stash para que el
    // bucle sanitice al publicar con el perfil vigente.
    // 2.5.528 ítem 1: aproxProfile + aproxCurvatureAllowed — el flag
    // APROX debe viajar con el stash, o el bucle re-bloquearía 10/12 a
    // 0 aunque la app los hubiera dejado pasar (el daemon no conoce el
    // perfil cargado por la app: solo sabe lo que trae el JSON).
    uint32_t profileLevel = 0;
    float trajectoryConfidence = 0.0f;
    bool aproxProfile = false;
    bool aproxCurvatureAllowed = false;
    bool any() const noexcept { return presentMask != 0; }
    // Copia solo los campos presentes sobre `dst` (merge parcial).
    void applyTo(portal::hcr::HcrControlsV2& dst) const noexcept {
        if (presentMask == 0) return;
#define HCR_APPLY(bit, field) \
        if ((presentMask & (1u << static_cast<uint32_t>(bit))) != 0) dst.field = controls.field
        HCR_APPLY(kHcrEnabled, enabled);
        HCR_APPLY(kHcrLayout, layout);
        HCR_APPLY(kHcrMode, mode);
        HCR_APPLY(kHcrFocus, focus);
        HCR_APPLY(kHcrZoneWidth, zoneWidth);
        HCR_APPLY(kHcrTemporalApertureMs, temporalApertureMs);
        HCR_APPLY(kHcrTemporalMix, temporalMix);
        HCR_APPLY(kHcrReachabilityThreshold, reachabilityThreshold);
        HCR_APPLY(kHcrBoundaryMemory, boundaryMemory);
        HCR_APPLY(kHcrWavefrontCurvature, wavefrontCurvature);
        HCR_APPLY(kHcrCurvatureWeight, curvatureWeight);
        HCR_APPLY(kHcrEnergyFlow, energyFlow);
        HCR_APPLY(kHcrFlowDirection, flowDirection);
        HCR_APPLY(kHcrPhaseTransport, phaseTransport);
        HCR_APPLY(kHcrCausalOrder, causalOrder);
        HCR_APPLY(kHcrDepth, depth);
        HCR_APPLY(kHcrHalo, halo);
        HCR_APPLY(kHcrCenterLock, centerLock);
        HCR_APPLY(kHcrImpact, impact);
        HCR_APPLY(kHcrBassArticulation, bassArticulation);
        HCR_APPLY(kHcrRoomCorrection, roomCorrection);
        HCR_APPLY(kHcrMaxBoostDb, maxBoostDb);
        HCR_APPLY(kHcrMaxCutDb, maxCutDb);
        HCR_APPLY(kHcrCrossoverHz, crossoverHz);
        HCR_APPLY(kHcrPerceptualTransition, perceptualTransition);
        HCR_APPLY(kHcrTransitionHysteresis, transitionHysteresis);
        HCR_APPLY(kHcrReserveMargin, reserveMargin);
        HCR_APPLY(kHcrBassManagement, bassManagement);
        HCR_APPLY(kHcrPreferenceLearning, preferenceLearning);
#undef HCR_APPLY
    }
    // Merge de otro pendiente sobre este (presentes de `o` ganan).
    void merge(const PendingHcr& o) noexcept {
        o.applyTo(controls);
        presentMask |= o.presentMask;
        if (o.any()) {
            profileLevel = o.profileLevel;
            trajectoryConfidence = o.trajectoryConfidence;
            // 2.5.528 ítem 1: el flag APROX viaja con el perfil (la app
            // siempre empuja el estado completo con sus flags; un empuje
            // parcial sin flags caería a no-APROX, igual que el nivel
            // cae a 0 sin profileLevel en el JSON).
            aproxProfile = o.aproxProfile;
            aproxCurvatureAllowed = o.aproxCurvatureAllowed;
        }
    }
};

// Estado vivo que el hilo de comandos lee. El bucle principal del daemon
// lo actualiza cada iteración con stores atómicos; el hilo solo lee.
// (No es copiable por los atómicos: se pasa siempre por referencia.)
// ── PROCEDENCIA POR CAMPO (2.5.531, ítem 1) ──────────────────────────────────
// Quién puso cada valor del estado perceptual, por campo. Vive en
// CommandPlaneState (NO en el snapshot: el ABI no se toca) y la protege
// provenanceMutex — NO pendingMutex: el filtro corre antes del stash y
// GET_EFFECTIVE_STATE lee deseado + procedencia. Orden de locks en todo
// el archivo: provenanceMutex -> pendingMutex (nunca al revés).
//
// Origen: PROFILE (panel / perfil aplicado), BRAIN (cerebro, sus 7
// campos), SOCKET (herramienta externa por socket), SYSTEM (el sistema:
// EffectsOffTransition neutro, vigilante). UNKNOWN = nadie lo ha puesto
// todavía (o su override por socket se borró explícitamente).
enum class PerceptualSender : int32_t {
    kUnknown = -1, kProfile = 0, kBrain = 1, kSocket = 2, kSystem = 3, kRestore = 4
};
inline const char* perceptualSenderName(PerceptualSender s) noexcept {
    switch (s) {
        case PerceptualSender::kProfile: return "profile";
        case PerceptualSender::kBrain: return "brain";
        case PerceptualSender::kSocket: return "socket";
        case PerceptualSender::kSystem: return "system";
        case PerceptualSender::kRestore: return "restore";
        default: return "unknown";
    }
}
enum class PerceptualFieldOrigin : uint8_t {
    kUnknown = 0, kProfile = 1, kBrain = 2, kSocket = 3, kSystem = 4
};
inline const char* perceptualFieldOriginName(PerceptualFieldOrigin o) noexcept {
    switch (o) {
        case PerceptualFieldOrigin::kProfile: return "profile";
        case PerceptualFieldOrigin::kBrain: return "brain";
        case PerceptualFieldOrigin::kSocket: return "socket";
        case PerceptualFieldOrigin::kSystem: return "system";
        default: return "unknown";
    }
}

// Tabla de campos con procedencia: los campos del panel / cerebro /
// socket que el daemon protege por origen. Cada fila: (id, miembro de
// PendingPerceptual, clave JSON que usa la app, es campo del cerebro).
// Los 7 del cerebro son los que despacha dispatchDecision (width /
// compressor / exciter + exciterRed / highCut / loudnessTarget /
// antiDolby); el resto son los sliders del panel y los campos que Esse
// mueve por socket (ORBE/HOLOS, npEqClass, outputMode). Los ~90 campos
// restantes de PendingPerceptual NO tienen procedencia por campo: siguen
// con last-writer-wins + remitente registrado (H5, V-1).
#define IVANNA_TRACKED_PERCEPTUAL_FIELDS \
    X(kSpatialWidth, spatialWidth, "spatialWidth", true) \
    X(kCompressor, compressor, "compressor", true) \
    X(kHarmonicGain, harmonicGain, "harmonicGain", true) \
    X(kExciterRed, exciterRed, "exciterRed", true) \
    X(kHighCutHz, highCutHz, "highCutHz", true) \
    X(kLoudnessTarget, loudnessTarget, "loudnessTarget", true) \
    X(kAntiDolby, antiDolby, "antiDolby", true) \
    X(kOrbeAmount, orbeAmount, "orbeAmount", false) \
    X(kOrbeSpread, orbeSpread, "orbeSpread", false) \
    X(kOrbeProximityDb, orbeProximityDb, "orbeProximityDb", false) \
    X(kOrbeDiffuse, orbeDiffuse, "orbeDiffuse", false) \
    X(kOrbeDistanceM, orbeDistanceM, "orbeDistanceM", false) \
    X(kHolosAmount, holosAmount, "holosAmount", false) \
    X(kHolosSpread, holosSpread, "holosSpread", false) \
    X(kHolosProximityDb, holosProximityDb, "holosProximityDb", false) \
    X(kHolosDiffuse, holosDiffuse, "holosDiffuse", false) \
    X(kHolosHarmonics, holosHarmonics, "holosHarmonics", false) \
    X(kHolosDistanceM, holosDistanceM, "holosDistanceM", false) \
    X(kOmniAmount, omniAmount, "omniAmount", false) \
    X(kNeuroAdaptation, neuroAdaptation, "neuroAdaptation", false) \
    X(kHyperAmount, hyperAmount, "hyperAmount", false) \
    X(kVolterraEnabled, volterraEnabled, "volterraEnabled", false) \
    X(kNpAmount, npAmount, "npAmount", false) \
    X(kNpEqClass, npEqClass, "npEqClass", false) \
    X(kNpAzDeg, npAzDeg, "npAzDeg", false) \
    X(kConsvAmount, consvAmount, "consvAmount", false) \
    X(kConsvEnergyCap, consvEnergyCap, "consvEnergyCap", false) \
    X(kFusedAzimuthDeg, fusedAzimuthDeg, "azimuthDeg", false) \
    X(kFusedTrimDb, fusedTrimDb, "trimDb", false) \
    X(kFusedLoudnessComp, fusedLoudnessComp, "loudnessComp", false) \
    X(kFusedDynSafety, fusedDynSafety, "dynSafety", false) \
    X(kFusedHrtfWet, fusedHrtfWet, "hrtfWet", false) \
    X(kOutputMode, outputMode, "outputMode", false) \
    X(kUpmixingEnabled, upmixingEnabled, "upmixingEnabled", false) \
    X(kUpmixingImmersivity, upmixingImmersivity, "upmixingImmersivity", false) \
    X(kHolosEqLow, holosEqLow, "holosEqLow", false) \
    X(kHolosEqMid, holosEqMid, "holosEqMid", false) \
    X(kHolosEqHigh, holosEqHigh, "holosEqHigh", false) \
    X(kHolosEqPresence, holosEqPresence, "holosEqPresence", false) \
    X(kMasterBypass, masterBypass, "masterBypass", false)

enum class PerceptualFieldId : uint8_t {
#define X(id, member, key, brain) id,
    IVANNA_TRACKED_PERCEPTUAL_FIELDS
#undef X
    kCount
};
inline constexpr size_t kPerceptualTrackedFieldCount =
    static_cast<size_t>(PerceptualFieldId::kCount);

inline const char* perceptualFieldJsonKey(PerceptualFieldId id) noexcept {
    switch (id) {
#define X(id, member, key, brain) case PerceptualFieldId::id: return key;
        IVANNA_TRACKED_PERCEPTUAL_FIELDS
#undef X
        default: return "?";
    }
}
inline bool perceptualFieldIsBrain(PerceptualFieldId id) noexcept {
    switch (id) {
#define X(id, member, key, brain) case PerceptualFieldId::id: return brain;
        IVANNA_TRACKED_PERCEPTUAL_FIELDS
#undef X
        default: return false;
    }
}
inline float pendingPerceptualFieldValue(const PendingPerceptual& p,
                                         PerceptualFieldId id) noexcept {
    switch (id) {
#define X(id, member, key, brain) case PerceptualFieldId::id: return p.member;
        IVANNA_TRACKED_PERCEPTUAL_FIELDS
#undef X
        default: return std::numeric_limits<float>::quiet_NaN();
    }
}
// Ausente = NaN = no tocar (el merge «ausente = se conserva» no cambia):
// soltar un campo del PendingPerceptual parseado es como si la app no lo
// hubiera enviado.
inline void pendingPerceptualFieldDrop(PendingPerceptual& p,
                                       PerceptualFieldId id) noexcept {
    switch (id) {
#define X(id, member, key, brain) \
    case PerceptualFieldId::id: p.member = std::numeric_limits<float>::quiet_NaN(); break;
        IVANNA_TRACKED_PERCEPTUAL_FIELDS
#undef X
        default: break;
    }
}
// ¿El comando trae SOLO campos del cerebro (y al menos uno)? Así se
// reconoce el despacho del cerebro sin que la app marque "sender":
// despacha exactamente sus 7 campos; el panel y el restore traen el mapa
// completo (con campos que no son del cerebro). Los campos NO seguidos no
// cuentan: un comando con un campo del cerebro + uno no seguido no es
// solo-cerebro.
inline bool pendingPerceptualOnlyBrainFields(const PendingPerceptual& p) noexcept {
    bool anyBrain = false;
    for (size_t i = 0; i < kPerceptualTrackedFieldCount; ++i) {
        const auto id = static_cast<PerceptualFieldId>(i);
        if (std::isnan(pendingPerceptualFieldValue(p, id))) continue;
        if (!perceptualFieldIsBrain(id)) return false;
        anyBrain = true;
    }
    return anyBrain;
}
// ¿La clave JSON `key` está en la lista "changed" del comando
// (["orbeAmount", ...])? La app la manda cuando el usuario mueve un
// deslizador: es la marca precisa de "este campo sí lo movió el usuario"
// (sin ella, el daemon usa la comparación de valor contra el último del
// panel). Búsqueda por clave entrecomillada exacta, sin parsear JSON.
inline bool perceptualChangedContains(const std::string& req, const char* key) noexcept {
    const std::size_t at = req.find("\"changed\"");
    if (at == std::string::npos) return false;
    const std::size_t open = req.find('[', at);
    const std::size_t close = (open == std::string::npos)
        ? std::string::npos : req.find(']', open);
    if (open == std::string::npos || close == std::string::npos) return false;
    const std::string quoted = std::string("\"") + key + "\"";
    return req.find(quoted, open) != std::string::npos &&
           req.find(quoted, open) < close;
}

struct FieldProvenance {
    PerceptualFieldOrigin origin = PerceptualFieldOrigin::kUnknown;
    uint64_t profileGen = 0;    // generación de perfil vigente al escribir
    uint64_t timestampMs = 0;   // CLOCK_MONOTONIC al escribir
    float lastProfileValue = 0.0f;  // último valor que afirmó el PERFIL
    bool hasLastProfileValue = false;
};

struct PerceptualProvenance {
    FieldProvenance fields[kPerceptualTrackedFieldCount];
    void noteWrite(PerceptualFieldId id, PerceptualFieldOrigin origin,
                   uint64_t profileGen, uint64_t nowMs) noexcept {
        auto& f = fields[static_cast<size_t>(id)];
        f.origin = origin;
        f.profileGen = profileGen;
        f.timestampMs = nowMs;
    }
    void noteProfileValue(PerceptualFieldId id, float v) noexcept {
        auto& f = fields[static_cast<size_t>(id)];
        f.lastProfileValue = v;
        f.hasLastProfileValue = true;
    }
    // Borrado explícito de overrides por socket (CLEAR_SOCKET_OVERRIDES o
    // flag en SET_PERCEPTUAL_STATE): el origen vuelve a UNKNOWN; los
    // VALORES se quedan hasta que el panel o el perfil los re-empuje (el
    // daemon no conoce el valor del perfil para restaurarlo). Devuelve
    // cuántos campos se borraron.
    uint64_t clearSocketOverrides(uint64_t nowMs) noexcept {
        uint64_t n = 0;
        for (auto& f : fields) {
            if (f.origin == PerceptualFieldOrigin::kSocket) {
                f.origin = PerceptualFieldOrigin::kUnknown;
                f.timestampMs = nowMs;
                ++n;
            }
        }
        return n;
    }
};

struct CommandPlaneState {
    std::atomic<int32_t> sessionId{0};
    std::atomic<uint64_t> sessionGen{0};
    // FASE A (2026-11-18): package de la sesión descubierta + app en
    // foreground. Los escribe el bucle principal en el ciclo de
    // descubrimiento (~3 s) y los lee GET_STATUS; nunca se tocan en el hot
    // path de audio. Protegidos por sessionPackageMutex (no por atómicos:
    // son strings). La app los usa para expirar la guarda de huérfano al
    // cambiar de app y para no re-acoplar a una sesión rancia de fondo.
    // "" = desconocido (daemon viejo o /proc ilegible): la app conserva el
    // comportamiento anterior.
    mutable std::mutex sessionPackageMutex;
    mutable std::string sessionPackage;
    mutable std::string foregroundPackage;
    std::atomic<uint64_t> generation{0};
    std::atomic<uint32_t> verdict{IVANNA_VERDICT_BYPASS};
    std::atomic<uint64_t> startMs{0};
    std::atomic<uint64_t> clientsServed{0};
    // PID de la app IVANNA que abrió el socket (peer creds). El bucle
    // principal lo vigila: si muere (forzar cierre), limpia
    // desiredPerceptual y vuelve el snapshot a neutro (Fallo 2).
    std::atomic<int32_t> appPid{0};

    // SET_PERCEPTUAL_STATE pendiente (hilo de comandos -> bucle principal).
    // `mutable` porque handleCommand recibe const CommandPlaneState&: el
    // hilo solo hace stash (merge bajo mutex); el bucle principal hace
    // take (vacía) y aplica al snapshot antes de publicar. El mutex es el
    // único lock del plano de comandos y nunca se toma en el bucle de
    // fusión salvo para este drenaje (una copia por iteración como mucho).
    mutable std::mutex pendingMutex;
    mutable PendingPerceptual pendingPerceptual;
    // Estado DESEADO por la app (acumulado, nunca vaciado por el bucle):
    // sobrevive al cambio de app de música (Fallo 2). takePending lo
    // vacía; este no. Se limpia solo si la app muere (clearOnAppExit).
    mutable PendingPerceptual desiredPerceptual;
    // Nº de SET_PERCEPTUAL_STATE recibidos (0 = la app nunca envió su
    // estado: el snapshot publicado es makeDefault() neutro). Lo lee
    // GET_STATUS para que el doctor distinga "neutro por diseño" de
    // "neutro porque la app no publicó".
    mutable std::atomic<uint64_t> perceptualGen{0};

    // 2.5.531, ítem 1: procedencia por campo + generación de perfil +
    // remitente del último SET_PERCEPTUAL_STATE (V-1). La procedencia la
    // protege provenanceMutex (NO pendingMutex: ver el bloque de arriba).
    // profileGen sube SOLO cuando el usuario APLICA un perfil (restaurar
    // NO es aplicar); brainMode recuerda el último modo que mandó la app
    // (0 auto, 1 manual; default auto = fail-closed: el cerebro es el
    // único escritor de sus 7 campos).
    mutable std::mutex provenanceMutex;
    mutable PerceptualProvenance provenance;
    mutable std::atomic<uint64_t> profileGen{0};
    mutable std::atomic<int> brainMode{0};
    // 2.5.531, ítem 4: sesión propia de la app (SET_OWN_SESSION o campo
    // ownSessionId en SET_PERCEPTUAL_STATE). 0 = aún no publicada.
    mutable std::atomic<int32_t> ownSessionId{0};
    mutable std::atomic<uint64_t> ownSessionGen{0};
    // 2.5.531, ítem 3: espejo de telemetría del efecto (lo escribe el
    // bucle principal desde EffectTelemetryMirror; rms/peak en -1.0 =
    // sin espejo todavía; lpcConfidence en -1.0 = sin frame LPC).
    mutable std::atomic<float> telemetryRms{-1.0f};
    mutable std::atomic<float> telemetryPeak{-1.0f};
    mutable std::atomic<int32_t> telemetrySessionId{0};
    mutable std::atomic<uint64_t> telemetryGeneration{0};
    mutable std::atomic<float> telemetryLpcConfidence{-1.0f};
    mutable std::atomic<int32_t> telemetryLpcSessionId{0};
    mutable std::atomic<uint64_t> telemetryLpcGeneration{0};
    // 2.5.531, ítem 1 (V-1): último SET_PERCEPTUAL_STATE. lastSetSender:
    // -1 nunca, 0 profile, 1 brain, 2 socket, 3 system, 4 restore.
    mutable std::atomic<int32_t> lastSetSender{-1};
    mutable std::atomic<uint64_t> lastSetProfileGen{0};
    mutable std::atomic<uint64_t> lastSetBrainRejected{0};
    mutable std::atomic<uint64_t> lastSetSocketSkipped{0};
    mutable std::atomic<uint64_t> lastSetTimestampMs{0};

    // HCR (v2.5.522, relevo Ruta B): stash HCR pendiente + deseado
    // acumulado (misma disciplina que el perceptual: el hilo solo
    // stashea; el bucle principal toma y publica al bus HCR como ÚNICO
    // escritor — la app/JNI NO puede escribir omega_hcr_snapshot:
    // /data/adb/ivanna_omega/ es drwx--x--x root:root y la app recibe
    // EACCES (verificado en vivo 2026-12-03)). hcrGen = nº de
    // SET_HCR_CONTROLS aceptados (0 = la app nunca envió HCR: el bus
    // publica el neutro del spec, OFF). hcrPublishedGen = generación del
    // bus HCR (la que el efecto aplica), espejada por el bucle;
    // hcrBusWriterOpen = el escritor del bus está abierto (espejo para
    // GET_HCR_STATUS, igual que snapshotGeneration/busWriterOpen del bus
    // de control). hcrProfileLevel/hcrTrajectoryConfidence = últimos
    // valores recibidos (para sanitize() al publicar: el gate de perfil
    // — ORBIT/curvatura/flujo/corrección/boost — depende de ellos).
    // "pending" (hay empuje sin drenar) se deriva de pendingHcr.any(),
    // no es un flag aparte.
    mutable std::mutex pendingHcrMutex;
    mutable PendingHcr pendingHcr;
    mutable PendingHcr desiredHcr;
    mutable std::atomic<uint64_t> hcrGen{0};
    mutable std::atomic<uint64_t> hcrPublishedGen{0};
    std::atomic<bool> hcrBusWriterOpen{false};
    mutable std::atomic<uint32_t> hcrProfileLevel{0};
    mutable std::atomic<float> hcrTrajectoryConfidence{0.0f};
    // 2.5.528 ítem 1: espejos APROX del último SET_HCR_CONTROLS (para
    // sanitize() al publicar: sin ellos el bucle re-bloquearía 10/12).
    mutable std::atomic<bool> hcrProfileAprox{false};
    mutable std::atomic<bool> hcrAproxCurvatureAllowed{false};

    // H5 (auditoría 39): uid/pid del peer que envió el último comando que
    // stasheó estado perceptual (cualquier SET_* que pase por
    // stashPendingPerceptual). -1 = nadie escribió aún: GET_STATUS omite
    // los campos (la app los parsea como null si no vienen). `mutable`:
    // stashPendingPerceptual recibe `const CommandPlaneState&` (como el
    // resto del estado que escribe: perceptualGen, pendingMutex).
    mutable std::atomic<int32_t> lastWriterUid{-1};
    mutable std::atomic<int32_t> lastWriterPid{-1};

    // H4b (auditoría 39): secreto HMAC del plano de control (64 hex =
    // 32 bytes), cargado por main() en arranque con loadOrGenerateAuthSecret.
    // Vacío = HMAC no configurado (solo tests host / daemon viejo): el gate
    // de mutación queda inactivo y manda solo el UID (comportamiento 512).
    // Se escribe una sola vez antes de arrancar el hilo de comandos.
    std::string authSecretHex;

    // H4b: PIDs autenticados por HELLO+HMAC (pid -> expiración). Protegido
    // por authMutex (el hilo de comandos escribe; handleCommand lee).
    mutable std::mutex authMutex;
    mutable std::unordered_map<int32_t, std::chrono::steady_clock::time_point> authenticatedPids;

    // L6: conexiones por UID en la ventana vigente (ventana fija: inicio +
    // contador). Protegido por rateMutex.
    mutable std::mutex rateMutex;
    mutable std::unordered_map<uint32_t,
        std::pair<std::chrono::steady_clock::time_point, uint32_t>> rateWindow;

    // Último snapshot publicado al SHM (lo escribe el bucle principal,
    // leído de vuelta del bus: ver buildStatusReply). orbe/holos == 0 con
    // perceptualGen == 0 significa "la app nunca publicó su estado"; con
    // perceptualGen > 0 significa "el snapshot publicado lleva 0"
    // (decisión del usuario o puerta de modo, no un fallo de lectura).
    std::atomic<uint64_t> snapshotGeneration{0};
    // HALLAZGO-01 (513): el bucle principal espeja aquí si el escritor del
    // bus está abierto. GET_HEALTH lo lee de aquí, no del singleton
    // controlBus() (que el daemon v2 no abre: publicaba con un bus local,
    // así que generation era siempre 0 y healthy siempre false).
    std::atomic<bool> busWriterOpen{false};
    std::atomic<float> snapshotOrbeAmount{0.f};
    std::atomic<float> snapshotHolosAmount{0.f};
    // 522 (auditoría 521 §7 ítem 17): espejo del upmixing/WFS del último
    // snapshot PUBLICADO, igual que orbe/holos (lo escribe el bucle
    // principal leyéndolo de vuelta del bus). GET_STATUS los emite como
    // valores reales en vez de 0.0 fijos: 0 con perceptualGen == 0 = la
    // app nunca publicó su estado; 0 con perceptualGen > 0 = apagado por
    // decisión del usuario o por puerta de modo. enabled se guarda como
    // 0.0/1.0 (el snapshot lleva u32) para emitirlo con el mismo formato
    // numérico que antes (0.0/1.0, que el parse Kotlin lee como >= 0.5).
    std::atomic<float> snapshotUpmixingEnabled{0.f};
    std::atomic<float> snapshotUpmixingImmersivity{0.f};
    std::atomic<float> snapshotWfsEnabled{0.f};
    std::atomic<float> snapshotWfsSpread{0.f};
    // 528 (ítem 2, re-enganche durable): espejo del vigilante de re-enganche
    // (daemon_reengage_watchdog.h). Lo escribe el bucle principal del daemon
    // en cada tick (~1/s) y lo leen GET_STATUS / GET_TELEMETRY /
    // GET_REENGAGE_STATUS. El pulso es VISIBLE, no silencioso:
    //   pulses = pulsos de bypass disparados en la vida del daemon;
    //   lastPulseMs = CLOCK_MONOTONIC (ms) del inicio del último pulso
    //     (0 = nunca; misma base que uptime_ms: edad = startMs+uptime-lastPulseMs);
    //   state: 0 idle, 1 arming, 2 pulsing (ReengageState);
    //   noEffectMs = ms continuos con beacon != Processing (0 si procesa);
    //   backoff = tope de 6 pulsos/hora alcanzado (el vigilante deja de
    //     pulsar); pulsesLastHour = pulsos dentro de la ventana de 1 h.
    // Delimitado para el merge con el Ítem 1 (que toca el HCR de este
    // mismo archivo): este bloque no toca nada HCR.
    std::atomic<uint64_t> reengagePulses{0};
    std::atomic<uint64_t> reengageLastPulseMs{0};
    std::atomic<int> reengageState{0};
    std::atomic<uint64_t> reengageNoEffectMs{0};
    std::atomic<bool> reengageBackoff{false};
    std::atomic<uint32_t> reengagePulsesLastHour{0};
    // 522: conexiones persistentes vivas (hilo por conexión). Tope de
    // concurrencia del plano de comandos (ver kMaxCommandConnections):
    // superarlo cierra la conexión nueva sin responder; el cliente cae
    // al camino efímero (un comando por conexión) y reintenta.
    std::atomic<int> activeConnections{0};
};

// Guarda un comando perceptual (merge: los campos presentes sobrescriben,
// los ausentes conservan el pendiente anterior). La generación se asigna
// aquí, bajo el mismo lock. No bloquea el bucle de fusión: el mutex solo
// se contiende con el drenaje del bucle (una vez por iteración).

// FASE A: publica los packages de la sesión descubierta / foreground
// (bucle principal -> hilo de comandos). Solo se escribe en el ciclo de
// descubrimiento (~3 s); GET_STATUS copia bajo el mismo lock.
inline void setDiscoveredSessionPackages(const CommandPlaneState& st,
                                         const std::string& pkg,
                                         const std::string& fg) noexcept {
    std::lock_guard<std::mutex> lk(st.sessionPackageMutex);
    st.sessionPackage = pkg;
    st.foregroundPackage = fg;
}

inline void copyDiscoveredSessionPackages(const CommandPlaneState& st,
                                          std::string& pkg, std::string& fg) noexcept {
    std::lock_guard<std::mutex> lk(st.sessionPackageMutex);
    pkg = st.sessionPackage;
    fg = st.foregroundPackage;
}
inline uint64_t stashPendingPerceptual(const CommandPlaneState& st,
                                       const PendingPerceptual& p,
                                       int peerUid = -1, int peerPid = -1) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingMutex);
    st.pendingPerceptual.merge(p);
    st.desiredPerceptual.merge(p);
    const uint64_t g =
        st.perceptualGen.fetch_add(1, std::memory_order_relaxed) + 1;
    st.pendingPerceptual.gen = g;
    st.desiredPerceptual.gen = g;
    // H5: registrar quién escribió (solo si el peer es conocido).
    if (peerPid > 0) {
        st.lastWriterUid.store(peerUid, std::memory_order_relaxed);
        st.lastWriterPid.store(peerPid, std::memory_order_relaxed);
    }
    return g;
}

// ── H4b: autenticación por desafío (HELLO + HMAC-SHA256) ────────────────────
// Protocolo (ver VERIFICACION-DAEMON-512.md, § Protocolo HMAC):
//   secreto: 32 B (64 hex) en daemon_auth.secret, 0600 root:root.
//   HELLO: {"action":"HELLO","proto":3,"nonce":"<32 hex>","hmac":"<64 hex>"}
//   hmac = hex(HMAC-SHA256(secreto_bytes, nonce_ascii)).
//   El daemon registra el PID del peer como autenticado 120 s; todo SET_* /
//   SEND_* / PUSH_* (JSON y texto) exige PID autenticado, salvo UID 0
//   (root ya posee el secreto; exigirlo rompería service.sh, que corre
//   ivanna_client como root). Las lecturas siguen solo con UID.

// Carga el secreto si existe y es válido (64 hex); si no, lo genera (32 B
// de /dev/urandom) y lo guarda 0600. Devuelve "" si no se pudo cargar ni
// generar (el gate queda inactivo, con log en el llamador). O_EXCL: si otro
// proceso lo creó entre medias, se carga ese.
inline std::string loadOrGenerateAuthSecret(const std::string& path) {
    const auto readValid = [&path]() -> std::string {
        FILE* f = std::fopen(path.c_str(), "r");
        if (!f) return std::string();
        char buf[128] = {};
        const std::size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
        std::fclose(f);
        std::string s(buf, n);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' ||
                              s.back() == ' ' || s.back() == '\t')) {
            s.pop_back();
        }
        if (s.size() != 64) return std::string();
        uint8_t raw[32];
        if (!ivanna::crypto::fromHex(s.data(), s.size(), raw, 32)) return std::string();
        return s;
    };
    const std::string existing = readValid();
    if (!existing.empty()) return existing;
    uint8_t raw[32];
    const int ur = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (ur < 0) return std::string();
    ssize_t got = 0;
    while (got < 32) {
        const ssize_t n = ::read(ur, raw + got, 32 - static_cast<size_t>(got));
        if (n <= 0) break;
        got += n;
    }
    ::close(ur);
    if (got != 32) return std::string();
    const std::string hex = ivanna::crypto::toHex(raw, 32);
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        if (errno == EEXIST) return readValid();
        return std::string();
    }
    (void)::fchmod(fd, 0600);
    ssize_t written = 0;
    while (written < 64) {
        const ssize_t n = ::write(fd, hex.data() + written, 64 - static_cast<size_t>(written));
        if (n <= 0) break;
        written += n;
    }
    ::close(fd);
    if (written != 64) {
        // P2-1 (2026-12-10): escritura parcial: no dejar un secreto
        // corrupto que bloquee HMAC para siempre (el próximo arranque
        // regenera limpio).
        ::unlink(path.c_str());
        return std::string();
    }
    return hex;
}

// Registra un PID como autenticado durante `ttlSeconds` (0 = expira ya;
// útil para probar la expiración sin esperar 120 s).
inline void registerAuthenticatedPid(const CommandPlaneState& st, int32_t pid,
                                     int ttlSeconds = kDaemonAuthTtlSeconds) {
    if (pid <= 0) return;
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::seconds(ttlSeconds);
    std::lock_guard<std::mutex> lk(st.authMutex);
    // Poda de expirados en cada inserción (el mapa no crece sin cota).
    for (auto it = st.authenticatedPids.begin(); it != st.authenticatedPids.end();) {
        if (it->second <= std::chrono::steady_clock::now()) it = st.authenticatedPids.erase(it);
        else ++it;
    }
    st.authenticatedPids[pid] = until;
}

// true si el PID está autenticado y vigente (poda el expirado al pasar).
inline bool isAuthenticatedPid(const CommandPlaneState& st, int32_t pid) noexcept {
    if (pid <= 0) return false;
    std::lock_guard<std::mutex> lk(st.authMutex);
    const auto it = st.authenticatedPids.find(pid);
    if (it == st.authenticatedPids.end()) return false;
    if (it->second <= std::chrono::steady_clock::now()) {
        st.authenticatedPids.erase(it);
        return false;
    }
    return true;
}

// Verifica un HELLO (nonce 32 hex + hmac 64 hex) contra el secreto.
// Comparación en tiempo constante; false si el secreto no está configurado.
inline bool verifyHelloHmac(const std::string& secretHex, const std::string& nonce,
                            const std::string& hmacHex) noexcept {
    if (secretHex.size() != 64 || nonce.size() != 32 || hmacHex.size() != 64) return false;
    uint8_t secret[32], provided[32], expected[32];
    if (!ivanna::crypto::fromHex(secretHex.data(), secretHex.size(), secret, 32)) return false;
    if (!ivanna::crypto::fromHex(hmacHex.data(), hmacHex.size(), provided, 32)) return false;
    ivanna::crypto::hmacSha256(secret, 32,
        reinterpret_cast<const uint8_t*>(nonce.data()), nonce.size(), expected);
    return ivanna::crypto::constTimeEqual(expected, provided, 32);
}

// L6: true si el UID puede abrir otra conexión (ventana fija de 10 s, 30
// conexiones). Al agotar la ventana, la conexión se cierra sin leer.
inline bool controlPeerRateOk(const CommandPlaneState& st, uint32_t uid) noexcept {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(st.rateMutex);
    auto& slot = st.rateWindow[uid];
    if (slot.second == 0 ||
        now - slot.first >= std::chrono::seconds(kControlRateLimitWindowSeconds)) {
        slot.first = now;
        slot.second = 1;
        return true;
    }
    if (slot.second >= static_cast<uint32_t>(kControlRateLimitMax)) return false;
    ++slot.second;
    return true;
}

// Vacía el pendiente (el bucle principal lo aplica al snapshot). false =
// no había nada pendiente.
inline bool takePendingPerceptual(CommandPlaneState& st,
                                  PendingPerceptual& out) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingMutex);
    if (!st.pendingPerceptual.any()) return false;
    out = st.pendingPerceptual;
    st.pendingPerceptual = PendingPerceptual{};
    return true;
}

// Copia el estado DESEADO acumulado (no lo vacía). El bucle principal lo
// usa para re-sembrar el snapshot neutro al cambiar de sesión (Fallo 2):
// los efectos del usuario sobreviven al cambio de app de música.
inline bool copyDesiredPerceptual(const CommandPlaneState& st,
                                  PendingPerceptual& out) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingMutex);
    if (!st.desiredPerceptual.any()) return false;
    out = st.desiredPerceptual;
    return true;
}

// ── FILTRO DE PROCEDENCIA (2.5.531, ítem 1) ────────────────────────────────
// Aplica las reglas de autoridad a un SET_PERCEPTUAL_STATE ya parseado,
// ANTES del stash. Los campos que la regla rechaza se sueltan (NaN: como
// si la app no los hubiera enviado; el merge «ausente = se conserva» no
// cambia). Corre bajo provenanceMutex; NO toma pendingMutex (el stash lo
// toma después, ya con el filtro liberado).
//
// Reglas:
//   R1 (cerebro único escritor): en AUTO, solo el remitente BRAIN puede
//       escribir los 7 campos del cerebro. Cualquier otro remitente los
//       pierde (se cuentan en brainRejected). En MANUAL cualquiera puede.
//   R2 (el socket sobrevive): un campo con origen SOCKET no lo pisa un
//       empuje del panel / restore, salvo (a) que el usuario moviera ESE
//       deslizador, (b) aplicación de otro perfil, (c) borrado explícito.
//       (a) se detecta por la lista "changed" de la app, o porque el
//       valor difiere del último que afirmó el panel (un re-empuje trae
//       el mismo valor que el panel ya tenía). El empuje del SISTEMA
//       (neutro de encendido/apagado) NUNCA pisa un override por socket:
//       el silencio lo hace masterBypass; los valores se quedan para el
//       re-encendido.
//   R3 (aplicar mata overrides): con profileApply, los campos del perfil
//       en el comando ganan sobre los overrides por socket y la
//       generación de perfil sube (solo al aplicar; restaurar no sube).
//   masterBypass es campo de MODO (encender/apagar), no un deslizador:
//       la R2 no lo protege (el neutro del sistema siempre lo escribe).
struct PerceptualFilterStats {
    uint64_t brainRejected = 0;
    uint64_t socketSkipped = 0;
    uint64_t applied = 0;
    uint64_t cleared = 0;
    uint64_t profileGen = 0;  // generación de perfil vigente tras el comando
};

inline PerceptualFilterStats filterPerceptualByProvenance(
    const CommandPlaneState& st, PendingPerceptual& p,
    PerceptualSender sender, int brainModeSpecified,
    bool profileApply, bool clearSocket, const std::string& req,
    uint64_t nowMs) noexcept {
    PerceptualFilterStats stats{};
    // El modo que manda la app es autoritativo y se recuerda; un comando
    // por socket puede traerlo explícito para ESE comando, pero no cambia
    // el recordado.
    if ((sender == PerceptualSender::kBrain ||
         sender == PerceptualSender::kProfile) &&
        brainModeSpecified >= 0) {
        st.brainMode.store(brainModeSpecified, std::memory_order_relaxed);
    }
    const int effectiveMode = (brainModeSpecified >= 0)
        ? brainModeSpecified
        : st.brainMode.load(std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(st.provenanceMutex);
        if (clearSocket) {
            stats.cleared = st.provenance.clearSocketOverrides(nowMs);
        }
        // R3: aplicar un perfil sube la generación (solo al aplicar).
        // Se sube antes del bucle para que los campos aplicados queden
        // marcados con la generación nueva; un apply que no aplicara
        // ningún campo (solo campos del cerebro en AUTO) subiría igual
        // la generación: marca el intento de aplicar, no un cambio.
        uint64_t gen = st.profileGen.load(std::memory_order_relaxed);
        if (profileApply && p.any()) {
            gen = st.profileGen.fetch_add(1, std::memory_order_relaxed) + 1;
        }
        stats.profileGen = gen;
        const auto originFor = [](PerceptualSender s) {
            switch (s) {
                case PerceptualSender::kBrain: return PerceptualFieldOrigin::kBrain;
                case PerceptualSender::kSocket: return PerceptualFieldOrigin::kSocket;
                case PerceptualSender::kSystem: return PerceptualFieldOrigin::kSystem;
                case PerceptualSender::kRestore: return PerceptualFieldOrigin::kProfile;
                default: return PerceptualFieldOrigin::kProfile;
            }
        };
        const PerceptualFieldOrigin origin = originFor(sender);
        for (size_t i = 0; i < kPerceptualTrackedFieldCount; ++i) {
            const auto id = static_cast<PerceptualFieldId>(i);
            const float v = pendingPerceptualFieldValue(p, id);
            if (std::isnan(v)) continue;
            auto& prov = st.provenance.fields[i];
            // R1: el cerebro es el único escritor de sus 7 campos en AUTO.
            if (perceptualFieldIsBrain(id) && sender != PerceptualSender::kBrain &&
                effectiveMode == 0) {
                pendingPerceptualFieldDrop(p, id);
                ++stats.brainRejected;
                continue;
            }
            // R2: el socket sobrevive (masterBypass exento: es modo).
            if (id != PerceptualFieldId::kMasterBypass &&
                prov.origin == PerceptualFieldOrigin::kSocket && !profileApply) {
                if (sender == PerceptualSender::kSystem) {
                    pendingPerceptualFieldDrop(p, id);
                    ++stats.socketSkipped;
                    continue;
                }
                if (sender == PerceptualSender::kProfile ||
                    sender == PerceptualSender::kRestore) {
                    const char* key = perceptualFieldJsonKey(id);
                    const bool userMoved = perceptualChangedContains(req, key);
                    const bool valueDiffers = !prov.hasLastProfileValue ||
                                              v != prov.lastProfileValue;
                    if (!userMoved && !valueDiffers) {
                        pendingPerceptualFieldDrop(p, id);
                        ++stats.socketSkipped;
                        continue;
                    }
                }
            }
            // El campo se aplica: anota origen + generación + marca, y si
            // lo afirmó el panel/restore, su valor es la nueva referencia
            // contra la que se compara el próximo re-empuje.
            st.provenance.noteWrite(id, origin, gen, nowMs);
            if (sender == PerceptualSender::kProfile ||
                sender == PerceptualSender::kRestore) {
                st.provenance.noteProfileValue(id, v);
            }
            ++stats.applied;
        }
    }
    // V-1: remitente + generación + rechazos del último SET (los
    // contadores son totales acumulados, no solo de este comando).
    st.lastSetSender.store(static_cast<int32_t>(sender), std::memory_order_relaxed);
    st.lastSetProfileGen.store(stats.profileGen, std::memory_order_relaxed);
    if (stats.brainRejected > 0) {
        st.lastSetBrainRejected.fetch_add(stats.brainRejected,
                                          std::memory_order_relaxed);
    }
    if (stats.socketSkipped > 0) {
        st.lastSetSocketSkipped.fetch_add(stats.socketSkipped,
                                          std::memory_order_relaxed);
    }
    st.lastSetTimestampMs.store(nowMs, std::memory_order_relaxed);
    return stats;
}

// ── HCR (v2.5.522, relevo Ruta B) ────────────────────────────────────────────
// Stash de un SET_HCR_CONTROLS (merge por campo presente; la generación
// es hcrGen, independiente de perceptualGen). Los valores ya vienen
// sanitizados por el handler (sanitize con el profileLevel del envío).
// Registra el último escritor (H5) igual que el stash perceptual y
// espeja profileLevel/trajectoryConfidence para que el bucle sanitice
// al publicar con el perfil vigente.
inline uint64_t stashPendingHcr(const CommandPlaneState& st,
                                const PendingHcr& p,
                                int peerUid = -1, int peerPid = -1) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingHcrMutex);
    st.pendingHcr.merge(p);
    st.desiredHcr.merge(p);
    const uint64_t g =
        st.hcrGen.fetch_add(1, std::memory_order_relaxed) + 1;
    st.pendingHcr.gen = g;
    st.desiredHcr.gen = g;
    st.hcrProfileLevel.store(p.profileLevel, std::memory_order_relaxed);
    st.hcrTrajectoryConfidence.store(p.trajectoryConfidence,
                                     std::memory_order_relaxed);
    // 2.5.528 ítem 1: espejar los flags APROX para el sanitize al publicar.
    st.hcrProfileAprox.store(p.aproxProfile, std::memory_order_relaxed);
    st.hcrAproxCurvatureAllowed.store(p.aproxCurvatureAllowed,
                                      std::memory_order_relaxed);
    if (peerPid > 0) {
        st.lastWriterUid.store(peerUid, std::memory_order_relaxed);
        st.lastWriterPid.store(peerPid, std::memory_order_relaxed);
    }
    return g;
}

// Vacía el pendiente HCR (el bucle principal lo aplica al bus HCR).
// false = no había nada pendiente.
inline bool takePendingHcr(CommandPlaneState& st,
                           PendingHcr& out) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingHcrMutex);
    if (!st.pendingHcr.any()) return false;
    out = st.pendingHcr;
    st.pendingHcr = PendingHcr{};
    return true;
}

// Vacía el pendiente HCR y devuelve el estado DESEADO acumulado (los 28
// escalares vigentes, ya sanitizados por el handler). Un empuje parcial
// no resetea los campos que no trae. false = no había nada pendiente.
inline bool takePendingHcr(CommandPlaneState& st,
                           portal::hcr::HcrControlsV2& out) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingHcrMutex);
    if (!st.pendingHcr.any()) return false;
    st.pendingHcr = PendingHcr{};
    out = st.desiredHcr.controls;
    return true;
}

// Copia el estado DESEADO acumulado (no lo vacía).
inline bool copyDesiredHcr(const CommandPlaneState& st,
                           PendingHcr& out) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingHcrMutex);
    if (!st.desiredHcr.any()) return false;
    out = st.desiredHcr;
    return true;
}

// Hay un empuje HCR sin drenar (para GET_HCR_STATUS "pending").
inline bool hcrHasPending(const CommandPlaneState& st) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingHcrMutex);
    return st.pendingHcr.any();
}

// La app murió: descartar un empuje HCR sin drenar para no resucitar
// controles rancios tras el reset a neutro (el bucle publica el neutro
// en la misma iteración; ver ivanna_daemon.cpp).
inline void clearPendingHcr(const CommandPlaneState& st) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingHcrMutex);
    st.pendingHcr = PendingHcr{};
}

// v2.5.472 (Fase 2, ítem E): escala de parallax vigente para la pose de
// Ruta B. La guarda el deseado acumulado (SET_PERCEPTUAL_STATE la trae
// desde SpatialControls.parallaxAmount); un comando de pose puede
// sobreescribirla en el mismo envío. Ausente en ambos = 1.0
// (comportamiento actual). El snapshot ABI v13 NO cambia: la escala se
// aplica al yaw/pitch al parsear, antes del stash.
inline float headPoseParallaxScale(const CommandPlaneState& st,
                                   float commandParallax) noexcept {
    if (!std::isnan(commandParallax))
        return std::clamp(commandParallax, 0.0f, 1.0f);
    PendingPerceptual desired;
    if (copyDesiredPerceptual(st, desired) && !std::isnan(desired.parallaxAmount))
        return std::clamp(desired.parallaxAmount, 0.0f, 1.0f);
    return 1.0f;
}

// La app murió (forzar cierre / crash): limpiar el estado deseado para
// no dejar bofo colgado sobre Tidal/Qobuz. El bucle principal vuelve el
// snapshot a neutro en la misma iteración (ivanna_daemon.cpp).
// RELEVO HCR: también se limpia el deseado HCR (el bucle republica el
// neutro del spec, OFF, al bus HCR en la misma iteración).
inline void clearOnAppExit(const CommandPlaneState& st) noexcept {
    std::lock_guard<std::mutex> lk(st.pendingMutex);
    st.desiredPerceptual = PendingPerceptual{};
    std::lock_guard<std::mutex> hcrLk(st.pendingHcrMutex);
    st.desiredHcr = PendingHcr{};
}

// 2.5.531, ítem 1: al morir la app, la procedencia se resetea con el
// deseado (los valores ya no existen; un override por socket de una app
// muerta no debe sobrevivir al reinicio). Función aparte de
// clearOnAppExit (sin anidar locks: toma SOLO provenanceMutex; el bucle
// la llama justo después de clearOnAppExit).
inline void resetPerceptualProvenanceOnAppExit(const CommandPlaneState& st) noexcept {
    std::lock_guard<std::mutex> lk(st.provenanceMutex);
    st.provenance = PerceptualProvenance{};
}

// Texto de estado para GET_STATUS, derivado del veredicto del cerebro.
// (El beacon puede sobreescribirlo cuando el efecto procesa de verdad.)
inline const char* verdictStatus(uint32_t v) noexcept {
    switch (v) {
        case IVANNA_VERDICT_LOADED: return "loaded";
        case IVANNA_VERDICT_OFF: return "off";
        case IVANNA_VERDICT_NO_CLOCK: return "no_clock";
        case IVANNA_VERDICT_STALE: return "stale";
        case IVANNA_VERDICT_BYPASS: default: return "bypass";
    }
}

// Vista del estado del efecto, pura (testeable en host, sin I/O).
struct StatusView {
    int effectState;            // EffectBeaconState como int (-1..2)
    const char* status;         // texto para GET_STATUS
    const char* consumer;       // "omega_effect" o "null"
    uint64_t dspFrames;
    uint64_t dspAppliedGen;
};

// Mapeo beacon -> vista de estado. Regla del servidor viejo: el snapshot
// solo cuenta como aplicado cuando el efecto procesa Y su generación
// aplicada alcanza la generación publicada por el daemon.
inline StatusView computeStatusView(uint64_t generation, EffectBeaconState beacon,
                                    uint64_t dspFrames, uint64_t dspAppliedGen,
                                    uint32_t verdict) noexcept {
    StatusView v{};
    v.effectState = static_cast<int>(beacon);
    v.dspFrames = dspFrames;
    v.dspAppliedGen = dspAppliedGen;
    const bool processing = (beacon == EffectBeaconState::Processing);
    const bool idle = (beacon == EffectBeaconState::EnabledIdle);
    v.consumer = (processing || idle) ? "omega_effect" : "null";
    if (processing && generation > 0 && dspAppliedGen >= generation) {
        v.status = "dsp_block_applied";
    } else if (processing) {
        v.status = "awaiting_dsp_generation";
    } else if (idle) {
        v.status = "effect_enabled_idle";
    } else {
        v.status = verdictStatus(verdict);
    }
    return v;
}

// Extrae el valor de "action" de un JSON compacto (el que manda la app).
// No es un parser JSON general: el único cliente es OmegaEngineBridge,
// que manda {"action":"..."} compacto. Devuelve false si no hay acción.
inline bool extractAction(const std::string& req, std::string& action) noexcept {
    const std::size_t k = req.find("\"action\"");
    if (k == std::string::npos) return false;
    const std::size_t colon = req.find(':', k + 8);
    if (colon == std::string::npos) return false;
    const std::size_t q1 = req.find('"', colon + 1);
    if (q1 == std::string::npos) return false;
    const std::size_t q2 = req.find('"', q1 + 1);
    if (q2 == std::string::npos) return false;
    action = req.substr(q1 + 1, q2 - q1 - 1);
    return !action.empty();
}

// Lee un número tras "key" en el JSON. Fallo 5: el viejo usaba strtod
// directo: "bypass":true daba 0.0 (igual que false) y "bypass":NaN daba
// NaN. Ahora: true/false -> 1/0, y lo no finito -> default.
inline float jsonNumber(const std::string& req, const char* key, float dflt) noexcept {
    const std::string pat = std::string("\"") + key + "\"";
    const std::size_t k = req.find(pat);
    if (k == std::string::npos) return dflt;
    const std::size_t colon = req.find(':', k + pat.size());
    if (colon == std::string::npos) return dflt;
    const char* p = req.c_str() + colon + 1;
    while (*p == ' ' || *p == '\t') ++p;
    if (std::strncmp(p, "true", 4) == 0) return 1.f;
    if (std::strncmp(p, "false", 5) == 0) return 0.f;
    const float v = static_cast<float>(std::strtod(p, nullptr));
    return std::isfinite(v) ? v : dflt;
}

// Lee un array de N floats tras "key" ([1.0, 2.0, ...]). exact=true exige
// los N valores; exact=false acepta al menos 1 (rellena el resto con 0).
// Devuelve false si la clave no existe o el array no parsea.
inline bool jsonFloatArray(const std::string& req, const char* key, float* out,
                           int count, bool exact) noexcept {
    const std::string pat = std::string("\"") + key + "\"";
    const std::size_t k = req.find(pat);
    if (k == std::string::npos) return false;
    const std::size_t colon = req.find(':', k + pat.size());
    if (colon == std::string::npos) return false;
    const std::size_t open = req.find('[', colon + 1);
    if (open == std::string::npos) return false;
    const char* p = req.c_str() + open + 1;
    int n = 0;
    while (n < count) {
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == '\n' || *p == '\r') ++p;
        if (*p == ']' || *p == '\0') break;
        char* end = nullptr;
        const double v = std::strtod(p, &end);
        if (end == p) return false;
        if (!std::isfinite(v)) return false;
        out[n++] = static_cast<float>(v);
        p = end;
    }
    if (exact && n != count) return false;
    if (!exact && n == 0) return false;
    for (int i = n; i < count; ++i) out[i] = 0.f;
    return true;
}

// ── HCR (v2.5.522, relevo Ruta B): parseo de SET_HCR_CONTROLS ───────────────
// Parsea los 28 escalares de HcrControlsV2 (claves camelCase = nombres de
// campo del struct; las pone la app en PortalControlCard.
// buildHcrControlsJson). Ausente = default del spec (struct OFF), NO el
// vigente: el merge parcial lo decide el llamador con presentMaskOut
// (bit i = campo i presente y finito; ver HcrFieldBit). profileLevel
// (0..4, opcional, default 0) y
// trajectoryConfidence (0..1, opcional, default 0) salen por referencia:
// el llamador sanitiza con ellos (fail-closed N0). La tarjeta misma
// trata la confianza como 0 (sin fuente medida), así que ORBIT nunca
// llega vivo por este canal. El clamp fino lo hace sanitize(), no aquí;
// aquí solo se rechaza lo no finito (ausente = default).
// 2.5.528 ítem 1: aproxProfile (0/1, opcional, default 0) y
// aproxCurvatureAllowed (0/1, opcional, default = aproxProfile: si la
// app dice APROX sin pronunciarse sobre la autorización, se entiende
// autorizada — la app/JNI solo mandan aprox=true con el perfil APROX
// cargado, y el flag existe para que el daemon no tenga que inferir).
inline void parseHcrControls(const std::string& req,
                             portal::hcr::HcrControlsV2& out,
                             uint32_t& profileLevelOut,
                             float& trajectoryConfidenceOut,
                             uint32_t& presentMaskOut,
                             bool& aproxProfileOut,
                             bool& aproxCurvatureAllowedOut) noexcept {
    namespace hcr = portal::hcr;
    out = hcr::HcrControlsV2{};  // defaults del spec (OFF)
    presentMaskOut = 0;
    const float absent = std::numeric_limits<float>::quiet_NaN();
    auto num = [&req, absent](const char* key) { return jsonNumber(req, key, absent); };
    auto u = [&presentMaskOut](float v, uint32_t dflt, uint32_t max, HcrFieldBit bit) {
        if (std::isnan(v)) return dflt;
        presentMaskOut |= (1u << static_cast<uint32_t>(bit));
        if (v < 0.0f) return 0u;
        if (v > static_cast<float>(max)) return max;
        return static_cast<uint32_t>(v);
    };
    auto f = [&presentMaskOut](float v, float dflt, HcrFieldBit bit) {
        if (std::isnan(v)) return dflt;
        presentMaskOut |= (1u << static_cast<uint32_t>(bit));
        return v;
    };
    out.enabled = u(num("enabled"), 0u, 1u, kHcrEnabled);
    out.layout = u(num("layout"), static_cast<uint32_t>(hcr::HcrLayout::kAuto),
                   static_cast<uint32_t>(hcr::HcrLayout::kArrayN), kHcrLayout);
    out.mode = u(num("mode"), static_cast<uint32_t>(hcr::HcrMode::kReference),
                 static_cast<uint32_t>(hcr::HcrMode::kLiveArray), kHcrMode);
    out.focus = f(num("focus"), out.focus, kHcrFocus);
    out.zoneWidth = f(num("zoneWidth"), out.zoneWidth, kHcrZoneWidth);
    out.temporalApertureMs = f(num("temporalApertureMs"), out.temporalApertureMs,
                               kHcrTemporalApertureMs);
    out.temporalMix = f(num("temporalMix"), out.temporalMix, kHcrTemporalMix);
    out.reachabilityThreshold = f(num("reachabilityThreshold"),
                                  out.reachabilityThreshold,
                                  kHcrReachabilityThreshold);
    out.boundaryMemory = f(num("boundaryMemory"), out.boundaryMemory, kHcrBoundaryMemory);
    out.wavefrontCurvature = f(num("wavefrontCurvature"), out.wavefrontCurvature,
                               kHcrWavefrontCurvature);
    out.curvatureWeight = f(num("curvatureWeight"), out.curvatureWeight,
                            kHcrCurvatureWeight);
    out.energyFlow = f(num("energyFlow"), out.energyFlow, kHcrEnergyFlow);
    out.flowDirection = f(num("flowDirection"), out.flowDirection, kHcrFlowDirection);
    out.phaseTransport = f(num("phaseTransport"), out.phaseTransport, kHcrPhaseTransport);
    out.causalOrder = f(num("causalOrder"), out.causalOrder, kHcrCausalOrder);
    out.depth = f(num("depth"), out.depth, kHcrDepth);
    out.halo = f(num("halo"), out.halo, kHcrHalo);
    out.centerLock = f(num("centerLock"), out.centerLock, kHcrCenterLock);
    out.impact = f(num("impact"), out.impact, kHcrImpact);
    out.bassArticulation = f(num("bassArticulation"), out.bassArticulation,
                             kHcrBassArticulation);
    out.roomCorrection = f(num("roomCorrection"), out.roomCorrection, kHcrRoomCorrection);
    out.maxBoostDb = f(num("maxBoostDb"), out.maxBoostDb, kHcrMaxBoostDb);
    out.maxCutDb = f(num("maxCutDb"), out.maxCutDb, kHcrMaxCutDb);
    out.crossoverHz = f(num("crossoverHz"), out.crossoverHz, kHcrCrossoverHz);
    out.perceptualTransition = f(num("perceptualTransition"), out.perceptualTransition,
                                 kHcrPerceptualTransition);
    out.transitionHysteresis = f(num("transitionHysteresis"), out.transitionHysteresis,
                                 kHcrTransitionHysteresis);
    out.reserveMargin = f(num("reserveMargin"), out.reserveMargin, kHcrReserveMargin);
    out.bassManagement = u(num("bassManagement"),
                           static_cast<uint32_t>(hcr::HcrBassManagement::kAuto),
                           static_cast<uint32_t>(hcr::HcrBassManagement::kManual),
                           kHcrBassManagement);
    // 2.5.531: `learning` SÍ se acepta (control 28, A/B explícito y
    // reversible; la app lo envía en el JSON HCR). sanitize() ya no lo
    // fuerza a 0: solo lo normaliza a 0/1. transducerGuard y
    // profileGeneration los sigue fijando el contrato (sanitize fuerza
    // guard=1; un cliente no puede desactivar el guarda ni inventar un
    // perfil): no se aceptan por socket.
    out.preferenceLearning = u(num("learning"), 0u, 1u, kHcrPreferenceLearning);
    const float pl = num("profileLevel");
    profileLevelOut = std::isnan(pl) ? 0u
        : (pl < 0.0f ? 0u : (pl > 4.0f ? 4u : static_cast<uint32_t>(pl)));
    const float tc = num("trajectoryConfidence");
    trajectoryConfidenceOut = std::isnan(tc) ? 0.0f : std::clamp(tc, 0.0f, 1.0f);
    // 2.5.528 ítem 1: flags APROX (0/1; ausente = 0, salvo la
    // autorización, que por defecto sigue a aproxProfile).
    const float ap = num("aproxProfile");
    aproxProfileOut = !std::isnan(ap) && ap >= 0.5f;
    const float ac = num("aproxCurvatureAllowed");
    aproxCurvatureAllowedOut =
        std::isnan(ac) ? aproxProfileOut : (ac >= 0.5f);
}

// Respuesta HELLO. Misma forma que el servidor viejo (command, proto,
// compatible, status); sin shm_version/ctrl_version: el cerebro v2 no es
// dueño de esos layouts. La app solo exige proto >= 2.
// H4b: `authenticated` indica si este HELLO autenticó el PID del peer
// (campo aditivo; el parse Kotlin lo ignora si no lo lee).
inline std::string buildHelloReply(uint32_t clientProto, bool authenticated = false) {
    const bool compatible = clientProto >= 1 && clientProto <= kDaemonProtoVersion;
    char buf[256];
    std::snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"command\":\"HELLO\",\"proto\":%u,\"daemon\":\"ivanna_daemon_v2\","
        "\"compatible\":%s,\"status\":\"%s\",\"authenticated\":%s}",
        kDaemonProtoVersion,
        compatible ? "true" : "false",
        compatible ? "ready" : "proto_mismatch",
        authenticated ? "true" : "false");
    return std::string(buf);
}

// Respuesta GET_STATUS. Campos que parseControlPlaneEvidence (Kotlin)
// exige: ok, generation, dsp_applied_generation, dsp_frames, effect_state,
// status, consumer, upmixing_enabled/immersivity, wfs_enabled/spread,
// discovered_session_id/gen. Los campos de efecto son REALES (beacon del
// efecto, no inventados): sin beacon, effect_state=-1 y status=veredicto.
// upmixing/wfs son REALES desde la 522 (espejo del snapshot publicado en
// CommandPlaneState, como orbe/holos); antes eran 0.0 fijos ("el cerebro
// v2 no los gestiona").
// Campos NUEVOS (aditivos, 2026-11-14): snapshot_generation (gen del
// último snapshot publicado), perceptual_generation (nº de
// SET_PERCEPTUAL_STATE recibidos; 0 = la app nunca publicó su estado y el
// snapshot es makeDefault neutro), orbe_amount / holos_amount (amounts del
// snapshot publicado). El parse Kotlin de estos 4 campos está PENDIENTE
// (MagiskBridge.kt, fuera del dominio Ruta B C++); el doctor los leerá
// cuando el parse exista.
// SEMÁNTICA (ítem 5, 520): orbe_amount / holos_amount son los amounts
// del último snapshot PUBLICADO — lo que el efecto aplica de verdad —,
// leídos de vuelta del bus por el bucle del daemon
// (ivanna_daemon.cpp: publishedSnapshotCopy), NO lo deseado por la app
// (desiredPerceptual) ni un espejo del lastSnap en memoria. En vivo (519,
// 2026-12-03) el espejo viejo decía 0.000 con el snapshot en 1.000/1.200
// y el RouteBDoctor lo marcó SNAPSHOT_DIVERGED. 0.000 con
// perceptual_generation == 0 = la app nunca publicó su estado (neutro por
// diseño); 0.000 con perceptual_generation > 0 = el snapshot publicado
// lleva 0 (decisión del usuario o puerta de modo), no un fallo de lectura.
inline std::string buildStatusReply(const CommandPlaneState& st, uint64_t nowMs,
                                    const char* beaconPath = OMEGA_EFFECT_BEACON_PATH) {
    const int32_t sid = st.sessionId.load(std::memory_order_relaxed);
    const uint64_t sgen = st.sessionGen.load(std::memory_order_relaxed);
    // 0044 (Fallo 3): "generation" es la del BUS (la que el efecto aplica),
    // no la de fusión (20 Hz). Con la de fusión, GET_STATUS quedaba
    // atascado en "awaiting_dsp_generation" porque dspAppliedGen nunca la
    // alcanzaba. st.generation ya no se usa aquí (la mantiene el bucle
    // para telemetría interna, no para el protocolo).
    const uint32_t verdict = st.verdict.load(std::memory_order_relaxed);
    const uint64_t startMs = st.startMs.load(std::memory_order_relaxed);
    const uint64_t uptime = (nowMs >= startMs) ? (nowMs - startMs) : 0;
    const uint64_t clients = st.clientsServed.load(std::memory_order_relaxed);
    const uint64_t snapGen = st.snapshotGeneration.load(std::memory_order_relaxed);
    const uint64_t percGen = st.perceptualGen.load(std::memory_order_relaxed);
    const float orbeAmt = st.snapshotOrbeAmount.load(std::memory_order_relaxed);
    const float holosAmt = st.snapshotHolosAmount.load(std::memory_order_relaxed);
    // 522 (auditoría 521 §7 ítem 17): upmixing/WFS REALES del snapshot
    // publicado (espejo del bucle principal, como orbe/holos). Ya no son
    // 0.0 fijos: "apagado" (0.0 con perceptualGen > 0) se distingue de
    // "la app nunca publicó" (0.0 con perceptualGen == 0). El parse
    // Kotlin (parseControlPlaneEvidence) ya lee estos 4 campos.
    const float upmixEnabled = st.snapshotUpmixingEnabled.load(std::memory_order_relaxed);
    const float upmixImmersivity = st.snapshotUpmixingImmersivity.load(std::memory_order_relaxed);
    const float wfsEnabled = st.snapshotWfsEnabled.load(std::memory_order_relaxed);
    const float wfsSpread = st.snapshotWfsSpread.load(std::memory_order_relaxed);
    // H5: último escritor del estado perceptual (-1 = nadie escribió aún).
    const int32_t lwUid = st.lastWriterUid.load(std::memory_order_relaxed);
    const int32_t lwPid = st.lastWriterPid.load(std::memory_order_relaxed);
    // 2.5.531, ítem 1 (V-1) + ítem 4: remitente del último SET, generación
    // de perfil, rechazos acumulados y sesión propia de la app. Campos
    // aditivos: el parse Kotlin los ignora si no los conoce.
    const int32_t lastSender = st.lastSetSender.load(std::memory_order_relaxed);
    const uint64_t profGen = st.profileGen.load(std::memory_order_relaxed);
    const uint64_t brainRej = st.lastSetBrainRejected.load(std::memory_order_relaxed);
    const uint64_t sockSkip = st.lastSetSocketSkipped.load(std::memory_order_relaxed);
    const int32_t ownSid = st.ownSessionId.load(std::memory_order_relaxed);
    // 528 (ítem 2): espejo del vigilante de re-enganche (lo escribe el
    // bucle principal; 0/false = nunca pulsó / sin parada). Campos aditivos:
    // ningún campo existente cambia y el parse Kotlin los ignora si no los
    // conoce (parseControlPlaneEvidence lee por clave).
    const uint64_t reengPulses = st.reengagePulses.load(std::memory_order_relaxed);
    const uint64_t reengLastMs = st.reengageLastPulseMs.load(std::memory_order_relaxed);
    const int reengState = st.reengageState.load(std::memory_order_relaxed);
    const uint64_t reengNoEffectMs = st.reengageNoEffectMs.load(std::memory_order_relaxed);
    uint64_t dspFrames = 0, dspAppliedGen = 0;
    const EffectBeaconState beacon =
        readEffectBeacon(2000ull, beaconPath, &dspFrames, &dspAppliedGen);
    const StatusView view = computeStatusView(snapGen, beacon, dspFrames, dspAppliedGen, verdict);
    // FASE A: discovered_session_package + foreground_package (saneados
    // [A-Za-z0-9._] en session_discovery.hpp: el %s no necesita escape).
    std::string sessionPkg, foregroundPkg;
    copyDiscoveredSessionPackages(st, sessionPkg, foregroundPkg);
    char buf[2048];
    std::snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"command\":\"GET_STATUS\",\"status\":\"%s\",\"generation\":%llu,"
        "\"route\":\"SYSTEM_WIDE\",\"consumer\":%s,\"effect_state\":%d,"
        "\"dsp_applied_generation\":%llu,\"dsp_frames\":%llu,\"error\":null,"
        "\"upmixing_enabled\":%.3f,\"upmixing_immersivity\":%.3f,"
        "\"wfs_enabled\":%.3f,\"wfs_spread\":%.3f,"
        "\"discovered_session_id\":%d,\"discovered_session_gen\":%llu,"
        "\"discovered_session_package\":\"%s\",\"foreground_package\":\"%s\","
        "\"snapshot_generation\":%llu,\"perceptual_generation\":%llu,"
        "\"orbe_amount\":%.3f,\"holos_amount\":%.3f,"
        "\"own_session_id\":%d,\"profile_generation\":%llu,"
        "\"last_set_sender\":\"%s\",\"brain_rejected_total\":%llu,"
        "\"socket_skipped_total\":%llu,"
        "\"reengage_pulses\":%llu,\"last_reengage_ms\":%llu,"
        "\"reengage_state\":\"%s\",\"reengage_no_effect_ms\":%llu,"
        "\"uptime_ms\":%llu,\"clients_served\":%llu}",
        view.status,
        (unsigned long long)snapGen,
        (std::strcmp(view.consumer, "omega_effect") == 0) ? "\"omega_effect\"" : "null",
        view.effectState,
        (unsigned long long)view.dspAppliedGen,
        (unsigned long long)view.dspFrames,
        static_cast<double>(upmixEnabled), static_cast<double>(upmixImmersivity),
        static_cast<double>(wfsEnabled), static_cast<double>(wfsSpread),
        static_cast<int>(sid), (unsigned long long)sgen,
        sessionPkg.c_str(), foregroundPkg.c_str(),
        (unsigned long long)snapGen, (unsigned long long)percGen,
        static_cast<double>(orbeAmt), static_cast<double>(holosAmt),
        static_cast<int>(ownSid), (unsigned long long)profGen,
        perceptualSenderName(static_cast<PerceptualSender>(lastSender)),
        (unsigned long long)brainRej, (unsigned long long)sockSkip,
        (unsigned long long)reengPulses, (unsigned long long)reengLastMs,
        reengageStateName(static_cast<ReengageState>(reengState)),
        (unsigned long long)reengNoEffectMs,
        (unsigned long long)uptime, (unsigned long long)clients);
    std::string reply(buf);
    // H5: emitir last_writer_uid/pid SOLO cuando hay un escritor registrado
    // (la app los parsea como null si no vienen; -1 no se emite).
    if (lwUid >= 0 && lwPid >= 0) {
        // P2-4 (2026-12-10): solo quitar la '}' si de verdad es la
        // última (si el snprintf truncó, el JSON ya está roto y quitar un
        // dígito lo corrompe con campos pegados).
        if (!reply.empty() && reply.back() == '}') {
            reply.pop_back();  // quita la '}' de cierre
            char extra[128];
            std::snprintf(extra, sizeof(extra),
                ",\"last_writer_uid\":%d,\"last_writer_pid\":%d}",
                static_cast<int>(lwUid), static_cast<int>(lwPid));
            reply += extra;
        }
        // Si no termina en '}', el JSON truncado se devuelve tal cual
        // (parse fallido en el lector, no JSON corrupto con campos pegados).
    }
    return reply;
}

// GET_TELEMETRY (texto, panel Magisk + OmegaDaemon): frames y samplerate
// son REALES desde la 522; temperatura y latencia siguen en -1 porque NO
// hay fuente real en el daemon (ningún sensor térmico ni medidor de
// latencia publica en este plano: inventarlos sería mentir; el -1 es el
// centinela honesto que OmegaDaemon ya traduce a "no disponible").
//   - frames: contador de frames del beacon del efecto (el mismo que
//     GET_STATUS dsp_frames). Sin beacon (efecto apagado) = -1.
//   - samplerate: sample_rate de la evidencia del efecto
//     (GET_PROCESSOR_EVIDENCE); si no hay evidencia, la tasa observada
//     del callback (GET_CLOCK_TELEMETRY); si tampoco hay, -1.
//   - version: sigue "unknown": el daemon no conoce la versión del
//     módulo (la publica HELLO como moduleVersion en la app, no aquí).
// bypass sale de desiredPerceptual (lo último que la app pidió);
// generation es la del bus (Fallo 3).
// OmegaDaemon.parseField acepta JSON ("temp":-1.0) igual que texto.
inline std::string buildTelemetryReply(const CommandPlaneState& st) noexcept {
    const uint64_t snapGen = st.snapshotGeneration.load(std::memory_order_relaxed);
    const uint32_t verdict = st.verdict.load(std::memory_order_relaxed);
    const int32_t sid = st.sessionId.load(std::memory_order_relaxed);
    const uint64_t clients = st.clientsServed.load(std::memory_order_relaxed);
    // 528 (ítem 2): espejo del vigilante (mismos campos que GET_STATUS).
    const uint64_t reengPulses = st.reengagePulses.load(std::memory_order_relaxed);
    const uint64_t reengLastMs = st.reengageLastPulseMs.load(std::memory_order_relaxed);
    const int reengState = st.reengageState.load(std::memory_order_relaxed);
    const uint64_t reengNoEffectMs = st.reengageNoEffectMs.load(std::memory_order_relaxed);
    // 2.5.531, ítem 3 (V-6): niveles del espejo del efecto (lo escribe el
    // bucle principal desde EffectTelemetryMirror). rms/peak en -1.0 =
    // sin espejo todavía (el -1 es el centinela honesto, como temp y
    // latencia); 0.0 con espejo = silencio medido, no ausencia de dato.
    // lpc_confidence en -1.0 = sin frame LPC (la tarjeta usa el modelo
    // del efecto solo cuando el puente está inactivo y suena una ruta).
    const float telRms = st.telemetryRms.load(std::memory_order_relaxed);
    const float telPeak = st.telemetryPeak.load(std::memory_order_relaxed);
    const int32_t telSid = st.telemetrySessionId.load(std::memory_order_relaxed);
    const uint64_t telGen = st.telemetryGeneration.load(std::memory_order_relaxed);
    const float telLpcConf = st.telemetryLpcConfidence.load(std::memory_order_relaxed);
    const int32_t telLpcSid = st.telemetryLpcSessionId.load(std::memory_order_relaxed);
    const uint64_t telLpcGen = st.telemetryLpcGeneration.load(std::memory_order_relaxed);
    PendingPerceptual desired;
    const bool haveDesired = copyDesiredPerceptual(st, desired);
    const int bypass = (haveDesired && !std::isnan(desired.masterBypass) &&
                        desired.masterBypass >= 0.5f) ? 1 : 0;
    int64_t frames = -1;
    {
        uint64_t beaconFrames = 0, beaconAppliedGen = 0;
        const EffectBeaconState beacon =
            readEffectBeacon(2000ull, OMEGA_EFFECT_BEACON_PATH, &beaconFrames, &beaconAppliedGen);
        if (beacon != EffectBeaconState::Unavailable) {
            frames = static_cast<int64_t>(beaconFrames);
        }
    }
    int64_t samplerate = -1;
    {
        ivanna::EffectEvidence ev{};
        if (ivanna::readEffectEvidence(ev) && ev.sampleRate > 0) {
            samplerate = static_cast<int64_t>(ev.sampleRate);
        } else {
            ivanna::EffectCallbackClockStatus cb{};
            if (ivanna::readEffectCallbackClockStatus(cb) && cb.valid &&
                cb.observedSampleRateHz > 0.0) {
                samplerate = static_cast<int64_t>(cb.observedSampleRateHz + 0.5);
            }
        }
    }
    char buf[1024];
    std::snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"command\":\"GET_TELEMETRY\",\"temp\":-1.0,\"latency\":-1.0,"
        "\"frames\":%lld,\"bypass\":%d,\"samplerate\":%lld,\"version\":\"unknown\","
        "\"generation\":%llu,\"status\":\"%s\",\"discovered_session_id\":%d,"
        "\"rms\":%.4f,\"peak\":%.4f,\"telemetry_session_id\":%d,"
        "\"telemetry_generation\":%llu,"
        "\"lpc_confidence\":%.4f,\"lpc_session_id\":%d,\"lpc_generation\":%llu,"
        "\"reengage_pulses\":%llu,\"last_reengage_ms\":%llu,"
        "\"reengage_state\":\"%s\",\"reengage_no_effect_ms\":%llu,"
        "\"clients_served\":%llu}",
        static_cast<long long>(frames), bypass,
        static_cast<long long>(samplerate),
        (unsigned long long)snapGen, verdictStatus(verdict),
        static_cast<int>(sid),
        static_cast<double>(telRms), static_cast<double>(telPeak),
        static_cast<int>(telSid), (unsigned long long)telGen,
        static_cast<double>(telLpcConf), static_cast<int>(telLpcSid),
        (unsigned long long)telLpcGen,
        (unsigned long long)reengPulses, (unsigned long long)reengLastMs,
        reengageStateName(static_cast<ReengageState>(reengState)),
        (unsigned long long)reengNoEffectMs,
        (unsigned long long)clients);
    return std::string(buf);
}

// GET_EFFECTIVE_STATE (2.5.531, ítem 2): valores fusionados vigentes +
// origen por campo + generación de perfil + remitente del último SET +
// modelo LPC del espejo. Solo los 40 campos seguidos; ausente = null.
// La procedencia y el deseado se leen en dos pasos (sin anidar locks:
// copyDesiredPerceptual suelta pendingMutex antes de tomar
// provenanceMutex): un SET entre medias puede dejar un valor con el
// origen anterior; es un reply de estado, no una transacción.
inline std::string buildEffectiveStateReply(const CommandPlaneState& st) {
    PendingPerceptual desired;
    const bool haveDesired = copyDesiredPerceptual(st, desired);
    std::string out;
    out += "{\"ok\":true,\"command\":\"GET_EFFECTIVE_STATE\",\"generation\":";
    out += std::to_string(st.perceptualGen.load(std::memory_order_relaxed));
    out += ",\"profile_generation\":";
    out += std::to_string(st.profileGen.load(std::memory_order_relaxed));
    const int32_t sender = st.lastSetSender.load(std::memory_order_relaxed);
    out += ",\"last_set_sender\":\"";
    out += perceptualSenderName(static_cast<PerceptualSender>(sender));
    out += "\",\"brain_mode\":\"";
    out += (st.brainMode.load(std::memory_order_relaxed) == 1) ? "manual" : "auto";
    out += "\",\"brain_rejected_total\":";
    out += std::to_string(st.lastSetBrainRejected.load(std::memory_order_relaxed));
    out += ",\"socket_skipped_total\":";
    out += std::to_string(st.lastSetSocketSkipped.load(std::memory_order_relaxed));
    out += ",\"own_session_id\":";
    out += std::to_string(st.ownSessionId.load(std::memory_order_relaxed));
    // LPC del espejo (ítem 5, criterio de Esse 23:52): confianza -1 =
    // sin frame; con el puente inactivo, el modelo lo da el analizador
    // del efecto (Ruta B). La tarjeta nunca debe decir «sin modelo
    // fiable» mientras una ruta suena: el frame llega fresco del efecto
    // mientras suena y se enfría a los 2000 ms de silencio.
    out += ",\"lpc_confidence\":";
    {
        char tmp[32];
        std::snprintf(tmp, sizeof(tmp), "%.4f",
            static_cast<double>(st.telemetryLpcConfidence.load(std::memory_order_relaxed)));
        out += tmp;
    }
    out += ",\"lpc_session_id\":";
    out += std::to_string(st.telemetryLpcSessionId.load(std::memory_order_relaxed));
    out += ",\"fields\":{";
    std::lock_guard<std::mutex> lk(st.provenanceMutex);
    for (size_t i = 0; i < kPerceptualTrackedFieldCount; ++i) {
        const auto id = static_cast<PerceptualFieldId>(i);
        const auto& prov = st.provenance.fields[i];
        if (i != 0) out += ",";
        out += "\"";
        out += perceptualFieldJsonKey(id);
        out += "\":{\"value\":";
        const float v = haveDesired ? pendingPerceptualFieldValue(desired, id)
                                    : std::numeric_limits<float>::quiet_NaN();
        if (std::isnan(v)) {
            out += "null";
        } else {
            char tmp[32];
            std::snprintf(tmp, sizeof(tmp), "%.4f", static_cast<double>(v));
            out += tmp;
        }
        out += ",\"origin\":\"";
        out += perceptualFieldOriginName(prov.origin);
        out += "\",\"profile_gen\":";
        out += std::to_string(prov.profileGen);
        out += ",\"timestamp_ms\":";
        out += std::to_string(prov.timestampMs);
        out += "}";
    }
    out += "}}";
    return out;
}

// GET_REENGAGE_STATUS (528, ítem 2, SOLO LECTURA): estado completo del
// vigilante de re-enganche. Sin él, GET_STATUS/GET_TELEMETRY solo muestran
// el resumen (pulsos + estado); aquí van también el backoff y los pulsos
// de la última hora, que es lo que distingue "vigilante esperando" de
// "vigilante agotado por tope". NO existe SET_REENGAGE/ENABLE por socket:
// el daemon no tiene handle sobre el efecto y una respuesta ok:true a un
// re-enganche por socket sería mentira (MAPA-CODIGO §2.6).
inline std::string buildReengageStatusReply(const CommandPlaneState& st) noexcept {
    const uint64_t pulses = st.reengagePulses.load(std::memory_order_relaxed);
    const uint64_t lastMs = st.reengageLastPulseMs.load(std::memory_order_relaxed);
    const int state = st.reengageState.load(std::memory_order_relaxed);
    const uint64_t noEffectMs = st.reengageNoEffectMs.load(std::memory_order_relaxed);
    const bool backoff = st.reengageBackoff.load(std::memory_order_relaxed);
    const uint32_t lastHour = st.reengagePulsesLastHour.load(std::memory_order_relaxed);
    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"command\":\"GET_REENGAGE_STATUS\",\"state\":\"%s\","
        "\"pulses\":%llu,\"pulses_last_hour\":%u,\"last_pulse_ms\":%llu,"
        "\"no_effect_ms\":%llu,\"backoff\":%s,\"pulse_active\":%s}",
        reengageStateName(static_cast<ReengageState>(state)),
        (unsigned long long)pulses, static_cast<unsigned>(lastHour),
        (unsigned long long)lastMs, (unsigned long long)noEffectMs,
        backoff ? "true" : "false",
        (state == static_cast<int>(ReengageState::kPulsing)) ? "true" : "false");
    return std::string(buf);
}

// GET_FOTOHOLO_STATUS (518, llamador FotoHolo): read-back del último
// estado FotoHolo aceptado por el daemon. Sin él, SET_FOTOHOLO_STATE era
// solo-escritura: la app publicaba enabled/intensidad y jamás podía
// verificar qué cree el daemon (ni siquiera tras reiniciarlo, cuando el
// deseado acumulado se pierde con el proceso).
// Fuente: desiredPerceptual acumulado (el mismo que lee GET_SUPREME_AXES
// y GET_TELEMETRY) — sin estado nuevo, sin tocar el layout del snapshot
// (ABI v18 colisionada: este comando es solo plano de control, no toca
// perceptual_state.h ni omega_control_bus.h).
//   published=false: la app nunca publicó SET_FOTOHOLO_STATE en la vida
//     de este daemon (enabled=false, intensity=0.0, generation=perceptualGen).
//   published=true: enabled/intensity son lo último aceptado; generation
//     es la del stash. La confirmación de APLICACIÓN por el DSP sigue
//     siendo GET_STATUS (dsp_applied_generation >= generation), igual que
//     hace FotoHoloRouteB.refreshEvidence().
inline std::string buildFotoHoloStatusReply(const CommandPlaneState& st) noexcept {
    PendingPerceptual desired;
    const bool haveDesired = copyDesiredPerceptual(st, desired);
    const bool published = haveDesired &&
        (!std::isnan(desired.fotoholoEnabled) || !std::isnan(desired.fotoholoIntensity));
    const bool enabled = published && !std::isnan(desired.fotoholoEnabled) &&
        desired.fotoholoEnabled >= 0.5f;
    const float intensity = (published && !std::isnan(desired.fotoholoIntensity))
        ? std::clamp(desired.fotoholoIntensity, 0.0f, 1.0f) : 0.0f;
    char buf[256];
    std::snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"command\":\"GET_FOTOHOLO_STATUS\",\"generation\":%llu,"
        "\"published\":%s,\"enabled\":%s,\"intensity\":%.4f}",
        (unsigned long long)st.perceptualGen.load(std::memory_order_relaxed),
        published ? "true" : "false",
        enabled ? "true" : "false",
        static_cast<double>(intensity));
    return std::string(buf);
}

// GET_HCR_STATUS (RELEVO HCR, v2.5.522): read-back unificado del último
// estado HCR aceptado por el daemon. Sin él, SET_HCR_CONTROLS era
// solo-escritura: la app publicaba los 28 escalares y jamás podía
// verificar qué cree el daemon (ni siquiera tras reiniciarlo, cuando el
// deseado acumulado se pierde con el proceso). Fuente: desiredHcr
// acumulado. generation/received_generation = nº de SET_HCR_CONTROLS
// aceptados (0 = la app nunca envió: el bus publica neutro, HCR OFF);
// published_generation = última generación estampada por el bucle al
// bus (0 = nunca publicó); bus_writer_open = el escritor del bus está
// abierto; pending = hay un empuje sin drenar. published=false: la app
// nunca publicó en la vida de este daemon (enabled=false, mode=0,
// temporalMix=0.0). published=true: enabled/mode/temporalMix son lo
// último aceptado. La confirmación de APLICACIÓN por el DSP sigue siendo
// la generación del bus HCR (readLatest del efecto), igual que GET_STATUS
// para el snapshot de control.
inline std::string buildHcrStatusReply(const CommandPlaneState& st) noexcept {
    PendingHcr desired;
    const bool haveDesired = copyDesiredHcr(st, desired);
    const bool published = haveDesired && desired.presentMask != 0;
    const bool enabled = published && desired.controls.enabled != 0;
    const uint32_t mode = published ? desired.controls.mode : 0u;
    const float mix = published ? desired.controls.temporalMix : 0.0f;
    // 2.5.523 (orden de Esse: HCR prendido sí o sí): el nivel del perfil
    // (0..4; 2 = APROX N2) y la confianza de trayectoria para que
    // GET_HCR_STATUS verifique el criterio completo (hcrGen >= 1, level 2).
    // 0 = la app nunca envió HCR.
    // 2.5.528 ítem 1: además aproxProfile/aproxCurvatureAllowed, para
    // verificar que el flag APROX viajó hasta el daemon.
    const uint32_t profileLevel = published ? desired.profileLevel : 0u;
    const float trajectoryConfidence =
        published ? desired.trajectoryConfidence : 0.0f;
    const bool aproxProfile = published && desired.aproxProfile;
    const bool aproxCurvatureAllowed =
        published && desired.aproxCurvatureAllowed;
    // 2.5.531: preferenceLearning/transducerGuard, para verificar el
    // contrato del control 28 (learning aceptado, guard=1 siempre). Sin
    // HCR recibido, los valores del contrato por defecto (learning 0,
    // guard 1).
    const uint32_t preferenceLearning =
        published ? desired.controls.preferenceLearning : 0u;
    const uint32_t transducerGuard =
        published ? desired.controls.transducerGuard : 1u;
    char buf[640];
    std::snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"command\":\"GET_HCR_STATUS\",\"generation\":%llu,"
        "\"received_generation\":%llu,\"published_generation\":%llu,"
        "\"published\":%s,\"enabled\":%s,\"mode\":%u,\"temporalMix\":%.4f,"
        "\"profileLevel\":%u,\"trajectoryConfidence\":%.4f,"
        "\"aproxProfile\":%s,\"aproxCurvatureAllowed\":%s,"
        "\"preferenceLearning\":%u,\"transducerGuard\":%u,"
        "\"bus_writer_open\":%s,\"pending\":%s}",
        (unsigned long long)st.hcrGen.load(std::memory_order_relaxed),
        (unsigned long long)st.hcrGen.load(std::memory_order_relaxed),
        (unsigned long long)st.hcrPublishedGen.load(std::memory_order_relaxed),
        published ? "true" : "false",
        enabled ? "true" : "false",
        mode,
        static_cast<double>(mix),
        profileLevel,
        static_cast<double>(trajectoryConfidence),
        aproxProfile ? "true" : "false",
        aproxCurvatureAllowed ? "true" : "false",
        preferenceLearning,
        transducerGuard,
        st.hcrBusWriterOpen.load(std::memory_order_relaxed) ? "true" : "false",
        hcrHasPending(st) ? "true" : "false");
    return std::string(buf);
}

// Nombres PF (texto SET_PF_<NOMBRE>:<v>) -> slot. Del servidor viejo
// (pfIndexForName, command_server.cpp:297): DRIVE=0, WET=1, MIX=2, ALPHA=3,
// BETA=4, GAMMA=5, FREQ=6, RESONANCE=7, LOW=8, MID=9, HIGH=10, PRESENCE=11,
// MASTER=12.
inline int pfIndexForName(const std::string& k) noexcept {
    static const char* names[13] = {"DRIVE", "WET", "MIX", "ALPHA", "BETA", "GAMMA",
                                    "FREQ", "RESONANCE", "LOW", "MID", "HIGH",
                                    "PRESENCE", "MASTER"};
    for (int i = 0; i < 13; ++i) if (k == names[i]) return i;
    return -1;
}

// Lee un string tras "key" en el JSON compacto ("preset":"Warm").
// Devuelve false si la clave no existe o el valor no es un string.
inline bool jsonString(const std::string& req, const char* key, std::string& out) noexcept {
    const std::string pat = std::string("\"") + key + "\"";
    const std::size_t k = req.find(pat);
    if (k == std::string::npos) return false;
    const std::size_t colon = req.find(':', k + pat.size());
    if (colon == std::string::npos) return false;
    const std::size_t q1 = req.find('"', colon + 1);
    if (q1 == std::string::npos) return false;
    const std::size_t q2 = req.find('"', q1 + 1);
    if (q2 == std::string::npos) return false;
    out = req.substr(q1 + 1, q2 - q1 - 1);
    return true;
}

// Presets del servidor viejo (applyPresetByName, command_server.cpp:262),
// portados a PendingPerceptual (el daemon v2 no tiene estado propio: el
// preset se stashea y el bucle lo aplica al snapshot). Los nombres son los
// de MagiskBridge.setPreset ("Spatial", "Warm") y los del servidor viejo
// ("ivanna omega", "spatial", "warm", "flat"/"neutral"); el match es
// insensible a mayúsculas y a espacios. Devuelve false si el nombre no
// existe (el llamador responde unknown_preset). "ivanna omega" NO toca
// dialogBoost/widener (el servidor viejo tampoco): se conservan.
inline bool applyPresetToPending(PendingPerceptual& p, const std::string& name) noexcept {
    std::string n;
    for (char c : name) {
        if (c == ' ' || c == '\t') continue;
        n.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
    }
    if (n == "ivannaomega") {
        p.spatialWidth = 1.55f; p.harmonicGain = 0.78f; p.compressor = -5.5f;
        p.highCutHz = 19500.f; p.antiDolby = 0.85f; p.loudnessTarget = -16.f;
        p.bassBoostDb = 0.f;
        return true;
    }
    if (n == "spatial") {
        p.spatialWidth = 2.2f; p.harmonicGain = 0.55f; p.compressor = -4.f;
        p.highCutHz = 19500.f; p.antiDolby = 0.85f; p.loudnessTarget = -16.f;
        p.bassBoostDb = 0.f; p.dialogBoostDb = 0.f; p.widenerMult = 1.4f;
        return true;
    }
    if (n == "warm") {
        p.spatialWidth = 1.1f; p.harmonicGain = 0.4f; p.compressor = -4.f;
        p.highCutHz = 19000.f; p.antiDolby = 0.85f; p.loudnessTarget = -16.f;
        p.bassBoostDb = 3.f; p.dialogBoostDb = 1.f; p.widenerMult = 1.1f;
        return true;
    }
    if (n == "flat" || n == "neutral") {
        p.spatialWidth = 1.f; p.harmonicGain = 0.f; p.compressor = -0.5f;
        p.highCutHz = 19500.f; p.antiDolby = 0.f; p.loudnessTarget = -16.f;
        p.bassBoostDb = 0.f; p.dialogBoostDb = 0.f; p.widenerMult = 1.f;
        return true;
    }
    return false;
}

// Comandos de TEXTO (MagiskBridge.sendCommand(String)): la app envía
// "SET_BYPASS:1", "STATUS", "GET_TELEMETRY", "SET_PF_DRIVE:0.5" y
// "RELOAD_PARAMS" sin JSON. El servidor viejo los atendía por prefijo; el
// respondedor v2 solo aceptaba JSON y los devolvía bad_request (el panel
// Magisk y OmegaDaemon los recibían como error). Se despachan aquí.
// Devuelve "" si el texto no es un comando conocido (sin respuesta,
// fail-closed; el test "petición no-JSON -> sin respuesta" lo exige).
inline std::string handleTextCommand(const std::string& req, const CommandPlaneState& st,
                                     int peerUid = -1, int peerPid = -1) {
    std::string t = req;
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r' || t.back() == '\n')) t.pop_back();
    std::string upper = t;
    for (char& c : upper) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    // H4b: los comandos de texto mutantes (SET_BYPASS / SET_PF_* /
    // SET_PRESET) exigen PID autenticado, salvo UID 0 (root). Las lecturas
    // (STATUS / GET_TELEMETRY / RELOAD_PARAMS) siguen solo con UID. Sin
    // secreto configurado, el gate está inactivo (comportamiento 512).
    const bool textMutating =
        (t.rfind("SET_BYPASS:", 0) == 0) || (t.rfind("SET_PF_", 0) == 0) ||
        (upper.rfind("SET_PRESET:", 0) == 0);
    if (textMutating && !st.authSecretHex.empty() && peerUid != 0 &&
        !(peerPid > 0 && isAuthenticatedPid(st, peerPid))) {
        return std::string("{\"ok\":false,\"error\":\"auth_required\"}");
    }
    if (t.rfind("SET_BYPASS:", 0) == 0) {
        const float v = static_cast<float>(std::strtod(t.c_str() + 11, nullptr));
        const bool on = std::isfinite(v) && v > 0.5f;
        PendingPerceptual p;
        p.masterBypass = on ? 1.f : 0.f;
        const uint64_t g = stashPendingPerceptual(st, p, peerUid, peerPid);
        char buf[192];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"SET_BYPASS\",\"bypass\":%s,\"generation\":%llu}",
            on ? "true" : "false", (unsigned long long)g);
        return std::string(buf);
    }
    if (upper == "STATUS" || upper == "GET_STATUS") {
        return buildStatusReply(st, effectBeaconNowMs());
    }
    if (upper == "GET_TELEMETRY" || upper == "TELEMETRY") {
        return buildTelemetryReply(st);
    }
    if (upper == "GET_REENGAGE_STATUS") {
        // 528 (ítem 2, SOLO LECTURA, texto legacy como GET_TELEMETRY).
        return buildReengageStatusReply(st);
    }
    if (upper == "GET_FOTOHOLO_STATUS") {
        return buildFotoHoloStatusReply(st);
    }
    if (t.rfind("SET_PF_", 0) == 0) {
        const std::size_t colon = t.find(':');
        if (colon == std::string::npos) return std::string();
        const std::string key = t.substr(7, colon - 7);
        const int idx = pfIndexForName(key);
        char* end = nullptr;
        const float v = static_cast<float>(std::strtod(t.c_str() + colon + 1, &end));
        if (idx < 0 || end == t.c_str() + colon + 1 || !std::isfinite(v)) return std::string();
        PendingPerceptual p;
        p.pfSingleIdx = idx;
        p.pfSingleValue = v;
        const uint64_t g = stashPendingPerceptual(st, p, peerUid, peerPid);
        char buf[192];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"pf_%s\":%.3f,\"generation\":%llu}",
            key.c_str(), static_cast<double>(v), (unsigned long long)g);
        return std::string(buf);
    }
    if (upper == "RELOAD_PARAMS" || upper == "RELOAD") {
        // v2 re-lee fusion_fx.conf en cada ciclo del bucle principal: no
        // hay nada que recargar a mano; se confirma ok (el panel lo espera).
        char buf[192];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"RELOAD_PARAMS\",\"reloaded\":true,\"generation\":%llu}",
            (unsigned long long)st.snapshotGeneration.load(std::memory_order_relaxed));
        return std::string(buf);
    }
    if (upper.rfind("SET_PRESET:", 0) == 0) {
        // v2.5.486 (ABI v16): SET_PRESET:<nombre> SÍ tiene llamador vivo
        // (MagiskBridge.setPreset: "Spatial", "Warm"). La respuesta copia
        // la forma del servidor viejo (command_server.cpp:1349):
        // {"ok":true,"preset":"<nombre>","gen":<gen>} o
        // {"ok":false,"error":"preset desconocido"}.
        const std::string name = t.substr(11);
        PendingPerceptual p;
        if (!applyPresetToPending(p, name)) {
            return std::string("{\"ok\":false,\"error\":\"preset desconocido\"}");
        }
        const uint64_t g = stashPendingPerceptual(st, p, peerUid, peerPid);
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"preset\":\"%s\",\"gen\":%llu}",
            name.c_str(), (unsigned long long)g);
        return std::string(buf);
    }
    // SET_REVERB: no tiene llamador vivo en la app ni handler en el
    // servidor viejo: sigue sin soporte, documentado en REPORT.md.
    return std::string();
}

// Despacho de un comando (texto JSON ya recibido). Devuelve la respuesta,
// o cadena vacía si no hay nada que responder.
// Despacho de un comando JSON (texto ya recibido). Devuelve la respuesta,
// o cadena vacía si no hay nada que responder.
// 0044 (Fallo 1): el respondedor v2 solo aceptaba HELLO/GET_STATUS/
// SET_PERCEPTUAL_STATE y devolvía "unsupported" para ~20 comandos reales
// de la app (SET_ROOM_RT60, SET_BYPASS, GET_CLOCK_TELEMETRY, ...). Ahora
// se despacha el protocolo completo del servidor viejo. Las claves JSON son
// las del servidor viejo (command_server.cpp); donde Gemini propuso otra
// clave se aceptan ambas (vieja primero).
inline std::string handleCommand(const std::string& req, const CommandPlaneState& st,
                                 int peerUid = -1, int peerPid = -1) {
    std::string action;
    if (!extractAction(req, action)) return std::string("{\"ok\":false,\"error\":\"bad_request\"}");
    // H4b: todo SET_* / SEND_* / PUSH_* exige PID autenticado, salvo UID 0
    // (root ya posee el secreto). Las lecturas (HELLO / PING / GET_*)
    // siguen solo con UID. Sin secreto configurado, el gate está inactivo
    // (comportamiento 512: los tests host sin secreto no se ven afectados).
    // 2.5.531: CLEAR_SOCKET_OVERRIDES también muta (borra protección).
    const bool mutating =
        action.rfind("SET_", 0) == 0 || action.rfind("SEND_", 0) == 0 ||
        action.rfind("PUSH_", 0) == 0 || action == "CLEAR_SOCKET_OVERRIDES";
    if (mutating && !st.authSecretHex.empty() && peerUid != 0 &&
        !(peerPid > 0 && isAuthenticatedPid(st, peerPid))) {
        return std::string("{\"ok\":false,\"error\":\"auth_required\"}");
    }
    if (action == "HELLO") {
        const float proto = jsonNumber(req, "proto", 0.0f);
        const uint32_t p = (proto < 0.0f) ? 0u : static_cast<uint32_t>(proto);
        // H4b: HELLO con nonce+hmac válido autentica el PID del peer 120 s.
        // Un HELLO sin hmac (o con hmac inválido) sigue respondiendo ok
        // (probe de vida), solo no autentica.
        bool authed = false;
        std::string nonce, hmac;
        if (peerPid > 0 && jsonString(req, "nonce", nonce) &&
            jsonString(req, "hmac", hmac)) {
            authed = verifyHelloHmac(st.authSecretHex, nonce, hmac);
            if (authed) registerAuthenticatedPid(st, peerPid);
        }
        return buildHelloReply(p, authed);
    }
    if (action == "PING") {
        return std::string("{\"ok\":true,\"command\":\"PING\",\"daemon\":\"ivanna_daemon_v2\"}");
    }
    if (action == "GET_STATUS" || action == "STATUS") {
        return buildStatusReply(st, effectBeaconNowMs());
    }
    if (action == "GET_TELEMETRY" || action == "TELEMETRY") {
        return buildTelemetryReply(st);
    }
    if (action == "GET_CLOCK_TELEMETRY") {
        // 0044 (Fallo 1): relevo del daemon para la APK (0043: la app no
        // puede leer /data/adb/ivanna_omega/ directamente). Campos reales
        // de cada struct; sin productor, *_valid=false y valores 0.
        ivanna::EffectCallbackClockStatus cb{};
        ivanna::EffectHardwareClockStatus hw{};
        const bool cbOk = ivanna::readEffectCallbackClockStatus(cb);
        const bool hwOk = ivanna::readEffectHardwareClockStatus(hw);
        ivanna::audio::AsrcStateSample asrc{};
        bool asrcOk = false;
        {
            ivanna::audio::AsrcStateReader r;
            if (r.open()) asrcOk = r.read(asrc);
        }
        ivanna::audio::WriteStageAsrcSample ws{};
        const bool wsOk = ivanna::audio::readWriteStageAsrc(ws);
        // Bug #4: la ausencia del write-stage ya no es muda — el motivo
        // (v5 retirado 2026-11-14 / dump viejo / dump inválido) viaja en
        // write_stage_reason. Campo aditivo: ningún campo existente cambia.
        const char* wsReason = wsOk ? "write-stage-activo"
            : ivanna::audio::writeStageAbsenceReason(
                  ivanna::audio::classifyWriteStageAbsence());
        char buf[1024];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_CLOCK_TELEMETRY\","
            "\"callback_rate_hz\":%.3f,\"callback_drift_ppm\":%d,\"callback_valid\":%s,"
            "\"hardware_rate_hz\":%.3f,\"hardware_drift_ppm\":%d,\"hardware_valid\":%s,"
            "\"asrc_state\":%d,\"asrc_drift_ppm\":%.3f,\"asrc_target_ppm\":%.3f,\"asrc_ratio\":%.6f,\"asrc_valid\":%s,"
            "\"write_stage_valid\":%s,\"write_stage_enabled\":%s,\"write_stage_ratio\":%.6f,"
            "\"write_stage_drift_ppm\":%.3f,\"write_stage_kalman_ppm\":%.3f,"
            "\"write_stage_clock\":\"%s\",\"write_stage_opens\":%llu,\"write_stage_ok\":%llu,"
            "\"write_stage_sat\":%d,\"write_stage_fir_taps\":%d,\"write_stage_neon\":%d,"
            "\"write_stage_age_ms\":%llu,\"write_stage_reason\":\"%s\"}",
            cbOk ? cb.observedSampleRateHz : 0.0, cbOk ? cb.driftPpm : 0, cbOk ? "true" : "false",
            hwOk ? hw.measuredSampleRateHz : 0.0, hwOk ? hw.driftPpm : 0, hwOk ? "true" : "false",
            asrcOk ? static_cast<int>(asrc.state) : -1,
            asrcOk ? asrc.driftPpm : 0.0, asrcOk ? asrc.targetPpm : 0.0,
            asrcOk ? asrc.appliedRatio : 0.0, asrcOk ? "true" : "false",
            wsOk ? "true" : "false", (wsOk && ws.enabled) ? "true" : "false",
            wsOk ? ws.ratio : 0.0, wsOk ? ws.driftPpm : 0.0, wsOk ? ws.kalmanDriftPpm : 0.0,
            wsOk ? ws.clock : "unknown",
            wsOk ? static_cast<unsigned long long>(ws.opens) : 0ULL,
            wsOk ? static_cast<unsigned long long>(ws.ok) : 0ULL,
            wsOk ? ws.sat : 0, wsOk ? ws.firTaps : 0, wsOk ? ws.neon : 0,
            wsOk ? static_cast<unsigned long long>(ws.ageMs) : 0ULL, wsReason);
        return std::string(buf);
    }
    if (action == "GET_PROCESSOR_EVIDENCE") {
        ivanna::EffectEvidence ev{};
        if (!ivanna::readEffectEvidence(ev)) {
            return std::string("{\"ok\":false,\"error\":\"no_evidence\"}");
        }
        char buf[1280];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_PROCESSOR_EVIDENCE\",\"version\":%u,"
            "\"hrtf_enabled\":%u,\"hrtf_cpu_blocks\":%llu,\"hrtf_dsp_blocks\":%llu,"
            "\"hrtf_pose_applies\":%llu,\"hrtf_in_energy\":%.6f,\"hrtf_out_energy\":%.6f,"
            "\"rir_loads\":%llu,\"rir_relinks\":%llu,\"rir_active_blocks\":%llu,"
            "\"rir_in_energy\":%.6f,\"rir_out_energy\":%.6f,\"rir_wet\":%.3f,"
            "\"sample_rate\":%u,\"hrtf_dataset_loaded\":%u,\"control_generation\":%llu,"
            "\"adaptive_enabled\":%u,\"adaptive_apply_blocks\":%llu,"
            "\"omni_process_calls\":%llu,\"omni_blocks_rendered\":%llu,\"omni_frames_rendered\":%llu,"
            "\"omni_applied_amount\":%.3f,\"omni_convergence_r\":%.3f,"
            "\"omni_scene_azimuth_deg\":%.3f,\"omni_diffuseness\":%.3f,\"omni_fault\":%u}",
            ev.version,
            ev.hrtfEnabled, static_cast<unsigned long long>(ev.hrtfCpuBlocks),
            static_cast<unsigned long long>(ev.hrtfDspBlocks),
            static_cast<unsigned long long>(ev.hrtfPoseApplies),
            ev.hrtfInEnergy, ev.hrtfOutEnergy,
            static_cast<unsigned long long>(ev.rirLoads),
            static_cast<unsigned long long>(ev.rirRelinks),
            static_cast<unsigned long long>(ev.rirActiveBlocks),
            ev.rirInEnergy, ev.rirOutEnergy, static_cast<double>(ev.rirWet),
            ev.sampleRate, ev.hrtfDatasetLoaded,
            static_cast<unsigned long long>(ev.controlGeneration),
            ev.adaptiveEnabled, static_cast<unsigned long long>(ev.adaptiveApplyBlocks),
            static_cast<unsigned long long>(ev.omniProcessCalls),
            static_cast<unsigned long long>(ev.omniBlocksRendered),
            static_cast<unsigned long long>(ev.omniFramesRendered),
            static_cast<double>(ev.omniAppliedAmount), static_cast<double>(ev.omniConvergenceR),
            static_cast<double>(ev.omniSceneAzimuthDeg), static_cast<double>(ev.omniDiffuseness),
            ev.omniFault);
        return std::string(buf);
    }
    if (action == "GET_SUPREME_AXES") {
        // v2.5.481 (Esse, daemon NUEVO): el daemon SÍ guarda los ejes
        // supremos (desiredPerceptual acumulado). Ausente = nunca se ha
        // puesto por socket: se devuelve el default del snapshot
        // (omega_control_bus.h: saturadores en 0 desde la 481).
        PendingPerceptual d;
        copyDesiredPerceptual(st, d);
        const auto val = [](float v, float def) {
            return std::isnan(v) ? def : v;
        };
        char buf[768];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_SUPREME_AXES\",\"generation\":%llu,"
            "\"warpedLatticeBlDrive\":%.4f,\"warpedLatticeLambda\":%.4f,"
            "\"transharmonicHarmonicGain\":%.4f,\"transharmonicImdCancel\":%.4f,"
            "\"transharmonicAnalogTapeDrive\":%.4f,\"snnHoaImmersivity\":%.4f,"
            "\"snnSpikeThreshold\":%.4f,\"pinnaManifoldWetMix\":%.4f,"
            "\"pinnaConchaDepth\":%.4f,\"pinnaHelixCurl\":%.4f,"
            "\"pinnaHeadWidth\":%.4f,\"msoItdNanoseconds\":%.1f}",
            (unsigned long long)st.perceptualGen.load(std::memory_order_relaxed),
            (double)val(d.supremeLatticeBlDrive, 0.f),
            (double)val(d.supremeLatticeLambda, 0.f),
            (double)val(d.supremeCvnnHarmonicGain, 0.f),
            (double)val(d.supremeCvnnImdCancel, 0.85f),
            (double)val(d.supremeCvnnTapeDrive, 0.f),
            (double)val(d.supremeSnnImmersivity, 0.65f),
            (double)val(d.supremeSnnSpikeThreshold, 0.45f),
            (double)val(d.supremePinnaWetMix, 0.62f),
            (double)val(d.supremePinnaConchaDepth, 0.163986f),
            (double)val(d.supremePinnaHelixCurl, 0.119832f),
            (double)val(d.supremePinnaHeadWidth, 0.138745f),
            (double)val(d.supremeMsoItdNs, 0.f));
        return std::string(buf);
    }
    if (action == "GET_HCR_STATUS") {
        // HCR (v2.5.522, relevo Ruta B): read-back unificado del relevo
        // (ver buildHcrStatusReply): lo recibido, lo publicado, el
        // escritor del bus, si hay empuje sin drenar y el estado deseado
        // (enabled/mode/temporalMix). Sin esto la app no podía distinguir
        // "el daemon tiene mis controles" de "el relevo no publica".
        return buildHcrStatusReply(st);
    }
    if (action == "GET_FOTOHOLO_STATUS") {
        // 518 (llamador FotoHolo): read-back del último SET_FOTOHOLO_STATE
        // aceptado. Sin este comando la app no podía distinguir "el daemon
        // tiene mi estado" de "el daemon reinició y lo perdió".
        return buildFotoHoloStatusReply(st);
    }
    if (action == "GET_HEALTH") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:1136).
        // generation = último snapshot publicado por el daemon (bus),
        // leída del ESTADO que espeja el bucle principal (igual que
        // GET_STATUS), NO del singleton controlBus(): el daemon v2 publica
        // con un bus local y jamás abre el singleton, así que leerlo daba
        // generation 0 y bus_open false siempre (HALLAZGO-01).
        // consumer = "omega_effect" solo si el efecto procesa o está
        // habilitado e inactivo (beacon); bus_open = el escritor del bus
        // está abierto. "healthy" exige: generación > 0, consumidor
        // enganchado y bus abierto — lo demás es parcial.
        const uint64_t gen = st.snapshotGeneration.load(std::memory_order_relaxed);
        uint64_t dspFrames = 0, dspAppliedGen = 0;
        const EffectBeaconState beacon =
            readEffectBeacon(2000ull, OMEGA_EFFECT_BEACON_PATH, &dspFrames, &dspAppliedGen);
        const bool hasConsumer = (beacon == EffectBeaconState::Processing) ||
                                 (beacon == EffectBeaconState::EnabledIdle);
        const bool busOpen = st.busWriterOpen.load(std::memory_order_relaxed);
        const bool healthy = (gen > 0) && hasConsumer && busOpen;
        char buf[512];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_HEALTH\",\"generation\":%llu,"
            "\"consumer\":%s,\"bus_open\":%s,\"healthy\":%s}",
            (unsigned long long)gen,
            hasConsumer ? "\"omega_effect\"" : "null",
            busOpen ? "true" : "false",
            healthy ? "true" : "false");
        return std::string(buf);
    }
    if (action == "GET_REENGAGE_STATUS") {
        // 528 (ítem 2, SOLO LECTURA): estado del vigilante de re-enganche.
        // No exige auth (como el resto de GET_*): solo lee el espejo.
        return buildReengageStatusReply(st);
    }
    if (action == "GET_ROOM_STATUS") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:996).
        // rt60/idx/wet salen del estado DESEADO acumulado (lo último que la
        // app pidió); ausente = default del snapshot (0.34 s / 51 / 0.22).
        PendingPerceptual d;
        copyDesiredPerceptual(st, d);
        const float rt60 = std::isnan(d.roomRt60S) ? 0.34f : d.roomRt60S;
        const int idx = std::isnan(d.roomIdx) ? 51 : static_cast<int>(d.roomIdx);
        const float wet = std::isnan(d.roomWet) ? 0.22f : d.roomWet;
        char buf[384];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_ROOM_STATUS\",\"rt60\":%.3f,"
            "\"room_idx\":%d,\"wet\":%.3f,\"generation\":%llu}",
            (double)rt60, idx, (double)wet,
            (unsigned long long)st.perceptualGen.load(std::memory_order_relaxed));
        return std::string(buf);
    }
    if (action == "GET_HEAD_POSE_STATUS") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:480).
        // El muerto comparaba el ack contra la última pose publicada (gen
        // propia); aquí se compara contra la pose DESEADA acumulada: si el
        // efecto confirma yaw/pitch (±0.001 rad), la pose está aplicada.
        // Sin pose pedida nunca = applied:false, requested:false.
        PendingPerceptual d;
        copyDesiredPerceptual(st, d);
        const bool requested = !std::isnan(d.headYawRad) || !std::isnan(d.headPitchRad);
        const float reqYaw = std::isnan(d.headYawRad) ? 0.f : d.headYawRad;
        const float reqPitch = std::isnan(d.headPitchRad) ? 0.f : d.headPitchRad;
        ivanna::EffectHeadPoseAck ack{};
        const bool ackOk = ivanna::readEffectHeadPoseAck(ack);
        const bool applied = ackOk && ack.valid &&
            std::fabs(ack.yaw_rad - reqYaw) <= 0.001f &&
            std::fabs(ack.pitch_rad - reqPitch) <= 0.001f;
        char buf[512];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_HEAD_POSE_STATUS\",\"applied\":%s,"
            "\"requested\":%s,\"yaw_rad\":%.3f,\"pitch_rad\":%.3f,"
            "\"generation\":%llu,\"consumer_generation\":%llu}",
            applied ? "true" : "false",
            requested ? "true" : "false",
            (double)reqYaw, (double)reqPitch,
            (unsigned long long)st.perceptualGen.load(std::memory_order_relaxed),
            (unsigned long long)(ackOk ? ack.generation : 0ULL));
        return std::string(buf);
    }
    if (action == "GET_AUDIO_FEATURES_STATUS") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:891).
        // El muerto guardaba la gen del SET y el seq de evidencia de ese
        // momento; aquí se comprueba contra el estado VIVO: aplicado =
        // la evidencia existe, el efecto aplicó una generación >= la del
        // último snapshot publicado (que ya lleva los toggles) y los
        // toggles coinciden con lo deseado. Sin toggles pedidos nunca =
        // "no_request" (como el muerto).
        PendingPerceptual d;
        copyDesiredPerceptual(st, d);
        const bool wantHrtf = !std::isnan(d.hrtfEnabled);
        const bool wantAdaptive = !std::isnan(d.adaptiveEnabled);
        if (!wantHrtf && !wantAdaptive) {
            return std::string("{\"ok\":true,\"command\":\"GET_AUDIO_FEATURES_STATUS\","
                "\"status\":\"no_request\",\"applied\":false}");
        }
        ivanna::EffectEvidence ev{};
        const bool evOk = ivanna::readEffectEvidence(ev);
        const uint64_t snapGen = st.snapshotGeneration.load(std::memory_order_relaxed);
        const bool applied = evOk && snapGen > 0 &&
            ev.controlGeneration >= snapGen &&
            (!wantHrtf || (ev.hrtfEnabled != 0) == (d.hrtfEnabled >= 0.5f)) &&
            (!wantAdaptive || (ev.adaptiveEnabled != 0) == (d.adaptiveEnabled >= 0.5f));
        char buf[512];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"GET_AUDIO_FEATURES_STATUS\","
            "\"status\":\"%s\",\"applied\":%s,\"generation\":%llu,"
            "\"evidence_generation\":%llu}",
            applied ? "applied" : "pending",
            applied ? "true" : "false",
            (unsigned long long)st.perceptualGen.load(std::memory_order_relaxed),
            (unsigned long long)(evOk ? ev.controlGeneration : 0ULL));
        return std::string(buf);
    }
    if (action == "SET_HIRES") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:915).
        // HIRES no necesita campo en el snapshot: escribe
        // /data/adb/ivanna_omega/hires.conf (contrato ivanna_hires_config.hpp);
        // el cambio exige reinicio del daemon/efecto (saved_restart_required).
        // La forma de la respuesta copia la del servidor viejo (applied:false
        // siempre: este comando no cambia nada en caliente).
        const float rateF = jsonNumber(req, "rate", 0.0f);
        const float depthF = jsonNumber(req, "depth", 0.0f);
        const int rate = static_cast<int>(rateF);
        const int depth = static_cast<int>(depthF);
        if (!ivanna::hires::isValidRate(rate) || !ivanna::hires::isValidDepth(depth)) {
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                "{\"ok\":false,\"command\":\"SET_HIRES\",\"applied\":false,"
                "\"status\":\"invalid_value\",\"error\":\"rate=%d depth=%d fuera de contrato\"}",
                rate, depth);
            return std::string(buf);
        }
        if (!ivanna::hires::writeConf("/data/adb/ivanna_omega/hires.conf", rate, depth)) {
            return std::string("{\"ok\":false,\"command\":\"SET_HIRES\",\"applied\":false,"
                "\"status\":\"write_failed\",\"error\":\"no se pudo escribir hires.conf\"}");
        }
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"SET_HIRES\",\"applied\":false,"
            "\"status\":\"saved_restart_required\",\"rate\":%d,\"depth\":%d}",
            rate, depth);
        return std::string(buf);
    }
    if (action == "SET_PRESET") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:1055).
        // El preset se stashea como PendingPerceptual (applyPresetToPending)
        // y el bucle lo aplica al snapshot. La forma de texto
        // "SET_PRESET:<nombre>" vive en handleTextCommand.
        std::string name;
        if (!jsonString(req, "preset", name)) {
            return std::string("{\"ok\":false,\"command\":\"SET_PRESET\",\"error\":\"bad_request\"}");
        }
        PendingPerceptual p;
        if (!applyPresetToPending(p, name)) {
            return std::string("{\"ok\":false,\"command\":\"SET_PRESET\",\"error\":\"unknown_preset\"}");
        }
        const uint64_t g = stashPendingPerceptual(st, p, peerUid, peerPid);
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"SET_PRESET\",\"status\":\"accepted_pending_consumer\","
            "\"generation\":%llu}",
            (unsigned long long)g);
        return std::string(buf);
    }
    if (action == "SET_PINNA_METRICS") {
        // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:1029).
        // Claves reales: "concha"/"helix"/"fosa" (default 0) y "width"/
        // "height"/"depth" (default 9999 = ausente; si están, SOBRESCRIBEN
        // a concha/helix/fosa). Normalización idéntica: |v| > 1.5 -> mm
        // (concha (v-18)/10, helix (v-60)/25, fosa (v-15)/10); si no, v
        // tal cual, todo clamp [-1,1]. La fosa va al slot head_width (el
        // snapshot no tiene slot de fosa; el muerto también la mapeaba
        // ahí). El flag SUPREME_PINNA_ON no se toca: en el modelo vivo la
        // pinna se gobierna por el wet mix (default 0.62). La respuesta
        // copia la del servidor viejo (valores CRUDOS + generación).
        const float absent = std::numeric_limits<float>::quiet_NaN();
        auto num = [&req, absent](const char* key) { return jsonNumber(req, key, absent); };
        float concha = num("concha");
        if (std::isnan(concha)) concha = 0.f;
        float helix = num("helix");
        if (std::isnan(helix)) helix = 0.f;
        float fosa = num("fosa");
        if (std::isnan(fosa)) fosa = 0.f;
        const float w = num("width");
        const float h = num("height");
        const float d = num("depth");
        if (!std::isnan(w)) concha = w;
        if (!std::isnan(h)) helix = h;
        if (!std::isnan(d)) fosa = d;
        const auto norm = [](float v, float center, float scale) {
            return (v > 1.5f || v < -1.5f)
                ? std::clamp((v - center) / scale, -1.f, 1.f)
                : std::clamp(v, -1.f, 1.f);
        };
        PendingPerceptual p;
        p.supremePinnaConchaDepth = norm(concha, 18.f, 10.f);
        p.supremePinnaHelixCurl = norm(helix, 60.f, 25.f);
        p.supremePinnaHeadWidth = norm(fosa, 15.f, 10.f);
        const uint64_t g = stashPendingPerceptual(st, p, peerUid, peerPid);
        char buf[384];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"action\":\"SET_PINNA_METRICS\",\"generation\":%llu,"
            "\"concha\":%.3f,\"helix\":%.3f,\"fosa\":%.3f}",
            (unsigned long long)g,
            (double)concha, (double)helix, (double)fosa);
        return std::string(buf);
    }
    if (action == "SET_PERCEPTUAL_STATE" || action == "SEND_PERCEPTUAL_STATE") {
        // Único canal app -> daemon para los ajustes (ORBE/HOLOS/upmixing/
        // EQ). Cada comando trae solo un subconjunto: ausente = NaN = no
        // tocar. El clamp se hace al aplicar (perceptual_state.h), no aquí.
        // No se publica directamente: el stash lo aplica el bucle principal
        // al snapshot antes de publicar (un solo escritor del SHM).
        const float absent = std::numeric_limits<float>::quiet_NaN();
        auto num = [&req, absent](const char* key) {
            return jsonNumber(req, key, absent);
        };
        PendingPerceptual p;
        p.compressor = num("compressor");
        // exciterRed acepta los dos alias del servidor viejo.
        p.exciterRed = num("exciterRed");
        if (std::isnan(p.exciterRed)) p.exciterRed = num("exciterReduction");
        p.highCutHz = num("highCutHz");
        if (std::isnan(p.highCutHz)) p.highCutHz = num("highCut");
        p.spatialWidth = num("spatialWidth");
        p.loudnessTarget = num("loudnessTarget");
        if (std::isnan(p.loudnessTarget)) p.loudnessTarget = num("loudnessTargetLuFS");
        p.harmonicGain = num("harmonicGain");
        p.antiDolby = num("antiDolby");
        if (std::isnan(p.antiDolby)) p.antiDolby = num("antiDolbyIntensity");
        p.upmixingEnabled = num("upmixingEnabled");
        p.upmixingImmersivity = num("upmixingImmersivity");
        p.orbeAmount = num("orbeAmount");
        p.orbeDistanceM = num("orbeDistanceM");
        p.orbeSpread = num("orbeSpread");
        p.orbeProximityDb = num("orbeProximityDb");
        p.orbeDiffuse = num("orbeDiffuse");
        p.orbeHeadTracking = num("orbeHeadTracking");
        p.holosAmount = num("holosAmount");
        p.holosDistanceM = num("holosDistanceM");
        p.holosSpread = num("holosSpread");
        p.holosProximityDb = num("holosProximityDb");
        p.holosDiffuse = num("holosDiffuse");
        p.holosHarmonics = num("holosHarmonics");
        p.holosWarmth = num("holosWarmth");
        p.holosDynamics = num("holosDynamics");
        p.holosWidth = num("holosWidth");
        p.holosGamma = num("holosGamma");
        p.holosRoomRt60 = num("holosRoomRt60");
        p.holosHeadTracking = num("holosHeadTracking");
        p.holosBandCount = num("holosBandCount");
        p.holosEqLow = num("holosEqLow");
        p.holosEqMid = num("holosEqMid");
        p.holosEqHigh = num("holosEqHigh");
        p.holosEqPresence = num("holosEqPresence");
        p.holosEqTiltDb = num("holosEqTiltDb");
        p.holosEqFreq = num("holosEqFreq");
        // OmniField (ABI v20, 2026-12-03, v2.5.522, D5): amount propio.
        p.omniAmount = num("omniAmount");
        // NEURO (ABI v21, 2026-12-04, v2.5.525): adaptación del cerebro
        // (la pone la app en buildFusedPerceptualFields como
        // "neuroAdaptation"; el clamp [0,1] se hace al aplicar en
        // perceptual_state.h, no aquí; ausente = NaN = se conserva el
        // vigente).
        p.neuroAdaptation = num("neuroAdaptation");
        // Φ + Volterra (ABI v13, 0038+0040): paridad Ruta B.
        p.hyperAmount = num("hyperAmount");
        p.hyperPreset = num("hyperPreset");
        p.hyperXtcEnabled = num("hyperXtcEnabled");
        p.volterraEnabled = num("volterraEnabled");
        // masterBypass (2.5.531, R2): campo de MODO — el neutro del
        // sistema lo escribe por este canal para silenciar sin matar los
        // overrides por socket; sin esta línea el sistema no podía apagar
        // (quedaba NaN) y el silencio solo llegaba por SET_BYPASS.
        p.masterBypass = num("masterBypass");
        // Física Nueva (ABI v14, Fase 2, v2.5.472): los 17 controles
        // NewPhysicsControls. Claves camelCase, mismo patrón que
        // orbeAmount/holosAmount/hyperAmount (las pone la app en
        // NewPhysicsStore.buildNewPhysicsPerceptualFields, NewPhysicsBridge.kt). El clamp
        // se hace al aplicar (perceptual_state.h), no aquí; ausente =
        // NaN = se conserva el vigente.
        p.npAmount = num("npAmount");
        p.npLgnMix = num("npLgnMix");
        p.npBsDamp = num("npBsDamp");
        p.npTorsoMix = num("npTorsoMix");
        p.npHeadRadiusM = num("npHeadRadiusM");
        p.npAzDeg = num("npAzDeg");
        p.npElDeg = num("npElDeg");
        p.npEqClass = num("npEqClass");
        p.npOmegaSigMix = num("npOmegaSigMix");
        p.npBoostCapDb = num("npBoostCapDb");
        p.npXtalkMix = num("npXtalkMix");
        p.npSigmaDistM = num("npSigmaDistM");
        p.npSplDb = num("npSplDb");
        p.npAirMix = num("npAirMix");
        p.npVolterraMix = num("npVolterraMix");
        p.npFreeEnergyMix = num("npFreeEnergyMix");
        p.npAbxMode = num("npAbxMode");
        // Conservación perceptual (ABI v17, 2026-11-21): el árbitro de
        // campo. Claves camelCase, mismo patrón que orbeAmount/holosAmount
        // (las pone la app en buildFusedPerceptualFields, FusedControls.kt).
        // El clamp se hace al aplicar (perceptual_state.h), no aquí;
        // ausente = NaN = se conserva el vigente.
        p.consvAmount = num("consvAmount");
        p.consvEnergyCap = num("consvEnergyCap");
        p.consvPhaseCoherence = num("consvPhaseCoherence");
        p.consvInertia = num("consvInertia");
        // Campos fusionados (ABI v18, F-6, 2026-11-30): los 12 controles
        // que no tenían campo en el snapshot. Claves camelCase, mismo
        // patrón que orbeAmount/holosAmount (las pone la app en
        // buildFusedPerceptualFields, FusedControls.kt). El clamp se hace
        // al aplicar (perceptual_state.h), no aquí; ausente = NaN = se
        // conserva el vigente. fused_azimuth_deg es el azimut de ORBE
        // (distinto de np_az_deg, Física Nueva v1).
        p.fusedAzimuthDeg = num("azimuthDeg");
        p.fusedFieldPumping = num("fieldPumping");
        p.fusedFieldCoherence = num("fieldCoherence");
        p.fusedRoomSizeM = num("roomSizeM");
        p.fusedHearingProfile = num("hearingProfile");
        p.fusedTonalCurve = num("tonalCurve");
        p.fusedTrimDb = num("trimDb");
        p.fusedLoudnessComp = num("loudnessComp");
        p.fusedDynSafety = num("dynSafety");
        p.fusedDynVoice = num("dynVoice");
        p.fusedTransducerCorrection = num("transducerCorrection");
        p.fusedHrtfWet = num("hrtfWet");
        // FORMATO .ivanna (ABI v20, 2026-12-04, ítems 11-12): attack/
        // release del compresor + split estructural HPSS. Claves
        // camelCase, mismo patrón (las pone la app en
        // buildFusedPerceptualFields, FusedControls.kt). El clamp se hace
        // al aplicar (perceptual_state.h), no aquí; ausente = NaN = se
        // conserva el vigente.
        p.fusedCompAttackMs = num("compAttackMs");
        p.fusedCompReleaseMs = num("compReleaseMs");
        p.fusedSplitTransientAmount = num("splitTransientAmount");
        p.fusedSplitTonalAmount = num("splitTonalAmount");
        // FIX 1 (bofo Genezi, v2.5.465): modo de salida (0 = desconocido,
        // 1 = audífonos, 2 = bocinas/Genezi). Lo pone la app
        // (PersistedStateRestorer, RouteBDeviceGate + usbDacTarget);
        // ausente = se conserva el vigente (merge en perceptual_state.h).
        p.outputMode = num("outputMode");
        // v2.5.472: escala del parallax (SpatialControls.parallaxAmount,
        // la trae buildFusedPerceptualFields). Se guarda como deseada y la
        // aplica el próximo SET_HEAD_POSE (ver headPoseParallaxScale).
        p.parallaxAmount = num("parallaxAmount");
        // 2.5.531, ítem 1/4: remitente, modo del cerebro, aplicar perfil,
        // borrado de overrides y sesión propia viajan en el mismo JSON.
        // Sin "sender" explícito se infiere: root/shell = socket (las
        // herramientas externas); solo campos del cerebro = brain (el
        // cerebro despacha exactamente sus 7 campos; el panel y el
        // restore traen el mapa completo); resto = profile.
        PerceptualSender sender = PerceptualSender::kProfile;
        {
            std::string senderName;
            if (jsonString(req, "sender", senderName)) {
                if (senderName == "brain") sender = PerceptualSender::kBrain;
                else if (senderName == "socket") sender = PerceptualSender::kSocket;
                else if (senderName == "system") sender = PerceptualSender::kSystem;
                else if (senderName == "restore") sender = PerceptualSender::kRestore;
                else sender = PerceptualSender::kProfile;
            } else if (peerUid == 0 || peerUid == 2000) {
                sender = PerceptualSender::kSocket;
            } else if (pendingPerceptualOnlyBrainFields(p)) {
                sender = PerceptualSender::kBrain;
            }
        }
        int brainModeSpecified = -1;
        {
            std::string modeName;
            if (jsonString(req, "brainMode", modeName)) {
                brainModeSpecified = (modeName == "manual") ? 1 : 0;
            }
        }
        const float profileApplyF = num("profileApply");
        const bool profileApply = !std::isnan(profileApplyF) && profileApplyF >= 0.5f;
        const float clearF = num("clearSocketOverrides");
        const bool clearSocket = !std::isnan(clearF) && clearF >= 0.5f;
        // Sesión propia de la app (ítem 4): no es un campo perceptual;
        // se guarda aparte y el bucle la estampa en el snapshot.
        const float ownSid = num("ownSessionId");
        bool didOwnSession = false;
        if (!std::isnan(ownSid) && ownSid >= 1.0f && ownSid <= 2147483647.0f) {
            st.ownSessionId.store(static_cast<int32_t>(ownSid),
                                  std::memory_order_relaxed);
            st.ownSessionGen.fetch_add(1, std::memory_order_relaxed);
            didOwnSession = true;
        }
        if (!p.any() && !didOwnSession && !profileApply && !clearSocket) {
            char buf[192];
            std::snprintf(buf, sizeof(buf),
                "{\"ok\":true,\"command\":\"%s\",\"status\":\"no_fields\",\"generation\":%llu}",
                action.c_str(),
                (unsigned long long)st.perceptualGen.load(std::memory_order_relaxed));
            return std::string(buf);
        }
        const PerceptualFilterStats fstats = filterPerceptualByProvenance(
            st, p, sender, brainModeSpecified, profileApply, clearSocket, req,
            effectBeaconNowMs());
        uint64_t gen = st.perceptualGen.load(std::memory_order_relaxed);
        const char* status = "accepted_pending_consumer";
        if (p.any()) {
            stashPendingPerceptual(st, p, peerUid, peerPid);
            gen = st.perceptualGen.load(std::memory_order_relaxed);
        } else if (fstats.brainRejected > 0 || fstats.socketSkipped > 0) {
            status = "rejected";
        } else {
            status = "accepted_flags_only";
        }
        char buf[384];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"%s\",\"status\":\"%s\",\"generation\":%llu,"
            "\"profile_generation\":%llu,\"sender\":\"%s\","
            "\"brain_rejected\":%llu,\"socket_skipped\":%llu,\"cleared\":%llu}",
            action.c_str(), status,
            (unsigned long long)gen,
            (unsigned long long)fstats.profileGen,
            perceptualSenderName(sender),
            (unsigned long long)fstats.brainRejected,
            (unsigned long long)fstats.socketSkipped,
            (unsigned long long)fstats.cleared);
        return std::string(buf);
    }
    if (action == "CLEAR_SOCKET_OVERRIDES") {
        // 2.5.531, ítem 1: borrado explícito de overrides por socket. Los
        // valores se quedan hasta que el panel o el perfil los re-empuje;
        // lo que se borra es la PROTECCIÓN (el origen vuelve a UNKNOWN).
        uint64_t cleared = 0;
        {
            std::lock_guard<std::mutex> lk(st.provenanceMutex);
            cleared = st.provenance.clearSocketOverrides(effectBeaconNowMs());
        }
        char buf[192];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"CLEAR_SOCKET_OVERRIDES\",\"cleared\":%llu,"
            "\"profile_generation\":%llu}",
            (unsigned long long)cleared,
            (unsigned long long)st.profileGen.load(std::memory_order_relaxed));
        return std::string(buf);
    }
    if (action == "SET_OWN_SESSION") {
        // 2.5.531, ítem 4: la app publica su propio sessionId (clave
        // "sessionId", alias "ownSessionId"). El bucle lo estampa en el
        // snapshot (reserved_v16, ABI v23) y el efecto trata esa sesión
        // como solo-telemetría.
        const float sid = jsonNumber(req, "sessionId",
                                     std::numeric_limits<float>::quiet_NaN());
        const float sidAlt = std::isnan(sid)
            ? jsonNumber(req, "ownSessionId", 0.0f) : sid;
        if (sidAlt < 1.0f || sidAlt > 2147483647.0f) {
            return std::string("{\"ok\":false,\"command\":\"SET_OWN_SESSION\","
                               "\"error\":\"bad_request\"}");
        }
        st.ownSessionId.store(static_cast<int32_t>(sidAlt),
                              std::memory_order_relaxed);
        const uint64_t g =
            st.ownSessionGen.fetch_add(1, std::memory_order_relaxed) + 1;
        char buf[192];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"SET_OWN_SESSION\",\"own_session_id\":%d,"
            "\"generation\":%llu}",
            static_cast<int>(sidAlt), (unsigned long long)g);
        return std::string(buf);
    }
    if (action == "GET_EFFECTIVE_STATE") {
        // 2.5.531, ítem 2: valores fusionados + origen por campo +
        // generación (ver buildEffectiveStateReply). Solo lectura.
        return buildEffectiveStateReply(st);
    }
    // ── HCR (v2.5.522, relevo Ruta B): SET_HCR_CONTROLS ─────────────────
    // Único canal app -> daemon para los 28 escalares de HcrControlsV2.
    // El gate H4b ya se aplicó arriba: SET_* exige PID autenticado salvo
    // UID 0 o secreto no configurado (esta rama no toca la autenticación
    // ni el rate-limit L6: un push por slider sobre la conexión
    // persistente no re-paga L6). Cada comando trae un subconjunto (el
    // push completo trae los 28; setHcrEnabled/setHcrMode traen uno):
    // ausente = no tocar (bit de presencia, no NaN: los defaults del
    // struct son valores válidos). Los valores presentes se sanitizan
    // contra el deseado acumulado con el profileLevel del envío
    // (fail-closed N0: ORBIT sin N2/confianza -> FOCUS, curvatura/flujo/
    // corrección/boost sin perfil -> 0); el bucle vuelve a sanitizar al
    // publicar con el último perfil. No se publica directo: el stash lo
    // aplica el bucle principal al bus HCR (único escritor del SHM).
    // Claves planas camelCase, mismo patrón que orbeAmount/holosAmount
    // (las pone OmegaEngineBridge.sendHcrControls). jsonNumber encuentra
    // la clave tanto plana como dentro de un objeto "controls" anidado.
    if (action == "SET_HCR_CONTROLS") {
        portal::hcr::HcrControlsV2 c;
        uint32_t profileLevel = 0;
        float trajectoryConfidence = 0.0f;
        uint32_t presentMask = 0;
        bool aproxProfile = false;
        bool aproxCurvatureAllowed = false;
        parseHcrControls(req, c, profileLevel, trajectoryConfidence, presentMask,
                         aproxProfile, aproxCurvatureAllowed);
        if (presentMask == 0) {
            char buf[192];
            std::snprintf(buf, sizeof(buf),
                "{\"ok\":true,\"command\":\"%s\",\"status\":\"no_fields\",\"generation\":%llu}",
                action.c_str(),
                (unsigned long long)st.hcrGen.load(std::memory_order_relaxed));
            return std::string(buf);
        }
        // Sanitize del merge (deseado acumulado + campos presentes) con
        // el perfil del envío; el PendingHcr lleva solo los presentes
        // (ya sanitizados) para que el bucle no resucite valores viejos.
        // 2.5.528 ítem 1: el sanitize lleva los flags APROX del envío —
        // sin ellos, un slider 10/12 desbloqueado en la app se
        // re-bloquearía aquí mismo (nivel 2 < 3).
        PendingHcr desired;
        portal::hcr::HcrControlsV2 merged =
            copyDesiredHcr(st, desired) ? desired.controls
                                        : portal::hcr::HcrControlsV2{};
        PendingHcr incoming;
        incoming.controls = c;
        incoming.presentMask = presentMask;
        incoming.applyTo(merged);
        merged.sanitize(profileLevel, trajectoryConfidence, aproxProfile,
                        aproxCurvatureAllowed);
        PendingHcr p;
        p.controls = merged;
        p.presentMask = presentMask;
        p.profileLevel = profileLevel;
        p.trajectoryConfidence = trajectoryConfidence;
        p.aproxProfile = aproxProfile;
        p.aproxCurvatureAllowed = aproxCurvatureAllowed;
        const uint64_t g = stashPendingHcr(st, p, peerUid, peerPid);
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "{\"ok\":true,\"command\":\"SET_HCR_CONTROLS\",\"status\":\"accepted_pending_consumer\",\"generation\":%llu}",
            (unsigned long long)g);
        return std::string(buf);
    }
    // ── Fallo 1: resto del protocolo real de la app ─────────────────────
    // (antes: {"ok":false,"error":"unsupported"} para todos). Claves = las
    // del servidor viejo; num2 acepta también la clave propuesta por Gemini.
    {
        PendingPerceptual p;
        bool handled = false;
        const float absent = std::numeric_limits<float>::quiet_NaN();
        auto num = [&req, absent](const char* key) { return jsonNumber(req, key, absent); };
        auto num2 = [&req, absent](const char* k1, const char* k2) {
            const float v = jsonNumber(req, k1, absent);
            return std::isnan(v) ? jsonNumber(req, k2, absent) : v;
        };
        if (action == "SET_ROOM_RT60") {
            p.roomRt60S = num("rt60");
            p.roomWet = num("wet");
            p.roomIdx = num("idx");
            handled = true;
        } else if (action == "SET_AUX_FIELD") {
            p.auxEnabled = num2("auxEnabled", "enabled");
            p.auxXoverHz = num2("auxXoverHz", "xoverHz");
            p.auxCoherence = num2("auxCoherence", "coherence");
            handled = true;
        } else if (action == "SET_BYPASS") {
            p.masterBypass = num2("bypass", "enabled");
            handled = true;
        } else if (action == "SET_EQ_BANDS") {
            if (jsonFloatArray(req, "gains", p.eqGains, 10, true)) p.hasEqBands = true;
            p.listenPhon = num("listenPhon");
            p.refPhon = num("refPhon");
            handled = true;
        } else if (action == "SET_WFS") {
            p.wfsEnabled = num2("wfsEnabled", "enabled");
            p.wfsSpread = num2("wfsSpread", "spread");
            handled = true;
        } else if (action == "SET_WFS_LAYOUT") {
            if (jsonFloatArray(req, "wfsSpeakerX", p.wfsSpeakerX, 7, true) &&
                jsonFloatArray(req, "wfsSpeakerY", p.wfsSpeakerY, 7, true) &&
                jsonFloatArray(req, "wfsSpeakerZ", p.wfsSpeakerZ, 7, true)) {
                p.hasWfsLayout = true;
            } else if (jsonFloatArray(req, "x", p.wfsSpeakerX, 7, true) &&
                       jsonFloatArray(req, "y", p.wfsSpeakerY, 7, true) &&
                       jsonFloatArray(req, "z", p.wfsSpeakerZ, 7, true)) {
                p.hasWfsLayout = true;
            }
            handled = true;
        } else if (action == "SET_4D") {
            p.fourdOn = num2("fourdOn", "enabled");
            p.fourdArc = num2("arcOn", "arc");
            p.fourdXtc = num2("xtcOn", "xtc");
            p.fourdArcDepth = num("arcDepth");
            p.fourdDepth = num("depth");
            p.fourdLeadMs = num("leadMs");
            handled = true;
        } else if (action == "SET_PF_PARAMS") {
            if (jsonFloatArray(req, "params", p.pfParams, 13, true)) p.hasPfParams = true;
            handled = true;
        } else if (action == "SET_HEAD_POSE") {
            p.headYawRad = num2("yawRad", "yaw");
            p.headPitchRad = num2("pitchRad", "pitch");
            p.parallaxAmount = num("parallaxAmount");
            // v2.5.472: el yaw/pitch se escalan por el parallax vigente
            // (0 = la pose no mueve el sonido en Ruta B; 1 = actual).
            const float par = headPoseParallaxScale(st, p.parallaxAmount);
            if (!std::isnan(p.headYawRad)) p.headYawRad *= par;
            if (!std::isnan(p.headPitchRad)) p.headPitchRad *= par;
            handled = true;
        } else if (action == "SET_SCENE_POSE") {
            const float clearV = num("clear");
            if (!std::isnan(clearV) && clearV >= 0.5f) {
                p.headYawRad = 0.f; p.headPitchRad = 0.f; p.sceneDistance = 1.f;
            } else {
                p.headYawRad = num2("azimuthRad", "yaw");
                p.headPitchRad = num2("elevationRad", "pitch");
                p.sceneDistance = num2("distance", "sceneDistance");
                // v2.5.472: misma escala de parallax que SET_HEAD_POSE.
                p.parallaxAmount = num("parallaxAmount");
                const float par = headPoseParallaxScale(st, p.parallaxAmount);
                if (!std::isnan(p.headYawRad)) p.headYawRad *= par;
                if (!std::isnan(p.headPitchRad)) p.headPitchRad *= par;
            }
            handled = true;
        } else if (action == "SET_INTENSITY") {
            p.intensity = num("intensity");
            handled = true;
        } else if (action == "SET_HARMONIC_GAIN") {
            p.harmonicGain = num("harmonicGain");
            handled = true;
        } else if (action == "SET_ADAPTIVE_STATE") {
            // Servidor viejo: targetGain/compAmount/excRed (NO
            // adaptiveEnabled/hrtfEnabled: esos son de SET_AUDIO_FEATURES).
            p.targetGain = num("targetGain");
            p.compAmount = num("compAmount");
            p.excRed = num2("excRed", "exciterRed");
            handled = true;
        } else if (action == "PUSH_SAF_STATE" || action == "SET_SAF_STATE") {
            p.safDeltaEnergy = num("deltaEnergy");
            p.safMetricNorm = num("metricNorm");
            p.safMemory = num("memory");
            p.safGain = num("safGain");
            if (jsonFloatArray(req, "q", p.safQ, 7, true)) p.hasSafQ = true;
            handled = true;
        } else if (action == "SET_AUDIO_FEATURES") {
            // Servidor viejo: los dos actuadores (hrtf/adaptive). 9999 =
            // ausente en el servidor viejo; aquí ausente = NaN.
            p.hrtfEnabled = num("hrtfEnabled");
            p.adaptiveEnabled = num("adaptiveEnabled");
            handled = true;
        } else if (action == "SET_PUNCH") {
            p.punchAmount = num("punchAmount");
            handled = true;
        } else if (action == "SET_SUPREME_AXES") {
            // v2.5.481 (Esse, daemon NUEVO garantizado): handler COMPLETO.
            // Antes solo harmonicGain tenía slot ("ABI v13 sin campos")
            // y el resto se ignoraba — por eso el tronidito en burbujita
            // (tape/harm/lattice) no se podía apagar por socket. Ahora
            // los 12 escalares supremos tienen campo en PendingPerceptual
            // y se publican al snapshot (applyPendingPerceptual). Las
            // claves JSON son las mismas que el servidor viejo
            // (command_server.cpp) para que la app no cambie nada.
            p.harmonicGain = num("harmonicGain");
            p.supremeLatticeBlDrive = num("warpedLatticeBlDrive");
            p.supremeLatticeLambda = num("warpedLatticeLambda");
            p.supremeCvnnHarmonicGain = num("transharmonicHarmonicGain");
            p.supremeCvnnImdCancel = num("transharmonicImdCancel");
            p.supremeCvnnTapeDrive = num("transharmonicAnalogTapeDrive");
            p.supremeSnnImmersivity = num("snnHoaImmersivity");
            p.supremeSnnSpikeThreshold = num("snnSpikeThreshold");
            p.supremePinnaWetMix = num("pinnaManifoldWetMix");
            p.supremePinnaConchaDepth = num("pinnaConchaDepth");
            p.supremePinnaHelixCurl = num("pinnaHelixCurl");
            p.supremePinnaHeadWidth = num("pinnaHeadWidth");
            p.supremeMsoItdNs = num("msoItdNanoseconds");
            handled = true;
        } else if (action == "SET_USER_FLAGS") {
            for (const auto& e : ivanna::kOmegaUserFlagTable) {
                const float v = num(e.key);
                if (!std::isnan(v) && v != ivanna::OMEGA_USER_FLAG_UNSET) {
                    p.userFlagsMask |= e.bit;
                    if (v >= 0.5f) p.userFlagsValue |= e.bit;
                    else p.userFlagsValue &= ~e.bit;
                }
            }
            const float style = num(ivanna::kOmegaUserFlagStyleKey);
            if (!std::isnan(style) && style != ivanna::OMEGA_USER_FLAG_UNSET) {
                const uint32_t enc = ivanna::omega_atlas_style_encode(static_cast<int>(style));
                if (enc != 0u) {
                    p.userFlagsMask |= ivanna::OMEGA_FLAG_ATLAS_STYLE_MASK;
                    p.userFlagsValue = (p.userFlagsValue & ~ivanna::OMEGA_FLAG_ATLAS_STYLE_MASK) | enc;
                }
            }
            handled = true;
        } else if (action == "SET_NPE") {
            p.npeEnabled = num("enabled");
            p.npeLateralInhib = num("lateralInhib");
            p.npeOhcCompression = num2("ohc", "ohcCompression");
            p.npeMasterDb = num("masterDb");
            handled = true;
        } else if (action == "SET_TEMPORAL_FIELD") {
            p.temporalEnabled = num("temporalEnabled");
            p.temporalAmount = num("temporalAmount");
            p.temporalAuto = num("temporalAuto");
            handled = true;
        } else if (action == "SET_XTC" || action == "SET_CROSSTALK") {
            p.xtcEnabled = num2("enabled", "xtcEnabled");
            handled = true;
        } else if (action == "SET_ROOM_CORRECTION") {
            if (jsonFloatArray(req, "roomCorrDb", p.roomCorrDb, 10, true)) p.hasRoomCorr = true;
            else if (jsonFloatArray(req, "db", p.roomCorrDb, 10, true)) p.hasRoomCorr = true;
            handled = true;
        } else if (action == "SET_FOTOHOLO_STATE") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:360).
            p.fotoholoEnabled = num2("enabled", "fotoholoEnabled");
            p.fotoholoIntensity = num2("intensity", "fotoholoIntensity");
            handled = true;
        } else if (action == "SET_UPMIXING") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:418).
            p.upmixingEnabled = num("upmixingEnabled");
            p.upmixingImmersivity = num("upmixingImmersivity");
            handled = true;
        } else if (action == "SET_COCHLEAR_INTENSITY" || action == "SET_COCHLEAR") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:724).
            p.cochlearIntensity = num2("intensity", "cochlearIntensity");
            handled = true;
        } else if (action == "SET_COCHLEAR_INVERSE_ENABLED" || action == "SET_COCHLEAR_ENABLED") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:743).
            p.cochlearEnabled = num("enabled");
            handled = true;
        } else if (action == "SET_SPSC_RING_FACTOR" || action == "SET_SPSC") {
            // v2.5.486 (ABI v16): por fin con slot en el snapshot (ABI v16).
            // El llamador Kotlin también lo manda por JNI a la Ruta A; por
            // socket llega aquí y el bucle lo aplica al snapshot.
            p.spscRingFactor = num2("factor", "spscRingFactor");
            handled = true;
        } else if (action == "SET_REALITY_RECONSTRUCTION" || action == "SET_REALITY") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:826).
            p.realityReconEnabled = num("enabled");
            p.intensity = num("intensity");
            handled = true;
        } else if (action == "SET_ROUTE_PROFILE") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:971).
            // Claves con nombre y alias a/b/c (el muerto aceptaba a/b/c
            // como alias; si están presentes, tienen prioridad).
            p.bassBoostDb = num("bassBoostDb");
            if (std::isnan(p.bassBoostDb)) p.bassBoostDb = num("a");
            p.dialogBoostDb = num("dialogBoostDb");
            if (std::isnan(p.dialogBoostDb)) p.dialogBoostDb = num("b");
            p.widenerMult = num("widenerMult");
            if (std::isnan(p.widenerMult)) p.widenerMult = num("c");
            handled = true;
        } else if (action == "SET_YAMNET_SCORES" || action == "PUSH_YAMNET_SCORES") {
            // v2.5.486 (ABI v16): relevo del servidor viejo (command_server.cpp:939).
            // Validación idéntica: speech/music/conf finitos en [0,1] y
            // classId entero en [0,520]. Payload inválido = error (no se
            // stashea nada). Los scores van al snapshot (transporte + futuro
            // consumo por el efecto); el daemon v2 no los usa aún.
            const float speech = num("speech");
            const float music = num("music");
            const float conf = num("confidence");
            const float cid = num("classId");
            const bool valid = !std::isnan(speech) && speech >= 0.f && speech <= 1.f &&
                               !std::isnan(music) && music >= 0.f && music <= 1.f &&
                               !std::isnan(conf) && conf >= 0.f && conf <= 1.f &&
                               !std::isnan(cid) && cid >= 0.f && cid <= 520.f &&
                               std::floor(cid) == cid;
            if (!valid) {
                return std::string("{\"ok\":false,\"command\":\"SET_YAMNET_SCORES\","
                    "\"error\":\"invalid_classifier_payload\"}");
            }
            p.yamnetSpeech = speech;
            p.yamnetMusic = music;
            p.yamnetClassId = cid;
            p.yamnetConfidence = conf;
            handled = true;
        }
        if (handled) {
            const uint64_t g = p.any() ? stashPendingPerceptual(st, p, peerUid, peerPid)
                                       : st.perceptualGen.load(std::memory_order_relaxed);
            char buf[384];
            std::snprintf(buf, sizeof(buf),
                "{\"ok\":true,\"command\":\"%s\",\"status\":\"%s\",\"generation\":%llu}",
                action.c_str(),
                p.any() ? "accepted_pending_consumer" : "no_fields",
                (unsigned long long)g);
            return std::string(buf);
        }
    }
    // v2.5.486 (ABI v16): los 16 comandos del handler muerto ya tienen
    // soporte (ver arriba). Lo que sigue sin soporte es solo SET_REVERB:
    // (texto legacy sin llamador ni handler en el servidor viejo). Se
    // responde un error bien formado para que la app no confunda "sin
    // respuesta" con "daemon muerto".
    return std::string("{\"ok\":false,\"error\":\"unsupported\"}");
}

// 522 — SOCKET PERSISTENTE (auditoría 521 §7 ítem 16; orden de Esse).
// Una conexión despacha N comandos hasta que el cliente cierre, agote el
// idle o el tope por conexión. Esto repara la causa raíz del parpadeo del
// indicador de Salud: antes el daemon cerraba tras cada respuesta y la
// app reabría un socket por comando; cualquier EPIPE/read=-1 en el
// intersticio volcaba isConnected a false un ciclo. Ahora el canal vive
// y el indicador solo cae si el daemon muere de verdad (o el canal se
// rompe dos veces seguidas en la app, con histéresis de 2 fallos).
//
// Seguridad de hilos: handleCommand() corre ahora desde varios hilos de
// conexión a la vez. Todo el estado compartido ya estaba protegido antes
// de la 522 (pending/auth/rate bajo mutex, contadores y espejos con
// atómicos; los lectores de beacon/evidencia/reloj son lecturas de
// fichero sin estado). No se añade estado mutable sin guarda.
//
// Límites (ver kPersistent* en la cabecera de este archivo):
//   - 1.er comando: sin datos en 150 ms se cierra sin responder (sonda
//     silenciosa, contrato viejo intacto).
//   - Comandos siguientes: idle de 30 s; la app manda tráfico cada
//     <= 5 s, así que una conexión viva nunca llega al idle.
//   - Un comando a medias se corta con el deadline de 1000 ms de antes
//     (HALLAZGO-05) y la conexión se cierra: un cliente que gotea retiene
//     UN hilo de conexión, nunca el accept.
//   - Máx 10000 comandos por conexión; al agotarlo se cierra y el
//     cliente reconecta (re-paga L6).
// Fallo 5 intacto: el acumulador reensambla JSON fragmentado (hasta
// 16 KiB, balanceo de llaves consciente de strings/escapes); un JSON
// incompleto al agotar el deadline se descarta sin responder (nunca
// aplicar un comando a medias). El sobrante de un recv() que traiga DOS
// comandos se conserva para el siguiente (leftover), no se tira.
enum class ReadCommandResult { kGot, kIdleTimeout, kClosed, kIncomplete };
struct ReadCommandOutcome {
    ReadCommandResult result = ReadCommandResult::kClosed;
    std::string req;
    bool isJson = false;
};

// Extrae UN comando completo del buffer (sin I/O). Devuelve true si hay
// uno: lo pone en `out` (con su tipo) y lo borra del buffer, dejando el
// sobrante para el siguiente comando. JSON: hasta la '}' que cierra el
// objeto raíz. Texto: hasta '\n'/'\r', o 1024 caracteres (contrato viejo).
inline bool extractOneCommand(std::string& buf, std::string& out, bool& isJson) noexcept {
    std::size_t i = 0;
    while (i < buf.size() && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) ++i;
    if (i >= buf.size()) return false;
    if (buf[i] != '{') {
        isJson = false;
        std::size_t end = buf.find_first_of("\r\n", i);
        if (end == std::string::npos) {
            if (buf.size() - i >= 1024) {
                out = buf.substr(i, 1024);
                buf.erase(0, i + 1024);
                return true;
            }
            return false;
        }
        out = buf.substr(i, end - i);
        buf.erase(0, end + 1);
        return true;
    }
    isJson = true;
    int depth = 0;
    bool inStr = false, esc = false, started = false;
    for (std::size_t j = i; j < buf.size(); ++j) {
        const char c = buf[j];
        if (inStr) {
            if (esc) esc = false;
            else if (c == '\\') esc = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') inStr = true;
        else if (c == '{') { ++depth; started = true; }
        else if (c == '}' && started && --depth == 0) {
            out = buf.substr(i, j - i + 1);
            buf.erase(0, j + 1);
            return true;
        }
    }
    return false;
}

// Texto pendiente sin '\n' (p. ej. "SET_BYPASS:1" de MagiskBridge, que
// envía sin salto de línea): el contrato viejo lo despacha AL TIMEOUT
// (o al EOF), no espera el '\n'. Sin esto, los comandos de texto por
// socket no responderían jamás. JSON incompleto NO se despacha nunca.
inline bool takePendingText(std::string& buf, std::string& out) noexcept {
    std::size_t i = 0;
    while (i < buf.size() && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) ++i;
    if (i >= buf.size() || buf[i] == '{') return false;
    const std::size_t len = buf.size() - i > 1024 ? 1024 : buf.size() - i;
    out = buf.substr(i, len);
    buf.clear();
    return true;
}

// Lee UN comando de `cfd`, con el sobrante de lecturas anteriores en
// `leftover`. Espera el primer byte hasta `idleTimeoutMs` (select); una
// vez que llegan datos, el comando debe completarse antes del deadline
// de 1000 ms (HALLAZGO-05). RCVTIMEO 150 ms ya está puesto en el socket.
inline ReadCommandOutcome readOneCommand(int cfd, int idleTimeoutMs,
                                         std::string& leftover) noexcept {
    ReadCommandOutcome oc;
    if (extractOneCommand(leftover, oc.req, oc.isJson)) {
        oc.result = ReadCommandResult::kGot;
        return oc;
    }
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(cfd, &rfds);
    struct timeval tv{idleTimeoutMs / 1000, (idleTimeoutMs % 1000) * 1000};
    const int sel = ::select(cfd + 1, &rfds, nullptr, nullptr, &tv);
    if (sel <= 0) {
        oc.result = (sel == 0) ? ReadCommandResult::kIdleTimeout
                               : ReadCommandResult::kClosed;
        return oc;
    }
    const uint64_t cmdStartMs = effectBeaconNowMs();
    char chunk[2048];
    while (leftover.size() < 16384 &&
           (effectBeaconNowMs() - cmdStartMs) < 1000) {
        const ssize_t n = ::recv(cfd, chunk, sizeof(chunk), 0);
        if (n <= 0) {
            // EOF/error/timeout (RCVTIMEO 150 ms sin datos): si el buffer
            // ya trae un comando completo, despacharlo; si trae un texto
            // pendiente sin '\n', despacharlo por timeout/EOF (contrato
            // viejo); un JSON a medias se descarta sin responder.
            if (extractOneCommand(leftover, oc.req, oc.isJson)) {
                oc.result = ReadCommandResult::kGot;
            } else if (takePendingText(leftover, oc.req)) {
                oc.isJson = false;
                oc.result = ReadCommandResult::kGot;
            } else if (n == 0) {
                oc.result = ReadCommandResult::kClosed;
            } else {
                oc.result = ReadCommandResult::kIncomplete;
            }
            return oc;
        }
        leftover.append(chunk, static_cast<std::size_t>(n));
        if (extractOneCommand(leftover, oc.req, oc.isJson)) {
            oc.result = ReadCommandResult::kGot;
            return oc;
        }
    }
    // Deadline agotado o buffer > 16 KiB sin comando completo: se
    // descarta sin responder y se cierra la conexión (nunca aplicar un
    // comando a medias; el cliente que gotea no retiene el hilo).
    oc.result = ReadCommandResult::kIncomplete;
    return oc;
}

inline void handleCommandConnection(int cfd, CommandPlaneState& st,
                                    bool enforcePeerAuth) noexcept {
    // H3/L6 (auditoría 39): las credenciales del peer se leen UNA vez
    // (antes se leía SO_PEERCRED dos veces: en isAuthorizedControlPeer y
    // para appPid). La misma lectura alimenta la auth, el rate-limit, el
    // registro de appPid y el gate HMAC (H4b/H5).
    struct PeerCreds { pid_t pid; uid_t uid; gid_t gid; } peer{};
    socklen_t peerLen = sizeof(peer);
    const bool haveCreds =
        (::getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &peer, &peerLen) == 0 &&
         peerLen == sizeof(peer));
    if (enforcePeerAuth) {
        const bool authorized =
            haveCreds &&
            ivanna::security::isAuthorizedControlUid(
                peer.uid, ivanna::security::cachedIvannaAppUids());
        if (!authorized) {
            // HALLAZGO-02 (513): el rechazo era MUDO (close sin responder
            // y sin loguear): indistinguible del bug accept()+close() de
            // la v2.5.401-439. Eso es lo que midió T02: el probe corría
            // con UID Termux 10385 (no autorizado) y el RESET se leyó como
            // "el daemon no responde", cuando el responder funciona para
            // peers autorizados (root/app). Se loguea limitado (1ª vez +
            // cada 1000, como el servidor viejo) con uid/pid; se sigue sin
            // responder. El contador clientsServed NO crece (antes se
            // contaba antes de la auth).
            if (ivanna::security::shouldLogRejectedPeer()) {
                OMEGA_CTRL_LOGW("rechazo peer no autorizado en @omega_daemon_socket (uid=%d pid=%d)",
                                haveCreds ? static_cast<int>(peer.uid) : -1,
                                haveCreds ? static_cast<int>(peer.pid) : -1);
            }
            ::close(cfd);
            return;
        }
    }
    // L6: límite de conexiones por UID (DoS local por saturación del hilo
    // secuencial). Se aplica también con enforcePeerAuth=false (el gate
    // HMAC no limita el ritmo). Un peer rechazado por auth no llega aquí,
    // así que no consume presupuesto de ritmo.
    // 522: L6 cuenta CONEXIONES, no comandos: una conexión persistente
    // autenticada paga 1 y despacha N comandos sin re-pagar. Un cliente
    // que inunda por una sola conexión queda acotado por el tope de
    // comandos por conexión (kPersistentMaxCommands) y por el deadline
    // de 1000 ms por comando.
    if (haveCreds && !controlPeerRateOk(st, static_cast<uint32_t>(peer.uid))) {
        ::close(cfd);
        return;
    }
    // H3: clientsServed solo tras pasar la autenticación y el rate-limit
    // (antes se contaba en serveCommandSocket ANTES de la auth: los
    // rechazados lo inflaban; el contrato L6 lo exige: 40 conexiones
    // rápidas -> clientsServed == 30).
    st.clientsServed.fetch_add(1, std::memory_order_relaxed);
    // Fallo 2: registrar el PID de la app que conecta (peer creds). El
    // bucle principal vigila si muere y limpia desiredPerceptual.
    // Solo se registra si el peer es la app IVANNA (UID en
    // cachedIvannaAppUids); root/shell (ivanna_client efímero) NO: cuando
    // el cliente sale, el daemon no debe creer que "la app murió".
    if (haveCreds && peer.pid > 0) {
        const auto appUids = ivanna::security::cachedIvannaAppUids();
        if (std::find(appUids.begin(), appUids.end(), peer.uid) != appUids.end()) {
            st.appPid.store(static_cast<int32_t>(peer.pid), std::memory_order_relaxed);
        }
    }
    struct timeval rcvTv{0, 150000};
    ::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &rcvTv, sizeof(rcvTv));
    // H4b/H5: el despacho recibe las credenciales del peer (uid/pid):
    // el gate HMAC y el registro del último escritor las necesitan.
    // Sin credenciales (-1), un SET_* con secreto configurado se
    // rechaza (fail-closed); sin secreto, manda solo el UID (512).
    const int peerUid = haveCreds ? static_cast<int>(peer.uid) : -1;
    const int peerPid = haveCreds ? static_cast<int>(peer.pid) : -1;
    std::string leftover;
    leftover.reserve(1024);
    // Bucle persistente: un comando por iteración hasta cierre del
    // cliente, idle, comando incompleto o tope por conexión. El camino
    // viejo (el cliente cierra tras la 1.ª respuesta) es este mismo
    // bucle con una sola iteración: readOneCommand ve EOF y cierra.
    for (int cmdCount = 0; cmdCount < kPersistentMaxCommands; ++cmdCount) {
        const int idleMs = (cmdCount == 0) ? 150 : kPersistentIdleTimeoutMs;
        ReadCommandOutcome oc = readOneCommand(cfd, idleMs, leftover);
        if (oc.result != ReadCommandResult::kGot) break;
        std::string reply;
        if (oc.isJson) {
            reply = handleCommand(oc.req, st, peerUid, peerPid);
        } else {
            reply = handleTextCommand(oc.req, st, peerUid, peerPid);
        }
        if (!reply.empty()) {
            // P2-3 (2026-12-10): un solo send podía dejar la respuesta
            // truncada en silencio. Enviar hasta completar o error.
            size_t off = 0;
            while (off < reply.size()) {
                const ssize_t sent = ::send(cfd, reply.data() + off,
                                            reply.size() - off, MSG_NOSIGNAL);
                if (sent <= 0) break;  // cliente muerto o error: cerrar
                off += static_cast<size_t>(sent);
            }
            if (off < reply.size()) break;  // respuesta truncada: no seguir
                                             // leyendo comandos en un canal roto
        }
    }
    ::close(cfd);
}

// Bucle accept del hilo de comandos. 522: hilo POR CONEXIÓN (antes el
// accept era secuencial y un cliente que goteaba lo retenía hasta ~1 s,
// con backlog 4). El accept solo acepta y delega; cada conexión vive en
// su propio hilo detachado y se cierra sola (idle / tope / EOF). El
// tope kMaxCommandConnections protege al daemon de una explosión de
// hilos: la conexión nº 17+ se cierra sin responder y el cliente cae al
// camino efímero. Nunca bloquea el bucle de fusión: corre en su propio
// hilo. Si algo inesperado ocurre, el hilo muere y el proceso sigue
// (la fusión y el descubrimiento no dependen de él).
inline void serveCommandSocket(int listenFd, CommandPlaneState& st,
                               const std::atomic<bool>& running,
                               bool enforcePeerAuth) noexcept {
    try {
        while (running.load(std::memory_order_relaxed)) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(listenFd, &rfds);
            struct timeval tv{1, 0};
            const int ret = ::select(listenFd + 1, &rfds, nullptr, nullptr, &tv);
            if (ret <= 0) continue;
            if (!FD_ISSET(listenFd, &rfds)) continue;
            const int cfd = ::accept(listenFd, nullptr, nullptr);
            if (cfd < 0) continue;
            // H3: clientsServed se incrementa en handleCommandConnection
            // SOLO tras pasar la autenticación y el rate-limit (antes se
            // contaba aquí, antes de la auth: los rechazados inflaban el
            // contador).
            if (st.activeConnections.load(std::memory_order_relaxed) >=
                kMaxCommandConnections) {
                ::close(cfd);
                continue;
            }
            st.activeConnections.fetch_add(1, std::memory_order_relaxed);
            try {
                std::thread([cfd, &st, enforcePeerAuth]() noexcept {
                    try {
                        handleCommandConnection(cfd, st, enforcePeerAuth);
                    } catch (...) {
                        ::close(cfd);
                    }
                    st.activeConnections.fetch_sub(1, std::memory_order_relaxed);
                }).detach();
            } catch (...) {
                // P2-2 (2026-12-10): no se pudo crear el hilo: soltar el
                // contador y el fd. El bucle de accept SIGUE (antes la
                // excepción mataba el servidor de comandos entero y el
                // contador quedaba fugado).
                st.activeConnections.fetch_sub(1, std::memory_order_relaxed);
                ::close(cfd);
            }
        }
    } catch (...) {
        // El hilo de comandos nunca tumba el proceso.
    }
}

} // namespace ivanna::daemon
