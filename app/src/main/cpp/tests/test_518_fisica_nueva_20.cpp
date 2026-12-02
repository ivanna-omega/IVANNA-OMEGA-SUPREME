// test_518_fisica_nueva_20.cpp — VÍA 1, 518: auditoría de la física nueva en 2.0+.
//
// Arnés de medición host (C++) sobre la cadena REAL (FusedChain, núcleo
// compartido Ruta A/B). Solo 2.0+ (GENEZI/SPEAKERS, sala 4.0×7.0 m, escucha
// a 3 m); NADA de audífonos (orden de Esse 2026-12-01: no se audita ni se
// toca). NO lee el snapshot (ABI v18 colisionada; v19 la reconcilia el
// coordinador de telemetría en feature/518): los controles se construyen
// directamente como FusedControls.
//
// Configuraciones medidas (GENEZI = botón "Fusión · Genezi", Ruta A con
// DAC USB JieLi → Genezi; SPEAKERS = bocina plana):
//   NEUTRAL        — setNeutral() (referencia bypass, debe ser bit-exacta)
//   GENEZI_ATR     — defaults ATREVIDA 502 en GENEZI, trim 0
//   GENEZI_ATR_T   — idem + trim P8 +14.652 dB (tabla GENEZI all-1.0)
//   GENEZI_LIVE    — ORBE 0.528 / HOLOS 0.364 (re-empuje vivo de la app,
//                    Ruta B, ver AGENTS.md), trim 0
//   GENEZI_LIVE_T  — idem + trim +14.652 dB
//   SPEAKERS_ATR   — defaults ATREVIDA en SPEAKERS, trim 0
// Ablaciones desde GENEZI_ATR (un operador a la vez a neutro): NO_SPATIAL,
// NO_FIELD, NO_OMNI, NO_PHI, NO_ROOM, NO_TONAL, NO_BRAIN, NO_SAFETY,
// NO_APEX, NO_TOMEGA; y el qué-pasaría-si XTC_ON (xtcEnabled=true).
//
// Métricas por configuración:
//   THD+N @100/1k/8k Hz (−3 dBFS, estéreo), IMD SMPTE, ganancia neta dB,
//   ganancia por banda 40 Hz–16 kHz (multitono 1/3 octava, vs bypass),
//   ILD codificado vs percibido con diafonía de sala κ=0.3 (Ψ Ec. 7,
//   techo D_max(0.3) ≈ 10.5 dB), rizado AM 375 Hz (picos locales de seno
//   1 kHz, método AGENTS.md), integridad mono (L==R → |L−R|), crest factor
//   y techo (±0.9885531) con señal tipo música, latencia (impulso),
//   CPU host (×RT; el G85 es mucho más lento: el dato de dispositivo es
//   el sondeo 2026-11-12: DSP total 9.6–10.9 ms vs presupuesto 6.67 ms).
//
// Estos tests MIDEN e imprimen; solo fallan por invariantes de seguridad
// (NaN/Inf, neutro no bit-exacto). Los veredictos van en
// AUDITORIA-FISICA-NUEVA.md. Los gates magistrales (que deben pasar tras
// las correcciones) viven en test_518_gates_20.cpp (pendiente de los fixes).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <complex>
#include <cstdint>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "ivanna_measure.hpp"

using namespace ivanna::fused;
using namespace ivanna::measure;

namespace {

constexpr double kFs = 48000.0;
constexpr double kCeil = 0.9885531;  // techo duro −0.1 dBFS (APEX)
constexpr double kKappaGenezi = 0.3; // diafonía de sala estéreo (Ψ Ec. 7)

// ── Generadores ──────────────────────────────────────────────────────────
void fillToneD(std::vector<double>& v, double freq, double amp, double phase0 = 0.0) {
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = amp * std::sin(2.0 * kPi * freq * static_cast<double>(i) / kFs + phase0);
}

// Multitono determinista: componentes a 1/3 de octava, fases pseudo-aleatorias
// con semilla fija, pico normalizado a peakAmp.
const std::vector<double>& bandFreqs() {
    static const std::vector<double> f = {
        40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800,
        1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000,
        12500, 16000};
    return f;
}
void fillMultitone(std::vector<double>& v, double peakAmp) {
    const auto& f = bandFreqs();
    std::vector<double> ph(f.size());
    for (std::size_t k = 0; k < f.size(); ++k) {
        const double s = std::sin(static_cast<double>(k + 1) * 12.9898) * 43758.5453;
        ph[k] = 2.0 * kPi * (s - std::floor(s));
    }
    double pk = 0.0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        double s = 0.0;
        for (std::size_t k = 0; k < f.size(); ++k)
            s += std::sin(2.0 * kPi * f[k] * static_cast<double>(i) / kFs + ph[k]);
        v[i] = s;
        pk = std::max(pk, std::fabs(s));
    }
    const double g = peakAmp / pk;
    for (auto& x : v) x *= g;
}

// Señal tipo música: 12 senos log-espaciados con AM lenta (0.5 Hz, 30%),
// estéreo levemente descorrelacionado (fases de R desplazadas).
void fillMusicLike(std::vector<double>& l, std::vector<double>& r, double peakAmp) {
    const double freqs[12] = {60, 110, 180, 300, 500, 800, 1300, 2100, 3400, 5500, 8000, 12000};
    double pk = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        const double t = static_cast<double>(i) / kFs;
        const double am = 1.0 + 0.3 * std::sin(2.0 * kPi * 0.5 * t);
        double sl = 0.0, sr = 0.0;
        for (int k = 0; k < 12; ++k) {
            const double ph = 0.7 * k + 0.31 * k * k;
            sl += std::sin(2.0 * kPi * freqs[k] * t + ph) / (1.0 + 0.15 * k);
            sr += std::sin(2.0 * kPi * freqs[k] * t + ph + 0.9) / (1.0 + 0.15 * k);
        }
        l[i] = sl * am;
        r[i] = sr * am;
        pk = std::max({pk, std::fabs(l[i]), std::fabs(r[i])});
    }
    const double g = peakAmp / pk;
    for (std::size_t i = 0; i < l.size(); ++i) { l[i] *= g; r[i] *= g; }
}

// ── Medición ─────────────────────────────────────────────────────────────
// Ajuste cos/seno en doble precisión (como project() pero sin pasar por float).
void projectD(const double* x, std::size_t n, double f, double& a, double& b) {
    double sa = 0.0, sb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double ph = 2.0 * kPi * f * static_cast<double>(i) / kFs;
        sa += x[i] * std::cos(ph);
        sb += x[i] * std::sin(ph);
    }
    a = 2.0 * sa / static_cast<double>(n);
    b = 2.0 * sb / static_cast<double>(n);
}
inline double ampAt(const double* x, std::size_t n, double f) {
    double a, b;
    projectD(x, n, f, a, b);
    return std::sqrt(a * a + b * b);
}
inline std::complex<double> phasorAt(const double* x, std::size_t n, double f) {
    double a, b;
    projectD(x, n, f, a, b);
    return {a, b};
}

struct RunOut {
    std::vector<double> l, r;
    double wallSec = 0.0;  // tiempo de process() (última llamada)
    bool finite = true;
    double peak = 0.0;
    long ceilHits = 0;  // muestras |x| >= techo
};

// Corre la cadena sobre inL/inR (3 s: 1 s de asentamiento + 2 s de señal;
// la ventana de medida es el último 1 s). Devuelve la salida completa.
RunOut runChain(FusedChain& chain, const std::vector<double>& inL,
                const std::vector<double>& inR) {
    RunOut o;
    o.l = inL;
    o.r = inR;
    const auto t0 = std::chrono::steady_clock::now();
    chain.process(o.l.data(), o.r.data(), static_cast<int>(o.l.size()));
    const auto t1 = std::chrono::steady_clock::now();
    o.wallSec = std::chrono::duration<double>(t1 - t0).count();
    o.finite = true;
    for (std::size_t i = 0; i < o.l.size(); ++i) {
        if (!std::isfinite(o.l[i]) || !std::isfinite(o.r[i])) o.finite = false;
        o.peak = std::max({o.peak, std::fabs(o.l[i]), std::fabs(o.r[i])});
        if (std::fabs(o.l[i]) >= kCeil || std::fabs(o.r[i]) >= kCeil) ++o.ceilHits;
    }
    return o;
}

// Ventana de medida: último segundo (48000 muestras).
constexpr std::size_t kWin = 48000;

void printHeader() {
    std::printf("\n=== 518 FISICA NUEVA 2.0+ — MEDICION HOST (FusedChain real, fs=48k) ===\n");
    std::printf("Sala ref: Genezi 2.0+sub, 4.0x7.0 m, escucha 3 m. Kappa sala k=0.3, Dmax=%.2f dB. Techo %.7f.\n",
                -20.0 * std::log10(kKappaGenezi), kCeil);
}

// ── Configuraciones ──────────────────────────────────────────────────────
FusedControls cfgGeneziAtrevida() {
    FusedControls c;  // defaults = ATREVIDA 502
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.mode = ivanna::OmegaOutputMode::GENEZI;
    c.clamp();
    return c;
}
FusedControls cfgSpeakersAtrevida() {
    FusedControls c;
    c.spatial.mode = ivanna::OmegaOutputMode::SPEAKERS;
    c.field.mode = ivanna::OmegaOutputMode::SPEAKERS;
    c.clamp();
    return c;
}
FusedControls cfgGeneziLive() {
    FusedControls c = cfgGeneziAtrevida();
    c.spatial.amount = 0.528f;  // re-empuje vivo de la app (Ruta B)
    c.field.amount = 0.364f;
    c.clamp();
    return c;
}

// ── Tests de medición ────────────────────────────────────────────────────

// 1) Tono 1 kHz −3 dBFS: THD+N, ganancia, ILD, rizado 375 Hz, mono.
TEST(Measure518, Tone1kHz) {
    printHeader();
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);

    auto measure = [&](const char* name, FusedControls c, bool apex = true, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setApexEnabled(apex);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf en la salida";
        const double* L = o.l.data() + (n - kWin);
        const double* R = o.r.data() + (n - kWin);
        // THD+N (vía float, como ivanna_measure)
        std::vector<float> lf(kWin), rf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) { lf[i] = static_cast<float>(L[i]); rf[i] = static_cast<float>(R[i]); }
        const Thdn tL = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const Thdn tR = thdn(rf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const double gainDb = dB20(ampAt(L, kWin, 1000.0) / 0.7071);
        // Rizado AM 375 Hz: amplitudes de picos locales del seno 1 kHz.
        double pkMin = 1e9, pkMax = 0.0;
        for (std::size_t i = 1; i + 1 < kWin; ++i) {
            if (L[i] > L[i - 1] && L[i] >= L[i + 1]) { pkMin = std::min(pkMin, L[i]); pkMax = std::max(pkMax, L[i]); }
        }
        const double rippleDb = dB20(pkMax / std::max(pkMin, 1e-12));
        // Integridad mono: con L==R a la entrada, |L-R| debe ser ~0.
        double monoMax = 0.0;
        for (std::size_t i = 0; i < kWin; ++i) monoMax = std::max(monoMax, std::fabs(L[i] - R[i]));
        std::printf("[1kHz -3dBFS] %-16s THD+N L %7.2f dB  R %7.2f dB | ganancia %+6.2f dB | rizado375 %5.2f dB | monoMax %.2e | pico %.4f | techoHits %ld | xRT %.2f\n",
                    name, tL.thdnDb, tR.thdnDb, gainDb, rippleDb, monoMax, o.peak, o.ceilHits,
                    3.0 / o.wallSec);
    };

    FusedControls neutral;
    neutral.setNeutral();
    measure("NEUTRAL", neutral);
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls atrT = cfgGeneziAtrevida();
    atrT.tonal.trimDb = 14.652f;
    measure("GENEZI_ATR_T", atrT);
    measure("GENEZI_LIVE", cfgGeneziLive());
    FusedControls liveT = cfgGeneziLive();
    liveT.tonal.trimDb = 14.652f;
    measure("GENEZI_LIVE_T", liveT);
    measure("SPEAKERS_ATR", cfgSpeakersAtrevida());
    // Ablaciones desde GENEZI_ATR.
    FusedControls c = cfgGeneziAtrevida();
    c.spatial.amount = 0.0f; c.spatial.headTracking = false; c.spatial.hrtfWet = 0.0f; c.clamp();
    measure("ABL_NO_SPATIAL", c);
    c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("ABL_NO_FIELD", c);
    c = cfgGeneziAtrevida();
    c.field.omniAmount = 0.0f; c.clamp();
    measure("ABL_NO_OMNI", c);
    c = cfgGeneziAtrevida();
    c.field.phiAmount = 0.0f; c.clamp();
    measure("ABL_NO_PHI", c);
    c = cfgGeneziAtrevida();
    c.listenerRoom.roomWet = 0.0f; c.clamp();
    measure("ABL_NO_ROOM", c);
    c = cfgGeneziAtrevida();
    c.tonal.curve = 0; c.tonal.amount = 0.0f; c.tonal.loudnessComp = false; c.clamp();
    measure("ABL_NO_TONAL", c);
    c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();  // MANUAL -> adaptation 0
    measure("ABL_NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.dynamics.safety = 0.0f; c.clamp();
    measure("ABL_NO_SAFETY", c);
    measure("ABL_NO_APEX", cfgGeneziAtrevida(), false, true);
    measure("ABL_NO_TOMEGA", cfgGeneziAtrevida(), true, false);
    c = cfgGeneziAtrevida();
    c.spatial.xtcEnabled = true; c.clamp();
    measure("WHATIF_XTC_ON", c);
}

// 2) Tono 100 Hz y 8 kHz −3 dBFS: THD+N + ganancia (el guardián de armónicos
//    HOLOS se valida a 100 Hz; el margen a amount 1.0 era solo 1.5 dB).
TEST(Measure518, Tone100HzAnd8kHz) {
    std::printf("\n--- Tonos 100 Hz / 8 kHz (-3 dBFS) ---\n");
    for (double f0 : {100.0, 8000.0}) {
        const std::size_t n = 3 * 48000;
        std::vector<double> inL(n), inR(n);
        fillToneD(inL, f0, 0.7071);
        fillToneD(inR, f0, 0.7071);
        auto measure = [&](const char* name, FusedControls c) {
            FusedChain chain;
            chain.prepare(kFs);
            chain.setControls(c);
            RunOut o = runChain(chain, inL, inR);
            ASSERT_TRUE(o.finite) << name << " f=" << f0 << ": NaN/Inf";
            const double* L = o.l.data() + (n - kWin);
            std::vector<float> lf(kWin);
            for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
            const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, f0);
            const double gainDb = dB20(ampAt(L, kWin, f0) / 0.7071);
            std::printf("[%5.0f Hz] %-16s THD+N %7.2f dB | ganancia %+6.2f dB | pico %.4f | techoHits %ld\n",
                        f0, name, t.thdnDb, gainDb, o.peak, o.ceilHits);
        };
        FusedControls neutral;
        neutral.setNeutral();
        measure("NEUTRAL", neutral);
        measure("GENEZI_ATR", cfgGeneziAtrevida());
        FusedControls atrT = cfgGeneziAtrevida();
        atrT.tonal.trimDb = 14.652f;
        measure("GENEZI_ATR_T", atrT);
        measure("GENEZI_LIVE", cfgGeneziLive());
        FusedControls liveT = cfgGeneziLive();
        liveT.tonal.trimDb = 14.652f;
        measure("GENEZI_LIVE_T", liveT);
        measure("SPEAKERS_ATR", cfgSpeakersAtrevida());
        FusedControls c = cfgGeneziAtrevida();
        c.brain.mode = 1; c.clamp();
        measure("ABL_NO_BRAIN", c);
        c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
        measure("ABL_NO_FIELD", c);
    }
}

// 3) Ganancia por banda 40 Hz–16 kHz (multitono 1/3 octava, pico −3 dBFS):
//    la forma espectral de la pérdida (¿plana o con forma?) decide si el
//    trim plano P8 puede compensarla o si deja desequilibrio tonal.
TEST(Measure518, BandGain) {
    std::printf("\n--- Ganancia por banda (multitono, pico -3 dBFS), dB vs entrada ---\n");
    std::printf("%-16s", "config");
    for (double f : bandFreqs()) std::printf(" %6.0f", f);
    std::printf(" | media min max\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMultitone(inL, 0.7071);
    fillMultitone(inR, 0.7071);
    auto measure = [&](const char* name, FusedControls c, bool apex = true, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setApexEnabled(apex);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::printf("%-16s", name);
        double sum = 0.0, mn = 1e9, mx = -1e9;
        for (double f : bandFreqs()) {
            const double g = dB20(ampAt(L, kWin, f) / ampAt(inL.data() + (n - kWin), kWin, f));
            sum += g; mn = std::min(mn, g); mx = std::max(mx, g);
            std::printf(" %+6.2f", g);
        }
        std::printf(" | %+6.2f %+6.2f %+6.2f\n", sum / bandFreqs().size(), mn, mx);
    };
    FusedControls neutral;
    neutral.setNeutral();
    measure("NEUTRAL", neutral);
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls atrT = cfgGeneziAtrevida();
    atrT.tonal.trimDb = 14.652f;
    measure("GENEZI_ATR_T", atrT);
    measure("GENEZI_LIVE", cfgGeneziLive());
    FusedControls liveT = cfgGeneziLive();
    liveT.tonal.trimDb = 14.652f;
    measure("GENEZI_LIVE_T", liveT);
    measure("SPEAKERS_ATR", cfgSpeakersAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("ABL_NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("ABL_NO_FIELD", c);
    c = cfgGeneziAtrevida();
    c.spatial.amount = 0.0f; c.spatial.headTracking = false; c.spatial.hrtfWet = 0.0f; c.clamp();
    measure("ABL_NO_SPATIAL", c);
    c = cfgGeneziAtrevida();
    c.tonal.curve = 0; c.tonal.amount = 0.0f; c.tonal.loudnessComp = false; c.clamp();
    measure("ABL_NO_TONAL", c);
    measure("ABL_NO_APEX", cfgGeneziAtrevida(), false, true);
    measure("ABL_NO_TOMEGA", cfgGeneziAtrevida(), true, false);
}

// 4) ILD: la cadena codifica ILD de campo cercano (Ψ Ec. 2) para bocinas;
//    la sala (κ=0.3) lo vuelve a mezclar (Ψ Ec. 7). ¿Cuánto ILD intencionado
//    sobrevive a la escucha a 3 m? Techo D_max(0.3) ≈ 10.46 dB.
TEST(Measure518, IldThroughRoom) {
    std::printf("\n--- ILD 1 kHz: entrada -> cadena -> percibido (kappa=0.3) ---\n");
    std::printf("%-16s %8s %8s %8s %8s %8s\n", "config", "ILD_in", "ILD_out", "ILD_perc", "err_perc", "Dmax");
    const double dmax = -20.0 * std::log10(kKappaGenezi);
    for (double ildIn : {6.0, 12.0}) {
        const double aR = 0.7071 * std::pow(10.0, -ildIn / 20.0);
        const std::size_t n = 3 * 48000;
        std::vector<double> inL(n), inR(n);
        fillToneD(inL, 1000.0, 0.7071);
        fillToneD(inR, 1000.0, aR);
        auto measure = [&](const char* name, FusedControls c) {
            FusedChain chain;
            chain.prepare(kFs);
            chain.setControls(c);
            RunOut o = runChain(chain, inL, inR);
            ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
            const double* L = o.l.data() + (n - kWin);
            const double* R = o.r.data() + (n - kWin);
            const auto pL = phasorAt(L, kWin, 1000.0);
            const auto pR = phasorAt(R, kWin, 1000.0);
            const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
            // Diafonía de sala: L' = L + κR, R' = R + κL (fasores).
            const auto qL = pL + kKappaGenezi * pR;
            const auto qR = pR + kKappaGenezi * pL;
            const double ildPerc = dB20(std::abs(qL) / std::max(std::abs(qR), 1e-12));
            std::printf("%-16s %8.2f %8.2f %8.2f %8.2f %8.2f\n", name, ildIn, ildOut, ildPerc,
                        ildPerc - ildIn, dmax);
        };
        std::printf("  [ILD_in = %.0f dB]\n", ildIn);
        FusedControls neutral;
        neutral.setNeutral();
        measure("NEUTRAL", neutral);
        measure("GENEZI_ATR", cfgGeneziAtrevida());
        measure("GENEZI_LIVE", cfgGeneziLive());
        measure("SPEAKERS_ATR", cfgSpeakersAtrevida());
        FusedControls c = cfgGeneziAtrevida();
        c.spatial.xtcEnabled = true; c.clamp();
        measure("WHATIF_XTC_ON", c);
    }
}

// 5) Señal tipo música: LUFS, crest factor, pico, techo, IMD SMPTE.
TEST(Measure518, MusicLike) {
    std::printf("\n--- Musica-like (12 senos + AM 0.5 Hz, pico -3 dBFS) ---\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMusicLike(inL, inR, 0.7071);
    auto measure = [&](const char* name, FusedControls c, bool apex = true, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setApexEnabled(apex);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const double* R = o.r.data() + (n - kWin);
        std::vector<float> lf(kWin), rf(kWin), li(kWin), ri(kWin);
        for (std::size_t i = 0; i < kWin; ++i) {
            lf[i] = static_cast<float>(L[i]); rf[i] = static_cast<float>(R[i]);
            li[i] = static_cast<float>(inL[n - kWin + i]); ri[i] = static_cast<float>(inR[n - kWin + i]);
        }
        const double lufsOut = lufsIntegrated(lf.data(), rf.data(), static_cast<int>(kWin));
        const double lufsIn = lufsIntegrated(li.data(), ri.data(), static_cast<int>(kWin));
        const double imd = imdSmpteDb(lf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
        auto crest = [](const double* x, std::size_t m) {
            double s = 0.0, pk = 0.0;
            for (std::size_t i = 0; i < m; ++i) { s += x[i] * x[i]; pk = std::max(pk, std::fabs(x[i])); }
            return dB20(pk / std::sqrt(s / m));
        };
        std::printf("[musica] %-16s LUFS %+6.2f -> %+6.2f (d %+5.2f) | crest %+5.2f -> %+5.2f dB | IMD %7.2f dB | pico %.4f | techoHits %ld | xRT %.2f\n",
                    name, lufsIn, lufsOut, lufsOut - lufsIn,
                    crest(inL.data() + (n - kWin), kWin), crest(L, kWin),
                    imd, o.peak, o.ceilHits, 3.0 / o.wallSec);
    };
    FusedControls neutral;
    neutral.setNeutral();
    measure("NEUTRAL", neutral);
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls atrT = cfgGeneziAtrevida();
    atrT.tonal.trimDb = 14.652f;
    measure("GENEZI_ATR_T", atrT);
    measure("GENEZI_LIVE", cfgGeneziLive());
    FusedControls liveT = cfgGeneziLive();
    liveT.tonal.trimDb = 14.652f;
    measure("GENEZI_LIVE_T", liveT);
    measure("SPEAKERS_ATR", cfgSpeakersAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("ABL_NO_BRAIN", c);
    measure("ABL_NO_APEX", cfgGeneziAtrevida(), false, true);
    measure("ABL_NO_TOMEGA", cfgGeneziAtrevida(), true, false);
}

// 6) Latencia (impulso) + CPU por hop de 128 (presupuesto 6.67 ms; el dato
//    de dispositivo 2026-11-12 era DSP total 9.6–10.9 ms con xruns).
TEST(Measure518, LatencyAndCpu) {
    std::printf("\n--- Latencia y CPU ---\n");
    const std::size_t n = 9600;
    std::vector<double> inL(n, 0.0), inR(n, 0.0);
    inL[4800] = 1.0;
    inR[4800] = 1.0;
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        std::size_t first = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (std::fabs(o.l[i]) > 1e-6 || std::fabs(o.r[i]) > 1e-6) { first = i; break; }
        }
        const double latMs = 1000.0 * static_cast<double>(static_cast<long>(first) - 4800) / kFs;
        // CPU: 2 s en hops de 128 (camino caliente real).
        FusedChain ch2;
        ch2.prepare(kFs);
        ch2.setControls(c);
        std::vector<double> bl(128, 0.5), br(128, 0.5);
        fillToneD(bl, 1000.0, 0.5);
        fillToneD(br, 1000.0, 0.5);
        const auto t0 = std::chrono::steady_clock::now();
        const int hops = (2 * 48000) / 128;
        for (int h = 0; h < hops; ++h) ch2.process(bl.data(), br.data(), 128);
        const auto t1 = std::chrono::steady_clock::now();
        const double wall = std::chrono::duration<double>(t1 - t0).count();
        const double msPerHop = 1000.0 * wall / hops;
        std::printf("[cpu] %-16s latencia %+7.2f ms (%ld muestras) | %.3f ms/hop (presupuesto 2.67 ms) | xRT %.2f\n",
                    name, latMs, static_cast<long>(first) - 4800, msPerHop, 2.0 / wall);
    };
    FusedControls neutral;
    neutral.setNeutral();
    measure("NEUTRAL", neutral);
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    measure("GENEZI_LIVE", cfgGeneziLive());
    measure("SPEAKERS_ATR", cfgSpeakersAtrevida());
}

// 7) Nivel alto (0 dBFS): ¿el trim P8 +14.652 dB empuja transitorios al techo?
TEST(Measure518, FullScaleMusic) {
    std::printf("\n--- Musica-like a 0 dBFS de pico (prueba de techo) ---\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMusicLike(inL, inR, 1.0);
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        std::printf("[0dBFS] %-16s pico %.4f | techoHits %ld / %zu (%.3f%%) | xRT %.2f\n",
                    name, o.peak, o.ceilHits, o.l.size(),
                    100.0 * static_cast<double>(o.ceilHits) / static_cast<double>(o.l.size()),
                    3.0 / o.wallSec);
    };
    FusedControls neutral;
    neutral.setNeutral();
    measure("NEUTRAL", neutral);
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls atrT = cfgGeneziAtrevida();
    atrT.tonal.trimDb = 14.652f;
    measure("GENEZI_ATR_T", atrT);
    measure("GENEZI_LIVE_T", [&] { FusedControls c = cfgGeneziLive(); c.tonal.trimDb = 14.652f; return c; }());
}

}  // namespace
