// RoomSweepAnalyzer.cpp — Frente 10 (2.5.531): deconvolución ESS +
// guardado del perfil medido. Off-RT siempre (FFT, vectores, FILE*).
// Ver RoomSweepAnalyzer.hpp para el método y PortalProfileStore.hpp
// para el formato del perfil. El seam JNI al final de este archivo es
// la única entrada desde Kotlin (RoomSweepSession.kt): ningún otro
// archivo JNI se toca.
//
// Nota de instalación (honesta): la app NO puede escribir
// /data/adb/ivanna_omega/portal_hcr_profile.json (ivanna_data_file 0644,
// la app solo lee — verificado en vivo 2026-12-04). El guardado escribe
// SIEMPRE la ruta de la app que le pasa Kotlin (filesDir, escribible) y
// ADEMÁS intenta la ruta del motor; el JSON de respuesta dice si la
// instalación llegó al motor (`installed`). Si no llegó, el perfil
// medido queda guardado en la app + en Descargas y la activación en el
// motor espera la instalación por root (daemon/Magisk) + autoLoad —
// eso es trabajo del frente de instalación, no de esta unidad. El atlas
// en vivo (g_hcrAtlas) SÍ se llena aquí mismo, así que la confianza de
// trayectoria medida ya vive en este proceso aunque el archivo aún no
// esté instalado.
#include "RoomSweepAnalyzer.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <jni.h>

#include "AcousticEnergyFlux.hpp"  // aggregateTrajectoryConfidence()
#include "BoundaryMemoryAtlas.hpp"
#include "PortalProfileStore.hpp"

namespace portal::hcr {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kSweepF0Hz = 20.0f;
constexpr float kSweepF1Hz = 20000.0f;
// El barrido suena tras silencio 1.0 s + ráfaga 0.3 s + gap 0.5 s.
constexpr double kSweepOffsetS = 1.8;

size_t nextPow2(size_t n) noexcept {
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

// FFT radix-2 iterativa (doble precisión). `inverse` divide por N.
void fft(std::vector<std::complex<double>>& a, bool inverse) noexcept {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2.0 * kPi / static_cast<double>(len) *
                           (inverse ? 1.0 : -1.0);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<double> u = a[i + k];
                const std::complex<double> v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse) {
        const double inv = 1.0 / static_cast<double>(n);
        for (auto& x : a) x *= inv;
    }
}

float db20(double x) noexcept {
    return static_cast<float>(20.0 * std::log10(x > 1e-12 ? x : 1e-12));
}

float clampf(float v, float lo, float hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

double rmsOf(const float* p, size_t n) noexcept {
    if (n == 0) return 0.0;
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) s += static_cast<double>(p[i]) * p[i];
    return std::sqrt(s / static_cast<double>(n));
}

// Mediana de un vector (copia, ordena). n == 0 ⇒ 0.
float medianOf(std::vector<float> v) noexcept {
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return (n % 2 == 1) ? v[n / 2] : 0.5f * (v[n / 2 - 1] + v[n / 2]);
}

// Pendiente (dB/muestra) por regresión lineal de y sobre x.
double linSlope(const std::vector<double>& x, const std::vector<double>& y) noexcept {
    const size_t n = x.size();
    if (n < 2) return 0.0;
    double mx = 0.0, my = 0.0;
    for (size_t i = 0; i < n; ++i) { mx += x[i]; my += y[i]; }
    mx /= static_cast<double>(n);
    my /= static_cast<double>(n);
    double sxx = 0.0, sxy = 0.0;
    for (size_t i = 0; i < n; ++i) {
        sxx += (x[i] - mx) * (x[i] - mx);
        sxy += (x[i] - mx) * (y[i] - my);
    }
    return sxx > 0.0 ? sxy / sxx : 0.0;
}

}  // namespace

RoomSweepAnalysis analyzeSweepRecording(const float* rec, size_t recLen,
                                        const float* sweep, size_t sweepLen,
                                        float sampleRate) noexcept {
    RoomSweepAnalysis out{};
    if (rec == nullptr || sweep == nullptr) {
        std::snprintf(out.reason, sizeof(out.reason),
                      "Sin grabación o sin barrido de referencia");
        return out;
    }
    if (!std::isfinite(sampleRate) || sampleRate < 8000.0f ||
        sampleRate > 192000.0f) {
        std::snprintf(out.reason, sizeof(out.reason),
                      "Tasa de muestreo inválida (%.0f Hz)", sampleRate);
        return out;
    }
    if (sweepLen < static_cast<size_t>(sampleRate) || recLen <= sweepLen) {
        std::snprintf(out.reason, sizeof(out.reason),
                      "Grabación demasiado corta para el barrido");
        return out;
    }
    const double sr = sampleRate;
    const double sweepDurS = static_cast<double>(sweepLen) / sr;

    // ── Ruido y saturación (de la toma, antes de deconvolucionar) ──────
    const size_t noiseLen = static_cast<size_t>(0.9 * sr);
    const double noiseRms = rmsOf(rec, noiseLen < recLen ? noiseLen : recLen);
    out.noiseDbfs = db20(noiseRms);
    float peak = 0.0f;
    for (size_t i = 0; i < recLen; ++i)
        peak = std::max(peak, std::fabs(rec[i]));
    out.peakDbfs = db20(peak);
    if (peak >= 0.98f) {
        std::snprintf(out.reason, sizeof(out.reason),
                      "El micrófono saturó (pico %.1f dBFS): baja el volumen "
                      "del Genezi y repite",
                      out.peakDbfs);
        return out;
    }

    // ── Deconvolución: H(f) = conj(S)·R / (|S|² + reg) ─────────────────
    const size_t n = nextPow2(recLen + sweepLen);
    std::vector<std::complex<double>> r(n), s(n);
    for (size_t i = 0; i < recLen; ++i) r[i] = rec[i];
    for (size_t i = 0; i < sweepLen; ++i) s[i] = sweep[i];
    fft(r, false);
    fft(s, false);
    double maxS2 = 0.0;
    for (size_t i = 0; i < n; ++i)
        maxS2 = std::max(maxS2, std::norm(s[i]));
    if (!(maxS2 > 0.0) || !std::isfinite(maxS2)) {
        std::snprintf(out.reason, sizeof(out.reason),
                      "El barrido de referencia está vacío");
        return out;
    }
    const double reg = 1e-4 * maxS2;
    std::vector<std::complex<double>> h(n);
    for (size_t i = 0; i < n; ++i)
        h[i] = std::conj(s[i]) * r[i] / (std::norm(s[i]) + reg);
    std::vector<std::complex<double>> irC = h;
    fft(irC, true);
    std::vector<float> ir(recLen);
    for (size_t i = 0; i < recLen; ++i)
        ir[i] = static_cast<float>(irC[i].real());

    // ── Directo ─────────────────────────────────────────────────────────
    const size_t directWin = static_cast<size_t>(0.030 * sr);
    size_t directIdx = 0;
    float directPeak = 0.0f;
    for (size_t i = 0; i < directWin && i < recLen; ++i) {
        if (std::fabs(ir[i]) > directPeak) {
            directPeak = std::fabs(ir[i]);
            directIdx = i;
        }
    }
    if (directPeak <= 0.0f || !std::isfinite(directPeak)) {
        std::snprintf(out.reason, sizeof(out.reason),
                      "No se encontró el sonido directo en la grabación");
        return out;
    }
    out.directDelayMs =
        static_cast<float>(directIdx * 1000.0 / sr);

    // ── H por banda (dB relativa a la mediana) + pico por banda ────────
    std::vector<float> hBandRaw(kRoomSweepBandCount, 0.0f);
    for (uint32_t b = 0; b < kRoomSweepBandCount; ++b) {
        const double fLo = kRoomSweepBandEdgesHz[b];
        const double fHi = kRoomSweepBandEdgesHz[b + 1];
        const size_t kLo = static_cast<size_t>(fLo * n / sr);
        const size_t kHi = static_cast<size_t>(fHi * n / sr);
        double sum = 0.0;
        size_t cnt = 0;
        for (size_t k = kLo; k < kHi && k < n / 2; ++k) {
            sum += db20(std::abs(h[k]));
            ++cnt;
        }
        hBandRaw[b] = cnt > 0 ? static_cast<float>(sum / cnt) : 0.0f;
        // Pico de la toma en la ventana en que el barrido pasa la banda.
        const double tLo = sweepDurS * std::log(fLo / kSweepF0Hz) /
                           std::log(kSweepF1Hz / kSweepF0Hz);
        const double tHi = sweepDurS * std::log(fHi / kSweepF0Hz) /
                           std::log(kSweepF1Hz / kSweepF0Hz);
        const size_t wLo = static_cast<size_t>((kSweepOffsetS + tLo) * sr);
        const size_t wHi = static_cast<size_t>((kSweepOffsetS + tHi) * sr);
        float bp = 0.0f;
        for (size_t i = wLo; i < wHi && i < recLen; ++i)
            bp = std::max(bp, std::fabs(rec[i]));
        out.bands[b].peakDbfs = db20(bp);
    }
    const float hMed = medianOf(hBandRaw);
    for (uint32_t b = 0; b < kRoomSweepBandCount; ++b)
        out.bands[b].hDb = hBandRaw[b] - hMed;

    // ── Decaimiento por banda (Schroeder sobre IR limitada a la banda) ─
    // IR truncada a 2 s: FFT pequeña (131072) por banda, off-RT.
    const size_t ir2Len = std::min(recLen, static_cast<size_t>(2.0 * sr));
    const size_t m = nextPow2(ir2Len);
    std::vector<std::complex<double>> f(m);
    for (size_t i = 0; i < ir2Len; ++i) f[i] = ir[i];
    fft(f, false);
    float lowPeak = 0.0f;  // pico IR < 250 Hz (excursión, proxy)
    for (uint32_t b = 0; b < kRoomSweepBandCount; ++b) {
        const double fLo = kRoomSweepBandEdgesHz[b];
        const double fHi = kRoomSweepBandEdgesHz[b + 1];
        const size_t kLo = static_cast<size_t>(fLo * m / sr);
        const size_t kHi = static_cast<size_t>(fHi * m / sr);
        std::vector<std::complex<double>> g = f;
        for (size_t k = 0; k < m; ++k) {
            const bool inBand =
                (k >= kLo && k < kHi) ||
                (k > m - kHi && k <= m - kLo && kLo > 0);
            if (!inBand) g[k] = 0.0;
        }
        fft(g, true);
        // Energía acumulada desde el final (Schroeder).
        std::vector<double> edc(ir2Len + 1, 0.0);
        double total = 0.0;
        for (size_t i = 0; i < ir2Len; ++i)
            total += std::norm(g[i]);
        if (total <= 0.0) {
            out.bands[b].decayDbPerSec = 0.0f;
            continue;
        }
        double acc = 0.0;
        for (size_t i = ir2Len; i-- > 0;) {
            acc += std::norm(g[i]);
            edc[i] = 10.0 * std::log10(acc / total + 1e-12);
        }
        edc[ir2Len] = -120.0;
        std::vector<double> xs, ys;
        for (size_t i = 0; i < ir2Len; ++i) {
            if (edc[i] <= -5.0 && edc[i] >= -25.0) {
                xs.push_back(static_cast<double>(i) / sr);
                ys.push_back(edc[i]);
            }
        }
        double slope = 0.0;
        if (xs.size() >= 5) {
            slope = linSlope(xs, ys);  // dB/s, negativa
        } else {
            // Sin rango −5..−25 dB: pendiente entre el inicio y el mínimo.
            slope = (edc[ir2Len - 1] - edc[0]) /
                    (static_cast<double>(ir2Len) / sr);
        }
        out.bands[b].decayDbPerSec =
            clampf(static_cast<float>(slope), -120.0f, 0.0f);
        if (fHi <= 250.0) {
            for (size_t i = 0; i < ir2Len; ++i)
                lowPeak = std::max(lowPeak,
                                   static_cast<float>(std::abs(g[i].real())));
        }
    }
    out.maxExcursionProxy =
        clampf(lowPeak / directPeak, 0.0f, 10.0f);

    // ── Modos (< 300 Hz): picos de |H| con prominencia ≥ 3 dB ──────────
    {
        const size_t kMax = static_cast<size_t>(300.0 * n / sr);
        std::vector<float> mag(kMax, 0.0f);
        for (size_t k = 0; k < kMax; ++k) mag[k] = db20(std::abs(h[k]));
        // Suavizado: media móvil de 5 bins.
        std::vector<float> sm(kMax, 0.0f);
        for (size_t k = 0; k < kMax; ++k) {
            double ssum = 0.0;
            size_t cc = 0;
            for (int d = -2; d <= 2; ++d) {
                const long kk = static_cast<long>(k) + d;
                if (kk >= 0 && static_cast<size_t>(kk) < kMax) {
                    ssum += mag[kk];
                    ++cc;
                }
            }
            sm[k] = cc > 0 ? static_cast<float>(ssum / cc) : mag[k];
        }
        const float medLow = medianOf(
            std::vector<float>(sm.begin(), sm.end()));
        struct Cand { float freq, zeta, mag; };
        std::vector<Cand> cands;
        const double binHz = sr / static_cast<double>(n);
        const size_t win15 = static_cast<size_t>(15.0 / binHz) + 1;
        for (size_t k = 3; k + 3 < kMax; ++k) {
            const float v = sm[k];
            if (v < medLow + 3.0f) continue;
            bool isMax = true;
            for (size_t d = 1; d <= 3; ++d)
                if (sm[k - d] > v || sm[k + d] > v) isMax = false;
            if (!isMax) continue;
            float mn = v;
            const size_t lo = k > win15 ? k - win15 : 0;
            const size_t hi = std::min(kMax - 1, k + win15);
            for (size_t j = lo; j <= hi; ++j) mn = std::min(mn, sm[j]);
            if (v - mn < 3.0f) continue;
            // Ancho a −3 dB.
            const double f0 = k * binHz;
            double f1 = f0, f2 = f0;
            for (long j = static_cast<long>(k); j >= 0; --j) {
                if (sm[j] < v - 3.0f) { f1 = j * binHz; break; }
                if (j == 0) f1 = 0.0;
            }
            for (size_t j = k; j < kMax; ++j) {
                if (sm[j] < v - 3.0f) { f2 = j * binHz; break; }
                if (j + 1 == kMax) f2 = kMax * binHz;
            }
            float zeta = 0.0f;
            if (f0 > 0.0 && f2 > f1)
                zeta = clampf(static_cast<float>((f2 - f1) / (2.0 * f0)),
                              0.0001f, 1.0f);
            if (zeta > 0.0f) cands.push_back(Cand{static_cast<float>(f0), zeta, v});
        }
        std::sort(cands.begin(), cands.end(),
                  [](const Cand& a, const Cand& b) { return a.mag > b.mag; });
        // Sin duplicados a menos de 5 Hz del anterior aceptado.
        for (const auto& c : cands) {
            if (out.modeCount >= kRoomSweepMaxModes) break;
            bool dup = false;
            for (uint32_t i = 0; i < out.modeCount; ++i)
                if (std::fabs(out.modes[i].freqHz - c.freq) < 5.0f) dup = true;
            if (dup) continue;
            out.modes[out.modeCount++] = RoomSweepMode{c.freq, c.zeta};
        }
    }

    // ── Trayectorias tempranas: picos del envolvente 5–80 ms ────────────
    {
        const size_t envWin = std::max<size_t>(1, static_cast<size_t>(0.001 * sr));
        std::vector<float> env(recLen, 0.0f);
        double run = 0.0;
        for (size_t i = 0; i < recLen; ++i) {
            run += std::fabs(ir[i]);
            if (i >= envWin) run -= std::fabs(ir[i - envWin]);
            env[i] = static_cast<float>(run / envWin);
        }
        const size_t tailLo = static_cast<size_t>(1.5 * sr);
        const size_t tailHi = std::min(recLen, static_cast<size_t>(2.0 * sr));
        double irNoise = 0.0;
        if (tailHi > tailLo) {
            double ssum = 0.0;
            for (size_t i = tailLo; i < tailHi; ++i)
                ssum += static_cast<double>(ir[i]) * ir[i];
            irNoise = std::sqrt(ssum / (tailHi - tailLo));
        }
        if (irNoise <= 0.0) irNoise = 1e-9;
        const float thr = static_cast<float>(
            std::max(4.0 * irNoise, 0.02 * static_cast<double>(directPeak)));
        const size_t tLo = directIdx + static_cast<size_t>(0.005 * sr);
        const size_t tHi = std::min(
            recLen - 1, directIdx + static_cast<size_t>(0.080 * sr));
        const size_t promWin = static_cast<size_t>(0.003 * sr);
        float bandMax = hBandRaw[0];
        uint32_t bandMaxIdx = 0;
        for (uint32_t b = 1; b < kRoomSweepBandCount; ++b)
            if (hBandRaw[b] > bandMax) { bandMax = hBandRaw[b]; bandMaxIdx = b; }
        const float pathFreq =
            0.5f * (kRoomSweepBandEdgesHz[bandMaxIdx] +
                    kRoomSweepBandEdgesHz[bandMaxIdx + 1]);
        for (size_t i = tLo; i < tHi && i + 1 < recLen; ++i) {
            if (env[i] < thr || env[i] < env[i - 1] || env[i] < env[i + 1])
                continue;
            float valley = env[i];
            const size_t plo = i > promWin ? i - promWin : 0;
            const size_t phi = std::min(recLen - 1, i + promWin);
            for (size_t j = plo; j <= phi; ++j) valley = std::min(valley, env[j]);
            if (env[i] < 1.5f * valley) continue;
            if (out.pathCount >= kRoomSweepMaxPaths) break;
            const float snrDb = db20(env[i] / irNoise);
            RoomSweepPath p{};
            p.delayMs = static_cast<float>((i - directIdx) * 1000.0 / sr);
            p.energy = env[i] * env[i];
            p.confidence = clampf((snrDb - 6.0f) / 18.0f, 0.0f, 1.0f);
            p.freqHz = pathFreq;
            out.paths[out.pathCount++] = p;
        }
    }

    out.ok = true;
    return out;
}

}  // namespace portal::hcr

// ── Seam JNI (frente 10) ────────────────────────────────────────────────────
// Las únicas entradas desde Kotlin (RoomSweepSession.kt, object
// RoomSweepSession). Nombres JNI exactos de ese objeto; no se toca
// ivanna_omega_jni.cpp. Off-RT: las llama la sesión en Dispatchers.IO.
//
// Dueños globales del JNI principal (ivanna_omega_jni.cpp, mismo
// proceso, no static): el atlas en vivo y su mutex. El guardado los
// llena bajo el mutex; autoLoad (DSPBridge, existente) los lee después.
extern std::mutex g_hcrMutex;
extern portal::hcr::BoundaryMemoryAtlas g_hcrAtlas;

namespace {

std::vector<float> readFloats(JNIEnv* env, jfloatArray a) {
    if (env == nullptr || a == nullptr) return {};
    const jsize n = env->GetArrayLength(a);
    if (n <= 0) return {};
    std::vector<float> out(static_cast<size_t>(n));
    env->GetFloatArrayRegion(a, 0, n, out.data());
    return out;
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o;
}

std::string failJson(const std::string& reason) {
    return std::string("{\"ok\":false,\"reason\":\"") + jsonEscape(reason) +
           "\"}";
}

void appendNum(std::string& s, double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.9g", v);
    s += buf;
}

}  // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_ivanna_omega_audio_RoomSweepSession_nativeAnalyzeSweep(
        JNIEnv* env, jobject, jfloatArray rec, jfloatArray sweep,
        jint sampleRate) {
    if (env == nullptr) return nullptr;
    const std::vector<float> recV = readFloats(env, rec);
    const std::vector<float> sweepV = readFloats(env, sweep);
    const portal::hcr::RoomSweepAnalysis a =
        portal::hcr::analyzeSweepRecording(
            recV.data(), recV.size(), sweepV.data(), sweepV.size(),
            static_cast<float>(sampleRate));
    std::string s;
    if (!a.ok) {
        s = failJson(a.reason[0] != '\0' ? a.reason : "Análisis fallido");
    } else {
        s += "{\"ok\":true,\"bands\":[";
        for (uint32_t i = 0; i < portal::hcr::kRoomSweepBandCount; ++i) {
            if (i != 0) s += ",";
            s += "{\"hDb\":";
            appendNum(s, a.bands[i].hDb);
            s += ",\"peakDbfs\":";
            appendNum(s, a.bands[i].peakDbfs);
            s += ",\"decayDbPerSec\":";
            appendNum(s, a.bands[i].decayDbPerSec);
            s += "}";
        }
        s += "],\"modes\":[";
        for (uint32_t i = 0; i < a.modeCount; ++i) {
            if (i != 0) s += ",";
            s += "{\"freqHz\":";
            appendNum(s, a.modes[i].freqHz);
            s += ",\"damping\":";
            appendNum(s, a.modes[i].damping);
            s += "}";
        }
        s += "],\"paths\":[";
        for (uint32_t i = 0; i < a.pathCount; ++i) {
            if (i != 0) s += ",";
            s += "{\"delayMs\":";
            appendNum(s, a.paths[i].delayMs);
            s += ",\"energy\":";
            appendNum(s, a.paths[i].energy);
            s += ",\"confidence\":";
            appendNum(s, a.paths[i].confidence);
            s += ",\"freqHz\":";
            appendNum(s, a.paths[i].freqHz);
            s += "}";
        }
        s += "],\"directDelayMs\":";
        appendNum(s, a.directDelayMs);
        s += ",\"noiseDbfs\":";
        appendNum(s, a.noiseDbfs);
        s += ",\"peakDbfs\":";
        appendNum(s, a.peakDbfs);
        s += ",\"maxExcursionProxy\":";
        appendNum(s, a.maxExcursionProxy);
        s += "}";
    }
    return env->NewStringUTF(s.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ivanna_omega_audio_RoomSweepSession_nativeSaveMeasuredProfile(
        JNIEnv* env, jobject, jfloatArray hDb, jfloatArray decayDbPerSec,
        jfloatArray xi, jfloatArray headroomDb, jfloatArray modalFreq,
        jfloatArray modalDamp, jfloatArray curvature, jfloat curvatureConfidence,
        jfloatArray pathEnergy, jfloatArray pathDelaySpread,
        jfloatArray pathPhaseSpread, jfloatArray pathConfidence,
        jfloat holdoutErrorDb, jint holdoutPoints, jint measuredPoints,
        jfloat maxExcursionProxy, jfloat reserveDbL, jfloat reserveDbR,
        jlong timestampMs, jstring appPath) {
    if (env == nullptr) return nullptr;
    const std::vector<float> hDbV = readFloats(env, hDb);
    const std::vector<float> decayV = readFloats(env, decayDbPerSec);
    const std::vector<float> xiV = readFloats(env, xi);
    const std::vector<float> headV = readFloats(env, headroomDb);
    const std::vector<float> mFreqV = readFloats(env, modalFreq);
    const std::vector<float> mDampV = readFloats(env, modalDamp);
    const std::vector<float> curvV = readFloats(env, curvature);
    const std::vector<float> pEnV = readFloats(env, pathEnergy);
    const std::vector<float> pDsV = readFloats(env, pathDelaySpread);
    const std::vector<float> pPsV = readFloats(env, pathPhaseSpread);
    const std::vector<float> pCfV = readFloats(env, pathConfidence);
    const char* appPathUtf =
        appPath != nullptr ? env->GetStringUTFChars(appPath, nullptr) : nullptr;
    const std::string appPathStr = appPathUtf != nullptr ? appPathUtf : "";
    if (appPathUtf != nullptr) env->ReleaseStringUTFChars(appPath, appPathUtf);

    if (hDbV.size() < 8 || decayV.size() < 8 || xiV.size() < 8 ||
        headV.size() < 8 || curvV.size() < 8 || appPathStr.empty() ||
        mFreqV.size() != mDampV.size() ||
        pEnV.size() != pDsV.size() || pEnV.size() != pPsV.size() ||
        pEnV.size() != pCfV.size()) {
        return env->NewStringUTF(
            failJson("Datos del barrido incompletos para guardar el perfil").c_str());
    }
    if (timestampMs <= 0 || measuredPoints < 4 || holdoutPoints < 1) {
        return env->NewStringUTF(
            failJson("Sin holdout válido: hacen falta al menos 4 puntos con "
                     "1 de holdout para un N2 medido").c_str());
    }

    // 1) Atlas en vivo: trayectorias + modos medidos (bajo g_hcrMutex).
    //    β_R sale de aquí; el perfil la guarda como boundaryConfidence /
    //    trajectoryConfidence. Si el guardado falla después, el atlas se
    //    vacía de nuevo (no se publica una medición que no se guardó).
    float beta = 0.0f;
    {
        const std::lock_guard<std::mutex> lock(g_hcrMutex);
        g_hcrAtlas.clear();
        for (size_t i = 0; i < mFreqV.size() && i < portal::hcr::kHcrMaxModes; ++i)
            g_hcrAtlas.addMode(mFreqV[i], mDampV[i]);
        for (size_t i = 0; i < pEnV.size(); ++i)
            g_hcrAtlas.addPath(pEnV[i], pDsV[i], pPsV[i], pCfV[i]);
        beta = portal::hcr::aggregateTrajectoryConfidence(g_hcrAtlas, 0.0f,
                                                          false);
    }

    // 2) Perfil medido N2 (id "hcr-...", NO "hcr-aprox-").
    portal::hcr::MeasuredProfileInput in{};
    in.sampleRate = 48000.0f;
    in.generation = 1;
    {
        portal::hcr::PortalProfileStore old;
        if (old.load(portal::hcr::kHcrProfilePath))
            in.generation = old.current().generation + 1;
    }
    for (uint32_t i = 0; i < 8; ++i) {
        in.hDbByBand[i] = hDbV[i];
        in.roomDecayDbPerSecByBand[i] = decayV[i];
        in.xiByBand[i] = xiV[i];
        in.headroomDbByBand[i] = headV[i];
        in.curvatureMap[i] = curvV[i];
    }
    in.bandCount = 8;
    in.modalCount = static_cast<uint32_t>(mFreqV.size());
    for (uint32_t i = 0; i < in.modalCount && i < portal::hcr::kHcrMaxModes; ++i) {
        in.modalFrequencies[i] = mFreqV[i];
        in.modalDamping[i] = mDampV[i];
    }
    in.curvatureConfidence = curvatureConfidence;
    in.fluxConfidence = 0.0f;  // sin sensor de intensidad: N3 no se abre
    in.boundaryConfidence = beta;
    in.trajectoryConfidence = beta;
    in.maxExcursionProxy = maxExcursionProxy;
    in.reserveDbPerSpeaker[0] = reserveDbL;
    in.reserveDbPerSpeaker[1] = reserveDbR;
    in.reserveDbPerSpeaker[2] =
        reserveDbL < reserveDbR ? reserveDbL : reserveDbR;
    in.holdoutErrorDb = holdoutErrorDb;
    in.holdoutPoints = static_cast<uint32_t>(holdoutPoints);
    in.measuredPoints = static_cast<uint32_t>(measuredPoints);
    in.calibrationTimestampMs = static_cast<uint64_t>(timestampMs);
    in.pathCount = static_cast<uint32_t>(pEnV.size());
    for (uint32_t i = 0; i < in.pathCount && i < 16; ++i) {
        in.pathEnergy[i] = pEnV[i];
        in.pathDelaySpreadS[i] = pDsV[i];
        in.pathPhaseSpreadRad[i] = pPsV[i];
        in.pathConfidence[i] = pCfV[i];
    }

    const portal::hcr::HcrProfile profile =
        portal::hcr::PortalProfileStore::makeMeasuredN2(in);
    portal::hcr::PortalProfileStore store;
    if (!store.setCurrent(profile)) {
        const std::lock_guard<std::mutex> lock(g_hcrMutex);
        g_hcrAtlas.clear();
        return env->NewStringUTF(
            failJson("El perfil medido no pasó la validación (holdout o "
                     "rangos): no se guardó nada").c_str());
    }
    if (!store.save(appPathStr.c_str())) {
        const std::lock_guard<std::mutex> lock(g_hcrMutex);
        g_hcrAtlas.clear();
        return env->NewStringUTF(
            failJson("No se pudo escribir el perfil medido en la app").c_str());
    }
    // Intento de instalación en la ruta del motor (falla sin root: la app
    // solo lee ahí — ver nota al inicio del archivo). `installed` dice
    // la verdad; el resto del flujo (autoLoad) no depende de este valor.
    const bool installed = store.save(portal::hcr::kHcrProfilePath);

    std::string s = "{\"ok\":true,\"profileId\":\"";
    s += profile.profileId;
    s += "\",\"trajectoryConfidence\":";
    appendNum(s, beta);
    s += ",\"installed\":";
    s += installed ? "true" : "false";
    s += ",\"appPath\":\"";
    s += jsonEscape(appPathStr);
    s += "\"}";
    return env->NewStringUTF(s.c_str());
}
