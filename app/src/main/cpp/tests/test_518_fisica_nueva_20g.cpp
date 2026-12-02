// test_518_fisica_nueva_20g.cpp — VÍA 1, 518: Bloque 3 (FIELD: HOLOS·Ω +
// OmniField + Phi + Gamma).
//
// Aísla por sub-bloque con el arnés host y responde con números:
//  G1) HolosOperator DIRECTO (núcleo, sin cadena): tono 1 kHz ILD 6 dB —
//      ¿qué operación colapsa el ILD 7.81→5.65 dB en GENEZI con
//      greenBypass? Ablación por parámetro (spread, headTracking,
//      distanceM, proximityDb, gamma, harmonics, warmth, dynamics,
//      diffuse, roomRt60, amount, bandCount, width, greenBypass).
//      Telemetría por banda (θ/coh/diffuseMix/Γ) en BASE.
//  G2) HolosOperator DIRECTO: IMD SMPTE por variante (¿el campo genera
//      IMD residual o es el cerebro? NO_BRAIN en cadena: −72.08 dB).
//  G3) FusedField DIRECTO (GENEZI, omniAmount=0 réplica de F2): ILD /
//      THD+N / IMD / mono — Holos+Phi vs Phi 0 vs Omni 1 (diagnóstico
//      de F2, no un cambio) vs amount 0.364.
//  G4) Cadena: knobs de campo vía FieldControls — A/B THD+N @1k,
//      IMD, ILD, mono, ganancia.
//  G5) Transitorio s1 en punto compilado (trim +5.149, roomWet 1.0,
//      punch 1.0): ¿cuánto aportan FIELD / Holos / Phi / ROOM a los
//      21 hits? (B2: sin cerebro 100 hits; el cerebro NO los causa.)
// Solo 2.0+ (GENEZI). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf o bypass no bit-exacto.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_field.hpp"
#include "../spatial/HolosOperator.hpp"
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

// ── G1/G2: HolosOperator directo ─────────────────────────────────────────
struct HolosCfg {
    const char* name;
    ivanna::HolosParams p;
};
ivanna::HolosParams holosGeneziBase() {
    ivanna::HolosParams p;
    p.amount = 1.0f;
    p.distanceM = 0.35f;
    p.spread = 1.2f;
    p.proximityDb = 6.0f;
    p.diffuse = 0.85f;
    p.harmonics = 0.002f;
    p.warmth = 0.0f;  // FieldControls.warmth default 0.0 (cadena)
    p.dynamics = 1.0f;
    p.width = 1.0f;
    p.gamma = 1.0f;
    p.roomRt60 = 0.34f;
    p.headTracking = true;
    p.bandCount = 24;
    p.greenBypass = true;  // GENEZI (F4)
    return p;
}

void measureHolosIld(const HolosCfg& cfg) {
    const std::size_t n = 3 * 48000;
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, aR);
    std::vector<double> l = inL, r = inR;
    ivanna::HolosOperator op;
    op.prepare(48000.0f);
    op.setParams(cfg.p);
    // Por trozos de 128 (como la cadena viva): la cola wet/dry interna
    // solo tiene 1280 muestras; una sola llamada larga la desborda.
    for (std::size_t off = 0; off < n; off += 128)
        op.process(l.data() + off, r.data() + off, 128);
    bool finite = true;
    for (std::size_t i = 0; i < n; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
    ASSERT_TRUE(finite) << cfg.name << ": NaN/Inf";
    const auto pL = phasorAt(l.data() + (n - kWin), kWin, 1000.0);
    const auto pR = phasorAt(r.data() + (n - kWin), kWin, 1000.0);
    const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
    const auto qL = pL + kKappaGenezi * pR;
    const auto qR = pR + kKappaGenezi * pL;
    const double ildPerc = dB20(std::abs(qL) / std::max(std::abs(qR), 1e-12));
    const double gainDb = dB20(std::abs(pL) / 0.7071);
    std::vector<float> lf(kWin);
    for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(l[n - kWin + i]);
    const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
    const PerSec ps = perSec(l, r);
    // Mono: L==R → |L−R| máx en el último segundo.
    std::vector<double> mL(n), mR(n);
    fillToneD(mL, 1000.0, 0.7071);
    fillToneD(mR, 1000.0, 0.7071);
    ivanna::HolosOperator op2;
    op2.prepare(48000.0f);
    op2.setParams(cfg.p);
    for (std::size_t off = 0; off < n; off += 128)
        op2.process(mL.data() + off, mR.data() + off, 128);
    double monoMax = 0.0;
    for (std::size_t i = n - kWin; i < n; ++i)
        monoMax = std::max(monoMax, std::fabs(mL[i] - mR[i]));
    std::printf("[HOLOS-ILD] %-14s ILD_out %6.2f dB | ILD_perc %6.2f dB | gan %+6.2f dB | "
                "THD+N %7.2f dB | monoMax %.2e | pico s3 %.4f | techo %ld/%ld/%ld | coh %.3f\n",
                cfg.name, ildOut, ildPerc, gainDb, t.thdnDb, monoMax, ps.peak[2],
                ps.ceil[0], ps.ceil[1], ps.ceil[2], op.meanCoherence());
}

TEST(Measure518g, HolosDirectIldAblation) {
    std::printf("\n=== Ronda G1: HolosOperator directo, ILD 6 dB @1 kHz (GENEZI: greenBypass) ===\n");
    std::printf("    (entrada ILD 6.00 dB; NO_FIELD en cadena = 7.81 dB; ATR en cadena = 5.63 dB)\n");
    ivanna::HolosParams b = holosGeneziBase();
    measureHolosIld({"BASE", b});
    { auto p = b; p.spread = 0.0f; measureHolosIld({"SPREAD0", p}); }
    { auto p = b; p.headTracking = false; measureHolosIld({"HEADTRK_OFF", p}); }
    { auto p = b; p.distanceM = 1.0f; measureHolosIld({"DIST1.0", p}); }
    { auto p = b; p.proximityDb = 0.0f; measureHolosIld({"PROX0", p}); }
    { auto p = b; p.gamma = 0.5f; measureHolosIld({"GAMMA0.5", p}); }
    { auto p = b; p.harmonics = 0.0f; measureHolosIld({"HARM0", p}); }
    { auto p = b; p.warmth = 0.5f; measureHolosIld({"WARM0.5", p}); }
    { auto p = b; p.dynamics = 0.0f; measureHolosIld({"DYN0", p}); }
    { auto p = b; p.diffuse = 0.0f; measureHolosIld({"DIFF0", p}); }
    { auto p = b; p.roomRt60 = 0.05f; measureHolosIld({"RT60_0.05", p}); }
    { auto p = b; p.amount = 0.5f; measureHolosIld({"AMT0.5", p}); }
    { auto p = b; p.amount = 0.364f; measureHolosIld({"AMT0.364", p}); }
    { auto p = b; p.bandCount = 12; measureHolosIld({"BAND12", p}); }
    { auto p = b; p.width = 0.0f; measureHolosIld({"WIDTH0", p}); }
    { auto p = b; p.greenBypass = false; measureHolosIld({"GREEN_ON", p}); }
    { auto p = b; p.spread = 0.0f; p.harmonics = 0.0f; measureHolosIld({"SPREAD0+HARM0", p}); }
    // Telemetría por banda en BASE (tras un tono ILD 6 dB asentado).
    {
        const std::size_t n = 3 * 48000;
        const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
        std::vector<double> l(n), r(n);
        fillToneD(l, 1000.0, 0.7071);
        fillToneD(r, 1000.0, aR);
        ivanna::HolosOperator op;
        op.prepare(48000.0f);
        op.setParams(b);
        for (std::size_t off = 0; off < n; off += 128)
            op.process(l.data() + off, r.data() + off, 128);
        std::printf("    [telem BASE] banda: theta(rad) coh diffuseMix gammaDb widthGain\n");
        for (int band = 0; band < op.activeBandCount(); ++band) {
            const auto& s = op.bandState(band);
            std::printf("    [telem BASE] b%02d: th %+6.3f coh %.3f dMix %.3f gDb %+6.2f wG %.3f\n",
                        band, s.theta, s.coh, op.bandDiffuseMix(band), op.bandGammaDb(band),
                        op.bandWidthGain(band));
        }
    }
}

void measureHolosImd(const HolosCfg& cfg) {
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        inL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * t) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * t);
        inR[i] = inL[i];
    }
    std::vector<double> l = inL, r = inR;
    ivanna::HolosOperator op;
    op.prepare(48000.0f);
    op.setParams(cfg.p);
    for (std::size_t off = 0; off < n; off += 128)
        op.process(l.data() + off, r.data() + off, 128);
    bool finite = true;
    for (std::size_t i = 0; i < n; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
    ASSERT_TRUE(finite) << cfg.name << ": NaN/Inf";
    std::vector<float> lf(kWin);
    for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(l[n - kWin + i]);
    const double imd = imdSmpteDb(lf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
    const double g60 = dB20(ampAt(l.data() + (n - kWin), kWin, 60.0) / 0.5657);
    const double g7k = dB20(ampAt(l.data() + (n - kWin), kWin, 7000.0) / 0.1414);
    std::printf("[HOLOS-IMD] %-14s IMD %7.2f dB | gan 60Hz %+6.2f dB | 7kHz %+6.2f dB\n",
                cfg.name, imd, g60, g7k);
}

TEST(Measure518g, HolosDirectImd) {
    std::printf("\n=== Ronda G2: HolosOperator directo, IMD SMPTE (60 Hz + 7 kHz, 4:1) ===\n");
    std::printf("    (cadena: ATR -61.48 dB; NO_BRAIN -72.08 dB; NO_FIELD -60.73 dB)\n");
    ivanna::HolosParams b = holosGeneziBase();
    measureHolosImd({"BASE", b});
    { auto p = b; p.spread = 0.0f; measureHolosImd({"SPREAD0", p}); }
    { auto p = b; p.harmonics = 0.0f; measureHolosImd({"HARM0", p}); }
    { auto p = b; p.dynamics = 0.0f; measureHolosImd({"DYN0", p}); }
    { auto p = b; p.diffuse = 0.0f; measureHolosImd({"DIFF0", p}); }
    { auto p = b; p.amount = 0.364f; measureHolosImd({"AMT0.364", p}); }
    { auto p = b; p.greenBypass = false; measureHolosImd({"GREEN_ON", p}); }
    { auto p = b; p.amount = 0.0f; measureHolosImd({"AMT0_BYPASS", p}); }
}

// ── G3: FusedField directo ───────────────────────────────────────────────
FusedControls fieldGeneziBase() {
    FusedControls c;
    c.field.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.omniAmount = 0.0f;  // réplica de F2 (la cadena lo fuerza a 0 en GENEZI)
    c.clamp();
    return c;
}

void measureFieldDirect(const char* name, FusedControls c) {
    const std::size_t n = 3 * 48000;
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, aR);
    std::vector<double> l = inL, r = inR;
    FusedField f;
    f.prepare(kFs);
    f.setControls(c.field);
    f.process(l.data(), r.data(), static_cast<int>(n));
    bool finite = true;
    for (std::size_t i = 0; i < n; ++i)
        if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
    ASSERT_TRUE(finite) << name << ": NaN/Inf";
    const auto pL = phasorAt(l.data() + (n - kWin), kWin, 1000.0);
    const auto pR = phasorAt(r.data() + (n - kWin), kWin, 1000.0);
    const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
    const double gainDb = dB20(std::abs(pL) / 0.7071);
    std::vector<float> lf(kWin);
    for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(l[n - kWin + i]);
    const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
    // IMD (segunda pasada, bitono).
    std::vector<double> biL(n), biR(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double tt = static_cast<double>(i) / kFs;
        biL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * tt) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * tt);
        biR[i] = biL[i];
    }
    FusedField f2;
    f2.prepare(kFs);
    f2.setControls(c.field);
    f2.process(biL.data(), biR.data(), static_cast<int>(n));
    std::vector<float> bf(kWin);
    for (std::size_t i = 0; i < kWin; ++i) bf[i] = static_cast<float>(biL[n - kWin + i]);
    const double imd = imdSmpteDb(bf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
    // Mono.
    std::vector<double> mL(n), mR(n);
    fillToneD(mL, 1000.0, 0.7071);
    fillToneD(mR, 1000.0, 0.7071);
    FusedField f3;
    f3.prepare(kFs);
    f3.setControls(c.field);
    f3.process(mL.data(), mR.data(), static_cast<int>(n));
    double monoMax = 0.0;
    for (std::size_t i = n - kWin; i < n; ++i)
        monoMax = std::max(monoMax, std::fabs(mL[i] - mR[i]));
    std::printf("[FIELD] %-14s ILD_out %6.2f dB | gan %+6.2f dB | THD+N %7.2f dB | "
                "IMD %7.2f dB | monoMax %.2e\n",
                name, ildOut, gainDb, t.thdnDb, imd, monoMax);
}

TEST(Measure518g, FusedFieldDirect) {
    std::printf("\n=== Ronda G3: FusedField directo, GENEZI (omni=0 = F2) ===\n");
    measureFieldDirect("FIELD_BASE", fieldGeneziBase());
    { FusedControls c = fieldGeneziBase(); c.field.phiAmount = 0.0f; c.clamp();
      measureFieldDirect("FIELD_PHI0", c); }
    { FusedControls c = fieldGeneziBase(); c.field.omniAmount = 1.0f; c.clamp();
      measureFieldDirect("FIELD_OMNI1", c); }
    { FusedControls c = fieldGeneziBase(); c.field.amount = 0.364f; c.clamp();
      measureFieldDirect("FIELD_AMT0.364", c); }
    { FusedControls c = fieldGeneziBase(); c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
      measureFieldDirect("FIELD_OFF", c); }
}

// ── G4: cadena con knobs de campo ────────────────────────────────────────
FusedControls cfgGeneziAtrevida() {
    FusedControls c;
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.mode = ivanna::OmegaOutputMode::GENEZI;
    c.clamp();
    return c;
}
struct ChainRunOut {
    std::vector<double> l, r;
    bool finite = true;
};
ChainRunOut runChain(FusedChain& chain, const std::vector<double>& inL,
                     const std::vector<double>& inR) {
    ChainRunOut o;
    o.l = inL;
    o.r = inR;
    chain.process(o.l.data(), o.r.data(), static_cast<int>(o.l.size()));
    for (std::size_t i = 0; i < o.l.size(); ++i)
        if (!std::isfinite(o.l[i]) || !std::isfinite(o.r[i])) o.finite = false;
    return o;
}

void measureChainField(const char* name, FusedControls c) {
    // Una sola FusedChain viva a la vez (es grande: tres en pila
    // desbordan el marco de 8 MB, como advierte 20f F3).
    const std::size_t n = 3 * 48000;
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
    double ildOut = 0.0, gainDb = 0.0, thdnDb = 0.0, imd = 0.0, monoMax = 0.0;
    {
        std::vector<double> inL(n), inR(n);
        fillToneD(inL, 1000.0, 0.7071);
        fillToneD(inR, 1000.0, aR);
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        ChainRunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const auto pL = phasorAt(o.l.data() + (n - kWin), kWin, 1000.0);
        const auto pR = phasorAt(o.r.data() + (n - kWin), kWin, 1000.0);
        ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
        gainDb = dB20(std::abs(pL) / 0.7071);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(o.l[n - kWin + i]);
        thdnDb = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0).thdnDb;
    }
    {
        // IMD.
        std::vector<double> biL(n), biR(n);
        for (std::size_t i = 0; i < n; ++i) {
            const double tt = static_cast<double>(i) / kFs;
            biL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * tt) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * tt);
            biR[i] = biL[i];
        }
        FusedChain chain2;
        chain2.prepare(kFs);
        chain2.setControls(c);
        ChainRunOut o2 = runChain(chain2, biL, biR);
        ASSERT_TRUE(o2.finite) << name << " IMD: NaN/Inf";
        std::vector<float> bf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) bf[i] = static_cast<float>(o2.l[n - kWin + i]);
        imd = imdSmpteDb(bf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
    }
    {
        // Mono.
        std::vector<double> mL(n), mR(n);
        fillToneD(mL, 1000.0, 0.7071);
        fillToneD(mR, 1000.0, 0.7071);
        FusedChain chain3;
        chain3.prepare(kFs);
        chain3.setControls(c);
        ChainRunOut o3 = runChain(chain3, mL, mR);
        ASSERT_TRUE(o3.finite) << name << " mono: NaN/Inf";
        for (std::size_t i = n - kWin; i < n; ++i)
            monoMax = std::max(monoMax, std::fabs(o3.l[i] - o3.r[i]));
    }
    std::printf("[CHAIN] %-16s ILD_out %6.2f dB | gan %+6.2f dB | THD+N %7.2f dB | "
                "IMD %7.2f dB | monoMax %.2e\n",
                name, ildOut, gainDb, thdnDb, imd, monoMax);
}

TEST(Measure518g, ChainFieldKnobs) {
    std::printf("\n=== Ronda G4: cadena, knobs de campo via FieldControls ===\n");
    std::printf("    (base b2: ATR ILD 5.63 | THD+N 1k -80.26 | IMD -61.48 | monoMax 1.59e-03)\n");
    measureChainField("GENEZI_ATR", cfgGeneziAtrevida());
    { FusedControls c = cfgGeneziAtrevida();
      c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
      measureChainField("NO_FIELD", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.phiAmount = 0.0f; c.clamp();
      measureChainField("NO_PHI", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.amount = 0.5f; c.clamp();
      measureChainField("AMT0.5", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.amount = 0.364f; c.clamp();
      measureChainField("AMT0.364", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.amount = 0.7f; c.clamp();
      measureChainField("AMT0.7", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.harmonics = 0.0f; c.clamp();
      measureChainField("HARM0", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.pumping = 1.0f; c.clamp();
      measureChainField("PUMP1_DYN0", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.gamma = 0.5f; c.clamp();
      measureChainField("GAMMA0.5", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.warmth = 0.5f; c.clamp();
      measureChainField("WARM0.5", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.roomRt60 = 0.05f; c.clamp();
      measureChainField("RT60_0.05", c); }
    { FusedControls c = cfgGeneziAtrevida(); c.field.diffuse = 0.0f; c.clamp();
      measureChainField("DIFF0", c); }
}

// ── G5: transitorio s1 en punto compilado ────────────────────────────────
TEST(Measure518g, CompiledTransientField) {
    std::printf("\n=== Ronda G5: transitorio s1 en punto compilado (trim +5.149, roomWet 1.0, punch 1.0) ===\n");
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
        ChainRunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const PerSec ps = perSec(o.l, o.r);
        std::printf("%-16s %8.4f %8.4f %8.4f %8ld %8ld %8ld\n", name, ps.peak[0], ps.peak[1],
                    ps.peak[2], ps.ceil[0], ps.ceil[1], ps.ceil[2]);
    };
    // Compilar el punto (mismo patrón que 20f F3).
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
    measure("COMP_FULL", base);
    { FusedControls c = base;
      c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
      measure("COMP_NO_FIELD", c); }
    { FusedControls c = base; c.field.phiAmount = 0.0f; c.clamp();
      measure("COMP_NO_PHI", c); }
    { FusedControls c = base; c.field.amount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
      measure("COMP_PHI_ONLY", c); }
    { FusedControls c = base; c.field.harmonics = 0.0f; c.clamp();
      measure("COMP_HARM0", c); }
    { FusedControls c = base; c.field.amount = 0.364f; c.clamp();
      measure("COMP_AMT0.364", c); }
    // Controles: ¿la sala (roomWet 1.0) es la que empuja el pico?
    { FusedControls c = base; c.listenerRoom.roomWet = 0.22f; c.clamp();
      measure("COMP_ROOM0.22", c); }
    { FusedControls c = base; c.tonal.trimDb = 0.0f; c.clamp();
      measure("COMP_TRIM0", c); }
}

}  // namespace
