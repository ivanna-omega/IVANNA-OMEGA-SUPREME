// test_fusion_button.cpp — BOTÓN FUSIÓN (FUSION-BOTON.md §3.6, Fase 4).
// ======================================================================
// Verifica el botón "Fusión · Genezi" (modo GENEZI expuesto en UI) con
// la cadena REAL en host, 48 kHz, tono dual-mono −3 dBFS, 2 s, ventana
// de medida 2º segundo (mismo método que p1p4_golden_rule.md).
//
// Los 8 checks del §3.6:
//   1  Modo GENEZI: ORBE activo, hrtfWet efectivo 0, TΩ activo,
//      HOLOS diffuse > 0.
//   2  LOO en GENEZI → re-derivar tabla nominal; neto @1 kHz con trim
//      compilado ±0.10 dB. BLOQUEADO: sin tabla nominal GENEZI medida
//      no se puede cerrar; el test MIDE la tabla LOO, la imprime y se
//      marca SKIP (no se fuerza a pasar). El bloqueo del trim en sí se
//      verifica en TrimBloqueadoEnGenezi (debe PASAR).
//   3  Residuo por banda ERB con trim compilado (trim interino 0):
//      ninguna banda peor que +2.65 dB (cota actual con un trim).
//   4  ITD/ILD (entrada +10.00 muestras / +6.02 dB): signo del ITD
//      preservado; |ΔILD| ≤ 2 dB vs control SPEAKERS.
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

double rmsDb(const std::vector<double>& v, int from, int to) {
    double s = 0.0;
    for (int i = from; i < to; ++i) s += v[i] * v[i];
    return db10(s / (to - from));
}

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

// ALL7 compilado (objetivo 1.0 en las 7 componentes), vía del compilador,
// idéntica a test_p8_calibration::all7Controls. El modo se impone después:
// la compilación es independiente del modo; el trim que trae es el de
// HEADPHONES (+19.482 dB) y en GENEZI lo sustituye el bloqueo (trim 0).
experience_compiler::CompileResult compileAll7() {
    FusedChain tmp;
    tmp.prepare(kFs);
    tmp.setExperienceCompilerEnabled(true);
    experience_compiler::ExperienceVector target;
    for (std::size_t i = 0; i < experience_compiler::kNumComponents; ++i)
        target.v[i] = 1.0;
    return tmp.compileExperience(target, experience_compiler::ReachableRegion{});
}

FusedControls all7ControlsInMode(ivanna::OmegaOutputMode mode) {
    FusedChain tmp;
    tmp.prepare(kFs);
    tmp.setExperienceCompilerEnabled(true);
    const auto compiled = compileAll7();
    tmp.applyCompiledExperience(compiled);
    FusedControls c = tmp.controls();
    c.spatial.mode = mode;
    c.clamp();
    return c;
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

// Entrada con ITD +10 muestras e ILD +6.02 dB (R 10 muestras tarde,
// −6 dB), mismo estímulo que p1p4_golden_rule.md §2.4. Si feedYaw,
// alimenta el vector de rotación de ese yaw antes de procesar.
ItdIld measureItdIld(const FusedControls& c, float yawDeg = 0.0f,
                     bool feedYaw = false) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    chain.setVolumetricEnabled(true);
    std::vector<double> l(kDur), r(kDur);
    for (int i = 0; i < kDur; ++i) {
        const double ph = 2.0 * kPi * 1000.0 * static_cast<double>(i) / kFs;
        l[i] = kAmp * std::sin(ph);
        const double phR = 2.0 * kPi * 1000.0 *
                           (static_cast<double>(i) - 10.0) / kFs;
        r[i] = 0.5 * kAmp * std::sin(phR);
    }
    if (feedYaw) {
        // Yaw sobre eje Z (convención Z-up del tracker): quaternion
        // [0, 0, sin(θ/2), cos(θ/2)].
        const float rv[4] = {
            0.0f, 0.0f,
            static_cast<float>(std::sin(yawDeg * kPi / 360.0)),
            static_cast<float>(std::cos(yawDeg * kPi / 360.0))};
        chain.spatial().feedRotationVector(rv, 1000.0f);
    }
    chain.process(l.data(), r.data(), kDur);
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

// RT60 por respuesta al impulso (Schroeder): impulso 0.9 dual-mono +
// 4 s de ceros; EDC sobre energía L+R con t=0 en el pico de salida;
// ajuste lineal por mínimos cuadrados entre −5 dB y el cruce más
// profundo disponible (−35, −25 o −15 dB); RT60 = −60/pendiente.
// NaN si la cola no cae ni 15 dB (no hay decaimiento medible).
double measureRt60(const FusedControls& c) {
    const int n = 192000;  // 4 s
    std::vector<double> l(n, 0.0), r(n, 0.0);
    l[0] = 0.9;
    r[0] = 0.9;
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    chain.setVolumetricEnabled(true);
    chain.process(l.data(), r.data(), n);
    int peakIdx = 0;
    double peak = 0.0;
    for (int i = 0; i < n; ++i) {
        const double e = l[i] * l[i] + r[i] * r[i];
        if (e > peak) {
            peak = e;
            peakIdx = i;
        }
    }
    double total = 0.0;
    for (int i = peakIdx; i < n; ++i) total += l[i] * l[i] + r[i] * r[i];
    if (total <= 0.0) return std::nan("");
    const int m = n - peakIdx;
    std::vector<double> edc(m);
    double run = 0.0;
    for (int i = n - 1; i >= peakIdx; --i) {
        run += l[i] * l[i] + r[i] * r[i];
        edc[i - peakIdx] = 10.0 * std::log10(run / total);
    }
    auto cross = [&](double level) {
        for (int i = 0; i < m; ++i)
            if (edc[i] <= level) return i;
        return -1;
    };
    const int t5 = cross(-5.0);
    int tEnd = cross(-35.0);
    if (tEnd < 0) tEnd = cross(-25.0);
    if (tEnd < 0) tEnd = cross(-15.0);
    if (t5 < 0 || tEnd < 0 || tEnd - t5 < static_cast<int>(0.05 * kFs))
        return std::nan("");
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    const int cnt = tEnd - t5 + 1;
    for (int i = t5; i <= tEnd; ++i) {
        const double x = static_cast<double>(i) / kFs;
        const double y = edc[i];
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
    }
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
    EXPECT_EQ(diffGenezi, 0.0) << "hrtfWet tiene efecto en GENEZI: la puerta "
                                  "de HRTF (effectiveHrtfWet) no cierra";
}

// Check 1c: HOLOS diffuse > 0 en GENEZI (a nivel FusedField, donde vive
// la puerta). GENEZI con diffuse 0.85 vs 0.0 debe diferir; SPEAKERS con
// los mismos valores debe ser bit-idéntico (puerta: diffuse → 0).
TEST(FusionButton, HolosDiffusePasaEnGeneziYNoEnSpeakers) {
    auto runField = [](ivanna::OmegaOutputMode mode, float diffuse) {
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
        std::vector<double> l(kDur), r(kDur);
        fillToneDouble(l.data(), kDur, kFs, 1000.0, kAmp);
        fillToneDouble(r.data(), kDur, kFs, 1000.0, kAmp);
        field.process(l.data(), r.data(), kDur);
        return l;
    };
    const auto g85 = runField(ivanna::OmegaOutputMode::GENEZI, 0.85f);
    const auto g00 = runField(ivanna::OmegaOutputMode::GENEZI, 0.0f);
    const auto s85 = runField(ivanna::OmegaOutputMode::SPEAKERS, 0.85f);
    const auto s00 = runField(ivanna::OmegaOutputMode::SPEAKERS, 0.0f);
    auto maxDiff = [](const std::vector<double>& a,
                      const std::vector<double>& b) {
        double m = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i)
            m = std::max(m, std::fabs(a[i] - b[i]));
        return m;
    };
    const double dGenezi = maxDiff(g85, g00);
    const double dSpeakers = maxDiff(s85, s00);
    const double dMode = maxDiff(g85, s85);
    std::printf("[FUSION-1c] maxDiff diffuse .85-vs-0: GENEZI=%.3g "
                "SPEAKERS=%.3g; GENEZI-vs-SPEAKERS=%.3g\n",
                dGenezi, dSpeakers, dMode);
    EXPECT_GT(dGenezi, 1e-6) << "diffuse no mueve la salida en GENEZI";
    EXPECT_EQ(dSpeakers, 0.0) << "diffuse mueve la salida en SPEAKERS: "
                                 "la puerta HOLOS no cierra";
    EXPECT_GT(dMode, 1e-6) << "GENEZI y SPEAKERS suenan igual con diffuse 0.85";
}

// ── Check 2a (PASA): el bloqueo del trim ─────────────────────────────
// applyCompiledExperience en GENEZI aplica los amounts pero deja el
// trim en 0.0 dB; en HEADPHONES aplica el trim nominal recomputado
// (−Σ nominal·amounts). La cadena se pone en modo GENEZI en neutro
// (sin fundido pendiente: ambos estados neutros) y con el cerebro en
// AUTO, para que el clamp no fuerce la adaptation de NEURO a 0.
TEST(FusionButton, TrimBloqueadoEnGenezi) {
    const auto compiled = compileAll7();
    ASSERT_TRUE(compiled.ok);
    double expectedTrim = 0.0;
    for (std::size_t o = 0; o < experience_compiler::kNumOperators; ++o)
        expectedTrim -= experience_compiler::nominalGainDbPerUnit(o) *
                        compiled.amounts[o];
    auto applyInMode = [&](ivanna::OmegaOutputMode mode) {
        FusedChain chain;
        chain.prepare(kFs);
        chain.setExperienceCompilerEnabled(true);
        FusedControls n;
        n.setNeutral();
        n.spatial.mode = mode;
        n.brain.mode = 0;  // AUTO (setNeutral lo deja en MANUAL)
        chain.setControls(n);
        const bool applied = chain.applyCompiledExperience(compiled);
        return std::pair<bool, FusedControls>(applied, chain.controls());
    };
    const auto [appliedG, gotG] =
        applyInMode(ivanna::OmegaOutputMode::GENEZI);
    const auto [appliedH, gotH] =
        applyInMode(ivanna::OmegaOutputMode::HEADPHONES);
    std::printf("[FUSION-2a] trim: GENEZI=%.3f (esperado 0.0) "
                "HEADPHONES=%.3f (esperado %.3f)\n",
                gotG.tonal.trimDb, gotH.tonal.trimDb, expectedTrim);
    EXPECT_TRUE(appliedG);
    EXPECT_TRUE(appliedH);
    EXPECT_FLOAT_EQ(gotG.tonal.trimDb, 0.0f);
    EXPECT_NEAR(gotH.tonal.trimDb, expectedTrim, 1e-4);
    EXPECT_NEAR(gotG.spatial.amount, compiled.amounts[0], 1e-6);
    EXPECT_NEAR(gotG.field.amount, compiled.amounts[1], 1e-6);
    EXPECT_NEAR(gotG.brain.adaptation, compiled.amounts[6], 1e-6);
}

// ── Check 2 (BLOQUEADO): LOO en GENEZI ───────────────────────────────
// La tabla nominal GENEZI no existe (trabajo P8 pendiente): sin ella no
// hay trim que cierre ±0.10 dB. El test MIDE la tabla LOO en GENEZI con
// el trim interino 0 y la IMPRIME para la re-derivación, y se marca SKIP.
// No se fuerza a pasar: un EXPECT aquí mentiría sobre el estado real.
TEST(FusionButton, LooEnGeneziBloqueado) {
    const auto in = makeTone(1000.0, kAmp);
    const double inDb = goertzelDb(in, kSec, kDur, 1000.0);
    auto netDb = [&](const FusedControls& c) {
        std::vector<double> l, r;
        runChain(c, in, in, l, r);
        const double gL = goertzelDb(l, kSec, kDur, 1000.0) - inDb;
        const double gR = goertzelDb(r, kSec, kDur, 1000.0) - inDb;
        return 0.5 * (gL + gR);
    };
    FusedControls all7 = all7ControlsInMode(ivanna::OmegaOutputMode::GENEZI);
    all7.tonal.trimDb = 0.0f;  // trim interino del bloqueo (ver 2a)
    const double netAll7 = netDb(all7);
    std::printf("[FUSION-2] LOO GENEZI, trim 0, tono 1 kHz -3 dBFS "
                "(neto ALL7 %+.3f dB):\n",
                netAll7);
    for (int o = 0; o < 7; ++o) {
        FusedControls c = all7;
        zeroOperator(c, o);
        const double netLoo = netDb(c);
        std::printf("[FUSION-2]   sin %-9s neto %+.3f dB  marginal %+.3f dB\n",
                    kOpNames[o], netLoo, netLoo - netAll7);
    }
    GTEST_SKIP() << "BLOQUEADO: tabla nominal GENEZI pendiente de "
                    "re-derivación LOO (coordinador P8). Neto ALL7 con trim "
                    "interino 0: "
                 << netAll7 << " dB @1 kHz (esperado ≈ −14 dB hasta medir).";
}

// ── Check 3: residuo por banda ERB ────────────────────────────────────
// Ruido, ALL7 compilado en GENEZI con trim interino 0. Umbral §3.6:
// ninguna banda peor que +2.65 dB (cota actual con un trim). La tabla
// completa se imprime: el neto negativo (≈ −14 dB) es el hueco de la
// tabla pendiente, no un exceso; lo que este check veta es que alguna
// banda se DISPARE por encima de la cota conocida.
TEST(FusionButton, ResiduoPorBandaErb) {
    const auto in = makeNoise(0.5);
    FusedControls c = all7ControlsInMode(ivanna::OmegaOutputMode::GENEZI);
    c.tonal.trimDb = 0.0f;  // trim interino del bloqueo (ver 2a)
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
// Entrada +10.00 muestras / +6.02 dB. En GENEZI el signo del ITD debe
// preservarse (no la inversión de ORBE-solo, −19.06 muestras, §2.1) y
// la ILD no debe moverse más de 2 dB respecto al control SPEAKERS.
TEST(FusionButton, ItdIldPreservado) {
    const ItdIld genezi =
        measureItdIld(fusionControls(ivanna::OmegaOutputMode::GENEZI));
    const ItdIld speakers =
        measureItdIld(fusionControls(ivanna::OmegaOutputMode::SPEAKERS));
    std::printf("[FUSION-4] GENEZI: ITD=%+.2f muestras ILD=%+.2f dB | "
                "SPEAKERS: ITD=%+.2f muestras ILD=%+.2f dB\n",
                genezi.itdSamples, genezi.ildDb, speakers.itdSamples,
                speakers.ildDb);
    EXPECT_GT(genezi.itdSamples, 0.0)
        << "ITD invertido en GENEZI (ver riesgo 3 de FUSION-BOTON.md: "
           "ORBE invierte el ITD a azimut 0°)";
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
    // RMS estacionario (mediana fuera de fundidos) y caída en fundido.
    std::vector<double> steady;
    for (int b = 0; b < nBlocks; ++b)
        if (!inFade(b)) steady.push_back(blockRms[b]);
    std::sort(steady.begin(), steady.end());
    const double medRms = steady[steady.size() / 2];
    double minFadeRms = 1e9;
    for (int b = 0; b < nBlocks; ++b)
        if (inFade(b)) minFadeRms = std::min(minFadeRms, blockRms[b]);
    double maxStepSteady = 0.0, maxStepFade = 0.0;
    for (int b = 0; b + 1 < nBlocks; ++b) {
        if (blockRms[b] <= 0.0 || blockRms[b + 1] <= 0.0) continue;
        const double step =
            std::fabs(20.0 * std::log10(blockRms[b + 1] / blockRms[b]));
        if (inFade(b) || inFade(b + 1))
            maxStepFade = std::max(maxStepFade, step);
        else
            maxStepSteady = std::max(maxStepSteady, step);
    }
    std::printf("[FUSION-7] bloques de 0 exacto: %d | RMS estacionario "
                "mediana=%.4f mín-en-fundido=%.4f | escalón máx: fuera de "
                "fundido %.2f dB (cota 0.5), en fundido %.2f dB (informativo)\n",
                zeroBlocks, medRms, minFadeRms, maxStepSteady, maxStepFade);
    EXPECT_EQ(zeroBlocks, 0);
    EXPECT_LT(minFadeRms, 0.5 * medRms)
        << "el fundido no se observa: el cambio de modo no pasó por la rampa";
    EXPECT_LE(maxStepSteady, 0.5);
}

// ── Check 8: head-tracking, una sola rotación ─────────────────────────
// GENEZI, headTracking ON, yaw −30° / 0° / +30° (vector de rotación).
// La pose debe llegar al tracker (±2°) y el ITD de salida debe ser
// monótono con el yaw (una sola rotación; la HRTF está apagada en
// GENEZI, así que solo ORBE rota la escena y la XTC compensa la
// geometría — consumidores complementarios, no duplicados, §2.5).
TEST(FusionButton, HeadTrackingUnaSolaRotacion) {
    const double yaws[3] = {-30.0, 0.0, 30.0};
    double itd[3] = {0.0, 0.0, 0.0};
    for (int i = 0; i < 3; ++i) {
        const ItdIld m = measureItdIld(
            fusionControls(ivanna::OmegaOutputMode::GENEZI, true),
            static_cast<float>(yaws[i]), true);
        itd[i] = m.itdSamples;
        std::printf("[FUSION-8] yaw %+.0f°: tracker=%+.2f° ITD=%+.2f muestras\n",
                    yaws[i], m.trackerYawDeg, m.itdSamples);
        EXPECT_NEAR(m.trackerYawDeg, yaws[i], 2.0)
            << "la pose no llegó al tracker";
    }
    const bool monoUp = (itd[0] < itd[1]) && (itd[1] < itd[2]);
    const bool monoDown = (itd[0] > itd[1]) && (itd[1] > itd[2]);
    EXPECT_TRUE(monoUp || monoDown)
        << "ITD no monótono con el yaw ("
        << itd[0] << " / " << itd[1] << " / " << itd[2]
        << "): doble rotación o pose sin efecto";
}
