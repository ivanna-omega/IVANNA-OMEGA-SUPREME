// test_part1_audit.cpp — AUDITORÍA SUB-PARTE 1/3 (Núcleo DSP y Operadores).
// Tests de regresión de los hallazgos de la auditoría, escritos ANTES del
// arreglo para que fallen en main y pasen tras el fix (salvo el de ARMONÍA,
// que es caracterización de un comportamiento documentado y pasa en main).
//
//   E-CHAIN-1  pendiente de fundido de modo rancio en setControls().
//   E-CHAIN-2  fast-path neutro de Ruta B congela el fundido de modo.
//   E-DYN-1    upmixImmersivity: telemetría dice PULSO activo, el operador
//              no hace nada (el trabajo real es de ORBE).
//   E-TONAL-1  hueco de 64 ceros al enganchar ARMONÍA con bloques de 192
//              (caracterización: documenta el comportamiento, no lo cambia).
//   E-NAN-1    NaN envenena el detector de golpes del CUERPO RESONANTE.
//   E-NAN-2    SALA VIVA deja pasar el NaN de entrada (mezcla con dry crudo).
//   E-NAN-3    FusedChain::process(double) deja pasar NaN en neutro.
//   E-NP-2     cola de sala UPOLA y polo Laguerre fijos a 48 kHz.
//   E-NP-1     ganancia térmica con volterraMix = 0 (contrato del header:
//              "0 = identidad exacta").
//
// Estilo: gtest, como test_fused_chain.cpp / test_new_physics_consolidated.cpp.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_listener_room.hpp"
#include "../fused/fused_resonator.hpp"
#include "../fused/fused_tonal.hpp"
#include "../fused/new_physics_engine.hpp"
#include "../fused/np483_defaults.hpp"

using namespace ivanna::fused;
using namespace ivanna::newphys;

namespace {

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;

std::vector<double> toneD(std::size_t n, double amp = 0.7071, double freq = 1000.0) {
    std::vector<double> v(n);
    for (std::size_t i = 0; i < n; ++i)
        v[i] = amp * std::sin(2.0 * kPi * freq * static_cast<double>(i) / kFs);
    return v;
}

std::vector<float> toneF(int n, double amp, double freq, double sr = kFs) {
    std::vector<float> v(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        v[static_cast<std::size_t>(i)] =
            static_cast<float>(amp * std::sin(2.0 * kPi * freq * i / sr));
    return v;
}

bool allFiniteD(const std::vector<double>& v) {
    for (double x : v)
        if (!std::isfinite(x)) return false;
    return true;
}

double rmsF(const std::vector<float>& v, int first, int last) {
    double s = 0.0;
    for (int i = first; i < last; ++i) {
        const double x = v[static_cast<std::size_t>(i)];
        s += x * x;
    }
    return std::sqrt(s / static_cast<double>(last - first));
}

FusedControls engagedControls() {
    FusedControls c;
    c.spatial.amount = 1.0f;
    c.spatial.azimuthDeg = 30.0f;
    c.spatial.distanceM = 1.0f;
    c.spatial.hrtfWet = 0.5f;
    c.field.amount = 0.5f;
    c.field.omniAmount = 0.5f;
    c.field.phiAmount = 0.5f;
    c.listenerRoom.roomWet = 0.22f;
    c.transducer.correction = 1.0f;
    c.tonal.curve = 1;
    c.tonal.lowDb = 2.0f;
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compThresholdDb = -12.0f;
    c.dynamics.safety = 1.0f;
    c.brain.mode = 0;  // AUTO
    c.brain.adaptation = 1.0f;
    c.clamp();
    return c;
}

NewPhysicsControls e4Controls(float volterraMix) {
    NewPhysicsControls c;
    c.amount = 1.0f;
    c.eqClass = EquipmentClass::HOME_STEREO_E4;
    c.volterraMix = volterraMix;
    c.splEstimateDb = 85.0f;
    return c;
}

// Controles neutros para el motor Φ (solo la cola de sala / Volterra
// actúan; el resto de pilares en 0).
NewPhysicsControls npNeutralControls() {
    NewPhysicsControls c;
    c.amount = 1.0f;
    c.lgnPinnaMix = 0.0f;
    c.brightSpotDamp = 0.0f;
    c.torsoEchoMix = 0.0f;
    c.omegaSignatureMix = 0.0f;
    c.crosstalkCompMix = 0.0f;
    c.eqClass = EquipmentClass::HEADPHONES_E1;
    return c;
}

}  // namespace

// ── E-CHAIN-1 ────────────────────────────────────────────────────────────────
// Un push inmediato (sin cambio de modo) debe invalidar el pendiente de
// fundido viejo: si no, al completarse el fundido process() aplica el modo
// RANCIO y revierte el modo recién aplicado.
TEST(Part1Chain, ModeFadeStalePendingInvalidated) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(engagedControls());  // HEADPHONES, enganchada.

    // Push 1: cambio de modo a SPEAKERS (enganchada) -> se DIFIERE.
    FusedControls spk = engagedControls();
    spk.spatial.mode = ivanna::OmegaOutputMode::SPEAKERS;
    chain.setControls(spk);

    // Push 2: mismo modo que el VIGENTE (HEADPHONES), otro parámetro ->
    // camino inmediato. El pendiente SPEAKERS queda rancio y NO debe
    // aplicarse jamás.
    FusedControls hp2 = engagedControls();
    hp2.tonal.lowDb = 4.0f;
    chain.setControls(hp2);

    // Drenar el fundido por completo (OUT 256 + IN 512 muestras).
    std::vector<double> l = toneD(8192), r = toneD(8192);
    chain.process(l.data(), r.data(), 8192);

    EXPECT_EQ(chain.controls().spatial.mode, ivanna::OmegaOutputMode::HEADPHONES)
        << "el pendiente SPEAKERS rancio revirtió el modo HEADPHONES";
    EXPECT_FLOAT_EQ(chain.controls().tonal.lowDb, 4.0f);
}

// ── E-CHAIN-2 ────────────────────────────────────────────────────────────────
// Con la cadena neutra, un cambio de modo a SPEAKERS enganchado se difiere
// (fundido OUT). Mientras el fundido esté pendiente, el fast-path neutro de
// Ruta B NO puede saltarse process(): si lo hace, el fundido nunca avanza
// y la cadena queda en passthrough neutro para siempre.
TEST(Part1Chain, NeutralFastPathBlockedWhileModeFadePending) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setNeutral();
    EXPECT_TRUE(chain.neutralFastPathOk()) << "neutro estable: fast-path OK";

    FusedControls c = engagedControls();
    c.spatial.mode = ivanna::OmegaOutputMode::SPEAKERS;
    chain.setControls(c);  // difiere: fundido OUT pendiente.
    EXPECT_FALSE(chain.neutralFastPathOk())
        << "con fundido de modo pendiente, el fast-path debe NO tomarse";

    std::vector<double> l = toneD(4096), r = toneD(4096);
    chain.process(l.data(), r.data(), 4096);
    EXPECT_EQ(chain.controls().spatial.mode, ivanna::OmegaOutputMode::SPEAKERS)
        << "el modo diferido debe terminar aplicándose al procesar";
    EXPECT_FALSE(chain.isNeutral());
}

// ── E-DYN-1 ─────────────────────────────────────────────────────────────────
// Solo dynamics.upmixImmersivity > 0: PULSO no toca el audio (audioNeutral),
// el upmix real lo hace ORBE vía el resolutor. La telemetría no debe
// atribuirle actividad a PULSO.
TEST(Part1Chain, PulseUpmixOnlyNotAudioActive) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setNeutral();
    FusedControls c = chain.controls();
    c.dynamics.upmixImmersivity = 0.5f;
    c.clamp();
    chain.setControls(c);

    std::vector<double> l = toneD(2048), r = toneD(2048);
    chain.process(l.data(), r.data(), 2048);

    EXPECT_FALSE(chain.telemetry().active[6])
        << "PULSO no procesa audio con solo upmixImmersivity (lo hace ORBE)";
    EXPECT_FALSE(chain.isNeutral())
        << "la cadena sigue siendo no neutra: el upmix sí engancha algo";
}

// ── E-TONAL-1 (caracterización, pasa en main) ───────────────────────────────
// ARMONÍA trabaja en bloques internos de 128. Con bloques de entrada de 192
// (HAL), el primer bloque emite ceros en [128,192) y la salida queda 64
// muestras retrasada de forma permanente. Comportamiento documentado en el
// código ("cebado inicial de ceros SOLO a la salida"); este test lo fija
// para que no crezca sin que nadie lo note. Si algún día se arregla, este
// test debe actualizarse (el hueco debe ir a 0).
TEST(Part1Tonal, EngageBlock192ShortfallBounded) {
    FusedTonal t;
    t.prepare(kFs);
    TonalControls c;
    c.curve = 1;  // Harman
    c.lowDb = 2.0f;
    t.setControls(c);

    std::vector<double> l(192, 0.5), r(192, 0.5);
    t.process(l.data(), r.data(), 192);
    int zeros = 0;
    for (int i = 128; i < 192; ++i)
        if (l[i] == 0.0) ++zeros;
    EXPECT_EQ(zeros, 64)
        << "hueco documentado del primer bloque de 192: 64 ceros en [128,192)";

    // Régimen permanente: 10 bloques más de DC; sin ceros y todo finito.
    for (int b = 0; b < 10; ++b) {
        std::fill(l.begin(), l.end(), 0.5);
        std::fill(r.begin(), r.end(), 0.5);
        t.process(l.data(), r.data(), 192);
    }
    for (int i = 0; i < 192; ++i) {
        EXPECT_TRUE(std::isfinite(l[i])) << "salida no finita en régimen, i=" << i;
        EXPECT_NE(l[i], 0.0) << "cero inesperado en régimen, i=" << i;
    }
}

// ── E-NAN-1 ─────────────────────────────────────────────────────────────────
// Un NaN de entrada envenena envSlow_ del detector de golpes para siempre
// (NaN nunca se recupera por la recurrencia). Tras el fix, el wrapper sanea
// la entrada: la salida del bloque NaN es finita y el detector sigue
// disparando con el siguiente transiente.
TEST(Part1Resonator, NanInputDoesNotKillStrikeDetector) {
    FusedResonator res;
    res.prepare(kFs);
    ResonatorControls c;
    c.amount = 1.0f;
    c.material = 1;  // membrana
    c.resonance = 0.5f;
    c.brightness = 0.5f;
    c.bodyHz = 120.0f;
    c.mix = 1.0f;
    res.setControls(c);

    // Estímulo que dispara el detector: 240 muestras a 1.0 tras silencio.
    auto burst = [&]() {
        std::vector<double> b(240, 1.0), br = b;
        res.process(b.data(), br.data(), 240);
        std::vector<double> s(512, 0.0), sr = s;
        res.process(s.data(), sr.data(), 512);
    };
    auto silence = [&](int samples) {
        std::vector<double> s(static_cast<std::size_t>(samples), 0.0), sr = s;
        for (int off = 0; off < samples; off += 128)
            res.process(s.data() + off, sr.data() + off, 128);
    };

    burst();
    EXPECT_TRUE(res.core().hasActiveTail()) << "el transiente debe disparar la cola";
    silence(96000);  // 2 s: la cola decae (T60 ~0.7 s) y el detector se asienta.
    EXPECT_FALSE(res.core().hasActiveTail());

    // Bloque NaN: la salida debe ser finita (el NaN no sale).
    std::vector<double> n(128, std::numeric_limits<double>::quiet_NaN()), nr = n;
    res.process(n.data(), nr.data(), 128);
    EXPECT_TRUE(allFiniteD(n)) << "el NaN de entrada salió por la salida";

    // El detector debe seguir vivo tras el NaN.
    silence(96000);
    burst();
    EXPECT_TRUE(res.core().hasActiveTail())
        << "el detector de golpes murió por el NaN (envSlow_ envenenado)";
}

// ── E-NAN-2 ─────────────────────────────────────────────────────────────────
// SALA VIVA mezcla la señal seca CRUDA en la salida: un NaN de entrada sale
// como NaN aunque los sub-motores saneen sus entradas.
TEST(Part1ListenerRoom, NanInputSanitized) {
    FusedListenerRoom room;
    room.prepare(kFs);
    ListenerRoomControls c;  // roomWet = 0.22 por defecto.
    room.setControls(c);

    std::vector<double> n(128, std::numeric_limits<double>::quiet_NaN()), nr = n;
    room.process(n.data(), nr.data(), 128);
    EXPECT_TRUE(allFiniteD(n)) << "el NaN de entrada salió por la salida de SALA VIVA";
    EXPECT_TRUE(allFiniteD(nr));

    // Tras el NaN, el tono pasa limpio.
    std::vector<double> l = toneD(512), r = toneD(512);
    room.process(l.data(), r.data(), 512);
    EXPECT_TRUE(allFiniteD(l));
    EXPECT_TRUE(allFiniteD(r));
}

// ── E-NAN-3 ─────────────────────────────────────────────────────────────────
// process(double) en neutro era passthrough bit-exacto también para NaN.
// processFloat ya lo sanea (NaN -> 0.0f); process(double) debe hacer lo mismo.
TEST(Part1Chain, DoubleProcessNanContainedInNeutral) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setNeutral();
    std::vector<double> n(512, std::numeric_limits<double>::quiet_NaN()), nr = n;
    chain.process(n.data(), nr.data(), 512);
    EXPECT_TRUE(allFiniteD(n)) << "NaN en neutro salió por process(double)";
    for (double x : n) EXPECT_EQ(x, 0.0) << "NaN en neutro debe salir como 0.0";

    // Enganchada: el cerebro ya sanea, pero el contrato es el mismo.
    chain.setControls(engagedControls());
    std::vector<double> m(512, std::numeric_limits<double>::quiet_NaN()), mr = m;
    chain.process(m.data(), mr.data(), 512);
    EXPECT_TRUE(allFiniteD(m));
    EXPECT_TRUE(allFiniteD(mr));
}

// ── E-NP-2a ─────────────────────────────────────────────────────────────────
// El polo Laguerre por defecto (0.9983, τ≈12.5 ms a 48 kHz) debe derivarse
// de la tasa vigente cuando el llamador no lo fija: a 192 kHz es 0.9995834.
// A 48 kHz sigue siendo EXACTAMENTE 0.9983 (PoleDefault517 lo exige bit-exacto).
TEST(Part1Np, PoleDefaultDerivedAt192k) {
    const float* tri = kNp483Tri21Approx;
    const float* c3 = kNp483C3Approx;
    NewPhysicsEngine eng192;
    eng192.prepare(192000.0f);
    eng192.setControls(e4Controls(1.0f));
    ASSERT_TRUE(eng192.loadKlippelH2H3(tri, tri, c3, c3,
                                        kNp483Alpha3Approx, kNp483Alpha3Approx));
    const float expected192 = std::exp(-1.0f / (0.0125f * 192000.0f));
    EXPECT_NEAR(eng192.lagPole(), expected192, 1e-6f)
        << "el polo por defecto debe derivarse de fs (τ=12.5 ms a 192 kHz)";

    NewPhysicsEngine eng48;
    eng48.prepare(48000.0f);
    eng48.setControls(e4Controls(1.0f));
    ASSERT_TRUE(eng48.loadKlippelH2H3(tri, tri, c3, c3,
                                       kNp483Alpha3Approx, kNp483Alpha3Approx));
    EXPECT_FLOAT_EQ(eng48.lagPole(), 0.9983f)
        << "a 48 kHz el default sigue siendo 0.9983 exacto";
}

// ── E-NP-2b ─────────────────────────────────────────────────────────────────
// La cola de sala UPOLA tenía 24 partes × 128 = 3072 taps (64 ms a 48 kHz,
// solo 16 ms a 192 kHz): una IR medida a 192 kHz se truncaba en silencio.
// El número de partes debe escalar con fs para conservar 64 ms de cola.
TEST(Part1Np, RoomTailSpanScalesWithRate) {
    auto neutral = []() {
        NewPhysicsControls c;
        c.amount = 1.0f;
        c.lgnPinnaMix = 0.0f;
        c.brightSpotDamp = 0.0f;
        c.torsoEchoMix = 0.0f;
        c.omegaSignatureMix = 0.0f;
        c.crosstalkCompMix = 0.0f;
        c.eqClass = EquipmentClass::HEADPHONES_E1;
        return c;
    };
    auto impulse = [](int n) {
        std::vector<float> x(static_cast<std::size_t>(n), 0.0f);
        x[0] = 1.0f;
        return x;
    };

    // 192 kHz: delta en el tap 6000 (~31 ms). Con 24 partes fijas se pierde.
    {
        const int totalLen = 128 + 96 * 128;  // 12416 taps.
        std::vector<float> ll(static_cast<std::size_t>(totalLen), 0.0f),
            lr(static_cast<std::size_t>(totalLen), 0.0f),
            rl(static_cast<std::size_t>(totalLen), 0.0f),
            rr(static_cast<std::size_t>(totalLen), 0.0f);
        ll[6000] = 1.0f;
        NewPhysicsEngine eng, eng0;
        eng.prepare(192000.0f);
        eng.setControls(neutral());
        eng0.prepare(192000.0f);
        eng0.setControls(neutral());
        ASSERT_TRUE(eng.loadMeasuredRoomMimoTail(ll.data(), lr.data(), rl.data(),
                                                 rr.data(), totalLen, 1.0f));
        EXPECT_TRUE(eng.roomTailActive());
        auto L1 = impulse(16384), R1 = impulse(16384);
        auto L0 = impulse(16384), R0 = impulse(16384);
        eng.process(L1.data(), R1.data(), 16384);
        eng0.process(L0.data(), R0.data(), 16384);
        // El eco sale 512 muestras más tarde que el tap: el WOLA 512
        // retrasa la señal wet (dryDelay = 512) y la cola se suma sobre
        // el hop wet. Tap 6000 -> eco ~6512.
        float peakDiff = 0.0f;
        for (int i = 6300; i < 6900; ++i)
            peakDiff = std::max(peakDiff, std::abs(L1[static_cast<std::size_t>(i)] -
                                                   L0[static_cast<std::size_t>(i)]));
        EXPECT_GT(peakDiff, 1e-5f)
            << "el eco del tap 6000 (~31 ms) debe existir a 192 kHz";
        EXPECT_TRUE(std::isfinite(peakDiff));
    }

    // Control a 48 kHz: delta en el tap 2000 (~42 ms), como
    // RoomTailLoadAndReject; el comportamiento a 48 kHz no cambia.
    {
        const int totalLen = 3200;
        std::vector<float> ll(static_cast<std::size_t>(totalLen), 0.0f),
            lr(static_cast<std::size_t>(totalLen), 0.0f),
            rl(static_cast<std::size_t>(totalLen), 0.0f),
            rr(static_cast<std::size_t>(totalLen), 0.0f);
        ll[2000] = 1.0f;
        NewPhysicsEngine eng, eng0;
        eng.prepare(48000.0f);
        eng.setControls(neutral());
        eng0.prepare(48000.0f);
        eng0.setControls(neutral());
        ASSERT_TRUE(eng.loadMeasuredRoomMimoTail(ll.data(), lr.data(), rl.data(),
                                                 rr.data(), totalLen, 1.0f));
        auto L1 = impulse(8192), R1 = impulse(8192);
        auto L0 = impulse(8192), R0 = impulse(8192);
        eng.process(L1.data(), R1.data(), 8192);
        eng0.process(L0.data(), R0.data(), 8192);
        // Tap 2000 -> eco ~2512 (2000 + latencia WOLA 512).
        float peakDiff = 0.0f;
        for (int i = 2300; i < 2800; ++i)
            peakDiff = std::max(peakDiff, std::abs(L1[static_cast<std::size_t>(i)] -
                                                   L0[static_cast<std::size_t>(i)]));
        EXPECT_GT(peakDiff, 1e-5f) << "el eco del tap 2000 debe existir a 48 kHz";
    }
}

// ── E-NP-1 ─────────────────────────────────────────────────────────────────
// El header promete volterraMix = 0 -> "identidad exacta". Pero con kernel
// cargado y clase de altavoz, la ganancia térmica seguía multiplicando la
// señal (hasta +1.41 dB) aunque el slider estuviera en 0: un tono fijo
// deriva en RMS mientras la bobina se calienta. Con el fix, el RMS de un
// tono estacionario no deriva (la bobina sigue calentándose — el estado
// térmico se conserva — pero no se APLICA con mix 0).
TEST(Part1Np, ThermalGainOffWithMixZero) {
    const float* tri = kNp483Tri21Approx;
    const float* c3 = kNp483C3Approx;
    NewPhysicsEngine eng;
    eng.prepare(48000.0f);
    eng.setControls(e4Controls(0.0f));  // volterraMix = 0.
    ASSERT_TRUE(eng.loadKlippelH2H3(tri, tri, c3, c3,
                                     kNp483Alpha3Approx, kNp483Alpha3Approx));

    // 2 s de tono 1 kHz a 0.7. La bobina se calienta de verdad (sanity).
    auto L = toneF(96000, 0.7, 1000.0), R = toneF(96000, 0.7, 1000.0);
    eng.process(L.data(), R.data(), 96000);
    EXPECT_GT(eng.coilTempCL(), 26.0f)
        << "la bobina debe haberse calentado (si no, el test es vacuo)";

    // Ventanas en régimen permanente: con mix 0 no debe haber deriva.
    const double early = rmsF(L, 48000, 52800);
    const double late = rmsF(L, 91200, 96000);
    EXPECT_GT(early, 0.1) << "el tono debe salir con nivel";
    EXPECT_NEAR(late / early, 1.0, 0.001)
        << "con volterraMix=0 la ganancia térmica no debe colorear la señal";
}

// ── F-01 ────────────────────────────────────────────────────────────────────
// FusedChain::prepare() aceptaba +inf y tasas absurdas (solo exigía > 0.0).
// Con +inf el wet ramp se congela (step 0) y chainTime_ no avanza;
// con 1e9 la rampa de 30 ms tardaría 30M de muestras. Todas deben caer
// a 48000: la salida con tono debe ser bit-idéntica a prepare(48000).
TEST(Part1Chain, PrepareRejectsAbsurdRates) {
    auto run = [](double sr) {
        FusedChain chain;
        chain.prepare(sr);
        chain.setControls(engagedControls());
        std::vector<double> l = toneD(8192), r = toneD(8192);
        chain.process(l.data(), r.data(), 8192);
        return l;
    };
    // Calentamiento: la PRIMERA cadena del proceso difiere ~2.4e-09 de
    // las siguientes (init perezoso de un único uso: HRTF/twin); sin él,
    // la referencia sería el outlier y el test mediría ese efecto, no
    // la guarda de tasa.
    (void)run(48000.0);
    const std::vector<double> ref = run(48000.0);
    // OBSERVACIÓN (auditoría 2026-12-10): la cadena NO es bit-determinista
    // entre instancias: dos run(48000.0) seguidos difieren ~8e-10 (-180 dB,
    // inaudible, bajo cualquier piso de medida; fuente no investigada —
    // sospecha: ruido/semilla en el cerebro o en el fallback HRTF).
    // Por eso la comparación es con tolerancia 1e-6 y no bit-exacta: la
    // guarda se verifica igual (sin ella, prepare(1e9) dejaría la rampa
    // de 30 ms en ~0.00027 tras 8192 muestras y la salida diferiría del
    // ref en ~0.01-0.5, siete órdenes por encima de la tolerancia).
    const std::vector<double> ref2 = run(48000.0);
    double jit = 0.0;
    for (std::size_t i = 0; i < ref.size(); ++i)
        jit = std::max(jit, std::abs(ref[i] - ref2[i]));
    EXPECT_LT(jit, 1e-6) << "jitter entre dos run(48000.0): " << jit;
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double bad : {inf, nan, 1e9, -48000.0, 0.0}) {
        const std::vector<double> out = run(bad);
        ASSERT_EQ(out.size(), ref.size());
        double maxDiff = 0.0;
        for (std::size_t i = 0; i < ref.size(); ++i) {
            const double d = std::abs(out[i] - ref[i]);
            if (std::isfinite(d)) maxDiff = std::max(maxDiff, d);
        }
        EXPECT_TRUE(allFiniteD(out)) << "prepare(" << bad << ") produjo no finitos";
        EXPECT_LT(maxDiff, 1e-6) << "prepare(" << bad << ") no cayó a 48000";
    }
}

// ── F-02 ────────────────────────────────────────────────────────────────────
// loadKlippelH2H3 no validaba el polo: con NaN, std::clamp devuelve NaN
// y el NaN se propaga a la salida por evalKlippelChannel. NaN debe
// tratarse como "sin polo especificado" (el default): 0.9983 exacto a
// 48 kHz, derivado de fs a otra tasa.
TEST(Part1Np, NanPoleFallsBackToDerived) {
    const float* tri = kNp483Tri21Approx;
    const float* c3 = kNp483C3Approx;
    const float nan = std::numeric_limits<float>::quiet_NaN();

    NewPhysicsEngine eng;
    eng.prepare(48000.0f);
    eng.setControls(e4Controls(1.0f));
    ASSERT_TRUE(eng.loadKlippelH2H3(tri, tri, c3, c3,
                                     kNp483Alpha3Approx, kNp483Alpha3Approx, nan));
    EXPECT_TRUE(std::isfinite(eng.lagPole())) << "el polo NaN contaminó lagPole_";
    EXPECT_FLOAT_EQ(eng.lagPole(), 0.9983f) << "a 48k el fallback es el default";

    NewPhysicsEngine eng192;
    eng192.prepare(192000.0f);
    eng192.setControls(e4Controls(1.0f));
    ASSERT_TRUE(eng192.loadKlippelH2H3(tri, tri, c3, c3,
                                        kNp483Alpha3Approx, kNp483Alpha3Approx, nan));
    EXPECT_NEAR(eng192.lagPole(), std::exp(-1.0f / (0.0125f * 192000.0f)), 1e-6f)
        << "a 192k el fallback deriva de fs";

    // El motor sigue procesando finito con el polo que era NaN.
    auto L = toneF(8192, 0.5, 1000.0), R = toneF(8192, 0.5, 1000.0);
    eng.process(L.data(), R.data(), 8192);
    for (float x : L) EXPECT_TRUE(std::isfinite(x));
    for (float x : R) EXPECT_TRUE(std::isfinite(x));
}

// ── F-03 ────────────────────────────────────────────────────────────────────
// loadMeasuredRoomMimoTail no validaba tailMix: con NaN, roomTailMix_
// quedaba en NaN y la mezcla de la cola (wetMix * ...) sacaba NaN por
// la salida. Debe caer a 0.0 (mismo patrón que setRoomTailMix): la cola
// se carga pero no suena, y la salida es idéntica a no tener cola.
TEST(Part1Np, NanTailMixFallsBackToZero) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const int totalLen = 3200;
    std::vector<float> ll(static_cast<std::size_t>(totalLen), 0.0f),
        lr(static_cast<std::size_t>(totalLen), 0.0f),
        rl(static_cast<std::size_t>(totalLen), 0.0f),
        rr(static_cast<std::size_t>(totalLen), 0.0f);
    ll[200] = 1.0f;
    NewPhysicsEngine eng, eng0;
    eng.prepare(48000.0f);
    eng.setControls(npNeutralControls());
    eng0.prepare(48000.0f);
    eng0.setControls(npNeutralControls());
    ASSERT_TRUE(eng.loadMeasuredRoomMimoTail(ll.data(), lr.data(), rl.data(),
                                             rr.data(), totalLen, nan));
    EXPECT_TRUE(eng.roomTailActive()) << "la cola debe cargarse aunque el mix sea NaN";

    auto impulse = [](int n) {
        std::vector<float> x(static_cast<std::size_t>(n), 0.0f);
        x[0] = 1.0f;
        return x;
    };
    auto L1 = impulse(8192), R1 = impulse(8192);
    auto L0 = impulse(8192), R0 = impulse(8192);
    eng.process(L1.data(), R1.data(), 8192);
    eng0.process(L0.data(), R0.data(), 8192);
    float peakDiff = 0.0f;
    for (int i = 0; i < 8192; ++i) {
        EXPECT_TRUE(std::isfinite(L1[static_cast<std::size_t>(i)]))
            << "el mix NaN sacó NaN por la salida, i=" << i;
        peakDiff = std::max(peakDiff, std::abs(L1[static_cast<std::size_t>(i)] -
                                               L0[static_cast<std::size_t>(i)]));
    }
    EXPECT_EQ(peakDiff, 0.0f) << "con mix NaN->0 la cola no debe sonar";
}

// ── F-04 ────────────────────────────────────────────────────────────────────
// prepareKlippelVolterra solo re-derivaba el polo con kernel Genezi;
// con kernel de wakeV3Organs (loadKlippelH2H3, el camino vivo), un
// re-prepare a otra tasa dejaba el polo viejo (τ 4× más corto a 192k).
// El polo debe preservar su τ al cambiar la tasa: el default canónico
// se re-deriva (12.5 ms) y un polo explícito se re-escala como
// P^(fs_vieja/fs_nueva).
TEST(Part1Np, PolePreservesTauAcrossReprepare) {
    const float* tri = kNp483Tri21Approx;
    const float* c3 = kNp483C3Approx;

    // Polo explícito 0.9 a 48k -> re-prepare a 192k: 0.9^0.25 = 0.9740.
    NewPhysicsEngine eng;
    eng.prepare(48000.0f);
    eng.setControls(e4Controls(1.0f));
    ASSERT_TRUE(eng.loadKlippelH2H3(tri, tri, c3, c3,
                                     kNp483Alpha3Approx, kNp483Alpha3Approx, 0.9f));
    EXPECT_FLOAT_EQ(eng.lagPole(), 0.9f);
    eng.prepare(192000.0f);
    EXPECT_NEAR(eng.lagPole(), std::pow(0.9f, 48000.0f / 192000.0f), 1e-6f)
        << "el polo explícito debe preservar su τ al cambiar fs";

    // Default 0.9983 a 48k -> re-prepare a 192k: deriva canónica 12.5 ms.
    NewPhysicsEngine eng2;
    eng2.prepare(48000.0f);
    eng2.setControls(e4Controls(1.0f));
    ASSERT_TRUE(eng2.loadKlippelH2H3(tri, tri, c3, c3,
                                      kNp483Alpha3Approx, kNp483Alpha3Approx));
    EXPECT_FLOAT_EQ(eng2.lagPole(), 0.9983f);
    eng2.prepare(192000.0f);
    EXPECT_NEAR(eng2.lagPole(), std::exp(-1.0f / (0.0125f * 192000.0f)), 1e-6f)
        << "el default debe re-derivarse a 192k";
}
