// test_route_a_asrc_bypass.cpp
// ============================================================================
// 0033 — Bypass nativo del ASRC (decisión de Esse 2026-11-16)
// ----------------------------------------------------------------------------
// El ASRC no va en el Snapdragon: se bypassa y el reloj lo maneja el
// AudioTrack nativo. El código NO se borra (regla); se bypassa con el
// flag RouteAAsrc::setEnabled (conmutable en runtime).
//
// Telemetría 459 (vc 750) que respalda la decisión: PLL saturado en el
// riel −500 ppm (demanda −635 ppm, más allá del riel), buffer
// BridgePlayer sobrelleno (pll_occ 96694 > cap 92256), coste DSP 16–21
// ms/bloque con picos de hasta 109 ms. El ASRC (FIR 319 taps + doble
// precisión) es un coste grande y su PLL no corrige en este chip.
//
// Tests:
//  1. EnabledByDefault — una instancia nueva tiene enabled()==true
//     (comportamiento existente preservado; el bypass lo impone la capa
//     Kotlin con asrcEnabled=false).
//  2. BypassIsBitExact — con setEnabled(false), process() devuelve la
//     entrada SIN TOCARLA (memcmp exacto) y produced == inFrames.
//  3. BypassRespectsOutCap — con outCap < inFrames, solo se copian
//     outCap frames (nunca se escribe fuera del buffer).
//  4. ToggleReactivates — tras re-habilitar, el ASRC vuelve a remuestrear
//     (la salida ya NO es bit-idéntica a la entrada: el FIR 319 taps la
//     transforma; y es finita y acotada).
// ============================================================================
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "../ivanna_route_a_asrc.h"

namespace {

using ivanna::routea::RouteAAsrc;

constexpr int kSr = 48000;
constexpr double kPi = 3.14159265358979323846;

// Señal de prueba con contenido variado: seno + ruido determinista +
// offset DC + extremos (para que un passthrough roto se note).
std::vector<float> MixedStereo(int frames) {
    std::vector<float> in((size_t)frames * 2);
    uint32_t seed = 0x12345678u;
    for (int i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const double sine = 0.5 * std::sin(2.0 * kPi * 1000.0 * t);
        seed = seed * 1664525u + 1013904223u;
        const double noise = ((seed >> 16) & 0x7FFF) / 32767.0 - 0.5;
        in[(size_t)i * 2] = static_cast<float>(sine + 0.1 * noise + 0.05);
        in[(size_t)i * 2 + 1] = static_cast<float>(-sine + 0.1 * noise - 0.05);
    }
    // Extremos en los bordes (el passthrough no debe tocarlos).
    if (frames > 0) {
        in[0] = 1.0f; in[1] = -1.0f;
        in[(size_t)(frames - 1) * 2] = 0.999f;
        in[(size_t)(frames - 1) * 2 + 1] = -0.999f;
    }
    return in;
}

TEST(RouteAAsrcBypass, EnabledByDefault) {
    RouteAAsrc asrc;
    EXPECT_TRUE(asrc.enabled())
        << "Una instancia nueva debe nacer habilitada (comportamiento "
           "existente); el bypass lo impone la capa Kotlin";
}

TEST(RouteAAsrcBypass, BypassIsBitExact) {
    RouteAAsrc asrc;
    asrc.setEnabled(false);
    EXPECT_FALSE(asrc.enabled());
    const int frames = 2048;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> out((size_t)frames * 2, 0.0f);
    const int produced = asrc.process(in.data(), frames, out.data(), frames);
    EXPECT_EQ(produced, frames)
        << "En bypass, produced debe ser inFrames (sin remuestreo)";
    EXPECT_EQ(std::memcmp(out.data(), in.data(), (size_t)frames * 2 * sizeof(float)), 0)
        << "En bypass, la salida debe ser BIT-EXACTA a la entrada";
    // Y repetido en un segundo bloque (el bypass no acumula estado).
    std::vector<float> out2((size_t)frames * 2, 0.0f);
    const int produced2 = asrc.process(in.data(), frames, out2.data(), frames);
    EXPECT_EQ(produced2, frames);
    EXPECT_EQ(std::memcmp(out2.data(), in.data(), (size_t)frames * 2 * sizeof(float)), 0);
}

TEST(RouteAAsrcBypass, BypassRespectsOutCap) {
    RouteAAsrc asrc;
    asrc.setEnabled(false);
    const int frames = 2048;
    const int cap = 512;
    const std::vector<float> in = MixedStereo(frames);
    // Centinela después de la zona escribible: no debe tocarse.
    std::vector<float> out((size_t)frames * 2, 7.0f);
    const int produced = asrc.process(in.data(), frames, out.data(), cap);
    EXPECT_EQ(produced, cap);
    EXPECT_EQ(std::memcmp(out.data(), in.data(), (size_t)cap * 2 * sizeof(float)), 0);
    for (int i = cap * 2; i < frames * 2; ++i) {
        EXPECT_FLOAT_EQ(out[(size_t)i], 7.0f)
            << "El bypass no debe escribir más allá de outCap";
    }
}

TEST(RouteAAsrcBypass, ToggleReactivates) {
    RouteAAsrc asrc;
    asrc.setEnabled(false);
    const int frames = 4096;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> outBypass((size_t)frames * 2, 0.0f);
    EXPECT_EQ(asrc.process(in.data(), frames, outBypass.data(), frames), frames);
    EXPECT_EQ(std::memcmp(outBypass.data(), in.data(),
                          (size_t)frames * 2 * sizeof(float)),
              0);
    // Re-habilitar: el ASRC vuelve a remuestrear (la salida ya NO es
    // bit-idéntica: el FIR 319 taps la transforma; y es finita).
    asrc.setEnabled(true);
    EXPECT_TRUE(asrc.enabled());
    std::vector<float> outActive((size_t)frames * 2 + 64, 0.0f);
    const int produced =
        asrc.process(in.data(), frames, outActive.data(), frames + 32);
    EXPECT_GT(produced, 0);
    bool identical = (produced == frames) &&
                     (std::memcmp(outActive.data(), in.data(),
                                  (size_t)frames * 2 * sizeof(float)) == 0);
    EXPECT_FALSE(identical)
        << "Con el ASRC activo, la salida debe diferir de la entrada "
           "(el FIR la transforma); si es idéntica, el bypass sigue puesto";
    for (int i = 0; i < produced * 2; ++i) {
        EXPECT_TRUE(std::isfinite(outActive[(size_t)i]));
    }
}

// ── 531 (ASRC ACTIVO, orden de Esse 2026-12-06 22:59) ──────────────────
// La deriva medida (+221 a +308 ppm) está DENTRO del riel ±500 ppm, así
// que el bypass 0033 queda retirado: el camino ACTIVADO es el camino por
// defecto y el passthrough solo existe con setEnabled(false) explícito.
// Estos tests cubren el camino activado (no solo el bypass):
//  5. ActivoPorDefectoYTransforma — instancia nueva: enabled, el FIR
//     transforma la señal (no es bit-idéntica) y la salida es finita.
//  6. DerivaMedida531Aplicada — +221/+265/+308 ppm (rango medido) y
//     −308 ppm se guardan como OBJETIVO al instante; la APLICADA es la
//     primera llamada (condición inicial) y los pedidos siguientes NO la
//     saltan (rampa 531: las llamadas seguidas llegan con dt~0).
//  7. DerivaPositivaProduceMasFrames — con +265 ppm, tras 40 bloques el
//     total de salida supera al de entrada (el servo produce más rápido).
//  8. DerivaNegativaProduceMenosFrames — con −308 ppm, la salida queda
//     por debajo de la entrada.
//  9. CorreccionClampeadaAlRielNativo — ±1500 ppm se clampan a ±1000 en
//     el OBJETIVO; NaN/infinito → objetivo 0 (ratio 1.0, fail-closed);
//     la aplicada no salta con los pedidos seguidos (rampa 531).
// 10. PassthroughSoloConApagadoExplicito — activo → transforma; apagar
//     explícito → bit-exacto; re-encender → vuelve a transformar (el
//     estado sobrevive al apagado, como documenta process()).
// ============================================================================

TEST(RouteAAsrcActive531, ActivoPorDefectoYTransforma) {
    RouteAAsrc asrc;
    EXPECT_TRUE(asrc.enabled())
        << "531: una instancia nueva nace habilitada (el bypass 0033 "
           "queda retirado; la capa Kotlin ya no lo impone)";
    const int frames = 4096;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> out((size_t)frames * 2 + 64, 0.0f);
    const int produced = asrc.process(in.data(), frames, out.data(), frames + 32);
    EXPECT_GT(produced, 0);
    const bool identical = (produced == frames) &&
                           (std::memcmp(out.data(), in.data(),
                                        (size_t)frames * 2 * sizeof(float)) == 0);
    EXPECT_FALSE(identical)
        << "Con el ASRC activo, la salida debe diferir de la entrada "
           "(el FIR 319 taps la transforma); si es idéntica, el bypass "
           "sigue puesto";
    for (int i = 0; i < produced * 2; ++i) {
        EXPECT_TRUE(std::isfinite(out[(size_t)i]));
    }
}

TEST(RouteAAsrcActive531, DerivaMedida531Aplicada) {
    RouteAAsrc asrc;
    // Rango medido 2026-12-06 (+221 a +308 ppm): dentro del riel ±500.
    // 531 (rampa): el OBJETIVO se guarda tal cual al instante; la
    // APLICADA es la primera llamada (condición inicial) y los pedidos
    // siguientes NO la saltan: las llamadas seguidas llegan con dt~0 y
    // la rampa de 1 ppm/s no deja moverla.
    bool first = true;
    for (const double ppm : {221.0, 265.0, 308.0, -308.0}) {
        asrc.setClockCorrectionPpm(ppm);
        EXPECT_NEAR(asrc.clockCorrectionTargetPpm(), ppm, 1e-6)
            << "el objetivo medido debe leerse de vuelta tal cual";
        if (first) {
            EXPECT_NEAR(asrc.clockCorrectionPpm(), ppm, 1e-6)
                << "la primera llamada es la condición inicial: la "
                   "aplicada nace en el objetivo";
            first = false;
        } else {
            EXPECT_NEAR(asrc.clockCorrectionPpm(), 221.0, 1e-3)
                << "un pedido nuevo NO salta la aplicada (las llamadas "
                   "seguidas llegan con dt~0 y la rampa de 1 ppm/s no "
                   "deja moverla)";
        }
    }
}

TEST(RouteAAsrcActive531, DerivaPositivaProduceMasFrames) {
    RouteAAsrc asrc;
    asrc.setClockCorrectionPpm(265.0);  // mitad del rango medido 531
    const int frames = 4096;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> out(((size_t)frames + 64) * 2, 0.0f);
    // 40 bloques × 4096 = 163840 frames de entrada; a +265 ppm el extra
    // esperado es ~43 frames (menos ~1 del transitorio del primer
    // bloque). El margen 20 deja holgura de sobra.
    for (int b = 0; b < 40; ++b) {
        EXPECT_GT(asrc.process(in.data(), frames, out.data(), frames + 64), 0);
    }
    EXPECT_GT(asrc.totalOutFrames(), asrc.totalInFrames() + 20u)
        << "con deriva positiva el servo debe producir MÁS frames que "
           "los que entran (ratio > 1.0); si no, la corrección no se aplica";
}

TEST(RouteAAsrcActive531, DerivaNegativaProduceMenosFrames) {
    RouteAAsrc asrc;
    asrc.setClockCorrectionPpm(-308.0);  // extremo negativo del rango 531
    const int frames = 4096;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> out(((size_t)frames + 64) * 2, 0.0f);
    // A −308 ppm el déficit esperado es ~50 frames en 163840.
    for (int b = 0; b < 40; ++b) {
        EXPECT_GT(asrc.process(in.data(), frames, out.data(), frames + 64), 0);
    }
    EXPECT_LT(asrc.totalOutFrames() + 20u, asrc.totalInFrames())
        << "con deriva negativa el servo debe producir MENOS frames que "
           "los que entran (ratio < 1.0); si no, la corrección no se aplica";
}

TEST(RouteAAsrcActive531, CorreccionClampeadaAlRielNativo) {
    RouteAAsrc asrc;
    // 531 (rampa): el clamp se comprueba en el OBJETIVO (instantáneo);
    // la aplicada es la primera llamada (+1000) y los pedidos siguientes
    // NO la saltan (las llamadas seguidas llegan con dt~0).
    asrc.setClockCorrectionPpm(1500.0);
    EXPECT_NEAR(asrc.clockCorrectionTargetPpm(), 1000.0, 1e-6)
        << "el clamp nativo es ±1000 ppm (segunda capa; el riel ±500 lo "
           "impone la puerta de revival en Kotlin)";
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 1000.0, 1e-6)
        << "primera llamada: la aplicada nace en el objetivo clampeado";
    asrc.setClockCorrectionPpm(-1500.0);
    EXPECT_NEAR(asrc.clockCorrectionTargetPpm(), -1000.0, 1e-6);
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 1000.0, 1e-3)
        << "pedir −1000 no salta la aplicada de +1000 a −1000 en el acto";
    asrc.setClockCorrectionPpm(std::nan(""));
    EXPECT_NEAR(asrc.clockCorrectionTargetPpm(), 0.0, 1e-9)
        << "NaN → objetivo 0 (ratio 1.0, fail-closed)";
    asrc.setClockCorrectionPpm(std::numeric_limits<double>::infinity());
    EXPECT_NEAR(asrc.clockCorrectionTargetPpm(), 0.0, 1e-9);
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 1000.0, 1e-3)
        << "ni NaN ni infinito mueven la aplicada de golpe";
}

TEST(RouteAAsrcActive531, PassthroughSoloConApagadoExplicito) {
    RouteAAsrc asrc;
    const int frames = 4096;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> out((size_t)frames * 2 + 64, 0.0f);
    // 1. Activo: transforma.
    EXPECT_GT(asrc.process(in.data(), frames, out.data(), frames + 32), 0);
    EXPECT_NE(std::memcmp(out.data(), in.data(),
                          (size_t)frames * 2 * sizeof(float)),
              0);
    // 2. Apagado EXPLÍCITO: bit-exacto (el único passthrough que queda).
    asrc.setEnabled(false);
    std::vector<float> outOff((size_t)frames * 2, 0.0f);
    EXPECT_EQ(asrc.process(in.data(), frames, outOff.data(), frames), frames);
    EXPECT_EQ(std::memcmp(outOff.data(), in.data(),
                          (size_t)frames * 2 * sizeof(float)),
              0);
    // 3. Re-encendido: vuelve a transformar (el estado sobrevivió).
    asrc.setEnabled(true);
    std::vector<float> outOn((size_t)frames * 2 + 64, 0.0f);
    EXPECT_GT(asrc.process(in.data(), frames, outOn.data(), frames + 32), 0);
    EXPECT_NE(std::memcmp(outOn.data(), in.data(),
                          (size_t)frames * 2 * sizeof(float)),
              0);
    for (int i = 0; i < frames * 2; ++i) {
        EXPECT_TRUE(std::isfinite(outOn[(size_t)i]));
    }
}

// ── 531 (RAMPA DE CORRECCIÓN, reporte de Esse 2026-12-06 23:51) ───────
// La corrección saltaba de +10.7/+2.9 ppm a −5.4/−12.5 ppm en menos de
// 1 s y el ASRC aplicaba cada salto tal cual. La reparación: la aplicada
// se mueve hacia el objetivo a 1 ppm/s de reloj real (ver
// setClockCorrectionPpm). Estos tests alimentan el salto reportado y
// comprueban que la aplicada se mueve gradual, sin saltar más de ~1 ppm
// por paso de <1 s, y que converge al valor pedido (con un vaivén
// pequeño, para que la convergencia quepa en el test sin dormir 23 s:
// el salto grande demuestra el límite; el vaivén pequeño, la llegada).
// Los pasos usan el reloj real (sleep de 200 ms): cada cota se calcula
// con el dt MEDIDO en el test, así que la carga de la CI no falsea el
// resultado (más espera → más margen permitido, nunca menos).
// 11. SaltoReportado531SeMueveGradual — +10.7 → −12.5: el objetivo
//     cambia al instante, la aplicada no salta, avanza ≤1 ppm/s medido
//     y tras ~1 s sigue lejos de −12.5 (no llegó de golpe); process()
//     no mueve la aplicada (la rampa vive en el setter).
// 12. RampaConvergeSinSobrepasar — vaivén +2.0 → −2.0: la aplicada
//     baja monótona, sin pasar de −2.0, y llega al valor pedido.
// ============================================================================

TEST(RouteAAsrcClockSlew531, SaltoReportado531SeMueveGradual) {
    RouteAAsrc asrc;
    // El salto reportado por Esse (23:51): +10.7 → −12.5 ppm en <1 s.
    asrc.setClockCorrectionPpm(10.7);
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 10.7, 1e-6)
        << "primera llamada: condición inicial, aplicada = objetivo";
    const auto t0 = std::chrono::steady_clock::now();
    asrc.setClockCorrectionPpm(-12.5);
    EXPECT_NEAR(asrc.clockCorrectionTargetPpm(), -12.5, 1e-6)
        << "el objetivo sí cambia al instante (lo pide el PLL)";
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 10.7, 1e-3)
        << "pero la aplicada NO salta a −12.5 en el acto";
    double prev = asrc.clockCorrectionPpm();
    for (int i = 0; i < 5; ++i) {
        const auto before = std::chrono::steady_clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        asrc.setClockCorrectionPpm(-12.5);  // el PLL insiste: mismo pedido
        const auto after = std::chrono::steady_clock::now();
        const double dtSec =
            std::chrono::duration<double>(after - before).count();
        const double cur = asrc.clockCorrectionPpm();
        EXPECT_LE(prev - cur, 1.0 * dtSec + 1e-3)
            << "en un paso de " << dtSec << " s la aplicada no puede "
               "bajar más de 1 ppm/s (paso " << i << ")";
        EXPECT_LE(cur, prev + 1e-9)
            << "la aplicada baja monótona hacia el objetivo (paso " << i
            << ")";
        EXPECT_GE(cur, -12.5 - 1e-6)
            << "la aplicada nunca pasa del objetivo (paso " << i << ")";
        prev = cur;
    }
    const double totalSec = std::chrono::duration<double>(
                                std::chrono::steady_clock::now() - t0)
                                .count();
    EXPECT_LE(10.7 - prev, 1.0 * totalSec + 1e-3)
        << "en ~" << totalSec << " s la aplicada se movió ~1 ppm, no 23 ppm";
    EXPECT_GT(prev, 0.0)
        << "tras ~1 s la aplicada sigue LEJOS de −12.5: el salto de 23 ppm "
           "no se aplicó de golpe (tarda ~23 s en llegar)";
    // process() NO mueve la aplicada: la rampa vive en el setter, no en
    // el camino de audio (así el remuestreo por bloques no cambia el
    // ratio a mitad de bloque ni entre bloques por procesar).
    const int frames = 2048;
    const std::vector<float> in = MixedStereo(frames);
    std::vector<float> out((size_t)frames * 2 + 64, 0.0f);
    for (int b = 0; b < 3; ++b) {
        EXPECT_GT(asrc.process(in.data(), frames, out.data(), frames + 32), 0);
    }
    EXPECT_NEAR(asrc.clockCorrectionPpm(), prev, 1e-6)
        << "procesar audio no mueve la aplicada";
}

TEST(RouteAAsrcClockSlew531, RampaConvergeSinSobrepasar) {
    RouteAAsrc asrc;
    asrc.setClockCorrectionPpm(2.0);
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 2.0, 1e-6);
    asrc.setClockCorrectionPpm(-2.0);
    EXPECT_NEAR(asrc.clockCorrectionPpm(), 2.0, 1e-3)
        << "pedir −2.0 no salta la aplicada desde +2.0";
    // Vaivén de 4 ppm a 1 ppm/s: ~4 s de reloj real. Se insiste con el
    // mismo pedido cada 200 ms hasta llegar (máx. 40 pasos = 8 s, por si
    // la CI va cargada; el tiempo solo puede sobrar, nunca faltar: con
    // más espera la rampa llega antes, no después).
    double prev = asrc.clockCorrectionPpm();
    int steps = 0;
    for (; steps < 40; ++steps) {
        if (prev <= -2.0 + 1e-6) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        asrc.setClockCorrectionPpm(-2.0);
        const double cur = asrc.clockCorrectionPpm();
        EXPECT_LE(cur, prev + 1e-9)
            << "la aplicada baja monótona (paso " << steps << ")";
        EXPECT_GE(cur, -2.0 - 1e-6)
            << "la aplicada nunca pasa del objetivo";
        prev = cur;
    }
    EXPECT_NEAR(asrc.clockCorrectionPpm(), -2.0, 1e-6)
        << "la rampa CONVERGE al valor pedido (" << steps << " pasos)";
    EXPECT_LE(steps, 40);
}

}  // namespace
