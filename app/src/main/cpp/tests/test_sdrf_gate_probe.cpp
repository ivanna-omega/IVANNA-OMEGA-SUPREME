// test_sdrf_gate_probe.cpp — SONDA TEMPORAL (fix Grupo B 518, 2026-12-02).
//
// RONDA 3 — sub-ablaciones de ARMONÍA. La ronda 2 (commit e30aebaf)
// aisló el culpable: ARMONÍA. Quitarla sola arregla ambos casos con
// margen enorme (hotmix -83.979 → -125.287; bass -88.821 → -138.759);
// el upstream solo (NEURO+ORBE+HOLOS) pasa (-130.375 / -143.299) y el
// downstream solo pasa (-96.992 / -99.866); sin_neuro EMPEORA (-80.685 /
// -86.159: NEURO ayuda, NO es el culpable); sin_volterra es idéntico
// (VOLTERRA no aporta nada). La cola es un ringing resonante ~20-30 Hz
// no monótono que cae ~60 dB en ~100 ms.
//
// ARMONÍA tiene 3 sub-procesos en serie (fused_tonal.cpp):
//   1. Psychoacoustics (si loudnessComp) — envolventes IIR.
//   2. EvolutionaryEQ (si curve != 0) — FIR de 256 taps = 5.33 ms
//      (demasiado corto para explicar una cola de ~100 ms).
//   3. RoomCorrectionEq, 10 biquads peaking RBJ (31.5 Hz…16 kHz, Q=1.41)
//      — el biquad de 31.5 Hz con +2 dB (lowDb) tiene polo r=0.9987,
//      ~60 dB de caída en ~110 ms y ringing a 31.5 Hz: candidato
//      principal por cálculo. Esta ronda lo confirma o refuta:
//   ivanna, armonia_solo_evo, armonia_solo_roomeq, armonia_sin_psycho.
//
// El test FALLA A PROPÓSITO (ver FAIL() al final): la CI corre ctest con
// --output-on-failure, así que solo un test que falla publica su stdout en
// ctest_last.log. Es diagnóstico temporal: se revierte entero con el fix
// (junto con los accesores de la puerta en sdrf_diffuse_field.hpp y
// fused_listener_room.hpp). NO toca ningún test existente ni ninguna guarda.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
// Núcleo de medición del banco adversarial (proyecto CTest independiente
// tests/adversarial; se compila su .cpp en este target, ver CMakeLists).
#include "../../../../../tests/adversarial/src/adversarial_core.hpp"

using namespace ivanna::fused;
using namespace adv;

namespace {

constexpr double kFs = 48000.0;
constexpr int kHop = 128;  // hop del motor (muestras)

double toDbfs(double v) {
    return 20.0 * std::log10(std::max(v, 1e-300));
}

// IVANNA completa: mismos valores que test_fused_chain::engagedControls()
// y que test_p1_adversarial_matrix::engagedControls().
FusedControls engagedControls() {
    FusedControls c;
    c.spatial.amount = 1.0f;
    c.spatial.azimuthDeg = 30.0f;
    c.spatial.distanceM = 1.0f;
    c.spatial.hrtfWet = 0.5f;
    c.field.amount = 0.5f;
    c.field.omniAmount = 0.5f;
    c.field.phiAmount = 0.5f;
    c.listenerRoom.roomWet = 0.22f;
    c.transducer.correction = 1.0f;
    c.tonal.curve = 1;
    c.tonal.lowDb = 2.0f;
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compThresholdDb = -12.0f;
    c.dynamics.safety = 1.0f;
    c.brain.mode = 0;  // AUTO
    c.brain.adaptation = 1.0f;
    c.clamp();
    return c;
}

// Variante tonal sobre la config ivanna: fija curve, lowDb y loudnessComp
// (el resto de ARMONÍA queda como en engagedControls: mid/high/presence/
// trim en 0, amount 1.0).
FusedControls tonalVariant(int curve, float lowDb, bool loudnessComp) {
    FusedControls c = engagedControls();
    c.tonal.curve = curve;
    c.tonal.lowDb = lowDb;
    c.tonal.midDb = 0.0f;
    c.tonal.highDb = 0.0f;
    c.tonal.presenceDb = 0.0f;
    c.tonal.trimDb = 0.0f;
    c.tonal.loudnessComp = loudnessComp;
    c.clamp();
    return c;
}

// Inicio de la ventana de silencio residual: misma definición que
// measure() (adversarial_core.cpp §6): last+4800, donde last es la
// última muestra de la referencia por encima de -90 dBFS.
size_t residualWindowStart(const Signal& ref) {
    const double th90 = std::pow(10.0, -90.0 / 20.0);
    const size_t n = ref.frames();
    long last = -1;
    for (long i = static_cast<long>(n) - 1; i >= 0; --i) {
        const size_t k = static_cast<size_t>(i);
        if (std::fabs(ref.l[k]) > th90 || std::fabs(ref.r[k]) > th90) {
            last = i;
            break;
        }
    }
    if (last < 0) return n;
    return std::min(n, static_cast<size_t>(last) + 4800);
}

double rmsRange(const std::vector<double>& x, size_t a, size_t b) {
    if (b <= a) return 0.0;
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += x[i] * x[i];
    return std::sqrt(s / static_cast<double>(b - a));
}

struct ProbeResult {
    double residualDb = -300.0;
    double gateInPeakMaxDb = -300.0;
    double gateInPeakWindowDb = -300.0;
    std::uint64_t closedCount = 0;
    double firstCloseTimeS = -1.0;
    double storedEnergyEndDb = -300.0;
    double gateGainEnd = 1.0;
};

ProbeResult runProbe(const std::string& caseId, const FusedControls& c,
                     const char* label, bool fine) {
    GenOptions opt;
    opt.seed = 0;
    opt.variant = Variant::Mono;
    const Signal ref = generate_case(caseId, opt);
    const size_t n = ref.frames();
    const size_t winStart = residualWindowStart(ref);
    // Resumen denso desde 2 s antes de la ventana (la cola es lo que
    // importa); antes, un resumen cada 1 s. Con fine, cada 4 hops en
    // la zona densa (resolución ~10.7 ms de la caída).
    const size_t denseStart = (winStart > 96000) ? winStart - 96000 : 0;

    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    std::vector<double> l = ref.l, r = ref.r;

    ProbeResult res;
    std::uint64_t prevClosed = 0;
    const size_t nHops = (n + kHop - 1) / kHop;
    for (size_t hop = 0; hop < nHops; ++hop) {
        const size_t off = hop * static_cast<size_t>(kHop);
        const int chunk = static_cast<int>(std::min<size_t>(kHop, n - off));
        chain.process(l.data() + off, r.data() + off, chunk);
        FusedListenerRoom& room = chain.listenerRoom();
        const double inPeak = room.sdrfGateInputPeakHop();
        const double inPeakDb = toDbfs(inPeak);
        const double g = room.sdrfGateGain();
        const bool armed = room.sdrfGateArmed();
        const int silT = room.sdrfGateSilenceTimer();
        const std::uint64_t closed = room.sdrfGateClosedCount();
        const double storedE = room.sdrfStoredEnergy();
        double hopRms = 0.0, hopPeak = 0.0;
        for (int i = 0; i < chunk; ++i) {
            const double a = l[off + static_cast<size_t>(i)];
            const double b = r[off + static_cast<size_t>(i)];
            hopRms += a * a + b * b;
            hopPeak = std::max(hopPeak, std::max(std::fabs(a), std::fabs(b)));
        }
        hopRms = std::sqrt(hopRms / (2.0 * static_cast<double>(chunk)));
        const double t = static_cast<double>(off) / kFs;
        const bool inWindow = off >= winStart;
        if (inWindow) {
            res.gateInPeakWindowDb = std::max(res.gateInPeakWindowDb, inPeakDb);
        }
        res.gateInPeakMaxDb = std::max(res.gateInPeakMaxDb, inPeakDb);
        if (closed > prevClosed) {
            std::printf(
                "[PROBE] %s/%s CIERRE-PUERTA #%llu t=%.3fs hop=%zu gateIn=%.1f "
                "dBFS storedE=%.1f dB\n",
                caseId.c_str(), label, static_cast<unsigned long long>(closed),
                t, hop, inPeakDb, 10.0 * std::log10(std::max(storedE, 1e-300)));
            if (res.firstCloseTimeS < 0.0) res.firstCloseTimeS = t;
            prevClosed = closed;
        }
        const bool dense = off >= denseStart;
        const size_t period = dense ? (fine ? 4 : 48) : 384;
        if (hop % period == 0 || hop + 1 == nHops) {
            std::printf(
                "[PROBE] %s/%s t=%.3fs hop=%zu gateIn=%.1f dBFS gate=%.3f "
                "armed=%d silT=%d closed=%llu storedE=%.1f dB "
                "outRMS=%.1f dBFS outPk=%.1f dBFS%s\n",
                caseId.c_str(), label, t, hop, inPeakDb, g, armed ? 1 : 0,
                silT, static_cast<unsigned long long>(closed),
                10.0 * std::log10(std::max(storedE, 1e-300)), toDbfs(hopRms),
                toDbfs(hopPeak), inWindow ? " VENTANA" : "");
        }
    }
    const double resDb = toDbfs(
        std::max(rmsRange(l, winStart, n), rmsRange(r, winStart, n)));
    res.residualDb = resDb;
    res.closedCount = prevClosed;
    res.storedEnergyEndDb =
        10.0 * std::log10(std::max(chain.listenerRoom().sdrfStoredEnergy(), 1e-300));
    res.gateGainEnd = chain.listenerRoom().sdrfGateGain();
    // Cross-check con measure() (misma métrica que el test P1).
    Signal dut;
    dut.channels = 2;
    dut.sampleRate = kFs;
    dut.l = l;
    dut.r = r;
    MeasureOptions mopt;
    mopt.freq_hz = (caseId == "bass_01") ? 20.0 : 1000.0;
    mopt.case_id = caseId;
    const MeasureReport rep = measure(ref, dut, Thresholds{}, mopt);
    const MetricResult* sil = rep.find("residual_silence_dbfs");
    std::printf(
        "[PROBE] %s/%s RESUMEN residual=%.3f dBFS (measure: %s) "
        "gateInMax=%.1f gateInVentana=%.1f cierres=%llu primerCierre=%.3fs "
        "storedEfin=%.1f dB gateFin=%.3f\n",
        caseId.c_str(), label, resDb,
        (sil != nullptr) ? std::to_string(sil->value).c_str() : "n/a",
        res.gateInPeakMaxDb, res.gateInPeakWindowDb,
        static_cast<unsigned long long>(res.closedCount), res.firstCloseTimeS,
        res.storedEnergyEndDb, res.gateGainEnd);
    return res;
}

void probeCase(const std::string& caseId) {
    std::printf("[PROBE] ===== caso %s (RONDA 3: sub-ARMONIA) =====\n",
                caseId.c_str());
    const ProbeResult ivanna = runProbe(caseId, engagedControls(), "ivanna", true);
    // Solo EvoEQ (curve=1, sin lowDb, sin psico).
    const ProbeResult soloEvo =
        runProbe(caseId, tonalVariant(1, 0.0f, false), "armonia_solo_evo", false);
    // Solo RoomCorrectionEq (curve=0, lowDb=+2.0, sin psico).
    const ProbeResult soloRoom =
        runProbe(caseId, tonalVariant(0, 2.0f, false), "armonia_solo_roomeq", false);
    // EvoEQ + RoomEq, sin psico.
    const ProbeResult sinPsycho =
        runProbe(caseId, tonalVariant(1, 2.0f, false), "armonia_sin_psycho", false);
    std::printf(
        "[PROBE] %s SUB-ARMONIA residuales: ivanna=%.3f solo_evo=%.3f "
        "solo_roomeq=%.3f sin_psycho=%.3f (guarda -90 dBFS)\n",
        caseId.c_str(), ivanna.residualDb, soloEvo.residualDb,
        soloRoom.residualDb, sinPsycho.residualDb);
}

}  // namespace

TEST(SdrfGateProbe, Bass) {
    probeCase("bass_01");
    FAIL() << "SONDA-DIAGNOSTICO R3: este test falla a proposito para que "
              "CTest (--output-on-failure) publique sus mediciones en "
              "ctest_last.log; se revierte entero con el fix.";
}

TEST(SdrfGateProbe, HotMix) {
    probeCase("hotmix_01");
    FAIL() << "SONDA-DIAGNOSTICO R3: este test falla a proposito para que "
              "CTest (--output-on-failure) publique sus mediciones en "
              "ctest_last.log; se revierte entero con el fix.";
}
