// test_sdrf_gate_probe.cpp — SONDA TEMPORAL (fix Grupo B 518, 2026-12-02).
//
// RONDA 2 — ablaciones. La ronda 1 (commit 3b0cea0) REFUTÓ la hipótesis
// SDRF: la puerta SÍ cierra (1 cierre, gateInVentana -125.4 dBFS bass /
// -113.2 dBFS hotmix) y SIN sala el residual SIGUE fallando
// (ivanna_sin_sala: bass -89.551, hotmix -83.328 dBFS; guarda -90).
// La cola es el SECO de la cadena completa (NEURO→ORBE→HOLOS→VOLTERRA→
// ARMONÍA→PULSO), no el SDRF: la salida en ventana es bit-idéntica con y
// sin SDRF. Esta ronda aísla QUÉ operador(es) producen la cola seca:
// cadena completa menos un operador (ablación), el upstream solo
// (NEURO+ORBE+HOLOS), el downstream solo (VOLTERRA+ARMONÍA+PULSO) y los
// pares neuro+holos y orbe+holos. Además la config ivanna imprime cada 4
// hops en la ventana (resolución fina de la caída).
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

// Neutraliza el operador `op` (0 NEURO .. 6 PULSO) en `c`, con las mismas
// asignaciones que FusedControls::setNeutral() para ese operador. PULSO
// (op 6) apaga solo la compresión (compRatio 1.0) y DEJA safety=1.0: el
// limiter es la última barrera y siempre está encendido (como en P1).
void neutralizeOp(FusedControls& c, int op) {
    switch (op) {
        case 0:  // NEURO·Ω (brain)
            c.brain.mode = 1;
            c.brain.adaptation = 0.0f;
            break;
        case 1:  // ORBE·Ω (spatial)
            c.spatial.amount = 0.0f;
            c.spatial.wfsSpread = 0.0f;
            c.spatial.width = 1.0f;
            c.spatial.hrtfWet = 0.0f;
            c.spatial.xtcEnabled = false;
            c.spatial.upmixEnabled = false;
            c.spatial.upmixImmersivity = 0.0f;
            c.spatial.auxEnabled = false;
            break;
        case 2:  // HOLOS·Ω (field)
            c.field.amount = 0.0f;
            c.field.phiAmount = 0.0f;
            c.field.omniAmount = 0.0f;
            break;
        case 3:  // SALA VIVA (listenerRoom)
            c.listenerRoom.roomWet = 0.0f;
            c.listenerRoom.hearingProfile = 0;
            c.listenerRoom.signatureRoom = 0;
            c.listenerRoom.modalPeakProminenceDb = 0.0f;
            for (int i = 0; i < 10; ++i) c.listenerRoom.roomCorrDb[i] = 0.0f;
            break;
        case 4:  // VOLTERRA·Ω (transducer)
            c.transducer.correction = 0.0f;
            c.transducer.temporalAmount = 0.0f;
            break;
        case 5:  // ARMONÍA (tonal)
            c.tonal.curve = 0;
            c.tonal.trimDb = 0.0f;
            c.tonal.lowDb = 0.0f;
            c.tonal.midDb = 0.0f;
            c.tonal.highDb = 0.0f;
            c.tonal.presenceDb = 0.0f;
            break;
        case 6:  // PULSO (dynamics): sin compresión, limiter ON.
            c.dynamics.punch = 0.0f;
            c.dynamics.width = 1.0f;
            c.dynamics.compRatio = 1.0f;
            c.dynamics.exciter = 0.0f;
            c.dynamics.voice = 0.0f;
            c.dynamics.upmixImmersivity = 0.0f;
            c.dynamics.safety = 1.0f;
            break;
        default:
            break;
    }
    c.clamp();
}

// IVANNA completa menos el operador `op`.
FusedControls ablationControls(int op) {
    FusedControls c = engagedControls();
    neutralizeOp(c, op);
    return c;
}

// IVANNA completa menos los operadores de `ops` (lista terminada en -1).
FusedControls minusControls(const int* ops) {
    FusedControls c = engagedControls();
    for (int i = 0; ops[i] >= 0; ++i) neutralizeOp(c, ops[i]);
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
    std::printf("[PROBE] ===== caso %s (RONDA 2: ablaciones) =====\n",
                caseId.c_str());
    const ProbeResult ivanna = runProbe(caseId, engagedControls(), "ivanna", true);
    const ProbeResult sNeuro = runProbe(caseId, ablationControls(0), "sin_neuro", false);
    const ProbeResult sOrbe = runProbe(caseId, ablationControls(1), "sin_orbe", false);
    const ProbeResult sHolos = runProbe(caseId, ablationControls(2), "sin_holos", false);
    const ProbeResult sSala = runProbe(caseId, ablationControls(3), "sin_sala", false);
    const ProbeResult sVolt = runProbe(caseId, ablationControls(4), "sin_volterra", false);
    const ProbeResult sArm = runProbe(caseId, ablationControls(5), "sin_armonia", false);
    const ProbeResult sPulso = runProbe(caseId, ablationControls(6), "sin_pulso", false);
    // Upstream solo (NEURO+ORBE+HOLOS): sin sala, volterra, armonía, pulso.
    const int upOps[] = {3, 4, 5, 6, -1};
    const ProbeResult upstream = runProbe(caseId, minusControls(upOps), "upstream", false);
    // Downstream solo (VOLTERRA+ARMONÍA+PULSO): sin neuro, orbe, holos, sala.
    const int downOps[] = {0, 1, 2, 3, -1};
    const ProbeResult downstream = runProbe(caseId, minusControls(downOps), "downstream", false);
    // Pares: neuro+holos y orbe+holos (sin orbe / sin neuro, sin sala/downstream).
    const int nhOps[] = {1, 3, 4, 5, 6, -1};
    const ProbeResult neuroHolos = runProbe(caseId, minusControls(nhOps), "neuro+holos", false);
    const int ohOps[] = {0, 3, 4, 5, 6, -1};
    const ProbeResult orbeHolos = runProbe(caseId, minusControls(ohOps), "orbe+holos", false);
    std::printf(
        "[PROBE] %s ABLACIONES residuales: ivanna=%.3f sin_neuro=%.3f "
        "sin_orbe=%.3f sin_holos=%.3f sin_sala=%.3f sin_volterra=%.3f "
        "sin_armonia=%.3f sin_pulso=%.3f upstream=%.3f downstream=%.3f "
        "neuro+holos=%.3f orbe+holos=%.3f (guarda -90 dBFS)\n",
        caseId.c_str(), ivanna.residualDb, sNeuro.residualDb,
        sOrbe.residualDb, sHolos.residualDb, sSala.residualDb,
        sVolt.residualDb, sArm.residualDb, sPulso.residualDb,
        upstream.residualDb, downstream.residualDb, neuroHolos.residualDb,
        orbeHolos.residualDb);
}

}  // namespace

TEST(SdrfGateProbe, Bass) {
    probeCase("bass_01");
    FAIL() << "SONDA-DIAGNOSTICO R2: este test falla a proposito para que "
              "CTest (--output-on-failure) publique sus mediciones en "
              "ctest_last.log; se revierte entero con el fix.";
}

TEST(SdrfGateProbe, HotMix) {
    probeCase("hotmix_01");
    FAIL() << "SONDA-DIAGNOSTICO R2: este test falla a proposito para que "
              "CTest (--output-on-failure) publique sus mediciones en "
              "ctest_last.log; se revierte entero con el fix.";
}
