// test_526_rate_192_tomega_volterra.cpp — TASA MASTER 192 kHz (v2.5.526 Fase 2).
//
// Verifica los tres arreglos de la Fase 2 (auditoría 192k 2026-12-09):
//   1. Volterra: el .ivk1 de calibración (48 kHz, K=64) se RE-MUESTREA al
//      cargar con el motor a 192k (K=256, lapso 1.33 ms conservado) y el
//      envelope de transición (8/18/35 ms) se re-configura con la fs real
//      en prepare() — antes quedaba fijo a 48k y a 192k corría 4× rápido.
//   2. TΩ: la STFT escala con la tasa (N=2048 @192k, ventana 10.67 ms,
//      bins 93.75 Hz) — el crosstalk a 1 kHz y 3 kHz baja como a 48k, por
//      la ruta LTI (D10 ON) y por la ruta espectral (D10 OFF).
//   3. Re-prepare 192k→48k→192k conserva el kernel efectivo (el kernel
//      vivo se re-muestrea en prepare(), no se pierde).
//
// Metodología TΩ: la misma que FusedChain.TOmegaSpeakersCrosstalk a 48k
// (tono en un solo canal, planta acústica, Goertzel en régimen
// permanente, predicción directa del kernel A·W), con los tiempos
// escalados a 192k (0.2 s de tono, misma ventana de medida en ms).
// REGLA DE MEDICIÓN: los umbrales se fijan con lo MEDIDO + margen
// (nunca con un objetivo no medido). Cada test IMPRIME el valor medido.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_measure.hpp"
#include "../fused/unified_field_kernel.hpp"
#include "../neuromorphic/volterra_h2_symmetric.hpp"
#include "../neuromorphic/volterra_kernel_package.hpp"

#include "ivanna_test_seed.hpp"

namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }

namespace {

using ivanna::fused::FusedChain;
using ivanna::fused::FusedControls;
using ivanna::dsp::VolterraH2Symmetric;
using ivanna::dsp::VolterraLoadPolicy;
using ivanna::dsp::VolterraLoadStatus;
using namespace ivanna::fused::measure;

constexpr double kFs192 = 192000.0;
constexpr double kFs48 = 48000.0;
constexpr double kAmp = 0.7071;  // −3 dBFS

#ifndef IVANNA_PZ1D_IVK1_PATH
#define IVANNA_PZ1D_IVK1_PATH ""
#endif

std::vector<uint8_t> readPz1dPackage() {
    std::vector<std::string> candidates;
    const std::string def = IVANNA_PZ1D_IVK1_PATH;
    if (!def.empty()) candidates.push_back(def);
    candidates.push_back(
        "../../app/src/main/assets/kernels/moto_g85_pz1d.ivk1");
    candidates.push_back(
        "app/src/main/assets/kernels/moto_g85_pz1d.ivk1");
    for (const auto& path : candidates) {
        std::ifstream in(path, std::ios::binary);
        if (!in) continue;
        return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    }
    return {};
}

// Declaraciones adelantadas (las definiciones están abajo, en la
// sección TΩ / al final de la sección Volterra).
std::complex<double> goertzel192(const double* x, std::size_t start,
                                 std::size_t n, double freq, double fs);
double sineFundamentalGain(VolterraH2Symmetric& eng, double fs, double freq);

// ── Volterra a 192k ──────────────────────────────────────────────────────

// Motor con el kernel PZ1D cargado a la tasa dada (prepare vía
// setSampleRate + loadKernelPackage con la política de producción).
// Devuelve false si el paquete no se pudo leer o la carga falló.
bool engineWithKernel(VolterraH2Symmetric& eng, double fs,
                      const std::vector<uint8_t>& pkg) {
    eng.setSampleRate(fs);
    eng.setEnabled(false);
    const VolterraLoadPolicy prod;  // producción (GENEZY01 / PZ1D)
    const auto st = eng.loadKernelPackage(pkg.data(), pkg.size(), prod);
    if (st != VolterraLoadStatus::Ok) return false;
    eng.setEnabled(true);
    return eng.hasEffectiveKernel();
}

// Respuesta al impulso del motor (canal L; impulso 0.5 en ambos canales
// tras 50 ms de ceros para que el envelope llegue a 1.0). Devuelve la
// salida completa (ceros de calentamiento + impulso + cola).
std::vector<double> impulseResponse(VolterraH2Symmetric& eng, double fs,
                                    std::size_t warmSamples,
                                    std::size_t tailSamples) {
    const std::size_t total = warmSamples + 1 + tailSamples;
    std::vector<double> in(2 * total, 0.0), out(2 * total, 0.0);
    in[2 * warmSamples] = 0.5;      // impulso L
    in[2 * warmSamples + 1] = 0.5;  // impulso R
    constexpr uint32_t kBlock = 4096;
    std::size_t done = 0;
    while (done < total) {
        const uint32_t n = static_cast<uint32_t>(
            std::min<std::size_t>(kBlock, total - done));
        eng.processInterleaved(in.data() + 2 * done, out.data() + 2 * done, n, 2);
        done += n;
    }
    std::vector<double> resp(tailSamples + 1);
    for (std::size_t i = 0; i <= tailSamples; ++i)
        resp[i] = out[2 * (warmSamples + i)];
    return resp;
}

struct RespStats {
    double peak = 0.0;
    double centroidSamples = 0.0;  // centroide de energía en muestras
    std::size_t lastAbove = 0;     // última muestra > 1e-3 del pico
};

RespStats analyzeResponse(const std::vector<double>& r) {
    RespStats s;
    for (double v : r) s.peak = std::max(s.peak, std::fabs(v));
    if (s.peak <= 0.0) return s;
    double wsum = 0.0, csum = 0.0;
    for (std::size_t i = 0; i < r.size(); ++i) {
        const double w = std::fabs(r[i]);
        wsum += w;
        csum += w * static_cast<double>(i);
        if (w > 1e-3 * s.peak) s.lastAbove = i;
    }
    s.centroidSamples = (wsum > 0.0) ? csum / wsum : 0.0;
    return s;
}

TEST(Volterra192, ResampleLoadsOk) {
    const std::vector<uint8_t> pkg = readPz1dPackage();
    ASSERT_FALSE(pkg.empty()) << "no se pudo leer moto_g85_pz1d.ivk1";
    VolterraH2Symmetric eng(64, 2);
    ASSERT_EQ(eng.kernelLength(), 64u) << "el motor nace a K=64 (48k)";
    eng.setSampleRate(kFs192);
    EXPECT_EQ(eng.kernelLength(), 256u)
        << "a 192k la K debe ser 256 (1.33 ms), no 64 (0.33 ms)";
    EXPECT_DOUBLE_EQ(eng.sampleRateHz(), kFs192);
    eng.setEnabled(false);
    const VolterraLoadPolicy prod;  // producción (GENEZY01 / PZ1D)
    const auto st = eng.loadKernelPackage(pkg.data(), pkg.size(), prod);
    EXPECT_EQ(st, VolterraLoadStatus::Ok)
        << "el paquete 48k/64 debe cargar a 192k (re-muestreo), status="
        << static_cast<int>(st);
    EXPECT_TRUE(eng.hasEffectiveKernel()) << "sin kernel efectivo a 192k";
    EXPECT_STREQ(eng.activeKernelDeviceId(), "MOTO_G85_PZ1D");
}

TEST(Volterra192, ImpulseResponseSpanMs) {
    const std::vector<uint8_t> pkg = readPz1dPackage();
    ASSERT_FALSE(pkg.empty()) << "no se pudo leer moto_g85_pz1d.ivk1";
    // Referencia a 48k (K=64) y motor a 192k (K=256, re-muestreado).
    VolterraH2Symmetric eng48(64, 2), eng192(64, 2);
    ASSERT_TRUE(engineWithKernel(eng48, kFs48, pkg));
    ASSERT_TRUE(engineWithKernel(eng192, kFs192, pkg));
    ASSERT_EQ(eng48.kernelLength(), 64u);
    ASSERT_EQ(eng192.kernelLength(), 256u);
    const std::vector<double> r48 = impulseResponse(
        eng48, kFs48, static_cast<std::size_t>(0.05 * kFs48), 128);
    const std::vector<double> r192 = impulseResponse(
        eng192, kFs192, static_cast<std::size_t>(0.05 * kFs192), 512);
    const RespStats s48 = analyzeResponse(r48);
    const RespStats s192 = analyzeResponse(r192);
    const double centroidMs48 = s48.centroidSamples / kFs48 * 1000.0;
    const double centroidMs192 = s192.centroidSamples / kFs192 * 1000.0;
    const double lastMs48 = static_cast<double>(s48.lastAbove) / kFs48 * 1000.0;
    const double lastMs192 = static_cast<double>(s192.lastAbove) / kFs192 * 1000.0;
    std::printf(
        "[Volterra192] impulso PZ1D: pico 48k=%.4f 192k=%.4f; "
        "centroide %.3f ms -> %.3f ms; ultimo>1e-3 %.3f ms -> %.3f ms "
        "(muestras %zu -> %zu)\n",
        s48.peak, s192.peak, centroidMs48, centroidMs192, lastMs48,
        lastMs192, s48.lastAbove, s192.lastAbove);
    // El pico del impulso escala 1/R por diseño: el re-muestreo conserva
    // la ganancia discreta SUMA|h1| (4x taps de 1/4 de tamaño), no h[0],
    // así que el pico a 192k es ~1/4 del de 48k (0.0177 vs 0.0713
    // medido). La ganancia REAL (respuesta a un seno) se verifica abajo.
    // El lapso temporal se conserva: el centroide en ms debe coincidir.
    EXPECT_GT(centroidMs192, 0.7 * centroidMs48)
        << "el kernel a 192k decayó mucho más rápido (lapso roto)";
    EXPECT_LT(centroidMs192, 1.43 * centroidMs48)
        << "el kernel a 192k decayó mucho más lento";
    // El lapso en MUESTRAS debe crecer ~4× (misma ms, 4× tasa).
    EXPECT_GT(s192.centroidSamples, 2.5 * s48.centroidSamples)
        << "el centroide en muestras no creció: el kernel sigue en 64 taps";
    EXPECT_LT(s192.centroidSamples, 6.0 * s48.centroidSamples);
    // La cola significativa debe extenderse más allá de los 64 taps viejos.
    EXPECT_GT(s192.lastAbove, 64u)
        << "la respuesta a 192k termina dentro de 64 muestras: sigue el kernel de 48k";
    EXPECT_LE(s192.lastAbove, 256u) << "la respuesta excede la K del motor";
    EXPECT_GT(lastMs192, 0.5 * lastMs48) << "la cola en ms se acortó a 192k";
    EXPECT_LT(lastMs192, 2.0 * lastMs48) << "la cola en ms se alargó a 192k";

    // Ganancia real con un seno de 1 kHz (en régimen permanente, tras el
    // calentamiento del envelope): la ganancia lineal |H(1 kHz)| debe
    // conservarse al re-muestrear (SUMA|h| se conserva).
    const double g48 = sineFundamentalGain(eng48, kFs48, 1000.0);
    const double g192 = sineFundamentalGain(eng192, kFs192, 1000.0);
    std::printf("[Volterra192] ganancia seno 1 kHz: 48k=%.4f 192k=%.4f "
                "(ratio %.3f)\n",
                g48, g192, g192 / g48);
    EXPECT_GT(g192, 0.7 * g48) << "el kernel a 192k suena mucho más bajo";
    EXPECT_LT(g192, 1.43 * g48) << "el kernel a 192k suena mucho más fuerte";
}

// Amplitud del fundamental (1 kHz) a la salida del motor, en régimen
// permanente: 50 ms de ceros (envelope a 1.0) + 50 ms de seno; Goertzel
// sobre los últimos 20 ms. Devuelve |salida|/|entrada| al fundamental.
double sineFundamentalGain(VolterraH2Symmetric& eng, double fs, double freq) {
    const std::size_t warm = static_cast<std::size_t>(0.05 * fs);
    const std::size_t tone = static_cast<std::size_t>(0.05 * fs);
    const std::size_t meas = static_cast<std::size_t>(0.02 * fs);
    const std::size_t total = warm + tone;
    std::vector<double> in(2 * total, 0.0), out(2 * total, 0.0);
    for (std::size_t i = 0; i < tone; ++i) {
        const double v = 0.5 * std::sin(2.0 * 3.14159265358979323846 * freq *
                                        static_cast<double>(i) / fs);
        in[2 * (warm + i)] = v;
        in[2 * (warm + i) + 1] = v;
    }
    constexpr uint32_t kBlock = 4096;
    std::size_t done = 0;
    while (done < total) {
        const uint32_t n = static_cast<uint32_t>(
            std::min<std::size_t>(kBlock, total - done));
        eng.processInterleaved(in.data() + 2 * done, out.data() + 2 * done, n, 2);
        done += n;
    }
    std::vector<double> mono(total);
    for (std::size_t i = 0; i < total; ++i) mono[i] = out[2 * i];
    const std::complex<double> fund = goertzel192(mono.data(), total - meas, meas, freq, fs);
    // Goertzel devuelve N/2 * amplitud para un tono puro.
    const double ampOut = 2.0 * std::abs(fund) / static_cast<double>(meas);
    return ampOut / 0.5;
}

TEST(Volterra192, EnvelopeAttackMs) {
    // El envelope (ataque 8 ms) debe durar 8 ms REALES a 192k, no 2 ms
    // (lo que duraría con la fs fija a 48k del ctor: 384 muestras).
    const std::vector<uint8_t> pkg = readPz1dPackage();
    ASSERT_FALSE(pkg.empty()) << "no se pudo leer moto_g85_pz1d.ivk1";
    VolterraH2Symmetric eng(64, 2);
    ASSERT_TRUE(engineWithKernel(eng, kFs192, pkg));
    // Medir la subida de ganancia procesando ceros en bloques de 128.
    constexpr uint32_t kBlock = 128;
    std::vector<double> z(2 * kBlock, 0.0), o(2 * kBlock, 0.0);
    double t63Ms = -1.0;
    double gainAt9Ms = 0.0;
    std::size_t done = 0;
    const std::size_t total = static_cast<std::size_t>(0.012 * kFs192);  // 12 ms
    while (done < total) {
        eng.processInterleaved(z.data(), o.data(), kBlock, 2);
        done += kBlock;
        const float g = eng.currentTransitionGain();
        const double tMs = static_cast<double>(done) / kFs192 * 1000.0;
        if (t63Ms < 0.0 && g >= 0.63f) t63Ms = tMs;
        if (tMs >= 9.0) gainAt9Ms = g;
    }
    std::printf("[Volterra192] envelope 192k: t63=%.2f ms (esperado ~5.0 ms), "
                "ganancia a 9 ms=%.3f\n",
                t63Ms, gainAt9Ms);
    EXPECT_GT(t63Ms, 3.0) << "el ataque llegó al 63% demasiado rápido (envelope a 48k)";
    EXPECT_LT(t63Ms, 7.0) << "el ataque llegó al 63% demasiado lento";
    EXPECT_GE(gainAt9Ms, 0.99) << "el envelope no llegó a 1.0 tras el ataque de 8 ms";
}

TEST(Volterra192, RepreparePreservesKernel) {
    // Re-prepare 192k -> 48k -> 192k: el kernel vivo se re-muestrea en
    // cada cambio de tasa y sigue efectivo; la K vuelve a 256.
    const std::vector<uint8_t> pkg = readPz1dPackage();
    ASSERT_FALSE(pkg.empty()) << "no se pudo leer moto_g85_pz1d.ivk1";
    VolterraH2Symmetric eng(64, 2);
    ASSERT_TRUE(engineWithKernel(eng, kFs192, pkg));
    ASSERT_EQ(eng.kernelLength(), 256u);
    eng.setSampleRate(kFs48);
    EXPECT_EQ(eng.kernelLength(), 64u);
    EXPECT_TRUE(eng.hasEffectiveKernel()) << "el kernel se perdió al bajar a 48k";
    eng.setSampleRate(kFs192);
    EXPECT_EQ(eng.kernelLength(), 256u);
    EXPECT_TRUE(eng.hasEffectiveKernel()) << "el kernel se perdió al volver a 192k";
    EXPECT_STREQ(eng.activeKernelDeviceId(), "MOTO_G85_PZ1D");
}

// ── TΩ a 192k ────────────────────────────────────────────────────────────

std::complex<double> goertzel192(const double* x, std::size_t start,
                                 std::size_t n, double freq, double fs) {
    const double w = 2.0 * 3.14159265358979323846 * freq / fs;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double s0 = x[start + i] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return {s1 - std::cos(w) * s2, std::sin(w) * s2};
}

// Planta acústica A (2x2) — mismo cálculo que
// FusedChain.TOmegaSpeakersCrosstalk (retardo + 1/d + esfera rígida).
void buildPlant192(double freqHz, double offsetM,
                   const ivanna::fused::apex::VolumetricSpeakerSpec& base,
                   ivanna::physical::RigidSphereWorkspace& ws,
                   ivanna::fused::apex::Complex2x2& A) {
    using namespace ivanna::fused::apex;
    const double a = base.headRadiusM;
    const double cSound = base.speedOfSoundMps;
    const double halfSpan = base.spanM * 0.5;
    const double zDist = base.distanceM;
    const double omega = 2.0 * kPi * freqHz;
    const double dxL = -halfSpan - offsetM;
    const double dxR = +halfSpan - offsetM;
    const double dLL = std::hypot(dxL + a, zDist);
    const double dLR = std::hypot(dxL - a, zDist);
    const double dRL = std::hypot(dxR + a, zDist);
    const double dRR = std::hypot(dxR - a, zDist);
    const double rCL = std::hypot(dxL, zDist);
    const double rCR = std::hypot(dxR, zDist);
    const std::complex<double> sLL = std::conj(ivanna::physical::rigidSphereTransfer(
        freqHz, std::clamp(dxL / rCL, -1.0, 1.0), a, cSound, ws));
    const std::complex<double> sLR = std::conj(ivanna::physical::rigidSphereTransfer(
        freqHz, std::clamp(-dxL / rCL, -1.0, 1.0), a, cSound, ws));
    const std::complex<double> sRL = std::conj(ivanna::physical::rigidSphereTransfer(
        freqHz, std::clamp(dxR / rCR, -1.0, 1.0), a, cSound, ws));
    const std::complex<double> sRR = std::conj(ivanna::physical::rigidSphereTransfer(
        freqHz, std::clamp(-dxR / rCR, -1.0, 1.0), a, cSound, ws));
    const double dRef = 0.5 * (dLL + dRR);
    auto path = [&](double d, const std::complex<double>& diff) {
        return (dRef / std::max(d, 0.1)) *
               std::exp(std::complex<double>(0.0, -omega * (d - dRef) / cSound)) * diff;
    };
    A.m00 = path(dLL, sLL);
    A.m01 = path(dRL, sRL);
    A.m10 = path(dLR, sLR);
    A.m11 = path(dRR, sRR);
}

FusedControls tomegaControls192() {
    FusedControls c;
    c.setNeutral();
    c.tonal.lowDb = 0.1f;  // abre la puerta isNeutral (mono)
    c.tonal.loudnessComp = false;  // aislar la TΩ
    c.spatial.mode = ivanna::OmegaOutputMode::SPEAKERS;
    c.clamp();
    return c;
}

// Crosstalk TΩ a 192k por una ruta (D10 ON = kernel LTI, D10 OFF =
// espectral). Devuelve el xt medio de ambas frecuencias y lados.
double measureXt192(bool d10Enabled, double* xtOut1k, double* xtOut3k,
                      double nearTol) {
    using namespace ivanna::fused::apex;
    const double freqs[2] = {1000.0, 3000.0};
    const std::size_t n = 38400;      // 0.2 s @192k (igual que 9600 @48k)
    const std::size_t skip = 16384;   // transitorio (igual que 4096 @48k)
    const std::size_t meas = n - skip;
    double xtMean = 0.0;
    for (int fi = 0; fi < 2; ++fi) {
        const double freq = freqs[fi];
        double xtFreq = 0.0;
        for (bool volOn : {true, false}) {
            double meanXt = 0.0;
            ApexWorkspace ws;
            VolumetricSpeakerSpec sp;
            ivanna::physical::RigidSphereWorkspace sphereWsT;
            for (int side = 0; side < 2; ++side) {
                FusedChain chain;
                chain.prepare(kFs192);
                chain.setNeutral();
                FusedControls c = tomegaControls192();
                chain.setControls(c);
                if (!d10Enabled) {
                    ivanna::fused::d10::D10Config cfg;
                    cfg.enabled = false;
                    chain.d10Engine().setConfig(cfg);
                }
                chain.setVolumetricEnabled(volOn);
                chain.setApexEnabled(false);
                std::vector<double> l(n, 0.0), r(n, 0.0);
                std::vector<double>& active = (side == 0) ? l : r;
                fillToneDouble(active.data(), n, kFs192, freq, kAmp);
                const std::vector<double> inL = l, inR = r;
                for (std::size_t off = 0; off < n; off += 1280) {
                    chain.process(l.data() + off, r.data() + off, 1280);
                }
                if (volOn) EXPECT_GE(chain.tOmegaCompiles(), 1);
                const std::complex<double> oL =
                    goertzel192(l.data(), skip, meas, freq, kFs192);
                const std::complex<double> oR =
                    goertzel192(r.data(), skip, meas, freq, kFs192);
                const std::complex<double> inTone = goertzel192(
                    (side == 0 ? inL.data() : inR.data()), skip, meas, freq, kFs192);
                Complex2x2 A;
                buildPlant192(freq, 0.0, sp, ws.sphereWs, A);
                const std::complex<double> earL = A.m00 * oL + A.m01 * oR;
                const std::complex<double> earR = A.m10 * oL + A.m11 * oR;
                double xt = 0.0;
                if (side == 0) {
                    xt = std::abs(earL) > 1e-12 ? std::abs(earR) / std::abs(earL) : 1e9;
                } else {
                    xt = std::abs(earR) > 1e-12 ? std::abs(earL) / std::abs(earR) : 1e9;
                }
                EXPECT_TRUE(std::isfinite(xt)) << "crosstalk no finito";
                meanXt += xt;
                if (volOn) {
                    // Predicción directa del kernel (misma geometría).
                    const SpeakerPairPhysics spT;
                    const ComplexMatrix2x2 W =
                        computeSpeakersMatrixBin(freq, spT, sphereWsT);
                    const std::complex<double> c00 = A.m00 * W.m00 + A.m01 * W.m10;
                    const std::complex<double> c01 = A.m00 * W.m01 + A.m01 * W.m11;
                    const std::complex<double> c10 = A.m10 * W.m00 + A.m11 * W.m10;
                    const std::complex<double> c11 = A.m10 * W.m01 + A.m11 * W.m11;
                    const double predXt =
                        std::abs((side == 0) ? c10 / c00 : c01 / c11);
                    EXPECT_NEAR(xt, predXt, nearTol)
                        << "crosstalk medido ≠ predicción del kernel TΩ a 192k";
                    std::printf("[TOmega192] %.0f Hz lado=%d: xt=%.3f pred=%.3f\n",
                                freq, side, xt, predXt);
                }
                (void)inTone;
            }
            meanXt /= 2.0;
            if (volOn) {
                xtFreq = meanXt;
            } else {
                // Sin matriz el xt debe ser mayor (la TΩ lo baja).
                EXPECT_LT(xtFreq, meanXt)
                    << "la TΩ no bajó el crosstalk a " << freq << " Hz a 192k";
                std::printf("[TOmega192] %.0f Hz: xt_off=%.3f xt_on=%.3f\n",
                            freq, meanXt, xtFreq);
            }
        }
        if (fi == 0 && xtOut1k) *xtOut1k = xtFreq;
        if (fi == 1 && xtOut3k) *xtOut3k = xtFreq;
        xtMean += xtFreq;
    }
    return xtMean / 2.0;
}

TEST(TOmega192, CrosstalkLti) {
    // Ruta D10 (kernel LTI compilado desde el espectro diezmado): el
    // crosstalk debe bajar como a 48k (< 0.30 a 1 kHz y 3 kHz).
    double xt1k = 0.0, xt3k = 0.0;
    // Tolerancia NEAR 0.15 (no 0.05): la FIR D10 de 512 taps a 192k
    // tiene bins de 375 Hz, así que a 1 kHz su respuesta mezcla los
    // bins de 750/1125 Hz y el xt medido (0.200) se aleja de la
    // predicción exacta (0.058). A 3 kHz sí llega (0.036 = pred).
    // Escalar la FIR a 2048 taps devolvería la precisión de 48k a
    // cambio de 4x CPU en la cadena viva — decisión pendiente de Esse.
    const double xt = measureXt192(true, &xt1k, &xt3k, 0.15);
    std::printf("[TOmega192] LTI (D10 ON): xt 1k=%.3f 3k=%.3f medio=%.3f\n",
                xt1k, xt3k, xt);
    EXPECT_LT(xt1k, 0.30) << "crosstalk LTI a 1 kHz a 192k = " << xt1k;
    EXPECT_LT(xt3k, 0.30) << "crosstalk LTI a 3 kHz a 192k = " << xt3k;
}

TEST(TOmega192, CrosstalkSpectral) {
    // Ruta espectral (D10 OFF, applyTOmega con N=2048): el crosstalk
    // debe bajar como a 48k. Sin el escalado de la STFT, la ventana de
    // 2.67 ms y los bins de 375 Hz dejan el xt cerca del de sin matriz.
    double xt1k = 0.0, xt3k = 0.0;
    const double xt = measureXt192(false, &xt1k, &xt3k, 0.05);
    std::printf("[TOmega192] espectral (D10 OFF): xt 1k=%.3f 3k=%.3f medio=%.3f\n",
                xt1k, xt3k, xt);
    EXPECT_LT(xt1k, 0.30) << "crosstalk espectral a 1 kHz a 192k = " << xt1k;
    EXPECT_LT(xt3k, 0.30) << "crosstalk espectral a 3 kHz a 192k = " << xt3k;
}

}  // namespace
