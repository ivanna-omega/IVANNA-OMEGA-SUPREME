// test_518_fisica_nueva_20f.cpp — VÍA 1, 518: Bloque 2 (NEURO·Ω).
//
// Responde con números si la pérdida de ~13 dB y el H3 del cerebro están
// resueltos por F1 (makeup del AGC) o queda residuo, y dónde vive:
//  F1) NPE directo (NpeStereoCoreD, el mismo núcleo double de FusedBrain):
//      ablación por sub-bloque — esqueleto (todo a 0), NHO solo,
//      lateral solo, OHC solo, defaults (0.02/0.2/0.3, makeup ON),
//      defaults sin makeup — @1 kHz −3 dBFS: THD+N, H2/H3/H4/H5,
//      ganancia, pico por segundo (asentamiento del AGC).
//  F2) NPE directo, defaults: dependencia de nivel (−3/−12/−20/−40 dBFS)
//      y de frecuencia (100 Hz / 1 kHz / 8 kHz).
//  F3) Transitorio de arranque en cadena (tono 1 kHz −3 dBFS): pico y
//      techo por segundo (s1/s2/s3) en defaults y en punto compilado
//      (trim +5.149): completa vs NO_BRAIN vs SOLO_* — ¿el cerebro
//      contribuye al sobrepico de ~+2.85 dB / 21 muestras en techo en s1
//      del caveat del Bloque 1?
// Solo 2.0+ (GENEZI). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf o bypass no bit-exacto.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../neuromorphic/NpeStereoCore.hpp"
#include "ivanna_measure.hpp"

using namespace ivanna::fused;
using namespace ivanna::measure;

namespace {

constexpr double kFs = 48000.0;
constexpr double kCeil = 0.9885531;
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

// Pico y techo por segundo (3 s).
struct PerSec {
    double peak[3] = {0.0, 0.0, 0.0};
    long ceil[3] = {0, 0, 0};
};
PerSec perSec(const std::vector<double>& l, const std::vector<double>& r) {
    PerSec p;
    for (std::size_t i = 0; i < l.size(); ++i) {
        const int s = static_cast<int>(std::min<std::size_t>(i / 48000, 2));
        p.peak[s] = std::max({p.peak[s], std::fabs(l[i]), std::fabs(r[i])});
        if (std::fabs(l[i]) >= kCeil || std::fabs(r[i]) >= kCeil) ++p.ceil[s];
    }
    return p;
}

// ── F1/F2: NPE directo ───────────────────────────────────────────────────
struct NpeCfg {
    const char* name;
    float harmonic, lateral, ohc;
    bool makeup, enabled;
    bool smooth = false;  // 518-V1-B2: suavizado de inhibición lateral
    bool smoothOhc = false;  // 518-V1-B2: suavizado de ganancia OHC
};

void measureNpe(const NpeCfg& cfg, double freq, double amp, bool verbose = true) {
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, freq, amp);
    fillToneD(inR, freq, amp);
    std::vector<double> l = inL, r = inR;
    ivanna::neuromorphic::NpeStereoCoreD npe;
    npe.prepare(48000.0f);
    npe.setAgcMakeup(cfg.makeup);
    npe.setSmoothInhib(cfg.smooth);
    npe.setSmoothOhc(cfg.smoothOhc);
    npe.setParams(cfg.enabled, cfg.harmonic, cfg.lateral, cfg.ohc, 0.0f);
    // Por trozos de 128 (como FusedBrain) para que el fade/AGC vean
    // la misma cadencia; se muestrea agcGain_ al final de cada segundo.
    double agcAt[3] = {0.0, 0.0, 0.0};
    for (std::size_t off = 0; off < n; off += 128) {
        const int m = static_cast<int>(std::min<std::size_t>(128, n - off));
        npe.process(l.data() + off, r.data() + off, m);
        const int s = static_cast<int>(std::min<std::size_t>((off + m - 1) / 48000, 2));
        agcAt[s] = npe.agcGain();
    }
    bool finite = true;
    for (std::size_t i = 0; i < n; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
    ASSERT_TRUE(finite) << cfg.name << ": NaN/Inf";
    if (!cfg.enabled) {
        // Bypass bit-exacto: la salida debe ser la entrada.
        double maxDiff = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            maxDiff = std::max({maxDiff, std::fabs(l[i] - inL[i]), std::fabs(r[i] - inR[i])});
        std::printf("[NPE] %-22s BYPASS maxDiff %.3e | agc %.4f\n", cfg.name, maxDiff,
                    agcAt[2]);
        EXPECT_EQ(maxDiff, 0.0) << "el bypass del NPE no es bit-exacto";
        return;
    }
    const double* L = l.data() + (n - kWin);
    std::vector<float> lf(kWin);
    for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
    const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, freq);
    const double fund = ampAt(L, kWin, freq);
    const double gainDb = dB20(fund / amp);
    const PerSec ps = perSec(l, r);
    if (verbose) {
        std::printf("[NPE] %-22s f=%5.0f amp=%.4f THD+N %7.2f dB | gan %+6.2f dB | "
                    "H2 %7.2f H3 %7.2f H4 %7.2f H5 %7.2f | pico s1/s2/s3 %.4f/%.4f/%.4f "
                    "| techo %ld/%ld/%ld | agc s1/s2/s3 %.3f/%.3f/%.3f\n",
                    cfg.name, freq, amp, t.thdnDb, gainDb,
                    dB20(ampAt(L, kWin, 2 * freq) / fund),
                    dB20(ampAt(L, kWin, 3 * freq) / fund),
                    dB20(ampAt(L, kWin, 4 * freq) / fund),
                    dB20(ampAt(L, kWin, 5 * freq) / fund),
                    ps.peak[0], ps.peak[1], ps.peak[2], ps.ceil[0], ps.ceil[1], ps.ceil[2],
                    agcAt[0], agcAt[1], agcAt[2]);
    } else {
        std::printf("[NPE] %-22s f=%5.0f amp=%.4f THD+N %7.2f dB | gan %+6.2f dB | "
                    "H3 %7.2f | pico s1 %.4f s3 %.4f\n",
                    cfg.name, freq, amp, t.thdnDb, gainDb,
                    dB20(ampAt(L, kWin, 3 * freq) / fund), ps.peak[0], ps.peak[2]);
    }
}

TEST(Measure518f, NpeSubblockAblation) {
    std::printf("\n=== Ronda F1: NPE directo, ablacion por sub-bloque @1 kHz -3 dBFS ===\n");
    std::printf("    (esqueleto = NHO seco 0.7x + AGC + makeup + rodilla + fade; sin NHO/lateral/OHC)\n");
    measureNpe({"BYPASS", 0.02f, 0.2f, 0.3f, true, false}, 1000.0, 0.7071);
    measureNpe({"SKELETON_ALLZERO", 0.0f, 0.0f, 0.0f, true, true}, 1000.0, 0.7071);
    measureNpe({"NHO_ONLY_h0.02", 0.02f, 0.0f, 0.0f, true, true}, 1000.0, 0.7071);
    measureNpe({"LAT_ONLY_0.2", 0.0f, 0.2f, 0.0f, true, true}, 1000.0, 0.7071);
    measureNpe({"OHC_ONLY_0.3", 0.0f, 0.0f, 0.3f, true, true}, 1000.0, 0.7071);
    measureNpe({"DEFAULT_0.02/0.2/0.3", 0.02f, 0.2f, 0.3f, true, true}, 1000.0, 0.7071);
    measureNpe({"DEFAULT_NOMAKEUP", 0.02f, 0.2f, 0.3f, false, true}, 1000.0, 0.7071);
    // NHO a 0.2 (valor pre-F3): ¿cuánto H3 aporta el NHO solo?
    measureNpe({"NHO_ONLY_h0.2", 0.2f, 0.0f, 0.0f, true, true}, 1000.0, 0.7071);
    // OHC y lateral a la mitad: ¿escala lineal la distorsión?
    measureNpe({"OHC_ONLY_0.15", 0.0f, 0.0f, 0.15f, true, true}, 1000.0, 0.7071);
    measureNpe({"LAT_ONLY_0.1", 0.0f, 0.1f, 0.0f, true, true}, 1000.0, 0.7071);
    // 518-V1-B2 (fix de staging): inhibición lateral suavizada (tau 3 ms).
    measureNpe({"LAT_ONLY_0.2_SMOOTH", 0.0f, 0.2f, 0.0f, true, true, true}, 1000.0, 0.7071);
    measureNpe({"DEFAULT_SMOOTH", 0.02f, 0.2f, 0.3f, true, true, true}, 1000.0, 0.7071);
    // 518-V1-B2: ganancia OHC suavizada (mismo polo 3 ms).
    measureNpe({"OHC_ONLY_0.3_SMOOTH", 0.0f, 0.0f, 0.3f, true, true, false, true}, 1000.0, 0.7071);
    measureNpe({"DEFAULT_SMOOTH_BOTH", 0.02f, 0.2f, 0.3f, true, true, true, true}, 1000.0, 0.7071);
}

TEST(Measure518f, NpeLevelAndFreq) {
    std::printf("\n=== Ronda F2: NPE directo defaults, nivel y frecuencia ===\n");
    const NpeCfg dflt{"DEFAULT", 0.02f, 0.2f, 0.3f, true, true};
    for (double amp : {0.7071, 0.2512, 0.1, 0.01})
        measureNpe(dflt, 1000.0, amp, false);
    for (double f : {100.0, 8000.0})
        measureNpe(dflt, f, 0.7071, true);
    // 518-V1-B2: defaults suavizados en frecuencia (el H5 @100 Hz era −56.11).
    const NpeCfg dfltSm{"DEFAULT_SMOOTH", 0.02f, 0.2f, 0.3f, true, true, true};
    measureNpe(dfltSm, 100.0, 0.7071, true);
    measureNpe(dfltSm, 8000.0, 0.7071, true);
    const NpeCfg dfltSm2{"DEFAULT_SMOOTH_BOTH", 0.02f, 0.2f, 0.3f, true, true, true, true};
    measureNpe(dfltSm2, 100.0, 0.7071, true);
    measureNpe(dfltSm2, 8000.0, 0.7071, true);
    measureNpe({"OHC_ONLY_0.3_SMOOTH", 0.0f, 0.0f, 0.3f, true, true, false, true}, 100.0, 0.7071, true);
    // Piso NHO por frecuencia (¿cuánto H3/H5 aporta el NHO solo a 100 Hz?).
    measureNpe({"NHO_ONLY_h0.02", 0.02f, 0.0f, 0.0f, true, true}, 100.0, 0.7071, true);
    measureNpe({"NHO_ONLY_h0.02", 0.02f, 0.0f, 0.0f, true, true}, 8000.0, 0.7071, true);
    measureNpe({"OHC_ONLY_0.3", 0.0f, 0.0f, 0.3f, true, true}, 100.0, 0.7071, true);
    // 518-V1-B2, sonda h=0.01: ¿el H3 del NHO a 100 Hz escala con h?
    measureNpe({"NHO_ONLY_h0.01", 0.01f, 0.0f, 0.0f, true, true}, 100.0, 0.7071, true);
    measureNpe({"NHO_ONLY_h0.01", 0.01f, 0.0f, 0.0f, true, true}, 1000.0, 0.7071, true);
    measureNpe({"DEFAULT_SMOOTH_BOTH_h0.01", 0.01f, 0.2f, 0.3f, true, true, true, true}, 100.0, 0.7071, true);
    measureNpe({"DEFAULT_SMOOTH_BOTH_h0.01", 0.01f, 0.2f, 0.3f, true, true, true, true}, 1000.0, 0.7071, true);
    measureNpe({"SKELETON_ALLZERO", 0.0f, 0.0f, 0.0f, true, true}, 100.0, 0.7071, false);
    measureNpe({"SKELETON_ALLZERO", 0.0f, 0.0f, 0.0f, true, true}, 8000.0, 0.7071, false);
}

// ── F2b: IMD SMPTE directa del NPE (bitono 60 Hz + 7 kHz, 4:1) ──────────
// Atribuye la IMD del cerebro: ¿OHC (rizado a 120 Hz del tono de 60 Hz
// modulando el portador de 7 kHz), NHO (intermodulación tanh) o lateral?
void measureNpeImd(const NpeCfg& cfg) {
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        inL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * t) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * t);
        inR[i] = inL[i];
    }
    std::vector<double> l = inL, r = inR;
    ivanna::neuromorphic::NpeStereoCoreD npe;
    npe.prepare(48000.0f);
    npe.setAgcMakeup(cfg.makeup);
    npe.setSmoothInhib(cfg.smooth);
    npe.setSmoothOhc(cfg.smoothOhc);
    npe.setParams(cfg.enabled, cfg.harmonic, cfg.lateral, cfg.ohc, 0.0f);
    for (std::size_t off = 0; off < n; off += 128) {
        const int m = static_cast<int>(std::min<std::size_t>(128, n - off));
        npe.process(l.data() + off, r.data() + off, m);
    }
    bool finite = true;
    for (std::size_t i = 0; i < n; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
    ASSERT_TRUE(finite) << cfg.name << ": NaN/Inf";
    const double* L = l.data() + (n - kWin);
    std::vector<float> lf(kWin);
    for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
    const double imd = imdSmpteDb(lf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
    const double g60 = dB20(ampAt(L, kWin, 60.0) / 0.5657);
    const double g7k = dB20(ampAt(L, kWin, 7000.0) / 0.1414);
    std::printf("[NPE-IMD] %-22s IMD %7.2f dB | ganancia 60Hz %+6.2f dB | 7kHz %+6.2f dB\n",
                cfg.name, imd, g60, g7k);
}

TEST(Measure518f, NpeImdSmpte) {
    std::printf("\n=== Ronda F2b: IMD SMPTE directa del NPE (60 Hz + 7 kHz, 4:1) ===\n");
    measureNpeImd({"BYPASS", 0.02f, 0.2f, 0.3f, true, false});
    measureNpeImd({"SKELETON_ALLZERO", 0.0f, 0.0f, 0.0f, true, true});
    measureNpeImd({"NHO_ONLY_h0.01", 0.01f, 0.0f, 0.0f, true, true});
    measureNpeImd({"LAT_ONLY_0.2", 0.0f, 0.2f, 0.0f, true, true});
    measureNpeImd({"LAT_ONLY_0.2_SMOOTH", 0.0f, 0.2f, 0.0f, true, true, true});
    measureNpeImd({"OHC_ONLY_0.3", 0.0f, 0.0f, 0.3f, true, true});
    measureNpeImd({"OHC_ONLY_0.3_SMOOTH", 0.0f, 0.0f, 0.3f, true, true, false, true});
    measureNpeImd({"DEFAULT_h0.02", 0.02f, 0.2f, 0.3f, true, true});
    measureNpeImd({"DEFAULT_SMOOTH_BOTH_h0.01", 0.01f, 0.2f, 0.3f, true, true, true, true});
}

// ── F3: transitorio de arranque en cadena ────────────────────────────────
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

struct RunOut {
    std::vector<double> l, r;
    bool finite = true;
};
RunOut runChain(FusedChain& chain, const std::vector<double>& inL,
                const std::vector<double>& inR) {
    RunOut o;
    o.l = inL;
    o.r = inR;
    chain.process(o.l.data(), o.r.data(), static_cast<int>(o.l.size()));
    for (std::size_t i = 0; i < o.l.size(); ++i)
        if (!std::isfinite(o.l[i]) || !std::isfinite(o.r[i])) o.finite = false;
    return o;
}

TEST(Measure518f, ChainStartupTransient) {
    std::printf("\n=== Ronda F3: transitorio de arranque en cadena, tono 1 kHz -3 dBFS ===\n");
    std::printf("%-16s %8s %8s %8s %8s %8s %8s\n", "config", "pk_s1", "pk_s2", "pk_s3",
                "techo_s1", "techo_s2", "techo_s3");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    auto measure = [&](const char* name, const FusedControls& c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const PerSec ps = perSec(o.l, o.r);
        std::printf("%-16s %8.4f %8.4f %8.4f %8ld %8ld %8ld\n", name, ps.peak[0], ps.peak[1],
                    ps.peak[2], ps.ceil[0], ps.ceil[1], ps.ceil[2]);
    };
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    FusedControls c = cfgGeneziAtrevida();
    c.brain.mode = 1; c.clamp();
    measure("NO_BRAIN", c);
    measure("SOLO_BRAIN", cfgSolo(6));
    measure("SOLO_ROOM", cfgSolo(2));
    measure("SOLO_FIELD", cfgSolo(1));
    measure("SOLO_TONAL", cfgSolo(4));
    measure("SOLO_DYN", cfgSolo(5));
    measure("SOLO_SPATIAL", cfgSolo(0));
    // Punto compilado (roomWet=1.0, punch=1.0, trim +5.149): completa vs NO_BRAIN.
    // (Las cadenas se reservan en heap: FusedChain es grande y dos
    // instancias en el marco de pila del test lo desbordan con 8 MB.)
    auto ch0 = std::make_unique<FusedChain>();
    ch0->prepare(kFs);
    {
        FusedControls cc = ch0->controls();
        cc.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
        ch0->setControls(cc);
        std::vector<double> z(4800, 0.0), z2(4800, 0.0);
        ch0->process(z.data(), z2.data(), 4800);
    }
    experience_compiler::ExperienceVector target;
    for (std::size_t i = 0; i < experience_compiler::kNumComponents; ++i) target.v[i] = 1.0;
    const auto compiled = ch0->compileExperience(target, experience_compiler::ReachableRegion{});
    ASSERT_TRUE(compiled.ok);
    ch0.reset();
    FusedControls base;
    {
        auto ch = std::make_unique<FusedChain>();
        ch->prepare(kFs);
        FusedControls cc = ch->controls();
        cc.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
        ch->setControls(cc);
        std::vector<double> z(4800, 0.0), z2(4800, 0.0);
        ch->process(z.data(), z2.data(), 4800);
        ASSERT_TRUE(ch->applyCompiledExperience(compiled));
        base = ch->controls();
    }
    std::printf("[compilado] trim %.3f roomWet %.2f punch %.2f\n", base.tonal.trimDb,
                base.listenerRoom.roomWet, base.dynamics.punch);
    std::printf("%-16s %8s %8s %8s %8s %8s %8s\n", "config(comp)", "pk_s1", "pk_s2", "pk_s3",
                "techo_s1", "techo_s2", "techo_s3");
    measure("COMP_FULL_T5.149", base);
    FusedControls nb = base;
    nb.brain.mode = 1; nb.clamp();
    measure("COMP_NO_BRAIN", nb);
    // SOLO_BRAIN en punto compilado: resto neutro, cerebro compilado.
    FusedControls soloB = cfgNeutral();
    soloB.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    soloB.field.mode = ivanna::OmegaOutputMode::GENEZI;
    soloB.brain = base.brain;
    soloB.clamp();
    measure("COMP_SOLO_BRAIN", soloB);
}

}  // namespace
