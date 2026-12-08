// test_537_omnifield_level_match.cpp — OMNIFIELD: el level-match por canal
// (paso 8) NO debe saturar (537).
//
// Fallo: al SUBIR el slider HOLOS·OmniField el audio se degradaba: con el
// clamp viejo [0.5, 2.0] la ganancia que el render necesita quedaba FUERA
// del rango y el residuo era la degradación (mismo patrón que el blend del
// operador S de FÍSICA NUEVA, 537). Medido con el operador real (48 kHz,
// estado estacionario, último 1 s de 2 s), ANTES del fix:
//   tono 4 kHz dual-mono, amount=1: R +8.56 dB, balance +6.59 dB
//     (necesita tgt≈0.19; el piso 0.5 deja +8.4 dB = 20·log10(0.5/0.19));
//   tono 8 kHz dual-mono, amount=1: L −6.56 dB, corr L/R −0.56
//     (necesita tgt≈3.1–4.3; el techo 2.0 deja −3.8 dB o más);
//   multi-seno banda ancha (12 tonos), amount=1: R total +1.77 dB
//     (necesita 0.41); estéreo L>>R 1 kHz: L −2.41 dB, R +3.73 dB,
//     la imagen colapsa de 10.5 dB a 4.3 dB (L necesita 2.64).
// Fix (OmniField.hpp, paso 8): clamp [0.5, 2.0] → [0.1, 10.0] (±20 dB),
// que cubre el rango necesario medido ≈[0.19, 4.25] con ~2× de margen.
// Con el fix, todos los casos de abajo vuelven a ±1 dB por canal.
// Lo que este test NO fija (a propósito): la coloración espectral COMÚN
// del HRTF (pico +10 dB a 4–5 kHz, muesca −9 dB a 8 kHz a 0°) es la cue
// espacial del SIREN/CIPIC, no un error de ganancia; y la mezcla wet/dry
// a amount intermedio tiene peine por la fase del wet (a 2 kHz la fase
// wet es +152°, amount=0.5 da −11.9 dB) — ningún retardo único del dry lo
// alinea en todas las bandas, así que eso queda fuera de este fix.
#include <cmath>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "../spatial/OmniField.hpp"

using namespace ivanna::omnifield;

namespace {
constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;

double rmsSeg(const std::vector<double>& x, int a, int b) {
    double s = 0.0;
    for (int i = a; i < b; ++i) s += x[i] * x[i];
    return std::sqrt(s / static_cast<double>(b - a));
}

double db(double ratio) { return 20.0 * std::log10(ratio); }

// Corre el operador con amount dado y devuelve RMS L/R del último 1 s
// (estado estacionario: el level-match converge con 0.05/bloque) y del
// primer tramo para diagnóstico. Señal: 2 s @ 48 kHz.
struct RunResult {
    double inRmsL, inRmsR, outRmsL, outRmsR;
};

RunResult runOmni(const std::vector<double>& inL, const std::vector<double>& inR,
                  float amount) {
    const int n = static_cast<int>(inL.size());
    std::vector<double> l = inL, r = inR;
    OmniField omni;
    omni.prepare(48000.0f);
    OmniParams op;
    op.amount = amount;
    op.headTracking = false;   // como en el teléfono sin tracking
    op.convergence = true;     // default de producción
    omni.setParams(op);
    omni.process(l.data(), r.data(), n);
    RunResult res{};
    res.inRmsL = rmsSeg(inL, n - 48000, n);
    res.inRmsR = rmsSeg(inR, n - 48000, n);
    res.outRmsL = rmsSeg(l, n - 48000, n);
    res.outRmsR = rmsSeg(r, n - 48000, n);
    return res;
}

void checkTone(const char* name, double freqHz, double amp) {
    const int n = 96000;  // 2 s
    std::vector<double> l(n), r(n);
    for (int i = 0; i < n; ++i) {
        const double v = amp * std::sin(2.0 * kPi * freqHz * i / kFs);
        l[i] = v;
        r[i] = v;
    }
    const RunResult res = runOmni(l, r, 1.0f);
    const double dL = db(res.outRmsL / res.inRmsL);
    const double dR = db(res.outRmsR / res.inRmsR);
    std::printf("[OmniLevelMatch] %s amount=1: L %+.2f dB R %+.2f dB "
                "(antes del fix: 4 kHz R +8.56 dB, 8 kHz L -6.56 dB)\n",
                name, dL, dR);
    EXPECT_NEAR(dL, 0.0, 1.0) << name << ": canal L fuera de ±1 dB";
    EXPECT_NEAR(dR, 0.0, 1.0) << name << ": canal R fuera de ±1 dB";
}

}  // namespace

TEST(OmniLevelMatch537, DualMono1kHz_PreservesRmsAndBalance) {
    // Contrato base (ya pasaba antes del fix): 1 kHz dual-mono, amount=1.
    const int n = 96000;
    std::vector<double> l(n), r(n);
    for (int i = 0; i < n; ++i) {
        const double v = 0.5 * std::sin(2.0 * kPi * 1000.0 * i / kFs);
        l[i] = v;
        r[i] = v;
    }
    const RunResult res = runOmni(l, r, 1.0f);
    const double dL = db(res.outRmsL / res.inRmsL);
    const double dR = db(res.outRmsR / res.inRmsR);
    const double bal = db(res.outRmsR / res.outRmsL);
    std::printf("[OmniLevelMatch] 1 kHz amount=1: L %+.2f dB R %+.2f dB bal %+.2f dB\n",
                dL, dR, bal);
    EXPECT_NEAR(dL, 0.0, 1.0);
    EXPECT_NEAR(dR, 0.0, 1.0);
    EXPECT_NEAR(bal, 0.0, 0.5);
}

TEST(OmniLevelMatch537, Tone4kHz_NotBoosted) {
    // El clamp viejo saturaba por abajo (tgt≈0.19 < piso 0.5): R +8.56 dB.
    checkTone("4 kHz", 4000.0, 0.5);
}

TEST(OmniLevelMatch537, Tone8kHz_NotCut) {
    // El clamp viejo saturaba por arriba (tgt≈3.1–4.3 > techo 2.0): L −6.56 dB.
    checkTone("8 kHz", 8000.0, 0.5);
}

TEST(OmniLevelMatch537, Broadband_PreservesTotalRmsAndBalance) {
    // Multi-seno de 12 tonos a igual amplitud (banda ancha): el R total
    // era +1.77 dB con el clamp viejo (necesita tgt 0.41 < 0.5).
    static const double kFreqs[] = {100, 250, 500, 1000, 2000, 3000,
                                    4000, 5000, 6000, 8000, 10000, 12000};
    const int n = 144000;  // 3 s
    std::vector<double> l(n), r(n);
    for (int i = 0; i < n; ++i) {
        double v = 0.0;
        for (double f : kFreqs) v += 0.12 * std::sin(2.0 * kPi * f * i / kFs + f * 0.37);
        l[i] = v;
        r[i] = v;
    }
    const RunResult res = runOmni(l, r, 1.0f);
    const double dL = db(res.outRmsL / res.inRmsL);
    const double dR = db(res.outRmsR / res.inRmsR);
    const double bal = db(res.outRmsR / res.outRmsL);
    std::printf("[OmniLevelMatch] banda ancha amount=1: L %+.2f dB R %+.2f dB bal %+.2f dB\n",
                dL, dR, bal);
    EXPECT_NEAR(dL, 0.0, 1.0);
    EXPECT_NEAR(dR, 0.0, 1.0);
    EXPECT_NEAR(bal, 0.0, 0.5);
}

TEST(OmniLevelMatch537, StereoImagePreserved) {
    // Estéreo real L>>R a 1 kHz (separación de entrada 10.46 dB): con el
    // clamp viejo L −2.41 dB y R +3.73 dB, la imagen colapsaba a 4.3 dB.
    const int n = 96000;
    std::vector<double> l(n), r(n);
    for (int i = 0; i < n; ++i) {
        const double v = std::sin(2.0 * kPi * 1000.0 * i / kFs);
        l[i] = 0.5 * v;
        r[i] = 0.15 * v;
    }
    const RunResult res = runOmni(l, r, 1.0f);
    const double dL = db(res.outRmsL / res.inRmsL);
    const double dR = db(res.outRmsR / res.inRmsR);
    const double sepIn = db(res.inRmsL / res.inRmsR);
    const double sepOut = db(res.outRmsL / res.outRmsR);
    std::printf("[OmniLevelMatch] L>>R amount=1: L %+.2f dB R %+.2f dB "
                "separación in %.2f dB out %.2f dB\n",
                dL, dR, sepIn, sepOut);
    EXPECT_NEAR(dL, 0.0, 1.0);
    EXPECT_NEAR(dR, 0.0, 1.0);
    EXPECT_NEAR(sepOut, sepIn, 1.0);
}

TEST(OmniLevelMatch537, Amount0_BitExact) {
    // amount=0 sigue siendo bypass bit-exacto (el fix no lo toca).
    const int n = 96000;
    std::vector<double> l(n), r(n);
    for (int i = 0; i < n; ++i) {
        const double v = 0.5 * std::sin(2.0 * kPi * 1000.0 * i / kFs);
        l[i] = v;
        r[i] = 0.7 * v;
    }
    const std::vector<double> origL = l, origR = r;
    OmniField omni;
    omni.prepare(48000.0f);
    OmniParams op;
    op.amount = 0.0f;
    op.headTracking = false;
    op.convergence = true;
    omni.setParams(op);
    omni.process(l.data(), r.data(), n);
    for (int i = 0; i < n; ++i) {
        EXPECT_DOUBLE_EQ(l[i], origL[i]) << "L difiere en muestra " << i;
        EXPECT_DOUBLE_EQ(r[i], origR[i]) << "R difiere en muestra " << i;
        if (l[i] != origL[i] || r[i] != origR[i]) break;
    }
}
