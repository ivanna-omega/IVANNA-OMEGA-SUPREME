// test_518_fisica_nueva_20h.cpp — VÍA 1, 518: Bloque 4 (SALA VIVA).
//
// Atribución de la ganancia de la sala antes de normalizar:
//  H1) Sala directa (FusedListenerRoom sola, sin cadena ni TΩ): tono
//      1 kHz/100 Hz/8 kHz + multitono por banda, SIN BRIR (vía del arnés
//      20b: el arnés nunca sintetiza la BRIR) y CON BRIR sintetizada
//      (vía de producción, IvannaFusionCore).
//  H2) Campo difuso SDRF directo: ganancia por tono en régimen + THD+N
//      @1 kHz + |H(f)| por respuesta al impulso (delta -> DFT por banda).
//  H3) Cadena SOLO_ROOM con BRIR sintetizada (vía de producción) vs sin
//      ella: THD+N, ganancia, techo @1 kHz -3 dBFS.
//  H4) Transitorio s1 en punto compilado (trim +5.149): roomWet 0 / 0.22
//      / 1.0 — ¿la sala aporta o mitiga el sobrepico? (G5 medía 21 @1.0
//      y 118 @0.22; falta el 0.0.)
// Solo 2.0+ (GENEZI). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_listener_room.hpp"
#include "../fused/sdrf_diffuse_field.hpp"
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
FusedControls cfgSolo(int op) {  // 2 = room
    FusedControls base = cfgGeneziAtrevida();
    FusedControls n = cfgNeutral();
    n.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    n.field.mode = ivanna::OmegaOutputMode::GENEZI;
    if (op == 2) n.listenerRoom = base.listenerRoom;
    n.clamp();
    return n;
}

// ── H1: sala directa ────────────────────────────────────────────────────
void measureRoomDirect(const char* name, bool brir) {
    const std::size_t n = 3 * 48000;
    ListenerRoomControls c;
    c.clamp();
    FusedListenerRoom room;
    room.prepare(kFs);
    room.setControls(c);
    if (brir) room.synthesizeMasterStudioBrir(0.34f);
    std::printf("[H1] %-18s rirLoaded=%d effWet=%.3f\n", name, room.rirLoaded() ? 1 : 0,
                room.effectiveRoomWet());
    for (double f : {100.0, 1000.0, 8000.0}) {
        std::vector<double> l(n), r(n);
        fillToneD(l, f, 0.7071);
        fillToneD(r, f, 0.7071);
        room.process(l.data(), r.data(), static_cast<int>(n));
        bool finite = true;
        long ceilHits = 0;
        double peak = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
            peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
            if (std::fabs(l[i]) >= kCeil || std::fabs(r[i]) >= kCeil) ++ceilHits;
        }
        ASSERT_TRUE(finite) << name << " f=" << f << ": NaN/Inf";
        const double* L = l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, f);
        const auto ph = phasorAt(L, kWin, f);
        const double gainDb = dB20(std::abs(ph) / 0.7071);
        std::printf("[H1] %-18s f=%5.0f THD+N %7.2f dB | gan %+6.2f dB | fase %+6.3f rad | "
                    "pico %.4f | techo %ld\n",
                    name, f, t.thdnDb, gainDb, std::arg(ph), peak, ceilHits);
    }
    // Multitono por banda.
    {
        std::vector<double> l(n), r(n);
        fillMultitone(l, 0.7071);
        fillMultitone(r, 0.7071);
        room.process(l.data(), r.data(), static_cast<int>(n));
        const double* L = l.data() + (n - kWin);
        const double* in = l.data();  // la entrada ya no existe; rellenar de nuevo
        std::vector<double> inL(n);
        fillMultitone(inL, 0.7071);
        const double* inW = inL.data() + (n - kWin);
        (void)in;
        std::printf("[H1] %-18s multitono:", name);
        double sum = 0.0, mn = 1e9, mx = -1e9;
        for (double f : bandFreqs()) {
            const double g = dB20(ampAt(L, kWin, f) / ampAt(inW, kWin, f));
            sum += g; mn = std::min(mn, g); mx = std::max(mx, g);
            std::printf(" %+6.2f", g);
        }
        std::printf(" | media %+6.2f min %+6.2f max %+6.2f\n",
                    sum / bandFreqs().size(), mn, mx);
    }
}

TEST(Measure518h, RoomDirect) {
    std::printf("\n=== Ronda H1: sala directa (sin cadena, sin TΩ) ===\n");
    measureRoomDirect("ROOM_NO_BRIR", false);
    measureRoomDirect("ROOM_BRIR0.34", true);
}

// ── H2: SDRF directo ────────────────────────────────────────────────────
TEST(Measure518h, SdrfDirect) {
    std::printf("\n=== Ronda H2: campo difuso SDRF directo (rt60 0.34, rho 0.22) ===\n");
    const std::size_t n = 3 * 48000;
    // Ganancia por tono en régimen.
    for (double f : {100.0, 315.0, 630.0, 800.0, 1000.0, 3150.0, 8000.0, 10000.0}) {
        std::vector<double> l(n), r(n), oL(n), oR(n);
        fillToneD(l, f, 0.7071);
        fillToneD(r, f, 0.7071);
        SdrfDiffuseField d;
        d.prepare(kFs);
        d.setRt60(0.34f);
        d.setDensity(0.22f);
        d.process(l.data(), r.data(), oL.data(), oR.data(), static_cast<int>(n));
        const double* L = oL.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, f);
        const auto ph = phasorAt(L, kWin, f);
        std::printf("[H2] SDRF f=%5.0f |H| %+6.2f dB | fase %+6.3f rad | THD+N %7.2f dB\n",
                    f, dB20(std::abs(ph) / 0.7071), std::arg(ph), t.thdnDb);
    }
    // |H(f)| por respuesta al impulso (delta 1.0, 1 s de cola).
    {
        const std::size_t m = 48000;
        std::vector<double> l(m, 0.0), r(m, 0.0), oL(m, 0.0), oR(m, 0.0);
        l[0] = 1.0; r[0] = 1.0;
        SdrfDiffuseField d;
        d.prepare(kFs);
        d.setRt60(0.34f);
        d.setDensity(0.22f);
        d.process(l.data(), r.data(), oL.data(), oR.data(), static_cast<int>(m));
        double e = 0.0, pk = 0.0;
        for (std::size_t i = 0; i < m; ++i) {
            e += oL[i] * oL[i];
            pk = std::max(pk, std::fabs(oL[i]));
        }
        std::printf("[H2] SDRF impulso: energia %.4f | pico %.4f | |H(f)| por banda (dB):", e, pk);
        for (double f : bandFreqs()) {
            const double mag = ampAt(oL.data(), m, f);  // proyección ~ |H(f)| (delta=1)
            std::printf(" %+5.2f", dB20(mag));
        }
        std::printf("\n");
    }
    // |H(f)| del camino wet de la sala con BRIR: impulso por la sala.
    {
        const std::size_t m = 48000;
        std::vector<double> l(m, 0.0), r(m, 0.0);
        l[0] = 1.0; r[0] = 1.0;
        ListenerRoomControls c;
        c.clamp();
        FusedListenerRoom room;
        room.prepare(kFs);
        room.setControls(c);
        room.synthesizeMasterStudioBrir(0.34f);
        room.process(l.data(), r.data(), static_cast<int>(m));
        double e = 0.0;
        for (std::size_t i = 0; i < m; ++i) e += l[i] * l[i];
        std::printf("[H2] ROOM+BRIR impulso: energia %.4f | |Hwet(f)| por banda (dB, incl. mezcla):",
                    e);
        for (double f : bandFreqs()) {
            const double mag = ampAt(l.data(), m, f);
            std::printf(" %+5.2f", dB20(mag));
        }
        std::printf("\n");
    }
    // Mismo impulso sin BRIR (SDRF desde seco).
    {
        const std::size_t m = 48000;
        std::vector<double> l(m, 0.0), r(m, 0.0);
        l[0] = 1.0; r[0] = 1.0;
        ListenerRoomControls c;
        c.clamp();
        FusedListenerRoom room;
        room.prepare(kFs);
        room.setControls(c);
        room.process(l.data(), r.data(), static_cast<int>(m));
        double e = 0.0;
        for (std::size_t i = 0; i < m; ++i) e += l[i] * l[i];
        std::printf("[H2] ROOM_SIN_BRIR impulso: energia %.4f | |Hwet(f)| por banda (dB):", e);
        for (double f : bandFreqs()) {
            const double mag = ampAt(l.data(), m, f);
            std::printf(" %+5.2f", dB20(mag));
        }
        std::printf("\n");
    }
}

// ── H3: cadena SOLO_ROOM con BRIR (vía de producción) ───────────────────
TEST(Measure518h, ChainSoloRoomBrir) {
    std::printf("\n=== Ronda H3: cadena SOLO_ROOM @1 kHz -3 dBFS, con/sin BRIR ===\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
    auto measure = [&](const char* name, bool brir) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(cfgSolo(2));
        if (brir) chain.listenerRoom().synthesizeMasterStudioBrir(0.34f);
        std::vector<double> l = inL, r = inR;
        chain.process(l.data(), r.data(), static_cast<int>(n));
        bool finite = true;
        double peak = 0.0;
        long ceilHits = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i])) finite = false;
            peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
            if (std::fabs(l[i]) >= kCeil || std::fabs(r[i]) >= kCeil) ++ceilHits;
        }
        ASSERT_TRUE(finite) << name << ": NaN/Inf";
        const double* L = l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const PerSec ps = perSec(l, r);
        std::printf("[H3] %-22s rirLoaded=%d THD+N %7.2f dB | gan %+6.2f dB | pico %.4f | "
                    "techo %ld (s1/s2/s3 %ld/%ld/%ld)\n",
                    name, chain.listenerRoom().rirLoaded() ? 1 : 0, t.thdnDb,
                    dB20(ampAt(L, kWin, 1000.0) / 0.7071), peak, ceilHits,
                    ps.ceil[0], ps.ceil[1], ps.ceil[2]);
    };
    measure("SOLO_ROOM_SIN_BRIR", false);
    measure("SOLO_ROOM_CON_BRIR", true);
}

// ── H4: s1 compilado vs roomWet ──────────────────────────────────────────
TEST(Measure518h, CompiledTransientRoomWet) {
    std::printf("\n=== Ronda H4: transitorio s1 compilado (trim +5.149) vs roomWet ===\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, 0.7071);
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
    auto measure = [&](const char* name, FusedControls c) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        std::vector<double> l = inL, r = inR;
        chain.process(l.data(), r.data(), static_cast<int>(n));
        ASSERT_TRUE(std::isfinite(l[0]) && std::isfinite(r[0])) << name << ": NaN/Inf";
        const PerSec ps = perSec(l, r);
        std::printf("[H4] %-16s pk_s1 %.4f pk_s2 %.4f pk_s3 %.4f techo_s1 %ld techo_s2 %ld "
                    "techo_s3 %ld\n",
                    name, ps.peak[0], ps.peak[1], ps.peak[2], ps.ceil[0], ps.ceil[1], ps.ceil[2]);
    };
    measure("COMP_FULL", base);
    { FusedControls c = base; c.listenerRoom.roomWet = 0.0f; c.clamp();
      measure("COMP_ROOM0", c); }
    { FusedControls c = base; c.listenerRoom.roomWet = 0.22f; c.clamp();
      measure("COMP_ROOM0.22", c); }
    { FusedControls c = base; c.listenerRoom.roomWet = 1.0f; c.clamp();
      measure("COMP_ROOM1.0", c); }
    // Sala sola en punto compilado (roomWet 1.0, resto neutro): ¿su s1?
    { FusedControls c = cfgNeutral();
      c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
      c.field.mode = ivanna::OmegaOutputMode::GENEZI;
      c.listenerRoom = base.listenerRoom; c.clamp();
      measure("COMP_SOLO_ROOM", c); }
}

// ── H5: ¿de dónde sale el THD+N -60.6 dB de la sala CON BRIR? ───────────
// Hipótesis: (a) saturación softReflect/Kerr del SDRF (depende de nivel);
// (b) energía del arranque atrapada en el lazo SDRF g=1 sin decaimiento
// (no depende de nivel, no decae con el tiempo); (c) modulación lenta
// (bandas laterales, no armónicos). Se distingue por nivel, duración y
// espectro del residuo.
TEST(Measure518h, BrirDistortionMechanism) {
    std::printf("\n=== Ronda H5: mecanismo de distorsión de la sala CON BRIR @1 kHz ===\n");
    // (a) Dependencia de nivel, sala directa con BRIR.
    for (double amp : {0.7071, 0.1778, 0.0707}) {
        const std::size_t n = 3 * 48000;
        std::vector<double> l(n), r(n);
        fillToneD(l, 1000.0, amp);
        fillToneD(r, 1000.0, amp);
        ListenerRoomControls c;
        c.clamp();
        FusedListenerRoom room;
        room.prepare(kFs);
        room.setControls(c);
        room.synthesizeMasterStudioBrir(0.34f);
        room.process(l.data(), r.data(), static_cast<int>(n));
        const double* L = l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const double fund = ampAt(L, kWin, 1000.0);
        std::printf("[H5] ROOM_BRIR amp=%.4f THD+N %7.2f dB | gan %+6.2f dB | "
                    "H2 %7.2f H3 %7.2f H5 %7.2f | f-375 %7.2f f+375 %7.2f\n",
                    amp, t.thdnDb, dB20(fund / amp),
                    dB20(ampAt(L, kWin, 2000.0) / fund),
                    dB20(ampAt(L, kWin, 3000.0) / fund),
                    dB20(ampAt(L, kWin, 5000.0) / fund),
                    dB20(ampAt(L, kWin, 625.0) / fund),
                    dB20(ampAt(L, kWin, 1375.0) / fund));
    }
    // (b) Duración: tono 6 s con BRIR, THD+N por segundo (¿decae o crece?).
    {
        const std::size_t n = 6 * 48000;
        std::vector<double> l(n), r(n);
        fillToneD(l, 1000.0, 0.7071);
        fillToneD(r, 1000.0, 0.7071);
        ListenerRoomControls c;
        c.clamp();
        FusedListenerRoom room;
        room.prepare(kFs);
        room.setControls(c);
        room.synthesizeMasterStudioBrir(0.34f);
        room.process(l.data(), r.data(), static_cast<int>(n));
        for (int s = 1; s < 6; ++s) {
            const double* L = l.data() + static_cast<std::size_t>(s) * 48000;
            std::vector<float> lf(kWin);
            for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
            const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
            std::printf("[H5] ROOM_BRIR 6s segundo %d THD+N %7.2f dB\n", s + 1, t.thdnDb);
        }
    }
    // (b2) Arranque con fundido de 0.5 s (raised-cosine): ¿cae el residuo?
    {
        const std::size_t n = 3 * 48000;
        std::vector<double> l(n), r(n);
        for (std::size_t i = 0; i < n; ++i) {
            const double env = (i < 24000)
                ? 0.5 * (1.0 - std::cos(kPi * static_cast<double>(i) / 24000.0)) : 1.0;
            l[i] = env * 0.7071 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / kFs);
            r[i] = l[i];
        }
        ListenerRoomControls c;
        c.clamp();
        FusedListenerRoom room;
        room.prepare(kFs);
        room.setControls(c);
        room.synthesizeMasterStudioBrir(0.34f);
        room.process(l.data(), r.data(), static_cast<int>(n));
        const double* L = l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        std::printf("[H5] ROOM_BRIR fundido 0.5s THD+N %7.2f dB (vs abrupto arriba)\n", t.thdnDb);
    }
    // (d) SDRF directo con lazo g=1 (rt60 0, difusión pura, como con BRIR)
    // vs g<1 (rt60 0.34): ¿el lazo sin pérdida genera el residuo?
    for (float rt : {0.34f, 0.0f}) {
        const std::size_t n = 3 * 48000;
        std::vector<double> l(n), r(n), oL(n), oR(n);
        fillToneD(l, 1000.0, 0.7071);
        fillToneD(r, 1000.0, 0.7071);
        SdrfDiffuseField d;
        d.prepare(kFs);
        d.setRt60(rt);
        d.setDensity(0.22f);
        d.process(l.data(), r.data(), oL.data(), oR.data(), static_cast<int>(n));
        const double* L = oL.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, 1000.0);
        const double fund = ampAt(L, kWin, 1000.0);
        std::printf("[H5] SDRF rt60=%.2f |H| %+6.2f dB THD+N %7.2f dB | H2 %7.2f H3 %7.2f "
                    "f-375 %7.2f f+375 %7.2f | storedE %.4f\n",
                    rt, dB20(fund / 0.7071), t.thdnDb,
                    dB20(ampAt(L, kWin, 2000.0) / fund),
                    dB20(ampAt(L, kWin, 3000.0) / fund),
                    dB20(ampAt(L, kWin, 625.0) / fund),
                    dB20(ampAt(L, kWin, 1375.0) / fund), d.storedEnergy());
    }
}

// ── H6: cola/RT60 de la sala por IMPULSO (no por ráfaga) ───────────────
// La ráfaga de tono NO sirve para medir la cola: la puerta de silencio
// del SDRF (armada tras ≥100 ms de entrada sostenida) funde la salida a
// cero en 15 ms al llegar el silencio y vacía el estado — la "cola"
// medida sería la puerta, no la sala. Un impulso aislado no arma la
// puerta (como en los tests SDRF de cola RT60) y la cola se mide intacta.
// Se reporta RT60 por ajuste de pendiente en la ventana -10..-40 dB
// (como SlopeFitT60 de test_fused_listener_room) + niveles por ventana.
TEST(Measure518h, RoomTailRt60) {
    std::printf("\n=== Ronda H6: cola de la sala por impulso (RT60 por pendiente -10..-40 dB) ===\n");
    const std::size_t n = 96000;  // 2 s
    auto measure = [&](const char* name, bool brir) {
        std::vector<double> l(n, 0.0), r(n, 0.0);
        l[0] = 1.0; r[0] = 1.0;
        ListenerRoomControls c;
        c.clamp();
        FusedListenerRoom room;
        room.prepare(kFs);
        room.setControls(c);
        if (brir) room.synthesizeMasterStudioBrir(0.34f);
        room.process(l.data(), r.data(), static_cast<int>(n));
        // Energía por bloque de 10 ms, regresión en -10..-40 dB.
        const int blk = 480, nb = static_cast<int>(n) / blk;
        std::vector<double> e(static_cast<std::size_t>(nb), 0.0);
        double eMax = 0.0;
        for (int b = 0; b < nb; ++b) {
            double p = 0.0;
            for (int i = 0; i < blk; ++i) p += l[static_cast<std::size_t>(b * blk + i)] *
                                              l[static_cast<std::size_t>(b * blk + i)];
            e[static_cast<std::size_t>(b)] = p;
            eMax = std::max(eMax, p);
        }
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        int cnt = 0;
        for (int b = 0; b < nb; ++b) {
            const double db = 10.0 * std::log10(e[static_cast<std::size_t>(b)] / eMax + 1e-20);
            if (db <= -10.0 && db >= -40.0) {
                const double t = b * 0.01;
                sx += t; sy += db; sxx += t * t; sxy += t * db; ++cnt;
            }
        }
        const double rt60 = (cnt >= 3) ? -60.0 / ((cnt * sxy - sx * sy) / (cnt * sxx - sx * sx)) : -1.0;
        double eTot = 0.0, pk = 0.0;
        for (double v : e) eTot += v;
        for (double v : l) pk = std::max(pk, std::fabs(v));
        // Nivel de cola tardía: energía 1.0-2.0 s rel. a energía total.
        double eLate = 0.0;
        for (int b = 100; b < nb; ++b) eLate += e[static_cast<std::size_t>(b)];
        std::printf("[H6] %-16s RT60(pendiente) %.3f s (n=%d) | energia total %.4f | "
                    "cola 1-2 s %6.1f dB rel. total | pico %.4f\n",
                    name, rt60, cnt, eTot, dB20(std::sqrt(eLate / std::max(eTot, 1e-20))), pk);
    };
    measure("ROOM_NO_BRIR", false);
    measure("ROOM_BRIR0.34", true);
}

}  // namespace
