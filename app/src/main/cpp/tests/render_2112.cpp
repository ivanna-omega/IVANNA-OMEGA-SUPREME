// render_2112.cpp — Renderer offline de Rush 2112 por la FusedChain real (v2.5.522).
//
// NO es una imitación con ffmpeg: alimenta el WAV 48 kHz por la cadena
// fusionada completa (NEURO → ORBE → HOLOS → SALA → VOLTERRA → ARMONÍA →
// PULSO + split HPSS + TΩ + HCR) con los controles del perfil
// 2112.ivanna.json, y escribe un WAV 48 kHz/24-bit.
//
// Uso:
//   render_2112 [--rate <hz>] neutral
//   render_2112 [--rate <hz>] silence
//   render_2112 [--rate <hz>] excerpt <in.wav> <out.wav> <offset_s> <seconds> [controles]
//   render_2112 [--rate <hz>] full <in.wav> <out.wav> [controles]
// --rate: tasa de render en Hz (default 48000). La entrada debe ser WAV
// estéreo A ESA TASA (se rechaza cualquier otra) y la salida se escribe
// con el header a esa tasa. Pre-roll (1 s), cola (máx 5 s, 0.5 s de
// silencio < -100 dBFS) y offsets escalan con la tasa.
// v2.5.526 (kFs parametrizado): la tasa ya no es una constante de
// compilación. CAVEATS a tasa master (96/192k, medidos en la 526):
//  - HPSS se bypasea bit-exacto a fs > 96 kHz (FusedSplit Fase 3, 525).
//  - TΩ STFT ESCALA con la tasa (v2.5.526 Fase 2): N=512/hop=128 @48k,
//    2048/512 @192k, ventana 10.67 ms y bins 93.75 Hz constantes; el
//    kernel D10 diezma el espectro compilado a sus 257 bins. Ya NO hace
//    falta IVANNA_TOMEGA=0 para renders a 96/192k (queda como override).
//  - El kernel Volterra .ivk1 (48 kHz, K=64 taps) se RE-MUESTREA al
//    cargar a la K del motor (256 @192k, 1.33 ms; H1 lineal + H2
//    bilineal con 1/R y 1/R² para conservar la ganancia discreta) y el
//    envelope (8/18/35 ms) se re-configura con la fs real en prepare().
//    El polo Laguerre SÍ es rate-aware (525 Fase 2, tau 12.5 ms a toda
//    tasa). NO es "tasa master" renderizar a 48k y upsamplear.
//  - HRTF/SOFA: las HRIR se reconstruyen desde PCA a la tasa de prepare;
//    su validez a 96/192k no está verificada (ORBE usa HRTF 0 en GENEZI).
// A 48k (default) el comportamiento es bit-idéntico al de la 522/525:
// gFs=48000 reproduce exactamente las mismas constantes.
// [controles] opcionales, en orden: low mid high presence threshold exciter
// splitT splitH (defaults = 2112: -0.61 -0.83 0.25 1.19 -14.0 0.0 0.0 1.0).
// v2.5.525 (ítem 4 exciter): el default del exciter es 0.0 (CONGELADO —
// medido muerto en música, nulo −67.65 dB; el override por CLI sigue
// vivo para diagnóstico). El 0.3 viejo era el default de la 522.
//
// Pre-roll: 1 s de silencio antes del audio real (se descarta su salida).
// Absorbe el fundido de modo HEADPHONES→GENEZI (256 OUT + 512 IN), las
// rampas wet por operador (30 ms) y el calentamiento de historia de TΩ,
// para que el primer compás suene con la cadena ya enganchada.
// Cola: al terminar la entrada se alimentan ceros hasta 0.5 s seguidos
// por debajo de -100 dBFS de pico (máx 5 s) y se conserva la cola real
// (reverb/compresor/campo), no se corta en seco.
//
// Controles (2112.ivanna.json, formato IVANNA OMEGA v1.0):
//   ORBE 1.0 / 0.35 m, modo GENEZI, azimut 0; HOLOS 0.5; Phi 0.5;
//   Volterra on, correction 0.55 (kernel .ivk1 MOTO_G85_PZ1D cargado);
//   tonal Harman 1, trim 0.0, low -0.61 / mid -0.83 / high +0.25 / presence +1.19;
//   compresor threshold -14.0 / ratio 2.0 / attack 5.0 / release 100.0;
//   exciter 0.0 (CONGELADO 525, ítem 4 — el 0.3 viejo está medido muerto
//   en música; el override por CLI sigue vivo para diagnóstico);
//   split bypass (0.0, 1.0); cerebro AUTO/adapt 1.0;
//   conservación 0.0 (apagada). Todo lo demás: defaults del struct.
// Posiciones por objeto (2112-ivanna-omega.json): SIN slot en el motor —
// el render usa el campo global ORBE/HOLOS, no un renderer por objeto.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "fused/fused_chain.hpp"

using namespace ivanna::fused;

namespace {

// Tasa de render vigente (v2.5.526): la fija --rate en main() (default
// 48000 = comportamiento 522/525 exacto). Todas las constantes de tiempo
// del driver derivan de aquí (pre-roll, cola, offsets, header WAV).
double gFs = 48000.0;
constexpr int kBlockFrames = 4096;
std::size_t preRollFrames() {  // 1 s de silencio
    return static_cast<std::size_t>(gFs + 0.5);
}

#ifndef IVANNA_SOFA_ASSET_DIR
#define IVANNA_SOFA_ASSET_DIR ""
#endif
#ifndef IVANNA_IVK1_PATH
#define IVANNA_IVK1_PATH ""
#endif

double dbfs(double x) { return 20.0 * std::log10(std::max(std::fabs(x), 1e-12)); }

void stats(const std::vector<double>& l, const std::vector<double>& r,
           double& rmsDb, double& peakDb) {
    double s = 0.0, peak = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        s += l[i] * l[i] + r[i] * r[i];
        peak = std::max(peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
    }
    const double mean = l.empty() ? 0.0 : s / (2.0 * static_cast<double>(l.size()));
    rmsDb = dbfs(std::sqrt(mean));
    peakDb = dbfs(peak);
}

// ── WAV PCM (16/24/32-bit int) ─────────────────────────────────────────────
bool readWav(const std::string& path, int& channels, int& sampleRate,
             std::vector<double>& l, std::vector<double>& r) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { std::cerr << "no se puede abrir " << path << "\n"; return false; }
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
    if (b.size() < 44 || std::memcmp(b.data(), "RIFF", 4) != 0 ||
        std::memcmp(b.data() + 8, "WAVE", 4) != 0) {
        std::cerr << "no es RIFF/WAVE: " << path << "\n"; return false;
    }
    int fmtChannels = 0, fmtRate = 0, fmtBits = 0, fmtTag = 0;
    std::size_t dataOff = 0, dataLen = 0;
    std::size_t p = 12;
    while (p + 8 <= b.size()) {
        const uint32_t id = *reinterpret_cast<const uint32_t*>(b.data() + p);
        const uint32_t sz = *reinterpret_cast<const uint32_t*>(b.data() + p + 4);
        if (std::memcmp(&id, "fmt ", 4) == 0 && sz >= 16) {
            const uint8_t* f = b.data() + p + 8;
            fmtTag = f[0] | (f[1] << 8);
            fmtChannels = f[2] | (f[3] << 8);
            fmtRate = f[4] | (f[5] << 8) | (f[6] << 16) | (f[7] << 24);
            fmtBits = f[14] | (f[15] << 8);
            // WAVE_FORMAT_EXTENSIBLE (0xFFFE, lo que escribe ffmpeg):
            // el formato real va en el SubFormat GUID (offset 24).
            if (fmtTag == 65534 && sz >= 40) {
                fmtTag = f[24] | (f[25] << 8);
            }
        } else if (std::memcmp(&id, "data", 4) == 0) {
            dataOff = p + 8;
            dataLen = sz;
            break;
        }
        p += 8 + sz + (sz & 1);
    }
    if (fmtTag != 1 || (fmtChannels != 1 && fmtChannels != 2) || dataOff == 0 ||
        (fmtBits != 16 && fmtBits != 24 && fmtBits != 32)) {
        std::cerr << "WAV no soportado (tag=" << fmtTag << " ch=" << fmtChannels
                  << " bits=" << fmtBits << ")\n";
        return false;
    }
    const int bytesPer = fmtBits / 8;
    const std::size_t frames = dataLen / (bytesPer * fmtChannels);
    l.resize(frames);
    r.resize(frames);
    const uint8_t* d = b.data() + dataOff;
    for (std::size_t i = 0; i < frames; ++i) {
        for (int ch = 0; ch < fmtChannels; ++ch) {
            const uint8_t* s = d + (i * fmtChannels + ch) * bytesPer;
            int32_t v = 0;
            if (fmtBits == 16) {
                v = static_cast<int16_t>(s[0] | (s[1] << 8));
                // [2.5.526] Era `v <<= 8` ("a escala 24-bit"): con el
                // divisor final 2^31 (escala 32-bit) eso dejaba la
                // entrada 16-bit 256x (48.16 dB) por debajo — medido:
                // un WAV 16-bit RMS -15.4 dBFS se leía como -63.5 dBFS
                // y el render salía 48 dB bajo (el camino 24-bit, con
                // su propio <<= 8, sí llega a escala 32-bit y era
                // correcto — por eso los renders reales de 2112, desde
                // FLAC 24-bit, salían a nivel normal). <<= 16 lleva el
                // int16 a escala 32-bit (32767<<16 < 2^31, sin overflow).
                v <<= 16;
            } else if (fmtBits == 24) {
                v = (s[0] | (s[1] << 8) | (s[2] << 16));
                if (v & 0x800000) v -= 0x1000000;
                v <<= 8;
            } else {
                v = static_cast<int32_t>(s[0] | (s[1] << 8) | (s[2] << 16) |
                                         (s[3] << 24));
            }
            const double x = static_cast<double>(v) / 2147483648.0;
            if (ch == 0) l[i] = x; else r[i] = x;
        }
        if (fmtChannels == 1) r[i] = l[i];
    }
    channels = fmtChannels;
    sampleRate = fmtRate;
    return true;
}

bool writeWav24(const std::string& path, const std::vector<double>& l,
                const std::vector<double>& r, long& clamped, double rateHz) {
    const uint32_t rate = static_cast<uint32_t>(rateHz + 0.5);
    std::ofstream out(path, std::ios::binary);
    if (!out) { std::cerr << "no se puede escribir " << path << "\n"; return false; }
    const uint32_t frames = static_cast<uint32_t>(l.size());
    const uint32_t dataBytes = frames * 2 * 3;
    auto put32 = [&out](uint32_t v) {
        out.put(static_cast<char>(v & 0xff));
        out.put(static_cast<char>((v >> 8) & 0xff));
        out.put(static_cast<char>((v >> 16) & 0xff));
        out.put(static_cast<char>((v >> 24) & 0xff));
    };
    auto put16 = [&out](uint16_t v) {
        out.put(static_cast<char>(v & 0xff));
        out.put(static_cast<char>((v >> 8) & 0xff));
    };
    out.write("RIFF", 4); put32(36 + dataBytes);
    out.write("WAVE", 4);
    out.write("fmt ", 4); put32(16); put16(1); put16(2); put32(rate);
    put32(rate * 2 * 3); put16(2 * 3); put16(24);
    out.write("data", 4); put32(dataBytes);
    clamped = 0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        for (int ch = 0; ch < 2; ++ch) {
            double x = ch == 0 ? l[i] : r[i];
            if (!std::isfinite(x)) x = 0.0;
            long v = std::lrint(x * 8388608.0);
            if (v > 8388607) { v = 8388607; ++clamped; }
            if (v < -8388608) { v = -8388608; ++clamped; }
            const uint32_t u = static_cast<uint32_t>(v) & 0xffffff;
            out.put(static_cast<char>(u & 0xff));
            out.put(static_cast<char>((u >> 8) & 0xff));
            out.put(static_cast<char>((u >> 16) & 0xff));
        }
    }
    return static_cast<bool>(out);
}

// Controles por tema (defaults = 2112). Los 10 valores variables van por
// CLI; todo lo demas es fijo e identico para los 30 temas (misma formula).
//   low mid high presence threshold exciter splitT splitH volterra orbe
// volterra = corrección Volterra (0.55 = v1); orbe = amount ORBE (1.0 = v1).
// SONIC 523: los dos últimos permiten el perfil correctivo derivado de la
// medición (la ablación del render 522 midió Volterra como el mayor aporte
// al tilt de aire); sin ellos el perfil correctivo no podría bajar Volterra.
// ── Overrides por entorno (re-afinación 2112, 2026-12-04; portado del
// driver de la re-afinación para que el clon reproduzca combo2/combo3t) ──
// IVANNA_ORBE (def 1.0), IVANNA_DISTANCE (def 0.35 m), IVANNA_HOLOS (def 0.5),
// IVANNA_PHI (def 0.5), IVANNA_OMNI (def 1.0), IVANNA_VOLTERRA (def 0.55),
// IVANNA_ROOMWET (def 0.22), IVANNA_NEURO (adaptación cerebro, def 1.0),
// IVANNA_TOMEGA (0 = apaga TΩ, def 1 = sonido 522). El entorno GANA al
// CLI: es el knob de la re-afinación (combo3t = ORBE 0.7, HOLOS 0.35,
// PHI 0.4, VOLTERRA 0.2, ROOMWET 0.08, NEURO 0.3, TOMEGA 0).
// v2.5.523: IVANNA_TOMEGA=0 pone c.tOmegaEnabled=false (slot 68 JNI);
// ya NO usa chain.setVolumetricEnabled directo (el slot lo gobierna vía
// setControls + fundido de modo).
double envDouble(const char* name, double def) {
    const char* e = std::getenv(name);
    if (!e || !*e) return def;
    char* end = nullptr;
    const double v = std::strtod(e, &end);
    if (end == e) return def;
    std::cout << "override: " << name << "=" << v << " (def " << def << ")\n";
    return v;
}
void applyEnvOverrides(FusedControls& c) {
    c.spatial.amount = static_cast<float>(envDouble("IVANNA_ORBE", 1.0));
    c.spatial.distanceM = static_cast<float>(envDouble("IVANNA_DISTANCE", 0.35));
    c.field.amount = static_cast<float>(envDouble("IVANNA_HOLOS", 0.5));
    c.field.phiAmount = static_cast<float>(envDouble("IVANNA_PHI", 0.5));
    c.field.omniAmount = static_cast<float>(envDouble("IVANNA_OMNI", 1.0));
    c.transducer.correction = static_cast<float>(envDouble("IVANNA_VOLTERRA", 0.55));
    c.listenerRoom.roomWet = static_cast<float>(envDouble("IVANNA_ROOMWET", 0.22));
    c.brain.adaptation = static_cast<float>(envDouble("IVANNA_NEURO", 1.0));
    const char* tomega = std::getenv("IVANNA_TOMEGA");
    if (tomega && std::string(tomega) == "0") {
        c.tOmegaEnabled = false;
        std::cout << "tomega: APAGADO (IVANNA_TOMEGA=0, slot 68)\n";
    }
}
FusedControls controlsFor(double lowDb = -0.61, double midDb = -0.83,
                          double highDb = 0.25, double presenceDb = 1.19,
                          double thresholdDb = -14.0, double exciter = 0.0,
                          double splitT = 0.0, double splitH = 1.0,
                          double volterraCorrection = 0.55,
                          double orbeAmount = 1.0) {
    FusedControls c;  // defaults del struct (NO neutro: ORBE 1.0, HOLOS 1.0, Harman 1...)
    c.spatial.amount = static_cast<float>(orbeAmount);
    c.spatial.azimuthDeg = 0.0f;
    c.spatial.distanceM = 0.35f;
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.amount = 0.5f;      // HOLOS
    c.field.phiAmount = 0.5f;   // Phi
    // field.omniAmount 1.0 / diffuse 0.85 / spread 1.2 / harmonics 0.002: defaults
    c.listenerRoom.rt60Sec = 0.34f;   // default
    c.listenerRoom.roomWet = 0.22f;   // default
    // roomSizeM 5.0 (default): el perfil no declara tamaño de sala
    c.transducer.correction = static_cast<float>(volterraCorrection);
    c.tonal.curve = 1;                // Harman 2018 (default)
    c.tonal.trimDb = 0.0f;
    c.tonal.lowDb = static_cast<float>(lowDb);
    c.tonal.midDb = static_cast<float>(midDb);
    c.tonal.highDb = static_cast<float>(highDb);
    c.tonal.presenceDb = static_cast<float>(presenceDb);
    c.dynamics.compThresholdDb = static_cast<float>(thresholdDb);
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compAttackMs = 5.0f;    // default = sonido 521
    c.dynamics.compReleaseMs = 100.0f; // default = sonido 521
    c.dynamics.exciter = static_cast<float>(exciter);
    c.split.transientAmount = static_cast<float>(splitT);
    c.split.tonalAmount = static_cast<float>(splitH);
    // cerebro AUTO/adapt 1.0, conservación 0.0 (apagada): defaults
    // Overrides por entorno (re-afinación 2112): el entorno GANA al CLI.
    applyEnvOverrides(c);
    c.clamp();
    return c;
}

// Lee 10 doubles opcionales desde argv[start...]; lo que falte queda en
// default de 2112. Orden: low mid high presence threshold exciter splitT splitH volterra orbe.
FusedControls controlsFromArgv(int argc, char** argv, int start) {
    double v[10] = {-0.61, -0.83, 0.25, 1.19, -14.0, 0.0, 0.0, 1.0, 0.55, 1.0};
    for (int i = 0; i < 10 && start + i < argc; ++i) v[i] = std::atof(argv[start + i]);
    return controlsFor(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9]);
}

struct ChainSetup {
    bool volterraKernel = false;
    std::string volterraDevice;
    bool hcrAvailable = false;
};

void setupChain(FusedChain& chain, bool engaged, ChainSetup& setup,
                const FusedControls& controls) {
    chain.prepare(gFs);
    chain.setRouteTag("RutaA");
    const std::string sofaDir = IVANNA_SOFA_ASSET_DIR;
    if (!sofaDir.empty()) chain.spatial().setSofaSearchDir(sofaDir);
    // Kernel Volterra medido (MOTO_G85_PZ1D, K=64, fs 48 kHz): contrato —
    // cargar con el motor apagado y restaurar después.
    const std::string ivk1 = IVANNA_IVK1_PATH;
    if (!ivk1.empty()) {
        std::ifstream in(ivk1, std::ios::binary);
        if (in) {
            std::vector<uint8_t> pkg((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
            chain.transducer().setVolterraEnabled(false);
            const auto st = chain.transducer().loadKernelPackage(pkg.data(), pkg.size());
            chain.transducer().setVolterraEnabled(true);
            setup.volterraKernel = chain.transducer().volterraHasEffectiveKernel();
            const char* dev = chain.transducer().volterraActiveKernelDeviceId();
            setup.volterraDevice = dev ? dev : "";
            std::cout << "volterra: pkg=" << pkg.size() << "B status="
                      << static_cast<int>(st)
                      << " kernel=" << (setup.volterraKernel ? "SI" : "NO")
                      << " device=" << setup.volterraDevice << "\n";
        } else {
            std::cout << "volterra: NO se pudo leer " << ivk1 << "\n";
        }
    }
    setup.hcrAvailable = chain.hcrAvailable();
    if (engaged) {
        chain.setControls(controls);
    } else {
        chain.setNeutral();
    }
}

void printTelemetry(const FusedChain& chain) {
    const FusedTelemetry t = chain.telemetry();
    const FusedChainStats s = chain.stats();
    std::cout << "telemetria: operadores_activos=" << chain.appliedOperatorCount()
              << " [";
    for (int i = 0; i < 7; ++i) std::cout << (t.active[i] ? "1" : "0");
    std::cout << "] tOmega_compiles=" << chain.tOmegaCompiles()
              << " tOmega_active=" << (chain.tOmegaActive() ? "SI" : "NO")
              << " hcr_armed=" << (chain.hcrArmed() ? "SI" : "NO")
              << " hcr_available=" << (chain.hcrAvailable() ? "SI" : "NO")
              << " total_blocks=" << s.totalBlocks << "\n";
    std::cout << "  bloques_activos_por_operador:";
    for (int i = 0; i < 7; ++i)
        std::cout << " " << FusedChain::operatorName(i) << "=" << s.activeBlocks[i];
    std::cout << "\n  spatial_width=" << t.spatialWidth
              << " guardian_widener=" << t.guardianWidener
              << " guardian_eq_db=" << t.guardianEqBoostDb
              << " guardian_spread=" << t.guardianSpread
              << " guardian_intensity=" << t.guardianIntensity << "\n";
}

// Procesa `frames` muestras de inL/inR por la cadena en bloques de 4096 y
// las acumula en outL/outR. Devuelve false si aparece NaN/Inf.
bool runBlocks(FusedChain& chain, const double* inL, const double* inR,
               std::size_t frames, std::vector<double>& outL,
               std::vector<double>& outR) {
    std::vector<double> bl(kBlockFrames), br(kBlockFrames);
    std::size_t pos = 0;
    while (pos < frames) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlockFrames, frames - pos));
        std::memcpy(bl.data(), inL + pos, sizeof(double) * n);
        std::memcpy(br.data(), inR + pos, sizeof(double) * n);
        chain.process(bl.data(), br.data(), n);
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) {
                std::cerr << "NaN/Inf en la salida, muestra " << (pos + i) << "\n";
                return false;
            }
        }
        outL.insert(outL.end(), bl.begin(), bl.begin() + n);
        outR.insert(outR.end(), br.begin(), br.begin() + n);
        pos += n;
    }
    return true;
}

bool runSilence(FusedChain& chain, std::size_t frames, std::vector<double>& outL,
                std::vector<double>& outR) {
    std::vector<double> z(frames, 0.0);
    return runBlocks(chain, z.data(), z.data(), frames, outL, outR);
}

int runNeutral() {
    ChainSetup setup;
    FusedChain chain;
    setupChain(chain, false, setup, controlsFor());
    const std::size_t n = static_cast<std::size_t>(gFs + 0.5);  // 1 s
    std::vector<double> l(n), r(n), lIn(n), rIn(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double s = 0.7071 * std::sin(2.0 * 3.141592653589793 * 1000.0 *
                                           static_cast<double>(i) / gFs);
        l[i] = r[i] = s;
    }
    lIn = l; rIn = r;
    std::vector<double> outL, outR;
    if (!runBlocks(chain, l.data(), r.data(), n, outL, outR)) return 1;
    bool exact = true;
    for (std::size_t i = 0; i < n; ++i)
        if (outL[i] != lIn[i] || outR[i] != rIn[i]) { exact = false; break; }
    std::cout << "neutral_bit_exact=" << (exact ? "SI" : "NO") << "\n";
    printTelemetry(chain);
    return exact ? 0 : 1;
}

int runSilence() {
    ChainSetup setup;
    FusedChain chain;
    setupChain(chain, true, setup, controlsFor());
    std::vector<double> outL, outR;
    // Pre-roll 1 s + 2 s de silencio medido (la salida del pre-roll se descarta).
    std::vector<double> preL, preR;
    if (!runSilence(chain, preRollFrames(), preL, preR)) return 1;
    if (!runSilence(chain, static_cast<std::size_t>(2.0 * gFs + 0.5), outL, outR)) return 1;
    double rmsDb, peakDb;
    stats(outL, outR, rmsDb, peakDb);
    std::cout << "silencio_enganchado: rms_dbfs=" << rmsDb << " peak_dbfs=" << peakDb << "\n";
    printTelemetry(chain);
    return 0;
}

int runFile(const std::string& inPath, const std::string& outPath,
            double offsetSec, double seconds, bool full,
            const FusedControls& controls) {
    int channels = 0, rate = 0;
    std::vector<double> inL, inR;
    if (!readWav(inPath, channels, rate, inL, inR)) return 1;
    if (rate != static_cast<int>(gFs + 0.5) || channels != 2) {
        std::cerr << "se esperaba WAV " << static_cast<int>(gFs + 0.5)
                  << " Hz estereo, llego " << rate << " Hz ch="
                  << channels << "\n";
        return 1;
    }
    const std::size_t totalFrames = inL.size();
    std::size_t from = 0, count = totalFrames;
    if (!full) {
        from = static_cast<std::size_t>(offsetSec * gFs);
        count = std::min<std::size_t>(static_cast<std::size_t>(seconds * gFs),
                                      totalFrames - std::min(from, totalFrames));
    }
    double inRms, inPeak;
    {
        std::vector<double> segL(inL.begin() + from, inL.begin() + from + count);
        std::vector<double> segR(inR.begin() + from, inR.begin() + from + count);
        stats(segL, segR, inRms, inPeak);
    }
    std::cout << "entrada: frames=" << totalFrames << " (" << totalFrames / gFs
              << " s) segmento_frames=" << count << " rms_dbfs=" << inRms
              << " peak_dbfs=" << inPeak << " tasa=" << gFs << " Hz\n";
    std::cout << "controles: low=" << controls.tonal.lowDb
              << " mid=" << controls.tonal.midDb
              << " high=" << controls.tonal.highDb
              << " presence=" << controls.tonal.presenceDb
              << " thr=" << controls.dynamics.compThresholdDb
              << " exciter=" << controls.dynamics.exciter
              << " splitT=" << controls.split.transientAmount
              << " splitH=" << controls.split.tonalAmount
              << " volterra=" << controls.transducer.correction
              << " orbe=" << controls.spatial.amount << "\n";

    ChainSetup setup;
    FusedChain chain;
    setupChain(chain, true, setup, controls);

    std::vector<double> outL, outR;
    // 1) Pre-roll de silencio (su salida se descarta).
    {
        std::vector<double> preL, preR;
        if (!runSilence(chain, preRollFrames(), preL, preR)) return 1;
    }
    // 2) Audio real.
    if (!runBlocks(chain, inL.data() + from, inR.data() + from, count, outL, outR))
        return 1;
    // 3) Cola: ceros hasta 0.5 s seguidos < -100 dBFS de pico (máx 5 s).
    {
        const double thresh = std::pow(10.0, -100.0 / 20.0);
        std::size_t quietRun = 0, flushed = 0;
        const std::size_t maxFlush = static_cast<std::size_t>(5.0 * gFs + 0.5);
        const std::size_t quietNeed = static_cast<std::size_t>(0.5 * gFs + 0.5);
        std::vector<double> z(kBlockFrames, 0.0);
        while (flushed < maxFlush) {
            const int n = static_cast<int>(std::min<std::size_t>(kBlockFrames, maxFlush - flushed));
            std::vector<double> fl, fr;
            if (!runBlocks(chain, z.data(), z.data(), n, fl, fr)) return 1;
            double pk = 0.0;
            for (int i = 0; i < n; ++i)
                pk = std::max(pk, std::max(std::fabs(fl[i]), std::fabs(fr[i])));
            outL.insert(outL.end(), fl.begin(), fl.end());
            outR.insert(outR.end(), fr.begin(), fr.end());
            flushed += n;
            if (pk < thresh) {
                quietRun += n;
                if (quietRun >= quietNeed) break;
            } else {
                quietRun = 0;
            }
        }
        std::cout << "cola_flush_muestras=" << flushed << " (" << flushed / gFs << " s)\n";
    }
    // 4) La salida del pre-roll ya se descartó (vectores preL/preR
    // separados): NO se borra nada de outL/outR. El erase() original
    // borraba los primeros 48000 frames del AUDIO REAL (bug de pre-roll
    // encontrado en el re-render 522); la salida empieza en el primer
    // compás, intacta.
    double outRms, outPeak;
    stats(outL, outR, outRms, outPeak);
    std::cout << "salida: frames=" << outL.size() << " (" << outL.size() / gFs
              << " s) rms_dbfs=" << outRms << " peak_dbfs=" << outPeak << "\n";
    printTelemetry(chain);

    long clamped = 0;
    if (!writeWav24(outPath, outL, outR, clamped, gFs)) return 1;
    std::cout << "escrito " << outPath << " muestras_clampeadas_24bit=" << clamped << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    // --rate <hz> opcional en cualquier posición (se extrae de argv antes
    // del dispatch por modo). Default 48000 = comportamiento 522/525.
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--rate") {
            const double r = std::atof(argv[i + 1]);
            if (!std::isfinite(r) || r < 8000.0 || r > 384000.0) {
                std::cerr << "--rate fuera de [8000, 384000]: " << argv[i + 1] << "\n";
                return 2;
            }
            gFs = r;
            std::cout << "tasa_render=" << gFs << " Hz\n";
            for (int j = i; j + 2 < argc; ++j) argv[j] = argv[j + 2];
            argc -= 2;
            break;
        }
    }
    if (argc < 2) {
        std::cerr << "uso: render_2112 [--rate <hz>] neutral|silence|excerpt <in> <out> <off_s> <seg> [low mid high presence threshold exciter splitT splitH volterra orbe]|full <in> <out> [low mid high presence threshold exciter splitT splitH volterra orbe]\n";
        return 2;
    }
    const std::string mode = argv[1];
    if (mode == "neutral") return runNeutral();
    if (mode == "silence") return runSilence();
    if (mode == "excerpt" && argc >= 6)
        return runFile(argv[2], argv[3], std::atof(argv[4]), std::atof(argv[5]),
                       false, controlsFromArgv(argc, argv, 6));
    if (mode == "full" && argc >= 4)
        return runFile(argv[2], argv[3], 0, 0, true,
                       controlsFromArgv(argc, argv, 4));
    std::cerr << "modo o argumentos invalidos\n";
    return 2;
}
