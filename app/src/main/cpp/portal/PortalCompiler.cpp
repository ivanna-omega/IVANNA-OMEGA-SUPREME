// PortalCompiler.cpp — PHA-6 §3, §6.2: compilador del campo.
// Compone el plan MIMO 2×2 causal desde layout + controles + reachability.
// Fuera del hilo RT (SVD/optimización/FIR aquí, nunca en process()).
//
// Camino activo (documentado, verificado por tests):
//   REFERENCE, N0 (profileGeneration == 0), reachability inválida o
//   layout no 2.0  =>  plan IDENTIDAD (ganancias ≤ 1, sin boost).
//   FOCUS y demás modos no-REFERENCE con perfil N1+  =>  intento de
//   ajuste FIR por mínimos cuadrados (ver abajo); si el ajuste es
//   inestable, no finito, o viola los techos de ganancia/coeficiente,
//   FALLBACK HONESTO a identidad + ganancias escalares (diagonal 1.0,
//   sin boost). El plan devuelto lo delata: taps == 1 => identidad /
//   fallback; taps > 1 => ajuste FIR activo.
//
// Ajuste FIR (offline, double):
//   1. Por bin k (kFitBins = 16, log 63..8000 Hz) se resuelve la
//      objetivo regularizado G[k] = (H^H·W·H + λI)^{-1}·H^H·W·B.
//      H: 3 filas (oído L, oído R, punto central) × 2 altavoces, campo
//      libre (igual que HolographicReachability). B: filas oído =
//      identidad (preservar L/R), fila central = [0.5, 0.5] (el centro
//      es la media: mono/voz no se cancelan). W: oídos peso 1, punto
//      central peso focus/50 (FOCUS = pesos de punto principal).
//      λ = 0.5 · max(diag(H^H·W·H)): regularización FUERTE a propósito
//      (§3.2: λ sube cuando H está mal condicionada; nunca se invierten
//      nulos profundos). Si |G| > 4 se reintenta con λ ×4 (hasta 4
//      veces); si sigue > 4 => fallback.
//   2. Por ruta (out,in) se ajustan kFitTaps = 32 taps reales por
//      mínimos cuadrados sobre los 16 bins (Re/Im), con ridge +
//      penalización de segunda diferencia (suavidad espectral, T07),
//      resuelto por eliminación gaussiana con pivoteo parcial en double.
//      Causal por construcción: solo taps t ≥ 0 (T06).
//   3. Techo de ganancia (§3.4, §10): la respuesta del FIR ajustado en
//      los bins de ajuste se escala por ruta a ≤ 1.0 (sin boost). Luego
//      se valida: finito, max|tap| ≤ 2, Σ|tap| ≤ 8 por ruta. Si algo
//      falla => fallback a identidad.
//   4. Validación de centro y suavidad sobre el plan AJUSTADO (lo que
//      realmente se renderiza): ganancia mono (suma de fila) ≥ 0.7 y
//      ganancia side (diferencia de fila) ≥ 0.5 en todos los bins, y
//      salto de magnitud entre bins adyacentes ≤ 0.35 por ruta. Si
//      falla => fallback a identidad.
//      RESULTADO MEDIDO EN FASE 1 (sonda /tmp/probe_fit.py, numpy;
//      replicado por test_portal_pha6 T04/T07/T08): el ajuste FIR NO
//      supera esta validación con H sintética, en NINGUNA combinación
//      de (λ_rel 0.02..0.5, suavizado de objetivo, μ 1e-3..5e-2):
//        - El objetivo G ya trae un notch de mono (0.34–0.54) a
//          3–6 kHz por interferencia del espaciamiento entre oídos
//          (0.17 m ≈ 1.5λ), y side objetivo hasta 6.6 con λ pequeño.
//        - Un FIR de 32 taps @48 kHz (0.67 ms, resolución ~1.5 kHz)
//          no puede interpolar 16 bins logarítmicos de 63 Hz a 8 kHz:
//          residuo de ajuste 1.197 en magnitud incluso resuelto por
//          SVD; mono ajustado 0.10–0.25, salto 0.36–0.81.
//      Por eso en Fase 1 el camino activo es el FALLBACK A IDENTIDAD
//      (taps == 1): invertir H sintética sin medición destruiría el
//      centro y la suavidad espectral, justo lo que prohíben §3.2
//      ("no se invierten nulos profundos") y §4.1 ("sin medición,
//      modo conservador que preserva L/R"). El intento de ajuste se
//      ejecuta y se valida en cada compile(); Fase 2 (H medida, más
//      taps / particionado / bins lineales) puede reabrirlo.
// Halo: en Fase 1 Halo = 0 y se ignora (no decorrelaciona centro/mono,
// T09/T10). La frecuencia de muestreo del ajuste FIR es 48000 Hz por
// diseño (compile() no recibe sampleRate; el renderer re-muestrea el
// plan solo en Fase 4; a 44.1/96 kHz el plan identidad sigue siendo
// bit-exacto y el FIR FOCUS conserva su forma temporal aproximada).
#include "PortalCompiler.hpp"

#include <atomic>
#include <cmath>

namespace portal {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSpeedOfSound = 343.0;
constexpr double kFitSampleRateHz = 48000.0;
constexpr double kFitFreqLoHz = 63.0;
constexpr double kFitFreqHiHz = 8000.0;
constexpr double kMaxTapAbs = 2.0;
constexpr double kMaxTapL1 = 8.0;
constexpr double kMaxRouteGain = 1.0;

struct Cplx {
    double re = 0.0;
    double im = 0.0;
};
Cplx cadd(Cplx a, Cplx b) { return {a.re + b.re, a.im + b.im}; }
Cplx cconj(Cplx a) { return {a.re, -a.im}; }
double cabs2(Cplx a) { return a.re * a.re + a.im * a.im; }

Cplx freeField(double freqHz, double rM) {
    if (!(rM > 0.0) || !std::isfinite(rM)) return {0.0, 0.0};
    const double k = 2.0 * kPi * freqHz / kSpeedOfSound;
    const double ph = -k * rM;
    const double inv = 1.0 / rM;
    return {std::cos(ph) * inv, std::sin(ph) * inv};
}

double dist3(double x1, double y1, double z1, double x2, double y2,
             double z2) {
    const double dx = x1 - x2;
    const double dy = y1 - y2;
    const double dz = z1 - z2;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Posición de altavoz (mismo default Genezi que Reachability).
bool speakerPos(const PortalLayout& layout, uint32_t idx, double& x,
                double& y, double& z) {
    const SpeakerPosition& s = layout.speakers[idx];
    double sx = static_cast<double>(s.x_m);
    double sy = static_cast<double>(s.y_m);
    double sz = static_cast<double>(s.z_m);
    if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz)) {
        return false;
    }
    if (sx == 0.0 && sy == 0.0 && sz == 0.0) {
        sx = (idx == 0) ? -1.30 : 1.30;
        sy = 3.00;
        sz = 0.0;
    }
    if (!(std::sqrt(sx * sx + sy * sy + sz * sz) > 0.0)) return false;
    x = sx;
    y = sy;
    z = sz;
    return true;
}

// Resuelve (A + λI)·G = Rhs para G 2×2 compleja, A hermítica 2×2.
// Devuelve false si el sistema es singular.
bool solve2x2Hermitian(Cplx a00, Cplx a01, Cplx a11, double lambda,
                       const Cplx rhs[2][2], Cplx out[2][2]) {
    const double d0 = a00.re + lambda;
    const double d1 = a11.re + lambda;
    const double det = d0 * d1 - cabs2(a01);
    if (!std::isfinite(det) || det == 0.0) return false;
    // Inversa de [[d0, a01],[conj(a01), d1]] = 1/det [[d1, -a01],
    // [-conj(a01), d0]].
    for (uint32_t c = 0; c < 2; ++c) {
        const Cplx r0 = rhs[0][c];
        const Cplx r1 = rhs[1][c];
        out[0][c] = { (d1 * r0.re - (a01.re * r1.re - a01.im * r1.im)) / det,
                      (d1 * r0.im - (a01.re * r1.im + a01.im * r1.re)) / det };
        const Cplx ca01 = cconj(a01);
        out[1][c] = { (-(ca01.re * r0.re - ca01.im * r0.im) + d0 * r1.re) / det,
                      (-(ca01.re * r0.im + ca01.im * r0.re) + d0 * r1.im) / det };
    }
    return true;
}

// Eliminación gaussiana con pivoteo parcial, n ≤ 32, en double.
// A se destruye; devuelve false si aparece un pivote ~0.
bool solveLinear(double a[PortalCompiler::kFitTaps][PortalCompiler::kFitTaps],
                 double b[PortalCompiler::kFitTaps], uint32_t n,
                 double out[PortalCompiler::kFitTaps]) {
    for (uint32_t col = 0; col < n; ++col) {
        uint32_t piv = col;
        double best = std::fabs(a[col][col]);
        for (uint32_t r = col + 1; r < n; ++r) {
            const double v = std::fabs(a[r][col]);
            if (v > best) {
                best = v;
                piv = r;
            }
        }
        if (!(best > 1e-14) || !std::isfinite(best)) return false;
        if (piv != col) {
            for (uint32_t c = col; c < n; ++c) {
                const double t = a[col][c];
                a[col][c] = a[piv][c];
                a[piv][c] = t;
            }
            const double t = b[col];
            b[col] = b[piv];
            b[piv] = t;
        }
        const double inv = 1.0 / a[col][col];
        for (uint32_t r = col + 1; r < n; ++r) {
            const double f = a[r][col] * inv;
            if (f == 0.0) continue;
            for (uint32_t c = col; c < n; ++c) a[r][c] -= f * a[col][c];
            b[r] -= f * b[col];
        }
    }
    for (int32_t r = static_cast<int32_t>(n) - 1; r >= 0; --r) {
        double s = b[static_cast<uint32_t>(r)];
        for (uint32_t c = static_cast<uint32_t>(r) + 1; c < n; ++c) {
            s -= a[static_cast<uint32_t>(r)][c] * out[c];
        }
        out[static_cast<uint32_t>(r)] = s / a[static_cast<uint32_t>(r)][static_cast<uint32_t>(r)];
    }
    return true;
}

std::atomic<uint32_t> sNextGeneration{1};

void setIdentityPlan(PortalPlan& plan) {
    plan = PortalPlan{};
    plan.setIdentity();
    plan.outputChannels = 2;
    plan.inputChannels = 2;
    plan.generation = sNextGeneration.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

bool PortalCompiler::compile(const PortalLayout& layout,
                             const PortalControlSnapshot& controlsIn,
                             const ReachabilityResult& reach,
                             PortalPlan& outPlan) noexcept {
    setIdentityPlan(outPlan);  // fail-closed por defecto
    PortalControlSnapshot controls = controlsIn;
    if (!controls.sanitize()) return false;
    const bool is2_0 =
        (layout.kind == PortalLayoutKind::kStereo2_0 ||
         (layout.kind == PortalLayoutKind::kAuto && layout.speakerCount == 2 &&
          layout.inputChannels == 2 && layout.outputChannels == 2)) &&
        layout.speakerCount == 2 && layout.inputChannels == 2 &&
        layout.outputChannels == 2;
    if (!is2_0) return false;
    // REFERENCE / N0 / sin reachability: identidad (sin boost).
    if (controls.portalMode() == PortalMode::kReference ||
        controls.confidence() == PortalConfidence::kN0 || !reach.valid) {
        return true;
    }

    double spk[2][3] = {};
    for (uint32_t n = 0; n < 2; ++n) {
        if (!speakerPos(layout, n, spk[n][0], spk[n][1], spk[n][2])) {
            return true;  // identidad (ya puesta)
        }
    }
    // Puntos de control: oídos (±0.085, 0, 0) + centro (0, 0, 0).
    const double ctlX[3] = {-0.085, 0.085, 0.0};
    const double ctlW[3] = {1.0, 1.0,
                            static_cast<double>(controls.focus) / 50.0};
    // B: oídos = identidad; centro = [0.5, 0.5].
    const double targetB[3][2] = {{1.0, 0.0}, {0.0, 1.0}, {0.5, 0.5}};

    constexpr uint32_t kBins = kFitBins;
    constexpr uint32_t kTaps = kFitTaps;
    double freqs[kBins];
    const double logLo = std::log(kFitFreqLoHz);
    const double logHi = std::log(kFitFreqHiHz);
    for (uint32_t k = 0; k < kBins; ++k) {
        freqs[k] = std::exp(logLo + (logHi - logLo) *
                                       static_cast<double>(k) /
                                       static_cast<double>(kBins - 1));
    }

    // Paso 1: G[k] objetivo regularizado por bin.
    Cplx goal[kBins][2][2];
    for (uint32_t k = 0; k < kBins; ++k) {
        const double f = freqs[k];
        Cplx h[3][2];
        for (uint32_t m = 0; m < 3; ++m) {
            for (uint32_t n = 0; n < 2; ++n) {
                const double r = dist3(ctlX[m], 0.0, 0.0, spk[n][0],
                                       spk[n][1], spk[n][2]);
                h[m][n] = freeField(f, r);
            }
        }
        // A = H^H·W·H, Rhs = H^H·W·B.
        Cplx a00{0.0, 0.0}, a01{0.0, 0.0}, a11{0.0, 0.0};
        Cplx rhs[2][2] = {};
        for (uint32_t m = 0; m < 3; ++m) {
            const double w = ctlW[m];
            a00 = cadd(a00, {w * cabs2(h[m][0]), 0.0});
            a11 = cadd(a11, {w * cabs2(h[m][1]), 0.0});
            a01 = cadd(a01, {w * (cconj(h[m][0]).re * h[m][1].re -
                                  cconj(h[m][0]).im * h[m][1].im),
                             w * (cconj(h[m][0]).re * h[m][1].im +
                                  cconj(h[m][0]).im * h[m][1].re)});
            for (uint32_t c = 0; c < 2; ++c) {
                const double bmc = targetB[m][c];
                rhs[0][c] = cadd(rhs[0][c],
                                 {w * cconj(h[m][0]).re * bmc,
                                  w * cconj(h[m][0]).im * bmc});
                rhs[1][c] = cadd(rhs[1][c],
                                 {w * cconj(h[m][1]).re * bmc,
                                  w * cconj(h[m][1]).im * bmc});
            }
        }
        double lambda = 0.5 * (a00.re > a11.re ? a00.re : a11.re);
        if (!(lambda > 0.0)) lambda = 1e-9;
        bool ok = false;
        Cplx g[2][2] = {};
        for (uint32_t attempt = 0; attempt < 4 && !ok; ++attempt) {
            if (!solve2x2Hermitian(a00, a01, a11, lambda, rhs, g)) {
                lambda *= 4.0;
                continue;
            }
            double mx = 0.0;
            for (uint32_t o = 0; o < 2; ++o)
                for (uint32_t i = 0; i < 2; ++i)
                    mx = (cabs2(g[o][i]) > mx * mx)
                             ? std::sqrt(cabs2(g[o][i]))
                             : mx;
            if (mx <= 4.0 && std::isfinite(mx)) {
                ok = true;
            } else {
                lambda *= 4.0;
            }
        }
        if (!ok) return true;  // fallback honesto a identidad
        for (uint32_t o = 0; o < 2; ++o)
            for (uint32_t i = 0; i < 2; ++i) goal[k][o][i] = g[o][i];
    }

    // Paso 2: ajuste FIR por ruta (mínimos cuadrados + ridge + suavidad).
    PortalPlan fit{};
    fit.outputChannels = 2;
    fit.inputChannels = 2;
    fit.taps = kTaps;
    fit.valid = 1;
    const double ridge = 1e-6;
    const double smooth = 1e-3;
    for (uint32_t o = 0; o < 2; ++o) {
        for (uint32_t i = 0; i < 2; ++i) {
            double nmat[kTaps][kTaps] = {};
            double nrhs[kTaps] = {};
            for (uint32_t k = 0; k < kBins; ++k) {
                const double w = 2.0 * kPi * freqs[k] / kFitSampleRateHz;
                const Cplx gv = goal[k][o][i];
                for (uint32_t t = 0; t < kTaps; ++t) {
                    const double ct = std::cos(w * static_cast<double>(t));
                    const double st = std::sin(w * static_cast<double>(t));
                    nrhs[t] += ct * gv.re - st * gv.im;
                    for (uint32_t s = 0; s < kTaps; ++s) {
                        nmat[t][s] +=
                            std::cos(w * static_cast<double>(t - s));
                    }
                }
            }
            for (uint32_t t = 0; t < kTaps; ++t) {
                nmat[t][t] += ridge;
            }
            // Penalización de 2ª diferencia: μ·D2ᵀD2 (una sola vez).
            for (uint32_t d = 0; d + 2 < kTaps; ++d) {
                const double row[3] = {1.0, -2.0, 1.0};
                for (uint32_t a = 0; a < 3; ++a) {
                    for (uint32_t b = 0; b < 3; ++b) {
                        nmat[d + a][d + b] += smooth * row[a] * row[b];
                    }
                }
            }
            double taps[kTaps] = {};
            double amat[kTaps][kTaps];
            double brhs[kTaps];
            for (uint32_t t = 0; t < kTaps; ++t) {
                brhs[t] = nrhs[t];
                for (uint32_t s = 0; s < kTaps; ++s) amat[t][s] = nmat[t][s];
            }
            if (!solveLinear(amat, brhs, kTaps, taps)) return true;
            for (uint32_t t = 0; t < kTaps; ++t) {
                if (!std::isfinite(taps[t])) return true;  // fallback
                fit.fir[o][i][t] = static_cast<float>(taps[t]);
            }
        }
    }

    // Paso 3: techo de ganancia por ruta (≤ 1.0 en los bins de ajuste)
    // y validación de coeficientes.
    for (uint32_t o = 0; o < 2; ++o) {
        for (uint32_t i = 0; i < 2; ++i) {
            double maxResp = 0.0;
            for (uint32_t k = 0; k < kBins; ++k) {
                const double w = 2.0 * kPi * freqs[k] / kFitSampleRateHz;
                double re = 0.0;
                double im = 0.0;
                for (uint32_t t = 0; t < kTaps; ++t) {
                    const double c = static_cast<double>(fit.fir[o][i][t]);
                    re += c * std::cos(w * static_cast<double>(t));
                    im -= c * std::sin(w * static_cast<double>(t));
                }
                const double m = std::sqrt(re * re + im * im);
                if (m > maxResp) maxResp = m;
            }
            if (!(maxResp > 0.0) || !std::isfinite(maxResp)) return true;
            if (maxResp > kMaxRouteGain) {
                const double s = kMaxRouteGain / maxResp;
                for (uint32_t t = 0; t < kTaps; ++t) {
                    fit.fir[o][i][t] =
                        static_cast<float>(static_cast<double>(fit.fir[o][i][t]) * s);
                }
            }
            double l1 = 0.0;
            for (uint32_t t = 0; t < kTaps; ++t) {
                const double v = static_cast<double>(fit.fir[o][i][t]);
                if (!std::isfinite(v) || std::fabs(v) > kMaxTapAbs) {
                    return true;  // fallback honesto a identidad
                }
                l1 += std::fabs(v);
            }
            if (l1 > kMaxTapL1) return true;  // fallback
        }
    }
    if (!fit.isFinite()) return true;  // fallback
    // Paso 4: validación de centro y suavidad sobre el plan AJUSTADO.
    {
        auto respCplx = [&](uint32_t o, uint32_t i, uint32_t k, double& re,
                            double& im) {
            const double w = 2.0 * kPi * freqs[k] / kFitSampleRateHz;
            re = 0.0;
            im = 0.0;
            for (uint32_t t = 0; t < kTaps; ++t) {
                const double c = static_cast<double>(fit.fir[o][i][t]);
                re += c * std::cos(w * static_cast<double>(t));
                im -= c * std::sin(w * static_cast<double>(t));
            }
        };
        for (uint32_t k = 0; k < kBins; ++k) {
            double r00, i00, r01, i01, r10, i10, r11, i11;
            respCplx(0, 0, k, r00, i00);
            respCplx(0, 1, k, r01, i01);
            respCplx(1, 0, k, r10, i10);
            respCplx(1, 1, k, r11, i11);
            const double mono0 =
                std::sqrt((r00 + r01) * (r00 + r01) + (i00 + i01) * (i00 + i01));
            const double mono1 =
                std::sqrt((r10 + r11) * (r10 + r11) + (i10 + i11) * (i10 + i11));
            const double side0 =
                std::sqrt((r00 - r01) * (r00 - r01) + (i00 - i01) * (i00 - i01));
            const double side1 =
                std::sqrt((r10 - r11) * (r10 - r11) + (i10 - i11) * (i10 - i11));
            // Centro: perder más de -3 dB de mono o más de -6 dB de side
            // es degradar la música, no corregir el campo.
            if (mono0 < 0.7 || mono1 < 0.7 || side0 < 0.5 || side1 < 0.5) {
                return true;  // fallback honesto a identidad
            }
        }
        for (uint32_t o = 0; o < 2; ++o) {
            for (uint32_t i = 0; i < 2; ++i) {
                double prevRe = 0.0, prevIm = 0.0, prevMag = 0.0;
                respCplx(o, i, 0, prevRe, prevIm);
                prevMag = std::sqrt(prevRe * prevRe + prevIm * prevIm);
                for (uint32_t k = 1; k < kBins; ++k) {
                    double re = 0.0, im = 0.0;
                    respCplx(o, i, k, re, im);
                    const double mag = std::sqrt(re * re + im * im);
                    if (std::fabs(mag - prevMag) > 0.35) {
                        return true;  // fallback honesto a identidad
                    }
                    prevMag = mag;
                }
            }
        }
    }
    fit.generation = sNextGeneration.fetch_add(1, std::memory_order_relaxed);
    outPlan = fit;
    return true;
}

}  // namespace portal
