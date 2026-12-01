// test_fotoholo_session_policy.cpp — Contrato numérico del sensado Wi-Fi FotoHolo.
//
// Fija los números que el llamador (Kotlin) y el demonio comparten: techo
// de confianza RSSI 0.55, cadencia de escaneo, frescura del escaneo cacheado
// y umbrales de re-medición. Espejo de FotoHoloCallerPolicyTest.kt: los
// mismos vectores en ambos lados; si un lado cambia, el otro debe cambiar.
//
// Sin NDK, sin red, sin GTest: main() propio con contador PASS/FALLA, como
// test_daemon_command_responder.cpp.
#include <cmath>
#include <cstdio>

#include "../include/fotoholo_session_policy.hpp"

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

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

}  // namespace

int main() {
    using namespace ivanna::fotoholo;
    std::printf("test_fotoholo_session_policy (518, FotoHolo llamador + demonio)\n");

    // ── Techo de confianza RSSI: sin CSI nunca se finge más de 0.55 ──
    check(kRssiConfidenceCeiling == 0.55, "techo RSSI es 0.55");
    check(near(confidenceForMatchedAps(0), 0.0), "0 APs -> confianza 0.0");
    check(near(confidenceForMatchedAps(1), 0.15), "1 AP -> confianza 0.15");
    check(near(confidenceForMatchedAps(3), 0.15), "3 APs -> confianza 0.15");
    check(near(confidenceForMatchedAps(4), 0.35), "4 APs -> confianza 0.35");
    check(near(confidenceForMatchedAps(6), 0.45), "6 APs -> confianza 0.45");
    check(near(confidenceForMatchedAps(8), 0.55), "8 APs -> confianza 0.55 (techo)");
    check(near(confidenceForMatchedAps(20), 0.55), "20 APs -> confianza 0.55 (techo, no mas)");
    check(near(confidenceForMatchedAps(-2), 0.0), "APs negativos -> confianza 0.0");

    // ── Cadencia y frescura del escaneo ──
    check(kScanIntervalMs == 45'000, "intervalo de escaneo 45 s (limite Android 4/2 min)");
    check(cachedScanUsable(0) && cachedScanUsable(120), "escaneo cacheado usable hasta 120 s");
    check(!cachedScanUsable(121), "escaneo cacheado de 121 s ya no usable");
    check(!cachedScanUsable(-1), "edad negativa no usable");
    check(cachedScanFresh(0) && cachedScanFresh(60), "escaneo cacheado fresco hasta 60 s");
    check(!cachedScanFresh(61), "escaneo cacheado de 61 s ya no fresco");

    // ── Umbrales de re-medición ──
    check(kMinRadioConfidence == 0.25 && kMinMovementIndicator == 0.25,
          "umbrales de re-medicion 0.25 / 0.25");
    check(sceneRequestsRemeasurement(0.55, 0.5, 10 * 60 * 1000),
          "senal cambiada + calibracion vieja -> pide re-medicion");
    check(!sceneRequestsRemeasurement(0.24, 0.9, 10 * 60 * 1000),
          "confianza 0.24 (< 0.25) -> no pide re-medicion");
    check(!sceneRequestsRemeasurement(0.9, 0.24, 10 * 60 * 1000),
          "movimiento 0.24 (< 0.25) -> no pide re-medicion");
    check(sceneRequestsRemeasurement(0.55, 0.5, -1),
          "sin calibracion (edad desconocida) -> pide la medicion inicial");
    check(!sceneRequestsRemeasurement(0.55, 0.5, 4 * 60 * 1000),
          "calibracion de hace 4 min (< 5 min) -> suprimida, no pide re-medicion");
    check(sceneRequestsRemeasurement(0.55, 0.5, 5 * 60 * 1000),
          "calibracion de hace 5 min exactos -> vuelve a pedir re-medicion");

    std::printf("test_fotoholo_session_policy: %d PASS, %d FALLA\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
