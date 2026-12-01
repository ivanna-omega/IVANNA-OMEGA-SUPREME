// test_518_fisica_nueva_20b.cpp — VÍA 1, 518: segunda ronda de medición 2.0+.
//
// Profundiza la primera ronda (test_518_fisica_nueva_20.cpp):
//  1) Ganancia por banda con UN SOLO operador enganchado (resto neutro):
//     atribución limpia de la forma espectral (montaña rusa de 28 dB).
//  2) Ablaciones combinadas: piso residual de THD+N sin NEURO ni FIELD.
//  3) ILD con ablaciones: quién colapsa la imagen estéreo.
//  4) Espectro del residuo @1 kHz: armónicos (2f..5f) vs bandas laterales
//     (f±375, f±750): no-linealidad vs modulación temporal.
//  5) IMD SMPTE correcta: bitono 60 Hz + 7 kHz (4:1), bandas a 7k±k·60.
//  6) Barrido de trim P8 (0/+6/+10/+14.652): dónde empieza el clipping.
//  7) Retardo de grupo por fase del fasor @1 kHz (la latencia por impulso
//     solo ve el feedthrough seco de 2 muestras).
//  8) roomSizeM=7.0 (la sala real de Esse) vs default 5.0.
// Solo 2.0+ (GENEZI/SPEAKERS). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf o neutro no bit-exacto.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "ivanna_measure.hpp"

using namespace ivanna::fused;
using namespace ivanna::measure;

namespace {

constexpr double kFs = 48000.0;
constexpr double kCeil = 0.9885531;
constexpr double kKappaGenezi = 0.3;
constexpr std::size_t kWin = 48000;  // último segundo

void fillToneD(std::vector<double>& v, double freq, double amp, double phase0 = 0.0) {
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = amp * std::sin(2.0 * kPi * freq * static_cast<double>(i) / kFs + phase0);
}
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

struct RunOut {
    std::vector<double> l, r;
    bool finite = true;
    double peak = 0.0;
    long ceilHits = 0;
};
RunOut runChain(FusedChain& chain, const std::vector<double>& inL,
                const std::vector<double>& inR) {
    RunOut o;
    o.l = inL;
    o.r = inR;
    chain.process(o.l.data(), o.r.data(), static_cast<int>(o.l.size()));
    for (std::size_t i = 0; i < o.l.size(); ++i) {
        if (!std::isfinite(o.l[i]) || !std::isfinite(o.r[i])) o.finite = false;
        o.peak = std::max({o.peak, std::fabs(o.l[i]), std::fabs(o.r[i])});
        if (std::fabs(o.l[i]) >= kCeil || std::fabs(o.r[i]) >= kCeil) ++o.ceilHits;
    }
    return o;
}

FusedControls cfgGeneziAtrevida() {
    FusedControls c;
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.mode = ivanna::OmegaOutputMode::GENEZI;
    c.clamp();
    return c;
}
FusedControls cfgNeutral() {
    FusedControls c;
    c.setNeutral();
    return c;
}
// Un solo operador enganchado (resto neutro) en GENEZI.
FusedControls cfgSolo(int op) {  // 0 spatial, 1 field, 2 room, 3 transducer, 4 tonal, 5 dynamics, 6 brain
    FusedControls base = cfgGeneziAtrevida();
    FusedControls n = cfgNeutral();
    n.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    n.field.mode = ivanna::OmegaOutputMode::GENEZI;
    switch (op) {
        case 0: n.spatial = base.spatial; break;
        case 1: n.field = base.field; break;
        case 2: n.listenerRoom = base.listenerRoom; break;
        case 3: n.transducer = base.transducer; break;
        case 4: n.tonal = base.tonal; break;
        case 5: n.dynamics = base.dynamics; break;
        case 6: n.brain = base.brain; break;
        default: break;
    }
    n.clamp();
    return n;
}

// 1) Ganancia por banda, un solo operador.
TEST(Measure518b, SoloOperatorBandGain) {
    std::printf("\n=== Ronda B1: ganancia por banda, UN SOLO operador (dB vs entrada) ===\n");
    std::printf("%-16s", "config");
    for (double f : bandFreqs()) std::printf(" %6.0f", f);
    std::printf(" | media min max\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMultitone(inL, 0.7071);
    fillMultitone(inR, 0.7071);
    const char* names[7] = {"SOLO_SPATIAL", "SOLO_FIELD", "SOLO_ROOM", "SOLO_TRANSD",
                            "SOLO_TONAL", "SOLO_DYN", "SOLO_BRAIN"};
    for (int op = 0; op < 7; ++op) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(cfgSolo(op));
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << names[op] << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::printf("%-16s", names[op]);
        double sum = 0.0, mn = 1e9, mx = -1e9;
        for (double f : bandFreqs()) {
            const double g = dB20(ampAt(L, kWin, f) / ampAt(inL.data() + (n - kWin), kWin, f));
            sum += g; mn = std::min(mn, g); mx = std::max(mx, g);
            std::printf(" %+6.2f", g);
        }
        std::printf(" | %+6.2f %+6.2f %+6.2f\n", sum / bandFreqs().size(), mn, mx);
    }
}

// 2) Ablaciones combinadas @1 kHz: piso residual.
TEST(Measure518b, CombinedAblations1kHz) {
    std::printf("\n=== Ronda B2: ablaciones combinadas @1 kHz -3 dBFS ===\n");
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
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const double gainDb = dB20(ampAt(L, kWin, 1000.0) / 0.7071);
        std::printf("[1kHz] %-24s THD+N %7.2f dB | ganancia %+6.2f dB | pico %.4f | techoHits %ld\n",
                    name, t.thdnDb, gainDb, o.peak, o.ceilHits);
    };
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_BRAIN+NO_FIELD", c);
    c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f;
    c.tonal.curve = 0; c.tonal.amount = 0.0f; c.tonal.loudnessComp = false; c.clamp();
    measure("NO_BRAIN+NO_FIELD+NO_TONAL", c);
    c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f;
    c.tonal.curve = 0; c.tonal.amount = 0.0f; c.tonal.loudnessComp = false;
    c.listenerRoom.roomWet = 0.0f; c.clamp();
    measure("NO_BRAIN+NO_FIELD+NO_TONAL+NO_ROOM", c);
    measure("NO_BRAIN+NO_FIELD+NO_TONAL+NO_ROOM+NO_TOMEGA",
            [&] { FusedControls d = cfgGeneziAtrevida();
                  d.brain.mode = 1; d.field.amount = 0.0f; d.field.phiAmount = 0.0f; d.field.omniAmount = 0.0f;
                  d.tonal.curve = 0; d.tonal.amount = 0.0f; d.tonal.loudnessComp = false;
                  d.listenerRoom.roomWet = 0.0f; d.clamp(); return d; }(), true, false);
    measure("SOLO_BRAIN", cfgSolo(6));
    measure("SOLO_FIELD", cfgSolo(1));
    measure("SOLO_TONAL", cfgSolo(4));
    measure("SOLO_ROOM", cfgSolo(2));
    measure("SOLO_TOMEGA_ONLY", cfgNeutral(), true, true);  // neutro + TΩ (puerta: !neutral -> no corre)
    // TΩ solo: neutro es neutral, así que TΩ no se engancha; usar solo-field+tomoff como contraste:
    measure("SOLO_FIELD_NO_TOMEGA", cfgSolo(1), true, false);
    measure("SOLO_BRAIN_NO_TOMEGA", cfgSolo(6), true, false);
}

// 3) ILD con ablaciones: quién colapsa la imagen.
TEST(Measure518b, IldAblations) {
    std::printf("\n=== Ronda B3: ILD 1 kHz con ablaciones (ILD_in 6 dB) ===\n");
    std::printf("%-24s %8s %8s %8s\n", "config", "ILD_in", "ILD_out", "ILD_perc");
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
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
        const auto qL = pL + kKappaGenezi * pR;
        const auto qR = pR + kKappaGenezi * pL;
        const double ildPerc = dB20(std::abs(qL) / std::max(std::abs(qR), 1e-12));
        std::printf("%-24s %8.2f %8.2f %8.2f\n", name, 6.0, ildOut, ildPerc);
    };
    measure("NEUTRAL", cfgNeutral());
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_FIELD", c);
    c = cfgGeneziAtrevida();
    c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_OMNI", c);
    c = cfgGeneziAtrevida();
    c.field.diffuse = 0.0f; c.clamp();
    measure("NO_DIFFUSE", c);
    c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.spatial.amount = 0.0f; c.spatial.headTracking = false; c.spatial.hrtfWet = 0.0f; c.clamp();
    measure("NO_SPATIAL", c);
    c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f;
    c.brain.mode = 1; c.clamp();
    measure("NO_FIELD+NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.spatial.xtcEnabled = true; c.clamp();
    measure("XTC_ON", c);
    c = cfgGeneziAtrevida();
    c.field.diffuse = 0.0f; c.spatial.xtcEnabled = true; c.clamp();
    measure("NO_DIFFUSE+XTC_ON", c);
}

// 4) Espectro del residuo @1 kHz: armónicos vs bandas laterales.
TEST(Measure518b, ResidualSpectrum1kHz) {
    std::printf("\n=== Ronda B4: residuo @1 kHz -3 dBFS (dB rel. a fundamental) ===\n");
    std::printf("%-24s %7s %7s %7s %7s %7s %7s %7s %7s\n", "config", "H2", "H3", "H4", "H5", "f-375", "f+375", "f-750", "f+750");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const double fund = ampAt(L, kWin, 1000.0);
        const double f[8] = {2000.0, 3000.0, 4000.0, 5000.0, 625.0, 1375.0, 250.0, 1750.0};
        std::printf("%-24s", name);
        for (double ff : f) std::printf(" %7.2f", dB20(ampAt(L, kWin, ff) / fund));
        std::printf("\n");
    };
    measure("NEUTRAL", cfgNeutral());
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls atrT = cfgGeneziAtrevida();
    atrT.tonal.trimDb = 14.652f;
    measure("GENEZI_ATR_T", atrT);
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_FIELD", c);
    c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_BRAIN+NO_FIELD", c);
}

// 5) IMD SMPTE correcta: bitono 60 Hz (0.8) + 7 kHz (0.2), pico -3 dBFS.
TEST(Measure518b, ImdSmpteProper) {
    std::printf("\n=== Ronda B5: IMD SMPTE (60 Hz + 7 kHz, 4:1) ===\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        inL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * t) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * t);
        inR[i] = inL[i];
    }
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const double imd = imdSmpteDb(lf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
        const double g60 = dB20(ampAt(L, kWin, 60.0) / 0.5657);
        const double g7k = dB20(ampAt(L, kWin, 7000.0) / 0.1414);
        std::printf("[SMPTE] %-16s IMD %7.2f dB | ganancia 60Hz %+6.2f dB | 7kHz %+6.2f dB | pico %.4f\n",
                    name, imd, g60, g7k, o.peak);
    };
    measure("NEUTRAL", cfgNeutral());
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls atrT = cfgGeneziAtrevida();
    atrT.tonal.trimDb = 14.652f;
    measure("GENEZI_ATR_T", atrT);
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_FIELD", c);
}

// 6) Barrido de trim P8 @1 kHz.
TEST(Measure518b, TrimSweep1kHz) {
    std::printf("\n=== Ronda B6: barrido de trim @1 kHz -3 dBFS ===\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    for (float trim : {0.0f, 6.0f, 10.0f, 12.0f, 14.652f}) {
        FusedControls c = cfgGeneziAtrevida();
        c.tonal.trimDb = trim;
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << "trim " << trim << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const double gainDb = dB20(ampAt(L, kWin, 1000.0) / 0.7071);
        std::printf("[trim] %+7.3f dB | THD+N %7.2f dB | ganancia %+6.2f dB | pico %.4f | techoHits %ld / %zu (%.2f%%)\n",
                    trim, t.thdnDb, gainDb, o.peak, o.ceilHits, o.l.size(),
                    100.0 * static_cast<double>(o.ceilHits) / static_cast<double>(o.l.size()));
    }
}

// 7) Retardo de grupo por fase @1 kHz + roomSizeM 7.0.
TEST(Measure518b, GroupDelayAndRoom7) {
    std::printf("\n=== Ronda B7: retardo de grupo (fase @1 kHz) y roomSizeM 7.0 ===\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const auto pOut = phasorAt(L, kWin, 1000.0);
        // La entrada en la misma ventana tiene fase 0 (seno desde t=0 del buffer
        // completo; la ventana empieza en muestra 96000 = 2 s exactos = fase 0).
        const double phaseOut = std::atan2(pOut.imag(), pOut.real());
        // seno: salida = A*sin(wt + phi) con phi = atan2(b,a)... projectD ajusta
        // a*cos + b*sin; la fase del seno es atan2(a,b). Retardo = -fase/(2*pi*f).
        const double phaseSin = std::atan2(pOut.real(), pOut.imag());
        double delaySamples = -phaseSin / (2.0 * kPi * 1000.0) * kFs;
        while (delaySamples < 0) delaySamples += 48.0;
        while (delaySamples >= 48.0) delaySamples -= 48.0;
        const double gainDb = dB20(ampAt(L, kWin, 1000.0) / 0.7071);
        std::printf("[fase] %-16s retardo %.1f muestras (%.2f ms, mod 48) | ganancia %+6.2f dB | fase %.3f rad\n",
                    name, delaySamples, delaySamples / 48.0, gainDb, phaseOut);
        (void)phaseOut;
    };
    measure("NEUTRAL", cfgNeutral());
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.listenerRoom.roomSizeM = 7.0f; c.clamp();
    measure("GENEZI_ROOM7", c);
    c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("NO_BRAIN", c);

    // Retardo por puerta AM: tono 1 kHz con puerta 0.5 s on / 0.5 s off;
    // el flanco de subida en t=1.0 s tarda D en aparecer a la salida
    // (envolvente RMS en ventanas de 5 ms, cruce al 50%).
    std::printf("--- retardo por puerta AM (flanco en t=1.0 s) ---\n");
    {
        const std::size_t m = 3 * 48000;
        std::vector<double> gL(m), gR(m);
        for (std::size_t i = 0; i < m; ++i) {
            const double gate = (static_cast<long>(i / 24000) % 2 == 0) ? 1.0 : 0.0;
            const double t = static_cast<double>(i) / kFs;
            gL[i] = 0.7071 * std::sin(2.0 * kPi * 1000.0 * t) * gate;
            gR[i] = gL[i];
        }
        auto gateDelay = [&](const char* name, FusedControls cc) {
            FusedChain chain;
            chain.prepare(kFs);
            chain.setControls(cc);
            RunOut o = runChain(chain, gL, gR);
            ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
            // Envolvente RMS por ventana de 240 muestras (5 ms).
            const std::size_t w = 240;
            std::vector<double> env(o.l.size() / w, 0.0);
            for (std::size_t k = 0; k < env.size(); ++k) {
                double s = 0.0;
                for (std::size_t i = 0; i < w; ++i) s += o.l[k * w + i] * o.l[k * w + i];
                env[k] = std::sqrt(s / w);
            }
            // Nivel estacionario: media de las ventanas 1.2–1.25 s (índices 240..249).
            double steady = 0.0;
            for (std::size_t k = 240; k < 250; ++k) steady += env[k];
            steady /= 10.0;
            // Primer cruce del 50% de steady después de t=1.0 s (ventana 200).
            double delayMs = -1.0;
            for (std::size_t k = 200; k < env.size(); ++k) {
                if (env[k] >= 0.5 * steady) { delayMs = (static_cast<double>(k) * w / kFs - 1.0) * 1000.0; break; }
            }
            std::printf("[puerta] %-16s retardo %.1f ms (steady RMS %.4f)\n", name, delayMs, steady);
        };
        gateDelay("NEUTRAL", cfgNeutral());
        gateDelay("GENEZI_ATR", cfgGeneziAtrevida());
        gateDelay("NO_BRAIN", [&] { FusedControls d = cfgGeneziAtrevida(); d.brain.mode = 1; d.clamp(); return d; }());
    }
}

}  // namespace
