// test_518_fisica_nueva_20c.cpp — VÍA 1, 518: tercera ronda de medición 2.0+.
//
// Confirma mecanismos antes de cortar código:
//  C1) Dependencia de nivel de SOLO_BRAIN (ley AGC −18 dB) y SOLO_FIELD:
//      tonos 1 kHz a −3/−12/−20/−30/−40 dBFS. Si el cerebro normaliza a
//      −18 dB RMS, la ganancia sigue ganancia = −18 − nivelRMS.
//  C2) Aislamiento por sub-bloque del campo (ILD + IMD): HOLOS-core solo
//      (omni=0, phi=0), OmniField solo (amount=0, omni=1, phi=0),
//      Phi solo (amount=0, omni=0, phi=0.5).
//  C3) ILD con IPD: tono 1 kHz con ILD 6 dB Y desfase R de 90° (el estimador
//      de θ del campo ¿usa IPD o ILD?). Si con IPD el ILD se preserva, el
//      mecanismo es "θ estimado por IPD, ILD ignorado".
// Solo 2.0+ (GENEZI). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf.
#include <algorithm>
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
FusedControls cfgSolo(int op) {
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

// C1) Dependencia de nivel: ganancia @1 kHz vs nivel de entrada.
TEST(Measure518c, LevelDependence) {
    std::printf("\n=== Ronda C1: ganancia @1 kHz vs nivel (ley AGC) ===\n");
    std::printf("%-16s %8s %8s %8s %8s %8s\n", "config", "-3dBFS", "-12dBFS", "-20dBFS", "-30dBFS", "-40dBFS");
    const double amps[5] = {0.7071, 0.2512, 0.1000, 0.0316, 0.0100};
    auto measure = [&](const char* name, FusedControls c) {
        std::printf("%-16s", name);
        for (double amp : amps) {
            const std::size_t n = 3 * 48000;
            std::vector<double> inL(n), inR(n);
            fillToneD(inL, 1000.0, amp);
            fillToneD(inR, 1000.0, amp);
            FusedChain chain;
            chain.prepare(kFs);
            chain.setControls(c);
            RunOut o = runChain(chain, inL, inR);
            ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
            const double g = dB20(ampAt(o.l.data() + (n - kWin), kWin, 1000.0) / amp);
            std::printf(" %+8.2f", g);
        }
        std::printf("\n");
    };
    measure("NEUTRAL", cfgNeutral());
    measure("GENEZI_ATR", cfgGeneziAtrevida());
    measure("SOLO_BRAIN", cfgSolo(6));
    measure("SOLO_FIELD", cfgSolo(1));
    measure("SOLO_ROOM", cfgSolo(2));
    measure("SOLO_TONAL", cfgSolo(4));
    std::printf("  (Ley AGC -18 dB RMS: tono -3 dBFS (RMS -6) -> -12.0 dB; -12 dBFS (RMS -15) -> -3.0 dB;\n");
    std::printf("   -20 dBFS (RMS -23) -> +5.0 dB (boost, tope x4=+12 dB); -30 dBFS -> +12 dB; -40 dBFS -> +12 dB)\n");
}

// C2) Sub-bloques del campo: ILD + IMD.
TEST(Measure518c, FieldSubblocks) {
    std::printf("\n=== Ronda C2: sub-bloques del campo (ILD 6 dB + IMD SMPTE) ===\n");
    // ILD.
    {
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
            ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
            const auto pL = phasorAt(o.l.data() + (n - kWin), kWin, 1000.0);
            const auto pR = phasorAt(o.r.data() + (n - kWin), kWin, 1000.0);
            const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
            const auto qL = pL + kKappaGenezi * pR;
            const auto qR = pR + kKappaGenezi * pL;
            const double ildPerc = dB20(std::abs(qL) / std::max(std::abs(qR), 1e-12));
            std::printf("[ILD] %-20s ILD_out %6.2f dB | ILD_perc %6.2f dB\n", name, ildOut, ildPerc);
        };
        FusedControls c;
        ild("NEUTRAL", cfgNeutral());
        ild("GENEZI_ATR", cfgGeneziAtrevida());
        c = cfgGeneziAtrevida();
        c.field.omniAmount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
        ild("HOLOS_CORE_SOLO", c);  // amount=1, omni=0, phi=0
        c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
        ild("OMNI_SOLO", c);  // amount=0, omni=1, phi=0
        c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
        ild("PHI_SOLO", c);  // amount=0, omni=0, phi=0.5
        c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.omniAmount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
        ild("NO_FIELD", c);
    }
    // IMD.
    {
        const std::size_t n = 3 * 48000;
        std::vector<double> inL(n), inR(n);
        for (std::size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / kFs;
            inL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * t) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * t);
            inR[i] = inL[i];
        }
        auto imd = [&](const char* name, FusedControls c) {
            FusedChain chain;
            chain.prepare(kFs);
            chain.setControls(c);
            RunOut o = runChain(chain, inL, inR);
            ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
            std::vector<float> lf(kWin);
            for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(o.l[n - kWin + i]);
            const double v = imdSmpteDb(lf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
            std::printf("[IMD] %-20s IMD %7.2f dB\n", name, v);
        };
        FusedControls c;
        imd("NEUTRAL", cfgNeutral());
        imd("GENEZI_ATR", cfgGeneziAtrevida());
        c = cfgGeneziAtrevida();
        c.field.omniAmount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
        imd("HOLOS_CORE_SOLO", c);
        c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
        imd("OMNI_SOLO", c);
        c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
        imd("PHI_SOLO", c);
        c = cfgGeneziAtrevida();
        c.field.harmonics = 0.0f; c.clamp();
        imd("HOLOS_HARM0", c);
        c = cfgGeneziAtrevida();
        c.field.dynamics = 0.0f; c.clamp();
        imd("HOLOS_DYN0", c);
        c = cfgGeneziAtrevida();
        c.field.gamma = 1.0f; c.clamp();
        imd("HOLOS_GAMMA1", c);
    }
}

// C3) ILD con IPD 90° en R.
TEST(Measure518c, IldWithIpd) {
    std::printf("\n=== Ronda C3: ILD 6 dB con IPD 0/90/180 deg en R ===\n");
    for (double ipdDeg : {0.0, 90.0, 180.0}) {
        const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
        const double phR = ipdDeg * kPi / 180.0;
        const std::size_t n = 3 * 48000;
        std::vector<double> inL(n), inR(n);
        fillToneD(inL, 1000.0, 0.7071, 0.0);
        fillToneD(inR, 1000.0, aR, phR);
        auto ild = [&](const char* name, FusedControls c) {
            FusedChain chain;
            chain.prepare(kFs);
            chain.setControls(c);
            RunOut o = runChain(chain, inL, inR);
            ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
            const auto pL = phasorAt(o.l.data() + (n - kWin), kWin, 1000.0);
            const auto pR = phasorAt(o.r.data() + (n - kWin), kWin, 1000.0);
            const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
            std::printf("[ILD+IPD %.0f] %-16s ILD_out %6.2f dB\n", ipdDeg, name, ildOut);
        };
        ild("NEUTRAL", cfgNeutral());
        ild("GENEZI_ATR", cfgGeneziAtrevida());
        FusedControls c = cfgGeneziAtrevida();
        c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
        ild("NO_FIELD", c);
    }
}

}  // namespace
