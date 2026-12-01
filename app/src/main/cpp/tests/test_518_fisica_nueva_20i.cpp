// test_518_fisica_nueva_20i.cpp — VÍA 1, 518: Bloque 5 (TΩ / matriz Kirkeby).
//
// (1) Matriz directa: M[k] = computeSpeakersMatrixBin por banda 40 Hz–16 kHz
//     (geometría viva span 0.90 m / dist 0.85 m): |m00|, |m01|, suma mono
//     eléctrica |m00+m01|, β(f), ganancia peor caso pre-tope y escala del
//     tope maxBoost. Residuo de inversión A·W con la planta A(ω) reconstruida
//     con las mismas fórmulas que computeSpeakersMatrixBin (4 caminos +
//     esfera rígida): diagonal y diafonía residual al oído, mono al oído
//     @0.85 m (modelo) y @3.0 m (geometría real de escucha de Esse).
// (2) A través de la cadena (kernel LTI D10 vivo): SOLO_TRANSD (= TΩ sola,
//     transductor identidad) vs SOLO_TRANSD sin TΩ (control ~0 dB), y
//     ablación GENEZI_ATR vs ABL_NO_TOMEGA: multitono por banda, THD+N
//     @100/1k/8k, IMD SMPTE, ILD.
// (3) Respuesta AL OÍDO a través de la cadena: fasores de salida × planta
//     A(f) por banda (multitono) y armónicos H2–H5 del tono 1 kHz al oído:
//     ¿el rolloff HF eléctrico es pre-compensación correcta o pérdida tonal?
//     ¿la mejora de THD+N sobrevive al oído?
// (3b) ILD al oído: tono 1 kHz con ILD_in 6 dB; fasores de salida × planta
//     A(f) @0.85 m y @3.0 m. La métrica κ=0.3 del arnés 20 no modela la
//     restauración XTC; esta es la ILD que realmente llega al oído.
// (4) Transitorio s1 en punto compilado (trim +5.149) con/sin TΩ.
// (5) Candidatos de re-calibración (solo cálculo directo, sin tocar
//     producción): barrido regHigh / maxBoostDb / regMid — planitud al oído,
//     tope de ganancia y diafonía residual.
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
#include "../fused/physical_head_model.hpp"
#include "../fused/unified_field_kernel.hpp"
#include "ivanna_measure.hpp"

using namespace ivanna::fused;
using namespace ivanna::measure;

namespace {

constexpr double kFs = 48000.0;
constexpr double kCeil = 0.9885531;  // techo duro −0.1 dBFS (APEX)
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
// Un solo operador enganchado (resto neutro) en GENEZI (copia de 20b).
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

// ── Planta acústica A(ω) ─────────────────────────────────────────────────
// Réplica EXACTA de la planta interna de computeSpeakersMatrixBin
// (unified_field_kernel.hpp): 4 caminos (retardo + 1/d, normalizados a
// dRef) + difracción de esfera rígida conjugada. Sirve para medir la
// respuesta AL OÍDO: oído = A · (salida eléctrica de la cadena).
struct Plant2x2 {
    std::complex<double> a00, a01, a10, a11;
};
Plant2x2 plantAt(double freqHz, double spanM, double distM,
                 ivanna::physical::RigidSphereWorkspace& ws) {
    const double a = 0.0875;    // kHeadRadiusM
    const double cSound = 343.0;
    const double halfSpan = std::clamp(spanM, 0.15, 5.0) * 0.5;
    const double zDist = std::clamp(distM, 0.25, 6.0);
    const double dxL = -halfSpan;
    const double dxR = +halfSpan;
    const double dLL = std::hypot(dxL + a, zDist);
    const double dLR = std::hypot(dxL - a, zDist);
    const double dRL = std::hypot(dxR + a, zDist);
    const double dRR = std::hypot(dxR - a, zDist);
    const double rCenterL = std::hypot(dxL, zDist);
    const double rCenterR = std::hypot(dxR, zDist);
    const double cgLL = std::clamp(dxL / rCenterL, -1.0, 1.0);
    const double cgLR = std::clamp(-dxL / rCenterL, -1.0, 1.0);
    const double cgRL = std::clamp(dxR / rCenterR, -1.0, 1.0);
    const double cgRR = std::clamp(-dxR / rCenterR, -1.0, 1.0);
    const std::complex<double> sLL = std::conj(
        ivanna::physical::rigidSphereTransfer(freqHz, cgLL, a, cSound, ws));
    const std::complex<double> sLR = std::conj(
        ivanna::physical::rigidSphereTransfer(freqHz, cgLR, a, cSound, ws));
    const std::complex<double> sRL = std::conj(
        ivanna::physical::rigidSphereTransfer(freqHz, cgRL, a, cSound, ws));
    const std::complex<double> sRR = std::conj(
        ivanna::physical::rigidSphereTransfer(freqHz, cgRR, a, cSound, ws));
    const double dRef = 0.5 * (dLL + dRR);
    const double omega = 2.0 * kPi * freqHz;
    auto pathTransfer = [&](double d, const std::complex<double>& diff) {
        const double mag = dRef / std::max(d, 0.1);
        const double ph = -omega * (d - dRef) / cSound;
        return mag * std::exp(std::complex<double>(0.0, ph)) * diff;
    };
    Plant2x2 A;
    A.a00 = pathTransfer(dLL, sLL);
    A.a01 = pathTransfer(dRL, sRL);
    A.a10 = pathTransfer(dLR, sLR);
    A.a11 = pathTransfer(dRR, sRR);
    return A;
}
// β(ω) de computeSpeakersMatrixBin (misma fórmula).
double betaAt(double freqHz, const apex::SpeakerPairPhysics& sp) {
    const double fCutLow = std::clamp(sp.bassXoverHz, 40.0, 250.0);
    const double lowRoll = 1.0 / (1.0 + std::pow(freqHz / fCutLow, 4.0));
    const double hiWeight = std::clamp((freqHz - 5000.0) / 5000.0, 0.0, 1.0);
    return sp.regMid + hiWeight * (sp.regHigh - sp.regMid) + lowRoll * 4.0;
}
// Solver Kirkeby SIN el tope maxBoost: W_raw = (A^H A + βI)^{-1} A^H.
// Devuelve además la ganancia peor caso (norma de fila) pre-tope.
struct RawSolve {
    apex::ComplexMatrix2x2 w;
    double worstGain = 0.0;  // lineal, pre-tope
};
RawSolve solveUncapped(const Plant2x2& A, double beta) {
    const double r00 = std::norm(A.a00) + std::norm(A.a10) + beta;
    const double r11 = std::norm(A.a01) + std::norm(A.a11) + beta;
    const std::complex<double> r01 = std::conj(A.a00) * A.a01 + std::conj(A.a10) * A.a11;
    const double det = r00 * r11 - std::norm(r01);
    RawSolve out;
    if (!(det > 1e-18) || !std::isfinite(det)) return out;
    const double invDet = 1.0 / det;
    const std::complex<double> inv00(r11 * invDet, 0.0);
    const std::complex<double> inv01 = -r01 * invDet;
    const std::complex<double> inv10 = -std::conj(r01) * invDet;
    const std::complex<double> inv11(r00 * invDet, 0.0);
    out.w.m00 = inv00 * std::conj(A.a00) + inv01 * std::conj(A.a01);
    out.w.m01 = inv00 * std::conj(A.a10) + inv01 * std::conj(A.a11);
    out.w.m10 = inv10 * std::conj(A.a00) + inv11 * std::conj(A.a01);
    out.w.m11 = inv10 * std::conj(A.a10) + inv11 * std::conj(A.a11);
    out.worstGain = std::max(std::abs(out.w.m00) + std::abs(out.w.m01),
                             std::abs(out.w.m10) + std::abs(out.w.m11));
    return out;
}

// (1) Matriz directa + residuo de inversión al oído.
TEST(Measure518i, DirectMatrix) {
    std::printf("\n=== Bloque 5 (1): matriz Kirkeby directa, por banda ===\n");
    std::printf("Geometria viva: span 0.90 m / dist 0.85 m / a 0.0875 m / c 343.\n");
    apex::UnifiedFieldWorkspace ws;
    const apex::SpeakerPairPhysics sp;  // defaults vivos
    const double maxLin = std::pow(10.0, sp.maxBoostDb / 20.0);
    std::printf("%6s %7s %7s %8s %7s %9s %9s | %6s %6s\n", "f(Hz)", "|m00|", "|m01|",
                "monoElec", "beta", "worstPre", "capScale", "f(Hz)", "beta");
    double sumElec = 0.0, mnElec = 1e9, mxElec = -1e9, sumHfElec = 0.0;
    int nHf = 0;
    for (double f : bandFreqs()) {
        const apex::ComplexMatrix2x2 W =
            apex::computeSpeakersMatrixBin(f, sp, ws.sphereWs);
        const Plant2x2 A = plantAt(f, 0.90, 0.85, ws.sphereWs);
        const double beta = betaAt(f, sp);
        const RawSolve raw = solveUncapped(A, beta);
        const double capScale = (raw.worstGain > maxLin && raw.worstGain > 1e-12)
                                    ? maxLin / raw.worstGain : 1.0;
        const double monoElec = dB20(std::abs(W.m00 + W.m01));
        sumElec += monoElec; mnElec = std::min(mnElec, monoElec); mxElec = std::max(mxElec, monoElec);
        if (f >= 8000.0) { sumHfElec += monoElec; ++nHf; }
        std::printf("%6.0f %+7.2f %+7.2f %+8.2f %7.3f %+9.2f %+9.2f | %6.0f %6.3f\n",
                    f, dB20(std::abs(W.m00)), dB20(std::abs(W.m01)), monoElec, beta,
                    dB20(raw.worstGain), dB20(capScale), f, beta);
        ASSERT_TRUE(std::isfinite(monoElec)) << "f=" << f << ": matriz no finita";
    }
    std::printf("[directa] monoElec media %+6.2f min %+6.2f max %+6.2f | media HF(8-16k) %+6.2f dB\n",
                sumElec / bandFreqs().size(), mnElec, mxElec, sumHfElec / nHf);

    // Residuo de inversión A·W al oído (mono): diagonal y diafonía.
    std::printf("\n--- Residuo A*W al oido (mono in -> oido L/R), dB ---\n");
    std::printf("%6s %8s %8s %8s %8s %8s %8s\n", "f(Hz)", "AW00", "AW01", "AW10", "AW11",
                "o85_L", "o85_R");
    double sumO85 = 0.0, mnO85 = 1e9, mxO85 = -1e9, sumHfO85 = 0.0;
    double sumO3 = 0.0, mnO3 = 1e9, mxO3 = -1e9, sumHfO3 = 0.0;
    double maxCross = -1e9;
    int nHf2 = 0;
    for (double f : bandFreqs()) {
        const apex::ComplexMatrix2x2 W =
            apex::computeSpeakersMatrixBin(f, sp, ws.sphereWs);
        const Plant2x2 A85 = plantAt(f, 0.90, 0.85, ws.sphereWs);
        const Plant2x2 A3 = plantAt(f, 0.90, 3.0, ws.sphereWs);
        // AW (modelo 0.85 m)
        const std::complex<double> aw00 = A85.a00 * W.m00 + A85.a01 * W.m10;
        const std::complex<double> aw01 = A85.a00 * W.m01 + A85.a01 * W.m11;
        const std::complex<double> aw10 = A85.a10 * W.m00 + A85.a11 * W.m10;
        const std::complex<double> aw11 = A85.a10 * W.m01 + A85.a11 * W.m11;
        const double o85L = dB20(std::abs(aw00 + aw01));
        const double o85R = dB20(std::abs(aw10 + aw11));
        // AW a 3.0 m (geometría real de escucha)
        const std::complex<double> bw00 = A3.a00 * W.m00 + A3.a01 * W.m10;
        const std::complex<double> bw01 = A3.a00 * W.m01 + A3.a01 * W.m11;
        const std::complex<double> bw10 = A3.a10 * W.m00 + A3.a11 * W.m10;
        const std::complex<double> bw11 = A3.a10 * W.m01 + A3.a11 * W.m11;
        const double o3L = dB20(std::abs(bw00 + bw01));
        const double o3R = dB20(std::abs(bw10 + bw11));
        maxCross = std::max({maxCross, dB20(std::abs(aw01)), dB20(std::abs(aw10))});
        sumO85 += o85L; mnO85 = std::min(mnO85, o85L); mxO85 = std::max(mxO85, o85L);
        sumO3 += o3L; mnO3 = std::min(mnO3, o3L); mxO3 = std::max(mxO3, o3L);
        if (f >= 8000.0) { sumHfO85 += o85L; sumHfO3 += o3L; ++nHf2; }
        std::printf("%6.0f %+8.2f %+8.2f %+8.2f %+8.2f %+8.2f %+8.2f | 3m L %+6.2f R %+6.2f\n",
                    f, dB20(std::abs(aw00)), dB20(std::abs(aw01)), dB20(std::abs(aw10)),
                    dB20(std::abs(aw11)), o85L, o85R, o3L, o3R);
    }
    std::printf("[directa] oido@0.85m media %+6.2f min %+6.2f max %+6.2f | HF %+6.2f dB | diafonia residual max %+6.2f dB\n",
                sumO85 / bandFreqs().size(), mnO85, mxO85, sumHfO85 / nHf2, maxCross);
    std::printf("[directa] oido@3.0m  media %+6.2f min %+6.2f max %+6.2f | HF %+6.2f dB\n",
                sumO3 / bandFreqs().size(), mnO3, mxO3, sumHfO3 / nHf2);
}

// (2) A través de la cadena: TΩ sola, control sin TΩ, ablación en cadena completa.
TEST(Measure518i, ChainTomOmega) {
    std::printf("\n=== Bloque 5 (2): TΩ a traves de la cadena (kernel LTI D10 vivo) ===\n");
    // 2a) Multitono por banda.
    std::printf("--- Ganancia por banda (multitono, pico -3 dBFS), dB vs entrada ---\n");
    std::printf("%-24s", "config");
    for (double f : bandFreqs()) std::printf(" %6.0f", f);
    std::printf(" | media min max\n");
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMultitone(inL, 0.7071);
    fillMultitone(inR, 0.7071);
    auto measureBand = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::printf("%-24s", name);
        double sum = 0.0, mn = 1e9, mx = -1e9;
        for (double f : bandFreqs()) {
            const double g = dB20(ampAt(L, kWin, f) / ampAt(inL.data() + (n - kWin), kWin, f));
            sum += g; mn = std::min(mn, g); mx = std::max(mx, g);
            std::printf(" %+6.2f", g);
        }
        std::printf(" | %+6.2f %+6.2f %+6.2f | pico %.4f techo %ld\n",
                    sum / bandFreqs().size(), mn, mx, o.peak, o.ceilHits);
    };
    measureBand("SOLO_TRANSD", cfgSolo(3), true);
    measureBand("SOLO_TRANSD_NO_TOMEGA", cfgSolo(3), false);
    measureBand("GENEZI_ATR", cfgGeneziAtrevida(), true);
    measureBand("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);

    // 2b) THD+N @100/1k/8k.
    std::printf("\n--- THD+N tono -3 dBFS ---\n");
    for (double f0 : {100.0, 1000.0, 8000.0}) {
        std::vector<double> tL(n), tR(n);
        fillToneD(tL, f0, 0.7071);
        fillToneD(tR, f0, 0.7071);
        auto measureTone = [&](const char* name, FusedControls c, bool tomega = true) {
            FusedChain chain;
            chain.prepare(kFs);
            chain.setVolumetricEnabled(tomega);
            chain.setControls(c);
            RunOut o = runChain(chain, tL, tR);
            ASSERT_TRUE(o.finite) << name << " f=" << f0 << ": NaN/Inf";
            const double* L = o.l.data() + (n - kWin);
            std::vector<float> lf(kWin);
            for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
            const Thdn t = thdn(lf.data(), static_cast<int>(kWin), kFs, f0);
            const double gainDb = dB20(ampAt(L, kWin, f0) / 0.7071);
            std::printf("[%5.0f Hz] %-24s THD+N %7.2f dB | ganancia %+6.2f dB | pico %.4f | techo %ld\n",
                        f0, name, t.thdnDb, gainDb, o.peak, o.ceilHits);
        };
        measureTone("SOLO_TRANSD", cfgSolo(3), true);
        measureTone("SOLO_TRANSD_NO_TOMEGA", cfgSolo(3), false);
        measureTone("GENEZI_ATR", cfgGeneziAtrevida(), true);
        measureTone("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);
    }

    // 2c) IMD SMPTE 60 Hz + 7 kHz, 4:1.
    std::printf("\n--- IMD SMPTE (60 Hz + 7 kHz, 4:1) ---\n");
    std::vector<double> sL(n), sR(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        sL[i] = 0.5657 * std::sin(2.0 * kPi * 60.0 * t) + 0.1414 * std::sin(2.0 * kPi * 7000.0 * t);
        sR[i] = sL[i];
    }
    auto measureSmpte = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, sL, sR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        std::vector<float> lf(kWin);
        for (std::size_t i = 0; i < kWin; ++i) lf[i] = static_cast<float>(L[i]);
        const double imd = imdSmpteDb(lf.data(), static_cast<int>(kWin), kFs, 60.0, 7000.0);
        const double g60 = dB20(ampAt(L, kWin, 60.0) / 0.5657);
        const double g7k = dB20(ampAt(L, kWin, 7000.0) / 0.1414);
        std::printf("[SMPTE] %-24s IMD %7.2f dB | ganancia 60Hz %+6.2f dB | 7kHz %+6.2f dB | pico %.4f | techo %ld\n",
                    name, imd, g60, g7k, o.peak, o.ceilHits);
    };
    measureSmpte("NEUTRAL", cfgNeutral(), true);
    measureSmpte("SOLO_TRANSD", cfgSolo(3), true);
    measureSmpte("GENEZI_ATR", cfgGeneziAtrevida(), true);
    measureSmpte("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);

    // 2d) ILD 1 kHz, entrada 6 dB.
    std::printf("\n--- ILD 1 kHz (ILD_in 6 dB) ---\n");
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
    std::vector<double> iL(n), iR(n);
    fillToneD(iL, 1000.0, 0.7071);
    fillToneD(iR, 1000.0, aR);
    auto measureIld = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, iL, iR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const double* R = o.r.data() + (n - kWin);
        const auto pL = phasorAt(L, kWin, 1000.0);
        const auto pR = phasorAt(R, kWin, 1000.0);
        const double ildOut = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
        const double kappa = 0.3;
        const auto qL = pL + kappa * pR;
        const auto qR = pR + kappa * pL;
        const double ildPerc = dB20(std::abs(qL) / std::max(std::abs(qR), 1e-12));
        std::printf("[ILD] %-24s ILD_out %6.2f dB | ILD_perc %6.2f dB\n", name, ildOut, ildPerc);
    };
    measureIld("NEUTRAL", cfgNeutral(), true);
    measureIld("SOLO_TRANSD", cfgSolo(3), true);
    measureIld("GENEZI_ATR", cfgGeneziAtrevida(), true);
    measureIld("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);
}

// (3) Respuesta AL OÍDO a través de la cadena.
TEST(Measure518i, AtEar) {
    std::printf("\n=== Bloque 5 (3): respuesta AL OIDO (salida electrica x planta A) ===\n");
    apex::UnifiedFieldWorkspace ws;
    const std::size_t n = 3 * 48000;
    std::vector<double> inL(n), inR(n);
    fillMultitone(inL, 0.7071);
    fillMultitone(inR, 0.7071);
    auto measureEar = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const double* R = o.r.data() + (n - kWin);
        const double* inW = inL.data() + (n - kWin);
        for (double dist : {0.85, 3.0}) {
            std::printf("%-24s @%.2fm", name, dist);
            double sum = 0.0, mn = 1e9, mx = -1e9, sumHf = 0.0;
            int nHf = 0;
            for (double f : bandFreqs()) {
                const Plant2x2 A = plantAt(f, 0.90, dist, ws.sphereWs);
                const auto pL = phasorAt(L, kWin, f);
                const auto pR = phasorAt(R, kWin, f);
                const auto earL = A.a00 * pL + A.a01 * pR;
                const double g = dB20(std::abs(earL) / ampAt(inW, kWin, f));
                sum += g; mn = std::min(mn, g); mx = std::max(mx, g);
                if (f >= 8000.0) { sumHf += g; ++nHf; }
                std::printf(" %+6.2f", g);
            }
            std::printf(" | %+6.2f %+6.2f %+6.2f | HF %+6.2f\n",
                        sum / bandFreqs().size(), mn, mx, sumHf / nHf);
        }
    };
    std::printf("%-24s", "config@dist");
    for (double f : bandFreqs()) std::printf(" %6.0f", f);
    std::printf(" | media min max | HF\n");
    measureEar("SOLO_TRANSD", cfgSolo(3), true);
    measureEar("GENEZI_ATR", cfgGeneziAtrevida(), true);
    measureEar("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);

    // 3b) Armónicos del tono 1 kHz al oído (H2–H5): ¿sobrevive la mejora de THD+N?
    std::printf("\n--- Armonicos 1 kHz al oido vs electrico (dB rel. a fundamental) ---\n");
    std::vector<double> tL(n), tR(n);
    fillToneD(tL, 1000.0, 0.7071);
    fillToneD(tR, 1000.0, 0.7071);
    auto measureHarm = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, tL, tR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const double* R = o.r.data() + (n - kWin);
        // Eléctrico (canal L).
        const double f1e = std::abs(phasorAt(L, kWin, 1000.0));
        double ssElec = 0.0;
        std::printf("[H-arm] %-16s elec:", name);
        for (double h : {2000.0, 3000.0, 4000.0, 5000.0}) {
            const double hm = std::abs(phasorAt(L, kWin, h));
            ssElec += hm * hm;
            std::printf(" %+7.2f", dB20(hm / f1e));
        }
        std::printf(" | THD_elec %+7.2f dB", dB20(std::sqrt(ssElec) / f1e));
        // Al oído @0.85 m (oído L).
        const Plant2x2 A1 = plantAt(1000.0, 0.90, 0.85, ws.sphereWs);
        const double f1o = std::abs(A1.a00 * phasorAt(L, kWin, 1000.0) +
                                    A1.a01 * phasorAt(R, kWin, 1000.0));
        double ssEar = 0.0;
        std::printf(" || oido@0.85:");
        for (double h : {2000.0, 3000.0, 4000.0, 5000.0}) {
            const Plant2x2 Ah = plantAt(h, 0.90, 0.85, ws.sphereWs);
            const auto eh = Ah.a00 * phasorAt(L, kWin, h) + Ah.a01 * phasorAt(R, kWin, h);
            ssEar += std::norm(eh);
            std::printf(" %+7.2f", dB20(std::abs(eh) / f1o));
        }
        std::printf(" | THD_oido %+7.2f dB\n", dB20(std::sqrt(ssEar) / f1o));
    };
    measureHarm("GENEZI_ATR", cfgGeneziAtrevida(), true);
    measureHarm("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);
}

TEST(Measure518i, EarIld) {
    std::printf("\n=== Bloque 5 (3b): ILD 1 kHz AL OIDO (ILD_in 6 dB) ===\n");
    apex::UnifiedFieldWorkspace ws;
    const std::size_t n = 3 * 48000;
    const double aR = 0.7071 * std::pow(10.0, -6.0 / 20.0);
    std::vector<double> inL(n), inR(n);
    fillToneD(inL, 1000.0, 0.7071);
    fillToneD(inR, 1000.0, aR);
    std::printf("%-16s %8s %8s %8s %8s\n", "config", "ILD_elec", "ILD_k03", "ILD_o85", "ILD_o3m");
    auto measure = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        RunOut o = runChain(chain, inL, inR);
        ASSERT_TRUE(o.finite) << name << ": NaN/Inf";
        const double* L = o.l.data() + (n - kWin);
        const double* R = o.r.data() + (n - kWin);
        const auto pL = phasorAt(L, kWin, 1000.0);
        const auto pR = phasorAt(R, kWin, 1000.0);
        const double ildElec = dB20(std::abs(pL) / std::max(std::abs(pR), 1e-12));
        const double kappa = 0.3;
        const auto qL = pL + kappa * pR;
        const auto qR = pR + kappa * pL;
        const double ildK = dB20(std::abs(qL) / std::max(std::abs(qR), 1e-12));
        double ildEar[2] = {0.0, 0.0};
        const double dists[2] = {0.85, 3.0};
        for (int d = 0; d < 2; ++d) {
            const Plant2x2 A = plantAt(1000.0, 0.90, dists[d], ws.sphereWs);
            const auto eL = A.a00 * pL + A.a01 * pR;
            const auto eR = A.a10 * pL + A.a11 * pR;
            ildEar[d] = dB20(std::abs(eL) / std::max(std::abs(eR), 1e-12));
        }
        std::printf("%-16s %8.2f %8.2f %8.2f %8.2f\n", name, ildElec, ildK, ildEar[0], ildEar[1]);
    };
    measure("NEUTRAL", cfgNeutral(), true);
    measure("SOLO_TRANSD", cfgSolo(3), true);
    measure("GENEZI_ATR", cfgGeneziAtrevida(), true);
    measure("ABL_NO_TOMEGA", cfgGeneziAtrevida(), false);
}
// (4) Transitorio s1 en punto compilado (trim +5.149) con/sin TΩ.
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
TEST(Measure518i, TransientS1TomOmega) {
    std::printf("\n=== Bloque 5 (4): transitorio s1 compilado (trim +5.149) con/sin TΩ ===\n");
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
    auto measure = [&](const char* name, FusedControls c, bool tomega = true) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setVolumetricEnabled(tomega);
        chain.setControls(c);
        std::vector<double> l = inL, r = inR;
        chain.process(l.data(), r.data(), static_cast<int>(n));
        ASSERT_TRUE(std::isfinite(l[0]) && std::isfinite(r[0])) << name << ": NaN/Inf";
        const PerSec ps = perSec(l, r);
        std::printf("[s1] %-24s pk_s1 %.4f pk_s2 %.4f pk_s3 %.4f techo_s1 %ld techo_s2 %ld techo_s3 %ld\n",
                    name, ps.peak[0], ps.peak[1], ps.peak[2], ps.ceil[0], ps.ceil[1], ps.ceil[2]);
    };
    measure("COMP_FULL", base, true);
    measure("COMP_FULL_NO_TOMEGA", base, false);
    { FusedControls c = base; c.listenerRoom.roomWet = 0.22f; c.clamp();
      measure("COMP_ROOM0.22", c, true); }
    { FusedControls c = base; c.listenerRoom.roomWet = 0.22f; c.clamp();
      measure("COMP_ROOM0.22_NO_TOMEGA", c, false); }
    { FusedControls c = base; c.listenerRoom.roomWet = 0.0f; c.clamp();
      measure("COMP_ROOM0", c, true); }
    { FusedControls c = base; c.listenerRoom.roomWet = 0.0f; c.clamp();
      measure("COMP_ROOM0_NO_TOMEGA", c, false); }
}

// (5) Candidatos de re-calibración (cálculo directo, sin tocar producción).
TEST(Measure518i, RecalibrationCandidates) {
    std::printf("\n=== Bloque 5 (5): candidatos de re-calibracion (matriz directa) ===\n");
    apex::UnifiedFieldWorkspace ws;
    struct Cand { const char* name; double regHigh; double maxBoostDb; double regMid; double distM; };
    const Cand cands[] = {
        {"vivo(0.35/3dB/0.06)", 0.35, 3.0, 0.06, 0.85},
        {"A regHigh 0.20", 0.20, 3.0, 0.06, 0.85},
        {"B regHigh 0.10", 0.10, 3.0, 0.06, 0.85},
        {"C maxBoost 6dB", 0.35, 6.0, 0.06, 0.85},
        {"D 0.10/6dB", 0.10, 6.0, 0.06, 0.85},
        {"E 0.20/6dB/0.03", 0.20, 6.0, 0.03, 0.85},
        {"F dist 3.0m", 0.35, 3.0, 0.06, 3.0},
        {"G 3.0m/regH 0.10", 0.10, 3.0, 0.06, 3.0},
    };
    std::printf("%-18s %8s %8s %8s %8s %8s %8s %8s\n", "candidato", "o85_med",
                "o85_HF", "o85_rng", "o3m_med", "o3m_HF", "o3m_rng", "crossMax");
    for (const Cand& cd : cands) {
        apex::SpeakerPairPhysics sp;
        sp.regHigh = cd.regHigh;
        sp.maxBoostDb = cd.maxBoostDb;
        sp.regMid = cd.regMid;
        sp.distanceM = cd.distM;
        double sum85 = 0.0, mn85 = 1e9, mx85 = -1e9, sumHf85 = 0.0;
        double sum3 = 0.0, mn3 = 1e9, mx3 = -1e9, sumHf3 = 0.0;
        double maxCross = -1e9, maxRow = -1e9;
        int nHf = 0;
        for (double f : bandFreqs()) {
            const apex::ComplexMatrix2x2 W =
                apex::computeSpeakersMatrixBin(f, sp, ws.sphereWs);
            const Plant2x2 A85 = plantAt(f, 0.90, 0.85, ws.sphereWs);
            const Plant2x2 A3 = plantAt(f, 0.90, 3.0, ws.sphereWs);
            const std::complex<double> aw00 = A85.a00 * W.m00 + A85.a01 * W.m10;
            const std::complex<double> aw01 = A85.a00 * W.m01 + A85.a01 * W.m11;
            const std::complex<double> aw10 = A85.a10 * W.m00 + A85.a11 * W.m10;
            const double o85 = dB20(std::abs(aw00 + aw01));
            const std::complex<double> bw00 = A3.a00 * W.m00 + A3.a01 * W.m10;
            const std::complex<double> bw01 = A3.a00 * W.m01 + A3.a01 * W.m11;
            const double o3 = dB20(std::abs(bw00 + bw01));
            maxCross = std::max({maxCross, dB20(std::abs(aw01)), dB20(std::abs(aw10))});
            maxRow = std::max({maxRow, dB20(std::abs(W.m00) + std::abs(W.m01)),
                               dB20(std::abs(W.m10) + std::abs(W.m11))});
            sum85 += o85; mn85 = std::min(mn85, o85); mx85 = std::max(mx85, o85);
            sum3 += o3; mn3 = std::min(mn3, o3); mx3 = std::max(mx3, o3);
            if (f >= 8000.0) { sumHf85 += o85; sumHf3 += o3; ++nHf; }
        }
        std::printf("%-18s %+8.2f %+8.2f %+8.2f %+8.2f %+8.2f %+8.2f %+8.2f | filaMax %+5.2f dB\n",
                    cd.name, sum85 / bandFreqs().size(), sumHf85 / nHf, mx85 - mn85,
                    sum3 / bandFreqs().size(), sumHf3 / nHf, mx3 - mn3, maxCross, maxRow);
    }
}

}  // namespace
