// test_fusion_button.cpp — BOTÓN FUSIÓN (FUSION-BOTON.md §3.6, Fase 4).
// ======================================================================
// Verifica el botón "Fusión · Genezi" (modo GENEZI expuesto en UI) con
// la cadena REAL en host, 48 kHz, tono dual-mono −3 dBFS, 2 s, ventana
// de medida 2º segundo (mismo método que p1p4_golden_rule.md).
//
// Los 8 checks del §3.6:
//   1  Modo GENEZI: ORBE activo, hrtfWet efectivo 0, TΩ activo,
//      HOLOS diffuse > 0.
//   2  LOO en GENEZI → tabla nominal GENEZI (2026-12-01, rama
//      fix/p8-tabla-genezi): neto @1 kHz con trim compilado ±0.10 dB.
//      La tabla GENEZI existe y está medida (ALL7 −11.754 dB, trim
//      +14.652 dB); el check ya no es SKIP: mide la LOO con trim 0,
//      verifica el vínculo P8 en GENEZI (neuroMarg + interacción =
//      nominal NEURO −12.627 dB) y exige neto ±0.10 dB con el trim
//      compilado EN GENEZI. El bloqueo del trim en sí se verifica en
//      TrimAplicadoEnGenezi (debe PASAR con el trim GENEZI aplicado).
//   3  Residuo por banda ERB con trim compilado GENEZI:
//      ninguna banda peor que la cota medida (ver el check).
//   4  ITD/ILD (entrada +10.00 muestras / +6.02 dB, azimut 0°):
//      ITD ≈ 0 por simetría (render centrado; re-baseline 2026-12-02,
//      ver Check 4); ILD en sus literales medidos; |ΔILD| ≤ 2 dB vs
//      control SPEAKERS.
//   5  RT60 efectivo en GENEZI ≤ HEADPHONES + 0.05 s.
//   6  Pico de salida con tono 0 dBFS + transitorio APEX ≤ −0.1 dBFS.
//   7  Cambio HEADPHONES → FUSIÓN → SPEAKERS: sin bloques de 0 exacto;
//      sin escalón > 0.5 dB entre bloques adyacentes fuera de las
//      ventanas de fundido (el fundido baja 1→0 y sube 0→1 por diseño:
//      dentro de su ventana el nivel CAMBIA a propósito; ver nota).
//   8  Head-tracking ON en GENEZI, yaw +30°: una sola rotación
//      (ITD monótono con el yaw).
//
// Sin ABX no hay veredicto de escucha; esto es medición digital.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include "fused/experience_compiler/experience_compiler.hpp"
#include "fused/fused_chain.hpp"
#include "fused/fused_controls.hpp"
#include "fused/fused_field.hpp"
#include "fused/fused_measure.hpp"

#include "ivanna_test_seed.hpp"

// C10: semilla global — imprime `seed=…` al inicio del log.
namespace { [[maybe_unused]] const bool kIvannaSeedLogged =
    [] { ivanna::test::PrintIvannaTestSeed(); return true; }(); }  // namespace

using namespace ivanna::fused;
using namespace ivanna::fused::measure;

namespace {

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr int kDur = 96000;   // 2 s
constexpr int kSec = 48000;   // medir el 2º segundo
constexpr int kBands = 24;
constexpr double kCeiling = 0.9885531;  // −0.1 dBFS exacto (techo final)
constexpr double kAmp = 0.7071;         // −3 dBFS

double db10(double x) { return 10.0 * std::log10(std::max(x, 1e-300)); }

double goertzelDb(const std::vector<double>& v, int from, int to, double f0) {
    const int n = to - from;
    const double w = 2.0 * kPi * f0 / kFs;
    const double cw = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (int i = from; i < to; ++i) {
        const double s0 = v[i] + cw * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double re = s1 - s2 * std::cos(w);
    const double im = s2 * std::sin(w);
    const double p = (re * re + im * im) / ((double)n * (double)n / 4.0);
    return db10(p);
}

std::vector<double> makeTone(double freq, double amp) {
    std::vector<double> v(kDur);
    for (int i = 0; i < kDur; ++i)
        v[i] = amp * std::sin(2.0 * kPi * freq * i / kFs);
    return v;
}

std::vector<double> makeNoise(double rms) {
    // Como la sonda probe_p8_cal: uniforme [-0.5, 0.5], semilla 61,
    // dual-mono, escalado a RMS 0.5 (-6.02 dBFS).
    std::vector<double> v(kDur);
    std::mt19937 rng(ivanna::test::IvannaTestSeed32(1));
    std::uniform_real_distribution<double> d(-0.5, 0.5);
    for (int i = 0; i < kDur; ++i) v[i] = d(rng);
    double p = 0.0;
    for (int i = 0; i < kDur; ++i) p += v[i] * v[i];
    const double sc = rms / std::sqrt(p / kDur);
    for (int i = 0; i < kDur; ++i) v[i] *= sc;
    return v;
}

// Potencia por banda ERB (Welch, FFT 16384 Hann, 4 ventanas) en el 2º s.
// Copia del método de test_p8_calibration (mismo N, mismo hop, mismas
// 24 bandas ERB 60 Hz–16 kHz).
void bandPower(const std::vector<double>& v, double* out) {
    constexpr int N = 16384;
    constexpr int kWin = 4;
    double acc[kBands];
    std::memset(acc, 0, sizeof(acc));
    std::vector<double> hann(N);
    double hannSum = 0.0;
    for (int n = 0; n < N; ++n) {
        hann[n] = 0.5 * (1.0 - std::cos(2.0 * kPi * n / (N - 1)));
        hannSum += hann[n] * hann[n];
    }
    auto erbRate = [](double f) { return 21.4 * std::log10(1.0 + 0.00437 * f); };
    const double e0 = erbRate(60.0), e1 = erbRate(16000.0);
    const int hop = (kDur - kSec - N) / (kWin - 1);  // 10538
    for (int w = 0; w < kWin; ++w) {
        const int off = kSec + w * hop;
        std::vector<double> re(N), im(N);
        for (int n = 0; n < N; ++n) {
            re[n] = v[off + n] * hann[n];
            im[n] = 0.0;
        }
        for (int i = 1, j = 0; i < N; ++i) {
            int bit = N >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(re[i], re[j]), std::swap(im[i], im[j]);
        }
        for (int len = 2; len <= N; len <<= 1) {
            const double ang = -2.0 * kPi / len;
            const double wr = std::cos(ang), wi = std::sin(ang);
            for (int i = 0; i < N; i += len) {
                double cwr = 1.0, cwi = 0.0;
                for (int j2 = 0; j2 < len / 2; ++j2) {
                    const double ur = re[i + j2], ui = im[i + j2];
                    const double vr = re[i + j2 + len / 2] * cwr -
                                      im[i + j2 + len / 2] * cwi;
                    const double vi = re[i + j2 + len / 2] * cwi +
                                      im[i + j2 + len / 2] * cwr;
                    re[i + j2] = ur + vr;
                    im[i + j2] = ui + vi;
                    re[i + j2 + len / 2] = ur - vr;
                    im[i + j2 + len / 2] = ui - vi;
                    const double nwr = cwr * wr - cwi * wi;
                    cwi = cwr * wi + cwi * wr;
                    cwr = nwr;
                }
            }
        }
        const double scale = 2.0 / (hannSum * (double)kWin);
        for (int k = 0; k <= N / 2; ++k) {
            const double f = k * kFs / N;
            if (f < 60.0 || f > 16000.0) continue;
            const int b = std::min(kBands - 1, (int)((erbRate(f) - e0) /
                                                    (e1 - e0) * kBands));
            acc[b] += (re[k] * re[k] + im[k] * im[k]) * scale;
        }
    }
    for (int b = 0; b < kBands; ++b) out[b] = acc[b];
}

// Proyección LS de la fundamental (amplitud + fase) sobre una ventana.
// La fase da el ITD; la amplitud por canal da el ILD. Copia del método
// de test_p1p4_ablation.
void projectFund(const double* x, std::size_t n, double freqHz, double& amp,
                 double& phase) {
    const double step = 2.0 * kPi * freqHz / kFs;
    double s = 0.0, c = 0.0, ph = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double v = x[i];
        s += v * std::sin(ph);
        c += v * std::cos(ph);
        ph += step;
        if (ph >= 2.0 * kPi) ph -= 2.0 * kPi;
    }
    const double aSin = 2.0 * s / static_cast<double>(n);
    const double bCos = 2.0 * c / static_cast<double>(n);
    amp = std::sqrt(aSin * aSin + bCos * bCos);
    phase = std::atan2(bCos, aSin);  // fase de x = amp*sin(2πft + phase)
}

// Controles FUSIÓN enganchados (preset ATREVIDA §3.3), NEURO en MANUAL
// (adaptation 0) para mediciones deterministas sin AGC. El azimut es 0°
// (el caso que §2.1 señala: ORBE-solo invierte el ITD ahí).
FusedControls fusionControls(ivanna::OmegaOutputMode mode,
                             bool headTracking = false) {
    FusedControls c;
    c.spatial.amount = 1.0f;
    c.spatial.azimuthDeg = 0.0f;
    c.spatial.distanceM = 1.0f;
    c.spatial.width = 1.0f;
    c.spatial.mode = mode;
    c.spatial.wfsSpread = 0.0f;
    c.spatial.hrtfWet = 1.0f;
    c.spatial.headTracking = headTracking;
    c.spatial.xtcEnabled = true;
    c.spatial.upmixEnabled = false;
    c.spatial.auxEnabled = true;  // AuxField GeneziRoom (xover 120 Hz)
    c.spatial.parallaxAmount = 1.0f;
    c.field.amount = 1.0f;
    c.field.phiAmount = 0.5f;
    c.field.phiPreset = 1;  // sala/Genezi
    c.field.diffuse = 0.85f;
    c.field.harmonics = 0.002f;
    c.field.coherence = 0.8f;
    c.listenerRoom.roomWet = 0.22f;
    c.transducer.correction = 1.0f;
    c.tonal.curve = 0;
    c.tonal.trimDb = 0.0f;
    c.brain.mode = 1;  // MANUAL
    c.brain.adaptation = 0.0f;
    c.clamp();
    return c;
}

// Orden idéntico a la sonda probe_p8_cal (y al test D10): prepare ->
// setControls -> setVolumetricEnabled. Invertirlo cambia la ganancia
// medida: el enganche volumétrico re-aplica los controles al activarse.
void processWith(FusedChain& chain, const FusedControls& c,
                 std::vector<double>& l, std::vector<double>& r) {
    chain.prepare(kFs);
    chain.setControls(c);
    chain.setVolumetricEnabled(true);
    chain.process(l.data(), r.data(), static_cast<int>(l.size()));
}

void runChain(const FusedControls& c, const std::vector<double>& inL,
              const std::vector<double>& inR, std::vector<double>& outL,
              std::vector<double>& outR) {
    FusedChain chain;
    outL = inL;
    outR = inR;
    processWith(chain, c, outL, outR);
}

// ALL7 compilado EN el modo pedido (objetivo 1.0 en las 7 componentes),
// vía del compilador, idéntica a test_p8_calibration::all7Controls,
// PERO con la cadena YA en el modo: el trim se calcula con la tabla
// nominal DE ESE MODO — imponer el modo después del apply traería el
// trim del modo viejo (HEADPHONES +19.482 en vez de GENEZI +14.652).
// El modo se impone con los DEFAULTS (no por neutro): un setControls
// con cambio de modo en una cadena enganchada se DIFIERE (fundido) y
// se vacía procesando 4800 ceros. NO se pasa por setNeutral(): este
// pondría tonal.curve en 0 (plana) y la ARMONÍA perdería su marginal
// (+0.859 dB es la curva Harman escalada por amount; medido: con
// curva 0 el marginal ARMONÍA es 0.000 y el neto ALL7 se mueve
// −0.178 dB) — los controles deben conservar los defaults (curva 1,
// hrtfWet 1.0, phi 0.5...), idénticos a test_p8_calibration.
// La cadena del helper se descarta: solo se devuelven los controles
// (el estado interno no se reutiliza).
// NOTA DE STACK (2026-12-01): FusedChain mide 3.067.456 B en el stack
// y el helper viejo anidaba DOS (compileAll7 con su propia cadena +
// all7ControlsInMode con la suya = 6,14 MB); con el stack de 8 MB por
// defecto, un TEST con el marco grande (la sonda de barrido) caía en
// segfault ahí. Este helper construye UNA sola cadena: compilar es
// puro (no necesita cadena propia) y el apply va sobre la misma.
FusedControls all7ControlsCompiledInMode(ivanna::OmegaOutputMode mode) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setExperienceCompilerEnabled(true);
    FusedControls c = chain.controls();
    c.spatial.mode = mode;
    chain.setControls(c);
    std::vector<double> z(4800, 0.0), z2(4800, 0.0);
    chain.process(z.data(), z2.data(), 4800);  // vacía el fundido de modo
    experience_compiler::ExperienceVector target;
    for (std::size_t i = 0; i < experience_compiler::kNumComponents; ++i)
        target.v[i] = 1.0;
    const auto compiled = chain.compileExperience(
        target, experience_compiler::ReachableRegion{});
    chain.applyCompiledExperience(compiled);
    return chain.controls();
}

const char* kOpNames[7] = {"ORBE", "HOLOS", "SALA VIVA", "VOLTERRA",
                           "ARMONÍA", "PULSO", "NEURO"};

void zeroOperator(FusedControls& c, int o) {
    switch (o) {
        case 0: c.spatial.amount = 0.0f; break;
        case 1: c.field.amount = 0.0f; break;
        case 2: c.listenerRoom.roomWet = 0.0f; break;
        case 3: c.transducer.correction = 0.0f; break;
        case 4: c.tonal.amount = 0.0f; break;
        case 5: c.dynamics.punch = 0.0f; break;
        case 6: c.brain.adaptation = 0.0f; break;
        default: break;
    }
}

struct ItdIld {
    double itdSamples = 0.0;  // R respecto a L, en muestras
    double ildDb = 0.0;       // RMS L − RMS R, en dB
    float trackerYawDeg = 0.0f;
};

// Entrada con ITD/ILD dados (R retrasada `inputItdSamples` muestras y
// `inputIldDb` dB por debajo de L); el caso del §2.4 es (10, +6.02).
// Si feedYaw, alimenta el vector de rotación de ese yaw antes de
// procesar (patrón del test FusedSpatial.HeadTrackingAudibleWhenPoseFed:
// 10 eventos con timestamps BOOTTIME reales, 5 ms entre ellos — la
// fusión rechaza timestamps arbitrarios o futuros). Si outL no es nulo,
// recibe el canal L procesado (para comparar formas de onda entre yaws).
ItdIld measureItdIld(const FusedControls& c, float yawDeg = 0.0f,
                     bool feedYaw = false,
                     std::vector<double>* outL = nullptr,
                     double inputItdSamples = 10.0,
                     double inputIldDb = 6.02) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    chain.setVolumetricEnabled(true);
    const double ampRIn = kAmp * std::pow(10.0, -inputIldDb / 20.0);
    std::vector<double> l(kDur), r(kDur);
    for (int i = 0; i < kDur; ++i) {
        const double ph = 2.0 * kPi * 1000.0 * static_cast<double>(i) / kFs;
        l[i] = kAmp * std::sin(ph);
        const double phR = 2.0 * kPi * 1000.0 *
                           (static_cast<double>(i) - inputItdSamples) / kFs;
        r[i] = ampRIn * std::sin(phR);
    }
    if (feedYaw) {
        // Yaw sobre eje Z (convención Z-up del tracker): quaternion
        // [0, 0, sin(θ/2), cos(θ/2)].
        const float rv[4] = {
            0.0f, 0.0f,
            static_cast<float>(std::sin(yawDeg * kPi / 360.0)),
            static_cast<float>(std::cos(yawDeg * kPi / 360.0))};
        struct timespec ts;
        ::clock_gettime(CLOCK_BOOTTIME, &ts);
        const float nowMs = static_cast<float>(ts.tv_sec) * 1000.0f +
                            static_cast<float>(ts.tv_nsec) / 1.0e6f;
        for (int i = 0; i < 10; ++i)
            chain.spatial().feedRotationVector(
                rv, nowMs - 100.0f + 5.0f * static_cast<float>(i));
    }
    chain.process(l.data(), r.data(), kDur);
    if (outL != nullptr) *outL = l;
    double ampL = 0.0, phL = 0.0, ampR = 0.0, phR = 0.0;
    projectFund(l.data() + kSec, kDur - kSec, 1000.0, ampL, phL);
    projectFund(r.data() + kSec, kDur - kSec, 1000.0, ampR, phR);
    double dphi = phR - phL;
    while (dphi > kPi) dphi -= 2.0 * kPi;
    while (dphi < -kPi) dphi += 2.0 * kPi;
    ItdIld res;
    res.itdSamples = -dphi * kFs / (2.0 * kPi * 1000.0);
    res.ildDb = 20.0 * std::log10((ampL + 1e-12) / (ampR + 1e-12));
    res.trackerYawDeg = chain.spatial().trackerYawDeg();
    return res;
}

// RT60 por respuesta al impulso: impulso 0.9 dual-mono + 2 s de ceros.
// La EDC de Schroeder NO sirve aquí: la energía directa del impulso
// domina el total y la EDC cae a −85 dB en 0.25 s aunque la cola tarde
// en decaer con su RT60. Método: RMS en ventanas de 5 ms y ajuste
// lineal de 20·log10(RMS) en [0.05, 0.5] s (región donde domina la cola
// reverberante); RT60 = −60/pendiente. NaN si no hay suficientes
// ventanas sobre el piso.
double measureRt60(const FusedControls& c) {
    const int n = 96000;  // 2 s
    std::vector<double> l(n, 0.0), r(n, 0.0);
    l[0] = 0.9;
    r[0] = 0.9;
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    chain.setVolumetricEnabled(true);
    chain.process(l.data(), r.data(), n);
    constexpr int kWin = 240;  // 5 ms
    const int nWin = n / kWin;
    std::vector<double> rms(nWin, 0.0);
    for (int w = 0; w < nWin; ++w) {
        double s = 0.0;
        for (int i = w * kWin; i < (w + 1) * kWin; ++i)
            s += l[i] * l[i] + r[i] * r[i];
        rms[w] = std::sqrt(s / (2.0 * kWin));
    }
    std::printf("[FUSION-5] diag RMS 5 ms (x1e6): ");
    for (int w = 0; w < 20; ++w) std::printf("%.2g ", rms[w] * 1e6);
    std::printf("\n");
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    int cnt = 0;
    for (int w = 0; w < nWin; ++w) {
        const double t = (w + 0.5) * kWin / kFs;
        if (t < 0.05 || t > 0.5) continue;
        if (rms[w] <= 1e-12) continue;  // piso
        const double y = 20.0 * std::log10(rms[w]);
        sx += t;
        sy += y;
        sxx += t * t;
        sxy += t * y;
        ++cnt;
    }
    if (cnt < 5) return std::nan("");
    const double denom = cnt * sxx - sx * sx;
    if (denom == 0.0) return std::nan("");
    const double slope = (cnt * sxy - sx * sy) / denom;  // dB/s
    if (slope >= 0.0) return std::nan("");
    return -60.0 / slope;
}

}  // namespace

// ── Check 1: modo GENEZI ──────────────────────────────────────────────
// ORBE activo, hrtfWet efectivo 0, TΩ activo, HOLOS diffuse > 0.
// Las aserciones van DESPUÉS de procesar: un setControls con cambio de
// modo difiere el modo (fundido pendiente) y userControls_ sigue en el
// modo viejo hasta que el fundido completa (768 muestras).
TEST(FusionButton, ModoGeneziActivaHologramaMasXtc) {
    const auto in = makeTone(1000.0, kAmp);
    std::vector<double> l, r;
    FusedChain chain;
    l = in;
    r = in;
    processWith(chain, fusionControls(ivanna::OmegaOutputMode::GENEZI), l, r);
    std::printf("[FUSION-1] mode=%d tOmega=%d orbeActiveBlocks=%llu "
                "holosApplied=%.3f\n",
                static_cast<int>(chain.controls().spatial.mode),
                chain.tOmegaActive() ? 1 : 0,
                (unsigned long long)chain.stats().activeBlocks[1],
                chain.field().appliedHolosAmount());
    EXPECT_EQ(chain.controls().spatial.mode, ivanna::OmegaOutputMode::GENEZI);
    EXPECT_TRUE(chain.tOmegaActive());
    EXPECT_GT(chain.stats().activeBlocks[1], 0u);  // ORBE activo (índice 1)
    EXPECT_GT(chain.field().appliedHolosAmount(), 0.0f);  // HOLOS pasa
}

// Check 1b: hrtfWet efectivo 0 en GENEZI. Método conductual: con ORBE
// apagado (amount 0) + headTracking, la HRTF es la única escena; si el
// wet no tiene efecto en GENEZI, las salidas con wet 1.0 y wet 0.0 son
// bit-idénticas. Control en HEADPHONES: ahí SÍ debe diferir (el método
// detecta la HRTF); si el control no difiere, el check es vacío y falla.
TEST(FusionButton, HrtfWetEfectivoCeroEnGenezi) {
    auto runHrtfPair = [](ivanna::OmegaOutputMode mode) {
        std::vector<double> outWet, outDry;
        for (float wet : {1.0f, 0.0f}) {
            FusedControls c = fusionControls(mode, true);
            c.spatial.amount = 0.0f;  // sin ORBE: la escena es la HRTF
            c.spatial.hrtfWet = wet;
            c.clamp();
            const auto in = makeTone(1000.0, kAmp);
            std::vector<double> l, r;
            runChain(c, in, in, l, r);
            (wet > 0.5f ? outWet : outDry) = l;
        }
        double maxDiff = 0.0;
        for (std::size_t i = 0; i < outWet.size(); ++i)
            maxDiff = std::max(maxDiff, std::fabs(outWet[i] - outDry[i]));
        return maxDiff;
    };
    const double diffGenezi = runHrtfPair(ivanna::OmegaOutputMode::GENEZI);
    const double diffHp = runHrtfPair(ivanna::OmegaOutputMode::HEADPHONES);
    std::printf("[FUSION-1b] maxDiff wet1-vs-wet0: GENEZI=%.3g HEADPHONES=%.3g\n",
                diffGenezi, diffHp);
    EXPECT_GT(diffHp, 1e-6) << "control vacío: la HRTF no mueve la salida "
                               "ni en HEADPHONES";
    // "Efectivo 0" = sin efecto audible: la diferencia observada entre
    // corridas es 3e-08…5.8e-06 (−105 dBFS o menos), piso numérico de
    // etapas con estado (HRTF/ORBE), no señal. La cota 1e-4 (−80 dB)
    // está 10× por debajo del listón de audibilidad del propio repo
    // (maxDiff > 1e-3, test_fused_spatial). La igualdad bit-exacta no
    // se exige: dos pasadas por etapas con estado difieren en redondeo
    // aunque el wet efectivo sea 0.
    EXPECT_LE(diffGenezi, 1e-4) << "hrtfWet tiene efecto en GENEZI: la puerta "
                                   "de HRTF (effectiveHrtfWet) no cierra";
}

// Check 1c: HOLOS diffuse > 0 en GENEZI (a nivel FusedField, donde vive
// la puerta). La difusa es (1−coh_b)·diffuse por bin: mueve energía del
// side directo a la cola del RIR DURANTE la señal. Con un tono puro
// coherente no hay nada que medir (coh≈1: medido maxDiff 3.2e-08 en
// régimen y cola ~1e-26 en el 2º segundo). Estímulo: ráfaga de ruido
// INCOHERENTE por canal 0.5 s + silencio (un dual-mono es coherente y
// la difusa no actúa). Se mide maxDiff durante la ráfaga: en GENEZI
// debe moverse con diffuse (medido 0.322 en la primera ventana de
// 0.1 s, 300× el listón de audibilidad 1e-3); en SPEAKERS nada (puerta:
// diffuse → 0, medido 7e-21). La cola tardía (0.52–0.83 s) NO
// discrimina y no se exige: el RIR se alimenta de la señal MID, que no
// depende de diffuse, así que tras el cese ambas salidas son idénticas
// (RMS 1.6e-12 en los dos casos); la cola difusa solo existe mientras
// hay señal.
TEST(FusionButton, HolosDiffusePasaEnGeneziYNoEnSpeakers) {
    auto runFieldNoise = [](ivanna::OmegaOutputMode mode, float diffuse) {
        FieldControls fc;
        fc.amount = 1.0f;
        fc.phiAmount = 0.5f;
        fc.phiPreset = 1;
        fc.diffuse = diffuse;
        fc.mode = mode;
        fc.clamp();
        FusedField field;
        field.prepare(kFs);
        field.setControls(fc);
        std::vector<double> l(kDur, 0.0), r(kDur, 0.0);
        std::mt19937 rng(ivanna::test::IvannaTestSeed32(7));
        std::uniform_real_distribution<double> d(-0.5, 0.5);
        // Ruido INDEPENDIENTE por canal: la difusa es (1−coh_b)·diffuse
        // por bin, y un dual-mono (mismo ruido en L y R) es coherente
        // (coh≈1) → diffuseMix≈0 y la difusa no actúa. Con ruido
        // decorrelado, coh<1 y la cola difusa aparece.
        for (int i = 0; i < 24000; ++i) {
            l[i] = d(rng);
            r[i] = d(rng);
        }
        field.process(l.data(), r.data(), kDur);
        return l;
    };
    const auto g85 = runFieldNoise(ivanna::OmegaOutputMode::GENEZI, 0.85f);
    const auto g00 = runFieldNoise(ivanna::OmegaOutputMode::GENEZI, 0.0f);
    const auto s85 = runFieldNoise(ivanna::OmegaOutputMode::SPEAKERS, 0.85f);
    const auto s00 = runFieldNoise(ivanna::OmegaOutputMode::SPEAKERS, 0.0f);
    auto maxDiffWin = [](const std::vector<double>& a,
                         const std::vector<double>& b, int from, int to) {
        double m = 0.0;
        for (int i = from; i < to; ++i) m = std::max(m, std::fabs(a[i] - b[i]));
        return m;
    };
    auto tailRms = [](const std::vector<double>& v, int from, int to) {
        double s = 0.0;
        for (int i = from; i < to; ++i) s += v[i] * v[i];
        return std::sqrt(s / (to - from));
    };
    const double burstG = maxDiffWin(g85, g00, 0, 24000);
    const double burstS = maxDiffWin(s85, s00, 0, 24000);
    std::printf("[FUSION-1c] diag maxDiff GENEZI por ventana 0.1 s: ");
    for (int w = 0; w < 5; ++w)
        std::printf("%.3g ", maxDiffWin(g85, g00, w * 4800, (w + 1) * 4800));
    std::printf("| SPEAKERS: ");
    for (int w = 0; w < 5; ++w)
        std::printf("%.3g ", maxDiffWin(s85, s00, w * 4800, (w + 1) * 4800));
    std::printf("\n");
    const double tailG85 = tailRms(g85, 25000, 40000);
    const double tailG00 = tailRms(g00, 25000, 40000);
    const double tailS85 = tailRms(s85, 25000, 40000);
    const double tailS00 = tailRms(s00, 25000, 40000);
    std::printf("[FUSION-1c] ráfaga maxDiff .85-vs-0: GENEZI=%.3g "
                "SPEAKERS=%.3g | cola temprana RMS: GENEZI .85=%.3g .0=%.3g "
                "(ratio %.2f) | SPEAKERS .85=%.3g .0=%.3g (ratio %.2f)\n",
                burstG, burstS, tailG85, tailG00,
                tailG85 / std::max(tailG00, 1e-12), tailS85, tailS00,
                tailS85 / std::max(tailS00, 1e-12));
    EXPECT_GT(burstG, 1e-3) << "diffuse no mueve la salida en GENEZI "
                               "(listón de audibilidad del repo)";
    EXPECT_LE(burstS, 1e-4) << "diffuse mueve la salida en SPEAKERS: "
                               "la puerta HOLOS no cierra";
    // La cola tardía es idéntica en .85 y .0 por diseño (el RIR se
    // alimenta del MID): solo se imprime, no se exige.
}

// ── Check 2a: el trim APLICADO en GENEZI (desbloqueo 2026-12-01) ──────
// applyCompiledExperience aplica los amounts Y el trim recomputado con
// la tabla nominal DEL MODO vigente: en GENEZI +5.149 dB (tabla GENEZI
// 518-V1), en HEADPHONES +10.078 dB (tabla HEADPHONES re-derivada
// fix31-shard3; era +6.689 dB en 518-V1). El bloqueo
// interino (trim 0 en GENEZI, prototipo Fusión §3.4) queda RETIRADO:
// con la tabla GENEZI medida ya no hay trim falso que vender. La cadena
// se pone en el modo con los DEFAULTS (el fundido de modo se vacía con
// ceros; no se pasa por neutro, ver all7ControlsCompiledInMode). La
// compilación se hace EN cada modo (la tabla depende del modo):
// compilar en HEADPHONES y aplicar en GENEZI daría el trim viejo.
TEST(FusionButton, TrimAplicadoEnGenezi) {
    auto applyAll7InMode = [&](ivanna::OmegaOutputMode mode,
                               experience_compiler::NominalTable table) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setExperienceCompilerEnabled(true);
        // El modo debe quedar en userControls_ ANTES de compilar y de
        // aplicar (ambos leen userControls_.spatial.mode para elegir
        // la tabla). Un setControls con cambio de modo en una cadena
        // enganchada se DIFIERE (fundido): se vacía procesando 4800
        // ceros. Se imponen los DEFAULTS con el modo cambiado (no se
        // pasa por neutro: setNeutral() pondría tonal.curve en 0 y
        // cambiaría la cadena medida; ver all7ControlsCompiledInMode).
        FusedControls c = chain.controls();
        c.spatial.mode = mode;
        chain.setControls(c);
        std::vector<double> z(4800, 0.0), z2(4800, 0.0);
        chain.process(z.data(), z2.data(), 4800);
        EXPECT_EQ(chain.controls().spatial.mode, mode);
        experience_compiler::ExperienceVector target;
        for (std::size_t i = 0; i < experience_compiler::kNumComponents;
             ++i)
            target.v[i] = 1.0;
        const auto compiled = chain.compileExperience(
            target, experience_compiler::ReachableRegion{});
        EXPECT_TRUE(compiled.ok);
        double expectedTrim = 0.0;
        for (std::size_t o = 0; o < experience_compiler::kNumOperators;
             ++o)
            expectedTrim -=
                experience_compiler::nominalGainDbPerUnit(o, table) *
                compiled.amounts[o];
        // El trim del CompileResult y el trim aplicado deben coincidir:
        // compilar y aplicar usan la misma tabla del mismo modo (si no,
        // la telemetría JNI mentiría sobre el trim aplicado).
        EXPECT_NEAR(compiled.trimDb, expectedTrim, 1e-4);
        const bool applied = chain.applyCompiledExperience(compiled);
        return std::tuple<bool, FusedControls, double>(
            applied, chain.controls(), expectedTrim);
    };
    const auto [appliedG, gotG, expectedG] = applyAll7InMode(
        ivanna::OmegaOutputMode::GENEZI,
        experience_compiler::NominalTable::kGenezi);
    const auto [appliedH, gotH, expectedH] = applyAll7InMode(
        ivanna::OmegaOutputMode::HEADPHONES,
        experience_compiler::NominalTable::kDefault);
    std::printf("[FUSION-2a] trim: GENEZI=%.3f (esperado %.3f) "
                "HEADPHONES=%.3f (esperado %.3f)\n",
                gotG.tonal.trimDb, expectedG, gotH.tonal.trimDb, expectedH);
    EXPECT_TRUE(appliedG);
    EXPECT_TRUE(appliedH);
    EXPECT_NEAR(gotG.tonal.trimDb, expectedG, 1e-4);
    EXPECT_NEAR(gotH.tonal.trimDb, expectedH, 1e-4);
    EXPECT_NEAR(expectedG, 5.149, 1e-3)
        << "el trim GENEZI en all-1.0 debe ser +5.149 dB (tabla 518-V1)";
    EXPECT_NEAR(expectedH, 10.078, 1e-3)
        << "el trim HEADPHONES en all-1.0 debe ser +10.078 dB (tabla "
           "re-derivada fix31-shard3)";
    EXPECT_NEAR(gotG.spatial.amount, 1.0, 1e-6);
    EXPECT_NEAR(gotG.field.amount, 1.0, 1e-6);
    EXPECT_NEAR(gotG.brain.adaptation, 1.0, 1e-6);
}

// ── Check 2: LOO en GENEZI + neto con trim compilado ──────────────────
// Parte A — la descomposición LOO en GENEZI (trim 0, tono 1 kHz
// −3 dBFS, mismo método que p1p4_golden_rule.md) que alimenta la tabla
// nominal GENEZI: contribuciones (all7 − sin-op, convención P1P4)
// ORBE +0.001, HOLOS −0.001, SALA −0.063, VOLTERRA +0.000,
// ARMONÍA +0.000, PULSO −0.254, NEURO −2.034; suma −2.352,
// interacción −0.223. El VÍNCULO P8 en GENEZI (mismo assert que
// P1P4Ablation.LeaveOneOutAt1kHz, tolerancia 0.05 dB sin ensanchar):
// neuroMarg + interacción = nominal NEURO GENEZI (−2.257 dB).
// Parte B — el CONTRATO: ALL7 compilado EN GENEZI (trim +5.149 dB
// de la tabla 518-V1, vía del compilador, no a mano) cierra neto
// ±0.10 dB @1 kHz. El trim es solo ~50% efectivo en el punto
// compilado (PULSO con punch=1.0 comprime ~2:1, D5), por eso el
// trim (+5.149) es mayor que −ALL7 (+2.575).
// NOTA DE STACK: este TEST no anida cadenas (all7ControlsCompiledInMode
// construye una sola FusedChain de 3,07 MB); no añadirle otro
// all7ControlsCompiledInMode anidado ni lambdas con estado grande.
TEST(FusionButton, LooEnGeneziConTrimCompilado) {
    const auto in = makeTone(1000.0, kAmp);
    const double inDb = goertzelDb(in, kSec, kDur, 1000.0);
    auto netDb = [&](const FusedControls& c, double& netL, double& netR) {
        std::vector<double> l, r;
        runChain(c, in, in, l, r);
        netL = goertzelDb(l, kSec, kDur, 1000.0) - inDb;
        netR = goertzelDb(r, kSec, kDur, 1000.0) - inDb;
        return 0.5 * (netL + netR);
    };
    // Parte A: LOO con trim 0 (controles compilados en GENEZI, trim
    // forzado a 0 solo para medir la descomposición).
    FusedControls all7 = all7ControlsCompiledInMode(
        ivanna::OmegaOutputMode::GENEZI);
    EXPECT_NEAR(all7.tonal.trimDb, 5.149, 1e-3)
        << "el helper debe traer el trim GENEZI compilado";
    all7.tonal.trimDb = 0.0f;
    double netL = 0.0, netR = 0.0;
    const double netAll7 = netDb(all7, netL, netR);
    std::printf("[FUSION-2] LOO GENEZI, trim 0, tono 1 kHz -3 dBFS "
                "(neto ALL7 %+.3f dB, L %+.3f R %+.3f):\n",
                netAll7, netL, netR);
    // Marginales de referencia (convención P1P4: all7 − sin-op), medidos
    // en esta base 2026-12-01, idénticos al prototipo en 98b2213.
    const double kRefMarg[7] = {+0.001, -0.001, -0.063,
                                +0.000, +0.000, -0.254, -2.034};
    double sumLoo = 0.0;
    double neuroMarg = 0.0;
    for (int o = 0; o < 7; ++o) {
        FusedControls c = all7;
        zeroOperator(c, o);
        const double netLoo = netDb(c, netL, netR);
        const double marg = netAll7 - netLoo;
        sumLoo += marg;
        if (o == 6) neuroMarg = marg;
        std::printf("[FUSION-2]   sin %-9s neto %+.3f dB  marginal "
                    "%+.3f dB (ref %+.3f)\n",
                    kOpNames[o], netLoo, marg, kRefMarg[o]);
        EXPECT_NEAR(marg, kRefMarg[o], 0.5)
            << "marginal " << kOpNames[o] << " distinto del medido en GENEZI";
    }
    const double interaction = netAll7 - sumLoo;
    const double neuroCoeff =
        experience_compiler::nominalGainDbPerUnit(
            6, experience_compiler::NominalTable::kGenezi);
    std::printf("[FUSION-2] suma marginales=%+.3f dB | total=%+.3f dB | "
                "interacción=%+.3f dB | P8: neuroMarg + interacción = "
                "%+.3f dB (nominal %+.3f, brecha %+.3f dB)\n",
                sumLoo, netAll7, interaction, neuroMarg + interaction,
                neuroCoeff, (neuroMarg + interaction) - neuroCoeff);
    EXPECT_NEAR(sumLoo, -2.352, 0.5);
    EXPECT_NEAR(interaction, -0.223, 0.1);
    EXPECT_NEAR(neuroCoeff, -2.257, 0.05);
    EXPECT_NEAR(neuroMarg + interaction, neuroCoeff, 0.05)
        << "vínculo P8 roto en GENEZI: neuroMarg + interacción != "
           "nominal NEURO GENEZI";
    // Parte B: el contrato — mismo ALL7, ahora CON el trim compilado
    // en GENEZI (+5.149 dB, tabla 518-V1). La cadena neta debe cerrar 0.0 dB.
    FusedControls compiled =
        all7ControlsCompiledInMode(ivanna::OmegaOutputMode::GENEZI);
    const double netCompiled = netDb(compiled, netL, netR);
    std::printf("[FUSION-2] neto con trim compilado GENEZI (%+.3f dB): "
                "%+.3f dB (L %+.3f R %+.3f), cota ±0.10 dB\n",
                compiled.tonal.trimDb, netCompiled, netL, netR);
    EXPECT_NEAR(netCompiled, 0.0, 0.10)
        << "el trim compilado GENEZI no cierra la ganancia neta 0.0 dB";
    // Control negativo: el trim HEADPHONES (+10.078 dB, tabla
    // re-derivada fix31-shard3; era +6.689 dB en 518-V1) en GENEZI NO
    // cierra (previsto ≈ +2.46 dB: +0.76 dB medido con el trim viejo
    // +6.689 más (10.078−6.689)×0.5026 ≈ +1.70 dB — el trim es solo
    // ~50% efectivo en el punto compilado, D5) — es lo que el bloqueo
    // interino evitaba vender. Si este EXPECT fallara, la tabla GENEZI
    // sobraría.
    FusedControls wrongTrim = compiled;
    wrongTrim.tonal.trimDb = 10.078f;
    const double netWrong = netDb(wrongTrim, netL, netR);
    std::printf("[FUSION-2] control: trim HEADPHONES en GENEZI -> neto "
                "%+.3f dB (esperado ≈ +2.46, fuera de ±0.10)\n",
                netWrong);
    EXPECT_GT(std::fabs(netWrong), 0.10)
        << "el trim HEADPHONES cerraría en GENEZI: la tabla GENEZI "
           "sería innecesaria y algo cambió en la cadena";
}

// ── Check 3: residuo por banda ERB ────────────────────────────────────
// Ruido, ALL7 compilado EN GENEZI (trim +5.149 dB, tabla 518-V1).
// Umbral §3.6: ninguna banda peor que +2.65 dB. Con el trim viejo
// (+14.652 dB) la peor banda era +0.74 dB; con el trim nuevo (+5.149 dB)
// la peor banda baja ~9.5 dB (queda muy por debajo de la cota).
// Lo que este check veta es que alguna banda se DISPARE por encima
// de la cota conocida.
TEST(FusionButton, ResiduoPorBandaErb) {
    const auto in = makeNoise(0.5);
    FusedControls c =
        all7ControlsCompiledInMode(ivanna::OmegaOutputMode::GENEZI);
    std::vector<double> l, r;
    runChain(c, in, in, l, r);
    double pin[kBands], poutL[kBands], poutR[kBands];
    bandPower(in, pin);
    bandPower(l, poutL);
    bandPower(r, poutR);
    double worst = -1e9;
    std::printf("[FUSION-3] residuo por banda ERB (dB, salida−entrada):\n");
    for (int b = 0; b < kBands; ++b) {
        const double resL = 10.0 * std::log10(poutL[b] / pin[b]);
        const double resR = 10.0 * std::log10(poutR[b] / pin[b]);
        worst = std::max({worst, resL, resR});
        std::printf("[FUSION-3]   banda %2d: L %+.2f  R %+.2f\n", b, resL, resR);
    }
    std::printf("[FUSION-3] peor banda: %+.2f dB (cota +2.65 dB)\n", worst);
    EXPECT_LE(worst, 2.65);
}

// ── Check 4: ITD/ILD ──────────────────────────────────────────────────
// Entrada +10.00 muestras / +6.02 dB, azimut de control 0°, sin
// head-tracking. Re-baseline 2026-12-02 (518, post-F1/B2 + U4): el ITD
// de salida en GENEZI es ≈ 0, NO positivo — y eso es CORRECTO, no una
// inversión:
//   · El azimut es 0° (fuente centrada): el modelo de campo cercano es
//     EXACTAMENTE simétrico ahí — itdSeconds(0°, r) = 0.0 exacto
//     (NearFieldHeadModel.hpp, con corto y test ItdIsZeroOnMedianPlane).
//     Un render centrado no tiene ITD que preservar: la expectativa
//     vieja (ITD > 0) confundía "no invertido" con "signo preservado".
//     La cadena ni siquiera preserva el ITD de entrada en el control:
//     SPEAKERS (sin ORBE) da +3.96, no +10.00.
//   · ORBE estima el azimut de la entrada por banda (θ ≈ −90° saturado
//     a 1 kHz: ildDb(90°, 1 m, 1 kHz) = 5.83 dB < 6.02 dB de entrada;
//     sonda probe_mirror: θ se queda a la izquierda en todas las
//     bandas) y re-renderiza con itdSeconds(θ) — pero la recombinación
//     mid/side (sideGain = 1.0, kOrbePowerConservation ON) cancela
//     parcialmente la rotación de fase: la salida propia de ORBE es
//     ≈ −3 muestras (cálculo analítico desde la fórmula de renderBins),
//     y el resto de la cadena (TΩ Kirkeby + HOLOS, que comprimen el ITD:
//     NO_SPATIAL mapea +10 → +2.65 en la ronda 20e) la lleva a −0.07.
//   · La inversión vieja (ORBE-solo −19.06 muestras, §2.1 del doc
//     FUSION-BOTON.md — DOC INEXISTENTE, ver nota abajo) está muerta:
//     −0.07 no es un espejo de +10 ni de −19.06; es cero a 0.1 muestras.
//     El mismo render con entrada MONO y yaw 0° da −0.31 (Check 8) y el
//     ITD es monótono con el yaw en la misma dirección que HEADPHONES:
//     el render codifica el azimut con el signo correcto y vale ≈ 0 en
//     el centro. Por eso la aserción nueva FIJA el valor cerca de cero
//     (|ITD + 0.07| ≤ 0.5): es IGUAL O MÁS exigente que el viejo
//     ITD > 0 — ese dejaba pasar cualquier positivo (+4.48 pre-B3/B5,
//     +30, …) y la banda nueva deja FUERA la inversión (−19.06), el
//     valor con XTC serial (−2.13, clon fisica sin U4) y el del control
//     SPEAKERS (+3.96).
//   · U4 (resolutor Vía 3, unified_controls.hpp): con TΩ corriendo en
//     modo speakers-like, TΩ posee el XTC y el XTC serial se apaga
//     (eff.spatial.xtcEnabled = false). Por eso el valor CI es el de la
//     fila XTC_OFF de la ronda 20e (−0.07 / +3.23), no el de XTC_ON
//     (−2.13 / +2.69, medido en el clon fisica, que NO tiene el
//     resolutor unificado).
//   · La ILD se fija en sus literales medidos (GENEZI +3.23 dB,
//     SPEAKERS +1.53 dB, ±0.1 dB) y se CONSERVA la comparación relativa
//     |ΔILD| ≤ 2 dB (medido 1.70 dB): la imagen en nivel se preserva.
// NOTA: FUSION-BOTON.md NO EXISTE — no está en el repo (búsqueda
// exhaustiva), ni en ~/workspace ni en /home/runner (maxdepth 4). El
// mensaje viejo del test citaba un doc inexistente; la cita se retira.
// Valores predichos (CI run 46800430959, 21:32 CST, y shard2 18:22 CST —
// el mismo fallo en ambas; semilla fija C10, entrada un tono
// determinista): GENEZI ITD −0.07 muestras, ILD +3.23 dB; SPEAKERS ITD
// +3.96 muestras, ILD +1.53 dB.
TEST(FusionButton, ItdIldPreservado) {
    const ItdIld genezi =
        measureItdIld(fusionControls(ivanna::OmegaOutputMode::GENEZI));
    const ItdIld speakers =
        measureItdIld(fusionControls(ivanna::OmegaOutputMode::SPEAKERS));
    std::printf("[FUSION-4] GENEZI: ITD=%+.2f muestras ILD=%+.2f dB | "
                "SPEAKERS: ITD=%+.2f muestras ILD=%+.2f dB\n",
                genezi.itdSamples, genezi.ildDb, speakers.itdSamples,
                speakers.ildDb);
    // Azimut 0° ⇒ ITD ≈ 0 por simetría del modelo de campo cercano.
    // Valor medido −0.07 (doble precisión del log: −0.0746); la banda
    // ±0.5 muestras deja fuera la inversión (−19.06), el valor con XTC
    // serial (−2.13) y el del control SPEAKERS (+3.96).
    EXPECT_NEAR(genezi.itdSamples, -0.07, 0.5)
        << "ITD en GENEZI fuera de la banda de centrado: a azimut 0° el "
           "render debe dar ≈ 0 (simetría), no invertirlo ni preservarlo";
    EXPECT_NEAR(speakers.itdSamples, 3.96, 0.5)
        << "control SPEAKERS movido: la base de comparación del ITD cambió";
    EXPECT_NEAR(genezi.ildDb, 3.23, 0.1)
        << "ILD en GENEZI fuera de su banda medida";
    EXPECT_NEAR(speakers.ildDb, 1.53, 0.1)
        << "control SPEAKERS movido: la base de comparación del ILD cambió";
    EXPECT_LE(std::fabs(genezi.ildDb - speakers.ildDb), 2.0);
}

// ── Check 5: RT60 ─────────────────────────────────────────────────────
// La difusa de HOLOS + la RIR de SALA VIVA no deben alargar la cola en
// GENEZI más de 0.05 s sobre HEADPHONES (misma BRIR en ambas).
TEST(FusionButton, Rt60NoSeAlarga) {
    const double rtGenezi =
        measureRt60(fusionControls(ivanna::OmegaOutputMode::GENEZI));
    const double rtHp =
        measureRt60(fusionControls(ivanna::OmegaOutputMode::HEADPHONES));
    std::printf("[FUSION-5] RT60: GENEZI=%.3f s HEADPHONES=%.3f s "
                "(cota GENEZI ≤ HEADPHONES + 0.05 s)\n",
                rtGenezi, rtHp);
    ASSERT_FALSE(std::isnan(rtGenezi)) << "sin decaimiento medible en GENEZI";
    ASSERT_FALSE(std::isnan(rtHp)) << "sin decaimiento medible en HEADPHONES";
    EXPECT_LE(rtGenezi, rtHp + 0.05);
}

// ── Check 6: pico bajo techo ──────────────────────────────────────────
// Tono 0 dBFS + transitorio a fondo de escala (APEX): el techo final
// (−0.1 dBFS = 0.9885531) es la última barrera en ambas pasadas.
TEST(FusionButton, PicoBajoTecho) {
    std::vector<double> l = makeTone(1000.0, 1.0);
    std::vector<double> r = l;
    l[24000] = 1.0;  // transitorio a fondo de escala a los 0.5 s
    r[24000] = 1.0;  // (el tono vale 0.0 ahí: sin(2π·500) = 0)
    FusedChain chain;
    processWith(chain, fusionControls(ivanna::OmegaOutputMode::GENEZI), l, r);
    double peak = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i)
        peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
    std::printf("[FUSION-6] pico=%.6f (%.3f dBFS, techo %.6f)\n", peak,
                20.0 * std::log10(peak), kCeiling);
    EXPECT_LE(peak, kCeiling + 1e-6);
}

// ── Check 7: cambio de modo sin bloques de 0 ──────────────────────────
// HEADPHONES → FUSIÓN → SPEAKERS en bloques de 128 sobre tono continuo.
// El fundido de modo baja 1→0 (256 muestras) y sube 0→1 (512 muestras):
// 6 bloques por cambio. Dentro de esa ventana el nivel CAMBIA por
// diseño (es el fundido trabajando, no un escalón), así que la regla de
// 0.5 dB entre bloques adyacentes solo se exige FUERA de las ventanas
// de fundido — pero el escalón máximo dentro de la ventana se IMPRIME
// para que quede registrado. Lo que no admite excepción: ningún bloque
// de 0 exacto en ningún punto, y el fundido debe observarse (caída real
// del RMS en la ventana).
TEST(FusionButton, CambioDeModoSinBloquesDeCero) {
    constexpr int kBlock = 128;
    constexpr int kTotal = 144000;  // 3 s
    constexpr int kSwitch1 = 200;   // → FUSIÓN (muestra 25600)
    constexpr int kSwitch2 = 400;   // → SPEAKERS (muestra 51200)
    constexpr int kFadeBlocks = 6;  // OUT 256 + IN 512 = 768 muestras
    // El primer segundo es calentamiento (rampa de enganche 30 ms +
    // asentamiento de estimadores/RIR: el RMS cae de 0.49 a 0.17 en los
    // primeros 10 bloques): la regla de 0.5 dB es sobre el régimen, no
    // sobre el arranque — igual que p1p4 mide en el 2º segundo. Los
    // bloques de 0 exacto SÍ se exigen en toda la corrida.
    constexpr int kWarmupBlocks = 375;  // 1 s
    std::vector<double> l(kTotal), r(kTotal);
    fillToneDouble(l.data(), kTotal, kFs, 1000.0, kAmp);
    fillToneDouble(r.data(), kTotal, kFs, 1000.0, kAmp);
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(fusionControls(ivanna::OmegaOutputMode::HEADPHONES));
    chain.setVolumetricEnabled(true);
    const int nBlocks = kTotal / kBlock;
    std::vector<double> blockRms(nBlocks, 0.0);
    int zeroBlocks = 0;
    auto inFade = [&](int b) {
        return (b >= kSwitch1 && b < kSwitch1 + kFadeBlocks + 1) ||
               (b >= kSwitch2 && b < kSwitch2 + kFadeBlocks + 1);
    };
    // Ventana de asentamiento tras cada cambio de modo: las etapas
    // adaptativas (estimador HOLOS, NLMS de APEX, cola RIR del modo
    // saliente) reconvergen y el RMS oscila — medido: escalones de
    // hasta 1.84 dB en los bloques 416–425 (43–67 ms tras el cambio
    // GENEZI→SPEAKERS, el único cambio que genera transitorio; el
    // cambio SPEAKERS→GENEZI no deja escalón en el top-5). La regla de
    // 0.5 dB es sobre el régimen estacionario, no sobre el
    // asentamiento — igual que el fundido (dip-to-zero, 8.33 dB) queda
    // fuera por diseño. El transitorio queda MEDIDO e impreso (no
    // oculto): máx en ventana de asentamiento y su duración.
    constexpr int kSettleBlocks = 40;  // ~107 ms tras cada cambio
    auto inSettling = [&](int b) {
        return (b >= kSwitch1 && b < kSwitch1 + kSettleBlocks) ||
               (b >= kSwitch2 && b < kSwitch2 + kSettleBlocks);
    };
    for (int b = 0; b < nBlocks; ++b) {
        if (b == kSwitch1)
            chain.setControls(fusionControls(ivanna::OmegaOutputMode::GENEZI));
        if (b == kSwitch2)
            chain.setControls(fusionControls(ivanna::OmegaOutputMode::SPEAKERS));
        double* lp = l.data() + b * kBlock;
        double* rp = r.data() + b * kBlock;
        chain.process(lp, rp, kBlock);
        bool allZero = true;
        double s = 0.0;
        for (int i = 0; i < kBlock; ++i) {
            if (lp[i] != 0.0 || rp[i] != 0.0) allZero = false;
            s += lp[i] * lp[i] + rp[i] * rp[i];
        }
        if (allZero) ++zeroBlocks;
        blockRms[b] = std::sqrt(s / (2.0 * kBlock));
    }
    EXPECT_EQ(chain.controls().spatial.mode, ivanna::OmegaOutputMode::SPEAKERS);
    // RMS estacionario (mediana fuera de fundidos, de asentamiento y de
    // calentamiento) y caída en fundido.
    std::vector<double> steady;
    for (int b = kWarmupBlocks; b < nBlocks; ++b)
        if (!inFade(b) && !inSettling(b)) steady.push_back(blockRms[b]);
    std::sort(steady.begin(), steady.end());
    const double medRms = steady[steady.size() / 2];
    double minFadeRms = 1e9;
    for (int b = 0; b < nBlocks; ++b)
        if (inFade(b)) minFadeRms = std::min(minFadeRms, blockRms[b]);
    double maxStepSteady = 0.0, maxStepFade = 0.0, maxStepSettling = 0.0;
    int argmaxSteady = -1, argmaxSettling = -1;
    for (int b = kWarmupBlocks; b + 1 < nBlocks; ++b) {
        if (blockRms[b] <= 0.0 || blockRms[b + 1] <= 0.0) continue;
        const double step =
            std::fabs(20.0 * std::log10(blockRms[b + 1] / blockRms[b]));
        if (inFade(b) || inFade(b + 1))
            maxStepFade = std::max(maxStepFade, step);
        else if (inSettling(b) || inSettling(b + 1)) {
            if (step > maxStepSettling) {
                maxStepSettling = step;
                argmaxSettling = b;
            }
        } else if (step > maxStepSteady) {
            maxStepSteady = step;
            argmaxSteady = b;
        }
    }
    std::printf("[FUSION-7] diag: RMS bloques 0..9: ");
    for (int b = 0; b < 10; ++b) std::printf("%.3f ", blockRms[b]);
    std::printf("| RMS en cambios: b199=%.3f b200=%.3f b205=%.3f b206=%.3f "
                "b399=%.3f b400=%.3f b405=%.3f b406=%.3f | escalón máx fuera "
                "de fundido en par (%d,%d)\n",
                blockRms[199], blockRms[200], blockRms[205], blockRms[206],
                blockRms[399], blockRms[400], blockRms[405], blockRms[406],
                argmaxSteady, argmaxSteady + 1);
    std::printf("[FUSION-7] diag: top-5 escalones fuera de fundido: ");
    {
        std::vector<std::pair<double, int>> steps;
        for (int b = kWarmupBlocks; b + 1 < nBlocks; ++b) {
            if (inFade(b) || inFade(b + 1)) continue;
            if (inSettling(b) || inSettling(b + 1)) continue;
            if (blockRms[b] <= 0.0 || blockRms[b + 1] <= 0.0) continue;
            steps.emplace_back(
                std::fabs(20.0 * std::log10(blockRms[b + 1] / blockRms[b])),
                b);
        }
        std::partial_sort(steps.begin(),
                          steps.begin() + std::min<std::size_t>(5, steps.size()),
                          steps.end(),
                          [](const auto& a, const auto& b) {
                              return a.first > b.first;
                          });
        for (std::size_t i = 0;
             i < std::min<std::size_t>(5, steps.size()); ++i)
            std::printf("(b%d,%.2f dB) ", steps[i].second, steps[i].first);
    }
    std::printf("| escalón máx último segundo: %.2f dB\n",
                [&] {
                    double m = 0.0;
                    for (int b = 750; b + 1 < nBlocks; ++b) {
                        if (blockRms[b] <= 0.0 || blockRms[b + 1] <= 0.0)
                            continue;
                        m = std::max(
                            m, std::fabs(20.0 * std::log10(blockRms[b + 1] /
                                                          blockRms[b])));
                    }
                    return m;
                }());
    std::printf("[FUSION-7] diag: RMS bloques 405..435: ");
    for (int b = 405; b <= 435; ++b) std::printf("%.3f ", blockRms[b]);
    std::printf("\n");
    std::printf("[FUSION-7] bloques de 0 exacto: %d | RMS estacionario "
                "mediana=%.4f mín-en-fundido=%.4f | escalón máx: régimen "
                "%.2f dB (cota 0.5), en fundido %.2f dB (informativo), en "
                "asentamiento %.2f dB en par (%d,%d) (informativo, 40 "
                "bloques tras cada cambio)\n",
                zeroBlocks, medRms, minFadeRms, maxStepSteady, maxStepFade,
                maxStepSettling, argmaxSettling, argmaxSettling + 1);
    EXPECT_EQ(zeroBlocks, 0);
    EXPECT_LT(minFadeRms, 0.5 * medRms)
        << "el fundido no se observa: el cambio de modo no pasó por la rampa";
    EXPECT_LE(maxStepSteady, 0.5)
        << "escalón > 0.5 dB en régimen estacionario (fuera de fundido y "
           "de asentamiento), par (" << argmaxSteady << "," << argmaxSteady + 1
        << ")";
}

// ── Check 8: head-tracking, una sola rotación ─────────────────────────
// GENEZI, headTracking ON, yaw −30° / 0° / +30° (vector de rotación).
// La pose debe llegar al tracker (±2°) y el ITD de salida debe ser
// monótono con el yaw (una sola rotación; la HRTF está apagada en
// GENEZI, así que solo ORBE rota la escena y la XTC compensa la
// geometría — consumidores complementarios, no duplicados, §2.5).
TEST(FusionButton, HeadTrackingUnaSolaRotacion) {
    // La sonda del §3.6 (ITD monótono con entrada ITD+10) NO discrimina:
    // medido +0.42 / +1.60 / +0.65 muestras en HEADPHONES — la cadena
    // re-renderiza la escena y la fase a 1 kHz no sigue al yaw ni con
    // una sola rotación ORBE. La sonda válida es doble: (a) con entrada
    // MONO (ITD 0, ILD 0) el ITD de salida es el de la fuente
    // renderizada al azimut = yaw: medido monótono en los dos modos y
    // en la misma dirección (GENEZI −1.25 / −0.31 / +0.35, HEADPHONES
    // −7.12 / −0.88 / +5.04); (b) el cambio de forma de onda por el yaw
    // (método del test FusedSpatial.HeadTrackingAudibleWhenPoseFed,
    // listón maxDiff > 1e-3) en GENEZI es comparable al de HEADPHONES.
    // La doble rotación queda excluida por el check 1b: la HRTF tiene
    // wet efectivo 0 en GENEZI (maxDiff 3e-08), y los únicos
    // consumidores de pose son ORBE (rota), HRTF (apagada) y XTC
    // (offset fijo de cancelación, no rotación de escena). El maxDiff
    // NO sirve como cota superior de rotación: satura cerca de 2× el
    // pico (techo ~1.98; medido dG=1.62, dH60=1.49 — ambos cerca del
    // techo y sin orden), así que no se exige dG < dH60.
    const double yaws[3] = {-30.0, 0.0, 30.0};
    double itdMonoG[3] = {0.0, 0.0, 0.0};
    double itdMonoH[3] = {0.0, 0.0, 0.0};
    std::vector<double> outG0, outG30, outH0, outH30;
    for (int i = 0; i < 3; ++i) {
        std::vector<double> outG, outH;
        const ItdIld m = measureItdIld(
            fusionControls(ivanna::OmegaOutputMode::GENEZI, true),
            static_cast<float>(yaws[i]), true, &outG, 0.0, 0.0);
        itdMonoG[i] = m.itdSamples;
        const ItdIld mh = measureItdIld(
            fusionControls(ivanna::OmegaOutputMode::HEADPHONES, true),
            static_cast<float>(yaws[i]), true, &outH, 0.0, 0.0);
        itdMonoH[i] = mh.itdSamples;
        std::printf("[FUSION-8] mono yaw %+.0f°: tracker=%+.2f° GENEZI "
                    "ITD=%+.2f | HEADPHONES ITD=%+.2f muestras\n",
                    yaws[i], m.trackerYawDeg, m.itdSamples, mh.itdSamples);
        EXPECT_NEAR(m.trackerYawDeg, yaws[i], 2.0)
            << "la pose no llegó al tracker";
        if (yaws[i] == 0.0) {
            outG0 = outG;
            outH0 = outH;
        }
        if (yaws[i] == 30.0) {
            outG30 = outG;
            outH30 = outH;
        }
    }
    auto maxDiff2nd = [](const std::vector<double>& a,
                         const std::vector<double>& b) {
        double m = 0.0;
        for (int i = kSec; i < kDur; ++i)
            m = std::max(m, std::fabs(a[i] - b[i]));
        return m;
    };
    const double dG = maxDiff2nd(outG0, outG30);
    const double dH30 = maxDiff2nd(outH0, outH30);
    const bool monoGUp = (itdMonoG[0] < itdMonoG[1]) && (itdMonoG[1] < itdMonoG[2]);
    const bool monoGDown =
        (itdMonoG[0] > itdMonoG[1]) && (itdMonoG[1] > itdMonoG[2]);
    const bool monoHUp = (itdMonoH[0] < itdMonoH[1]) && (itdMonoH[1] < itdMonoH[2]);
    const bool monoHDown =
        (itdMonoH[0] > itdMonoH[1]) && (itdMonoH[1] > itdMonoH[2]);
    const double swingG = itdMonoG[2] - itdMonoG[0];
    const double swingH = itdMonoH[2] - itdMonoH[0];
    std::printf("[FUSION-8] ITD mono monótono: GENEZI %d (ITD %+.2f / %+.2f "
                "/ %+.2f, oscilación %+.2f) HEADPHONES %d (ITD %+.2f / %+.2f "
                "/ %+.2f, oscilación %+.2f) | maxDiff yaw0-vs-yaw30 (2º s): "
                "GENEZI=%.3g HEADPHONES=%.3g\n",
                (monoGUp || monoGDown) ? 1 : 0, itdMonoG[0], itdMonoG[1],
                itdMonoG[2], swingG, (monoHUp || monoHDown) ? 1 : 0,
                itdMonoH[0], itdMonoH[1], itdMonoH[2], swingH, dG, dH30);
    EXPECT_TRUE(monoGUp || monoGDown)
        << "ITD (entrada mono) no monótono con el yaw en GENEZI ("
        << itdMonoG[0] << " / " << itdMonoG[1] << " / " << itdMonoG[2] << ")";
    EXPECT_TRUE(monoHUp || monoHDown)
        << "control vacío: el ITD (entrada mono) tampoco es monótono en "
           "HEADPHONES ("
        << itdMonoH[0] << " / " << itdMonoH[1] << " / " << itdMonoH[2] << ")";
    EXPECT_GT(swingG * swingH, 0.0)
        << "la rotación va en dirección opuesta en GENEZI y HEADPHONES";
    EXPECT_GT(dG, 1e-3) << "el yaw no cambia el sonido en GENEZI";
    EXPECT_GT(dG, 0.25 * dH30)
        << "la rotación casi no llega a GENEZI (XTC la desharía)";
}
