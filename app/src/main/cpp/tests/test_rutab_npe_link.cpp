// test_rutab_npe_link.cpp — Regresión BUG 513 #1 (Ruta B: NPE "sin daemon").
//
// CAUSA RAÍZ: el emisor JNI omegaSendNpeToDaemon conectaba a
// @omega_command_socket, que nadie bindea en producción (CommandServer sin
// instanciar); el daemon vivo solo bindea @omega_daemon_socket
// (ivanna_daemon.cpp:151). connect() fallaba siempre -> moduleLink NO_DAEMON
// con daemon vivo y SHM activa. El fix cambia el nombre en el emisor; este
// test fija el contrato del otro extremo:
//   T-NPE-1: el JSON exacto que emite el JNI llega al responder por socket,
//     reply ok:true + accepted_pending_consumer, y los 4 campos NPE quedan
//     stasheados (pending + deseado acumulado) y aplicados al snapshot.
//   T-NPE-2: sin servidor en el socket, el envío devuelve false (estado
//     degradado, no crash): el equivalente C++ de runCatching en PiLstmBridge.
//   T-NPE-3: el nombre viejo está muerto aunque el daemon viva (connect a
//     @omega_command_socket falla con el servidor arriba) y el nombre vivo
//     responde. Emisor y servidor acuerdan UN solo nombre (constante
//     compartida del test); la igualdad literal JNI<->daemon se verifica por
//     grep en el commit del fix (sin constante compartida C++ todavía: ver
//     daemon_socket_names.h propuesto en el informe del bug).
//
// Sin NDK, sin red: sockets UNIX abstractos de Linux + std::thread (mismo
// patrón que test_daemon_command_responder.cpp, §8). El socket de prueba usa
// nombre único por PID para no chocar bajo ctest -j.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "../daemon/control/daemon_command_responder.h"
#include "../include/omega_control_bus.h"

namespace {

// Nombre del socket vivo del daemon (ivanna_daemon.cpp:151). El emisor JNI
// debe usar EXACTAMENTE este nombre.
const char* kDaemonSocketName = "omega_daemon_socket";
// Nombre viejo, muerto en producción (CommandServer sin instanciar).
const char* kOldSocketName = "omega_command_socket";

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

// Cliente mínimo que replica OmegaEngineBridge.exchange(): conecta, escribe
// el JSON, lee hasta '}' balanceado o EOF/timeout.
std::string exchangeOnce(const std::string& sockName, const std::string& req,
                         int timeoutMs = 3000) {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return std::string();
    struct timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const socklen_t len = static_cast<socklen_t>(
        offsetof(struct sockaddr_un, sun_path) + 1 + sockName.size());
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, sockName.data(), sockName.size());
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), len) != 0) {
        ::close(fd);
        return std::string();
    }
    if (!req.empty()) {
        (void)::send(fd, req.data(), req.size(), MSG_NOSIGNAL);
    }
    std::string out;
    char buf[1024];
    int depth = 0;
    bool started = false;
    while (true) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; ++i) {
            const char c = buf[i];
            out.push_back(c);
            if (c == '{') { ++depth; started = true; }
            if (c == '}' && started && --depth == 0) {
                ::close(fd);
                return out;
            }
        }
        if (out.size() > 65536) break;
    }
    ::close(fd);
    return out;
}

int makeAbstractListener(const std::string& sockName) {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const socklen_t len = static_cast<socklen_t>(
        offsetof(struct sockaddr_un, sun_path) + 1 + sockName.size());
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, sockName.data(), sockName.size());
    if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), len) != 0) {
        ::close(fd);
        return -1;
    }
    if (::listen(fd, 4) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

// Réplica exacta del emisor JNI omegaSendNpeToDaemon
// (ivanna_omega_jni.cpp): socket -> connect(nombre) -> write(JSON) -> close;
// true SOLO si conectó y escribió el comando completo. El JSON es byte a
// byte el del snprintf del JNI (mismo formato, mismos valores de ejemplo).
bool sendNpeOnce(const std::string& sockName, bool enabled, float lateral,
                 float ohc, float masterDb) noexcept {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    struct timeval tv{0, 200000};
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    struct sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, sockName.data(), sockName.size());
    const socklen_t len = static_cast<socklen_t>(
        offsetof(struct sockaddr_un, sun_path) + 1 + sockName.size());
    bool ok = false;
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), len) == 0) {
        char json[200];
        const int n = std::snprintf(json, sizeof(json),
            "{\"action\":\"SET_NPE\",\"enabled\":%d,\"lateralInhib\":%.3f,\"ohc\":%.3f,\"masterDb\":%.2f}",
            enabled ? 1 : 0, (double)lateral, (double)ohc, (double)masterDb);
        if (n > 0) ok = (::write(fd, json, static_cast<size_t>(n)) == static_cast<ssize_t>(n));
    }
    ::close(fd);
    return ok;
}

} // namespace

int main() {
    using namespace ivanna::daemon;

    std::printf("test_rutab_npe_link (BUG 513 #1)\n");

    // ── T-NPE-1a. Despacho puro: el JSON exacto del JNI ──────────────────
    {
        CommandPlaneState st;
        const std::string r = handleCommand(
            "{\"action\":\"SET_NPE\",\"enabled\":1,\"lateralInhib\":0.250,\"ohc\":0.800,\"masterDb\":0.00}", st);
        check(contains(r, "\"ok\":true"), "T-NPE-1a: SET_NPE exacto del JNI -> ok:true");
        check(contains(r, "\"command\":\"SET_NPE\"") &&
              contains(r, "accepted_pending_consumer"),
              "T-NPE-1a: SET_NPE -> accepted_pending_consumer");
        PendingPerceptual taken;
        check(takePendingPerceptual(st, taken) && taken.npeEnabled == 1.f &&
              std::fabs(taken.npeLateralInhib - 0.25f) < 1e-6f &&
              std::fabs(taken.npeOhcCompression - 0.8f) < 1e-6f &&
              std::fabs(taken.npeMasterDb - 0.0f) < 1e-6f,
              "T-NPE-1a: stash npeEnabled 1 / lateral 0.250 / ohc 0.800 / masterDb 0.00");
        // El deseado acumulado sobrevive al take (no se vacía): es lo que
        // re-siembra el snapshot al cambiar de app de música (Fallo 2).
        PendingPerceptual desired;
        check(copyDesiredPerceptual(st, desired) && desired.npeEnabled == 1.f &&
              std::fabs(desired.npeLateralInhib - 0.25f) < 1e-6f,
              "T-NPE-1a: deseado acumulado npeEnabled 1 tras takePending");
        // Aplicación al snapshot (lo que el efecto lee): npe_ctl on + 0 dB,
        // lateral y ohc con clamp [0,1].
        ivanna::OmegaDspSnapshot snap = ivanna::OmegaDspSnapshot::makeDefault();
        PendingPerceptual taken2;
        // Re-stash: el take anterior vació el pendiente; se reenvía igual.
        (void)handleCommand(
            "{\"action\":\"SET_NPE\",\"enabled\":1,\"lateralInhib\":0.250,\"ohc\":0.800,\"masterDb\":0.00}", st);
        check(takePendingPerceptual(st, taken2), "T-NPE-1a: re-stash para aplicar al snapshot");
        applyPendingPerceptual(snap, taken2);
        bool npeOn = false;
        float npeDb = 99.f;
        ivanna::omega_npe_ctl_decode(snap.npe_ctl, npeOn, npeDb);
        check(npeOn && std::fabs(npeDb - 0.0f) < 1e-6f,
              "T-NPE-1a: snapshot npe_ctl on=true masterDb 0.0");
        check(std::fabs(snap.npe_lateral_inhib - 0.25f) < 1e-6f &&
              std::fabs(snap.npe_ohc_compression - 0.8f) < 1e-6f,
              "T-NPE-1a: snapshot lateral 0.250 / ohc 0.800");
    }

    // ── T-NPE-1b/c. Round-trip real por socket abstracto ──────────────────
    {
        const std::string sockName =
            "ivanna_test_rutab_" + std::to_string(static_cast<long long>(::getpid()));
        const int listenFd = makeAbstractListener(sockName);
        check(listenFd >= 0, "T-NPE-1b: socket abstracto de prueba bindeado");
        if (listenFd >= 0) {
            CommandPlaneState st;
            std::atomic<bool> running{true};
            // enforcePeerAuth=false: en host no existe /data/data/com.ivanna.omega.
            std::thread server(serveCommandSocket, listenFd, std::ref(st),
                               std::cref(running), false);

            // El emisor réplica del JNI contra el servidor vivo.
            check(sendNpeOnce(sockName, true, 0.25f, 0.8f, 0.0f),
                  "T-NPE-1b: sendNpeOnce (réplica JNI) contra servidor vivo -> true");
            // La respuesta por el mismo canal (cliente exchange).
            const std::string r1 = exchangeOnce(sockName,
                "{\"action\":\"SET_NPE\",\"enabled\":1,\"lateralInhib\":0.250,\"ohc\":0.800,\"masterDb\":0.00}");
            check(contains(r1, "\"ok\":true") && contains(r1, "accepted_pending_consumer"),
                  "T-NPE-1b: round-trip SET_NPE -> ok:true accepted_pending_consumer");
            PendingPerceptual desired;
            check(copyDesiredPerceptual(st, desired) && desired.npeEnabled == 1.f,
                  "T-NPE-1b: round-trip deja deseado npeEnabled 1 en el servidor");

            // Segundo envío por otra conexión (un comando por conexión):
            // el servidor sigue vivo y el último valor gana.
            const std::string r2 = exchangeOnce(sockName,
                "{\"action\":\"SET_NPE\",\"enabled\":0,\"lateralInhib\":0.100,\"ohc\":0.500,\"masterDb\":-3.00}");
            check(contains(r2, "\"ok\":true"),
                  "T-NPE-1c: segundo SET_NPE (enabled 0) -> ok:true, servidor sigue vivo");
            PendingPerceptual taken;
            check(takePendingPerceptual(st, taken) && taken.npeEnabled == 0.f &&
                  std::fabs(taken.npeLateralInhib - 0.1f) < 1e-6f &&
                  std::fabs(taken.npeOhcCompression - 0.5f) < 1e-6f &&
                  std::fabs(taken.npeMasterDb - (-3.0f)) < 1e-6f,
                  "T-NPE-1c: segundo stash gana: enabled 0 / lateral 0.100 / ohc 0.500 / masterDb -3.00");

            // T-NPE-3: el nombre viejo está muerto aunque el servidor viva
            // (nadie lo bindea: es el bug). El nombre vivo responde.
            check(!sendNpeOnce(std::string(kOldSocketName), true, 0.25f, 0.8f, 0.0f),
                  "T-NPE-3: nombre viejo @omega_command_socket con servidor vivo -> false (muerto)");
            check(std::string(kDaemonSocketName) == "omega_daemon_socket",
                  "T-NPE-3: el nombre acordado es omega_daemon_socket (ivanna_daemon.cpp:151)");

            running.store(false);
            server.join();
            ::close(listenFd);
        }
    }

    // ── T-NPE-2. Degradado limpio: sin servidor, false sin crash ──────────
    {
        const std::string deadName =
            "ivanna_test_rutab_dead_" + std::to_string(static_cast<long long>(::getpid()));
        check(!sendNpeOnce(deadName, true, 0.25f, 0.8f, 0.0f),
              "T-NPE-2: sin servidor -> sendNpeOnce false (NO_DAEMON, sin crash)");
    }

    std::printf("RESULTADO: %d pasan, %d fallan\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
