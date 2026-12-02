// test_518_fisica_nueva_20d.cpp — VÍA 1, 518: cuarta ronda (tabla P8).
//
// Re-deriva la tabla nominal GENEZI tras los fixes F1/F2/F3:
//  D1) LOO @1 kHz −3 dBFS, trim 0: ALL7 + 7 leave-one-outs -> marginales
//      (marginal_i = ganancia(ALL7) − ganancia(ALL7 sin i)); la interacción
//      (ALL7 − Σ marginales) se atribuye a NEURO (precedente del repo).
//  D2) Bisección del trim que cierra ganancia neta 0.0 dB @1 kHz (tono) y
//      en música-like (LUFS): el trim de verdad para all-1.0.
//  D3) Sonda diffuse del núcleo HOLOS: ILD con diffuse 0 vs 0.85 en
//      HOLOS_CORE_SOLO (¿el sideDirect colapsa el ILD del núcleo?).
//  D4) Residuo @100 Hz (H2/H3/H4/H5): ¿qué genera la distorsión de graves?
//  D5) Barrido de trim en el PUNTO COMPILADO (roomWet=1.0, punch=1.0,
//      vía del compilador real): efectividad del trim, absorción de
//      PULSO y CAP DE PICO del trim aplicado (+5.149 dB, tabla 518-V1):
//      tono 1 kHz −3 dBFS y música-like a pico −3 dBFS no deben tocar
//      el techo (±0.9885531) — 0 muestras en la ventana de medida.
//      El conteo se da en corrida completa Y en ventana (último 1 s)
//      para distinguir un transitorio de enganche de un recorte en
//      régimen: lo que veta es la ventana.
// Solo 2.0+ (GENEZI). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf.
#include <algorithm>
#include <array>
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
constexpr std::size_t kWin = 48000;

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
double gain1kHz(const FusedControls& c) {
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    RunOut o = runChain(chain, inL, inR);
    EXPECT_TRUE(o.finite) << "NaN/Inf";
    return dB20(ampAt(o.l.data() + (n - kWin), kWin, 1000.0) / 0.7071);
}

// D1) LOO GENEZI @1 kHz.
TEST(Measure518d, P8LooGenezi) {
    std::printf("\n=== Ronda D1: LOO GENEZI @1 kHz -3 dBFS, trim 0 ===\n");
    const double gAll = gain1kHz(cfgGeneziAtrevida());
    std::printf("ALL7: %+7.3f dB\n", gAll);
    const char* names[7] = {"ORBE", "HOLOS", "SALA", "VOLTERRA", "ARMONIA", "PULSO", "NEURO"};
    double loo[7];
    for (int i = 0; i < 7; ++i) {
        FusedControls c = cfgGeneziAtrevida();
        switch (i) {
            case 0: c.spatial.amount = 0.0f; c.spatial.headTracking = false; c.spatial.hrtfWet = 0.0f; break;
            case 1: c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; break;
            case 2: c.listenerRoom.roomWet = 0.0f; break;
            case 3: c.transducer.correction = 0.0f; break;
            case 4: c.tonal.curve = 0; c.tonal.amount = 0.0f; c.tonal.loudnessComp = false; break;
            case 5: c.dynamics.safety = 0.0f; c.dynamics.compRatio = 1.0f; c.dynamics.punch = 0.0f; break;
            case 6: c.brain.mode = 1; break;
        }
        c.clamp();
        const double g = gain1kHz(c);
        loo[i] = gAll - g;
        std::printf("sin %-8s: %+7.3f dB | marginal %-8s: %+7.3f dB\n", names[i], g, names[i], loo[i]);
    }
    double sum = 0.0;
    for (double v : loo) sum += v;
    const double inter = gAll - sum;
    std::printf("SUMA marginales: %+7.3f dB | ALL7: %+7.3f dB | INTERACCION: %+7.3f dB\n", sum, gAll, inter);
    std::printf("EFECTIVOS (interaccion -> NEURO): ORBE %+7.3f HOLOS %+7.3f SALA %+7.3f VOLTERRA %+7.3f ARMONIA %+7.3f PULSO %+7.3f NEURO %+7.3f\n",
                loo[0], loo[1], loo[2], loo[3], loo[4], loo[5], loo[6] + inter);
    std::printf("TRIM all-1.0 implicito: %+7.3f dB\n", -gAll);
}

// D2) Bisección del trim que cierra 0 dB (tono y música).
TEST(Measure518d, TrimBisection) {
    std::printf("\n=== Ronda D2: biseccion del trim (neto 0 dB) ===\n");
    auto netTone = [](double trim) {
        FusedControls c = cfgGeneziAtrevida();
        c.tonal.trimDb = static_cast<float>(trim);
        return gain1kHz(c);
    };
    double lo = -2.0, hi = 8.0;
    for (int it = 0; it < 7; ++it) {
        const double mid = 0.5 * (lo + hi);
        const double g = netTone(mid);
        std::printf("[tono] trim %+6.3f -> neto %+6.3f dB\n", mid, g);
        if (g > 0.0) hi = mid; else lo = mid;
    }
    std::printf("TRIM* tono (neto 0): %+6.3f dB\n", 0.5 * (lo + hi));
    // Música: LUFS.
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMusicLike(inL, inR, 0.7071);
    auto netLufs = [&](double trim) {
        FusedControls c = cfgGeneziAtrevida();
        c.tonal.trimDb = static_cast<float>(trim);
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        EXPECT_TRUE(o.finite);
        std::vector<float> lf(kWin), rf(kWin), li(kWin), ri(kWin);
        for (std::size_t i = 0; i < kWin; ++i) {
            lf[i] = static_cast<float>(o.l[n - kWin + i]); rf[i] = static_cast<float>(o.r[n - kWin + i]);
            li[i] = static_cast<float>(inL[n - kWin + i]); ri[i] = static_cast<float>(inR[n - kWin + i]);
        }
        return lufsIntegrated(lf.data(), rf.data(), static_cast<int>(kWin)) -
               lufsIntegrated(li.data(), ri.data(), static_cast<int>(kWin));
    };
    lo = -2.0; hi = 8.0;
    for (int it = 0; it < 6; ++it) {
        const double mid = 0.5 * (lo + hi);
        const double g = netLufs(mid);
        std::printf("[musica] trim %+6.3f -> dLUFS %+6.3f\n", mid, g);
        if (g > 0.0) hi = mid; else lo = mid;
    }
    std::printf("TRIM* musica (dLUFS 0): %+6.3f dB\n", 0.5 * (lo + hi));
}

// D3) Sonda diffuse del núcleo HOLOS (ILD).
TEST(Measure518d, HolosCoreDiffuseProbe) {
    std::printf("\n=== Ronda D3: ILD nucleo HOLOS, diffuse 0 vs 0.85 ===\n");
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, aR);
    auto ild = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        EXPECT_TRUE(o.finite) << name;
        const auto pL = phasorAt(o.l.data() + (n - kWin), kWin, 1000.0);
        const auto pR = phasorAt(o.r.data() + (n - kWin), kWin, 1000.0);
        const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
        std::printf("[ILD] %-28s ILD_out %6.2f dB\n", name, ildOut);
    };
    FusedControls c = cfgGeneziAtrevida();
    c.field.omniAmount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
    ild("HOLOS_CORE diffuse=0.85", c);
    c.field.diffuse = 0.0f; c.clamp();
    ild("HOLOS_CORE diffuse=0", c);
    c.field.diffuse = 0.85f; c.field.amount = 0.0f; c.clamp();
    ild("HOLOS_CORE amount=0 diffuse=0.85", c);
    ild("GENEZI_ATR", cfgGeneziAtrevida());
    ild("NO_FIELD", [&] { FusedControls d = cfgGeneziAtrevida(); d.field.amount = 0.0f; d.field.phiAmount = 0.0f; d.field.omniAmount = 0.0f; d.clamp(); return d; }());
}

// D4) Residuo @100 Hz.
TEST(Measure518d, ResidualSpectrum100Hz) {
    std::printf("\n=== Ronda D4: residuo @100 Hz -3 dBFS (dB rel. a fundamental) ===\n");
    std::printf("%-16s %7s %7s %7s %7s\n", "config", "H2", "H3", "H4", "H5");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 100.0, 0.7071);
    fillToneD(inR, 100.0, 0.7071);
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        EXPECT_TRUE(o.finite) << name;
        const double* L = o.l.data() + (n - kWin);
        const double fund = ampAt(L, kWin, 100.0);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 100.0);
        std::printf("%-16s", name);
        for (double ff : {200.0, 300.0, 400.0, 500.0})
            std::printf(" %7.2f", dB20(ampAt(L, kWin, ff) / fund));
        std::printf(" | THD+N %7.2f dB\n", t.thdnDb);
    };
    measure("NEUTRAL", cfgNeutral());
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("NO_BRAIN", c);
    c = cfgGeneziAtrevida();
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    measure("NO_FIELD", c);
}

// D5) Barrido de trim en el PUNTO COMPILADO (roomWet=1.0, punch=1.0, vía
// del compilador real): efectividad del trim y absorción de PULSO.
// El trim P8 se calibra en este punto (convención P1P4), no en defaults.
TEST(Measure518d, TrimSweepCompiledPoint) {
    std::printf("\n=== Ronda D5: trim en punto compilado (roomWet=1.0, punch=1.0) ===\n");
    // Controles compilados all-1.0 en GENEZI (vía del compilador real).
    FusedChain ch0;
    ch0.prepare(kFs);
    {
        FusedControls c = ch0.controls();
        c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
        ch0.setControls(c);
        std::vector<double> z(4800, 0.0), z2(4800, 0.0);
        ch0.process(z.data(), z2.data(), 4800);
    }
    experience_compiler::ExperienceVector target;
    for (std::size_t i = 0; i < experience_compiler::kNumComponents; ++i) target.v[i] = 1.0;
    const auto compiled = ch0.compileExperience(target, experience_compiler::ReachableRegion{});
    EXPECT_TRUE(compiled.ok);
    FusedControls base = ch0.controls();
    // Aplicar el compilado (recalcula el trim con la tabla del modo).
    {
        FusedChain ch;
        ch.prepare(kFs);
        FusedControls c = ch.controls();
        c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
        ch.setControls(c);
        std::vector<double> z(4800, 0.0), z2(4800, 0.0);
        ch.process(z.data(), z2.data(), 4800);
        EXPECT_TRUE(ch.applyCompiledExperience(compiled));
        base = ch.controls();
    }
    std::printf("[compilado] amounts: ORBE %.2f HOLOS %.2f SALA(roomWet) %.2f VOLT %.2f ARMONIA %.2f PULSO(punch) %.2f NEURO %.2f | trim %.3f\n",
                base.spatial.amount, base.field.amount, base.listenerRoom.roomWet,
                base.transducer.correction, base.tonal.amount, base.dynamics.punch,
                base.brain.adaptation, base.tonal.trimDb);
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    // Ventana de medida: último 1 s (régimen); la corrida completa
    // incluye el 1 s de asentamiento (enganche/RIR/compresor).
    auto winCeil = [&](const RunOut& o) {
        long hits = 0;
        double pk = 0.0;
        for (std::size_t i = n - kWin; i < n; ++i) {
            pk = std::max({pk, std::fabs(o.l[i]), std::fabs(o.r[i])});
            if (std::fabs(o.l[i]) >= kCeil || std::fabs(o.r[i]) >= kCeil) ++hits;
        }
        return std::pair<long, double>(hits, pk);
    };
    // Desglose por segundo: ¿los hits viven en el asentamiento (s1)
    // o en régimen (s2/s3)? La ventana de medida es s3.
    auto perSecCeil = [&](const RunOut& o) {
        long h[3] = {0, 0, 0};
        for (std::size_t i = 0; i < n; ++i) {
            if (std::fabs(o.l[i]) >= kCeil || std::fabs(o.r[i]) >= kCeil)
                ++h[i / 48000];
        }
        return std::array<long, 3>{h[0], h[1], h[2]};
    };
    for (double trim : {0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 5.149, 6.0}) {
        FusedControls c = base;
        c.tonal.trimDb = static_cast<float>(trim);
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        EXPECT_TRUE(o.finite);
        const double g = dB20(ampAt(o.l.data() + (n - kWin), kWin, 1000.0) / 0.7071);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(o.l[n - kWin + i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const auto w = winCeil(o);
        const auto ps = perSecCeil(o);
        std::printf("[trim-comp] %+5.3f dB -> neto %+6.3f dB | THD+N %7.2f dB | "
                    "pico %.4f (ventana %.4f) | techoHits %ld (ventana %ld, s1/s2/s3 %ld/%ld/%ld)\n",
                    trim, g, t.thdnDb, o.peak, w.second, o.ceilHits, w.first,
                    ps[0], ps[1], ps[2]);
        // Cap de pico del trim APLICADO (+5.149 dB, tabla 518-V1): en
        // régimen (ventana) el tono no debe tocar el techo. Los hits
        // del 1er segundo son el transitorio de enganche (sobrepico
        // ~+2.85 dB, presente también con trim 0): se imprimen arriba
        // y quedan para los bloques 2–5, no vetan el trim.
        if (trim == 5.149) {
            EXPECT_EQ(w.first, 0)
                << "el trim aplicado recorta en régimen (tono 1 kHz)";
        }
    }
    // Música-like a pico −3 dBFS con el trim APLICADO (+5.149 dB):
    // dLUFS (debe cerrar ~0), pico y techo (0 muestras en ventana).
    {
        std::vector<double> mL(n), mR(n);
        fillMusicLike(mL, mR, 0.7071);
        FusedControls c = base;  // trim compilado +5.149 dB
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, mL, mR);
        EXPECT_TRUE(o.finite);
        std::vector<float> lf(kWin), rf(kWin), li(kWin), ri(kWin);
        for (std::size_t i = 0; i < kWin; ++i) {
            lf[i] = static_cast<float>(o.l[n - kWin + i]);
            rf[i] = static_cast<float>(o.r[n - kWin + i]);
            li[i] = static_cast<float>(mL[n - kWin + i]);
            ri[i] = static_cast<float>(mR[n - kWin + i]);
        }
        const double dLufs = lufsIntegrated(lf.data(), rf.data(), static_cast<int>(kWin)) -
                             lufsIntegrated(li.data(), ri.data(), static_cast<int>(kWin));
        const auto w = winCeil(o);
        const auto ps = perSecCeil(o);
        std::printf("[trim-comp] musica-like trim %+5.3f dB -> dLUFS %+6.3f dB | "
                    "pico %.4f (ventana %.4f) | techoHits %ld (ventana %ld, s1/s2/s3 %ld/%ld/%ld)\n",
                    static_cast<double>(base.tonal.trimDb), dLufs, o.peak, w.second,
                    o.ceilHits, w.first, ps[0], ps[1], ps[2]);
        EXPECT_EQ(w.first, 0)
            << "el trim aplicado recorta en régimen (música-like)";
    }
}

}  // namespace
