// test_sdrf_gate_probe.cpp — SONDA TEMPORAL (fix Grupo B 518, 2026-12-02).
//
// Qué mide: qué está alimentando la puerta de silencio SDRF en la cadena
// completa, con evidencia. La puerta cierra solo si su entrada (el seco que
// alimenta SALA VIVA, salida de NEURO→ORBE→HOLOS) se mantiene por debajo
// de -80 dBFS (pico) 5 ms seguidos TRAS 100 ms de entrada sostenida
// (armado). P1AdversarialMatrix.Bass (-88.82 dBFS) y HotMix (-83.98 dBFS)
// fallan la guarda de silencio residual (-90 dBFS) solo en la config
// `ivanna`; la cola solo puede venir del SDRF (única memoria larga), así
// que la pregunta es si la puerta cierra, cuándo, y con qué entrada.
//
// Por hop (128 muestras) registra: pico de entrada a la puerta
// (sdrfGateInputPeakHop), ganancia de puerta, armado, temporizador de
// silencio, cierres acumulados y energía almacenada; y el RMS/pico de la
// salida de la cadena. Al final, el residual en la ventana P1 (misma
// definición que measure(): RMS desde last+4800 hasta el fin) y el
// cross-check con measure().
//
// Configs por caso (bass_01, hotmix_01):
//   ivanna           — cadena completa (la que falla)
//   op_sala_viva     — SALA VIVA sola (+ limiter)
//   ivanna_sin_sala  — ivanna con roomWet=0 (la cola seca D(t) sin SDRF)
//   sala+neuro       — SALA VIVA + NEURO
//   sala+holos       — SALA VIVA + HOLOS
//   sala+orbe        — SALA VIVA + ORBE
//
// El test FALLA A PROPÓSITO (ver FAIL() al final): la CI corre ctest con
// --output-on-failure, así que solo un test que falla publica su stdout en
// ctest_last.log. Sin el fallo, las mediciones serían invisibles. Es
// diagnóstico temporal: se revierte entero con el fix (junto con los
// accesores de la puerta en sdrf_diffuse_field.hpp y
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

// Solo el operador `op` activo (0 NEURO .. 6 PULSO); el resto neutro.
// Copia de test_p1_adversarial_matrix::operatorOnlyControls().
FusedControls operatorOnlyControls(int op) {
    FusedControls c;
    c.setNeutral();
    switch (op) {
        case 0:  // NEURO·Ω (brain)
            c.brain.mode = 0;
            c.brain.adaptation = 1.0f;
            break;
        case 1:  // ORBE·Ω (spatial)
            c.spatial.amount = 1.0f;
            c.spatial.azimuthDeg = 30.0f;
            c.spatial.distanceM = 1.0f;
            c.spatial.hrtfWet = 0.5f;
            break;
        case 2:  // HOLOS·Ω (field)
            c.field.amount = 0.5f;
            c.field.omniAmount = 0.5f;
            c.field.phiAmount = 0.5f;
            break;
        case 3:  // SALA VIVA (listenerRoom)
            c.listenerRoom.roomWet = 0.22f;
            break;
        case 4:  // VOLTERRA·Ω (transducer)
            c.transducer.correction = 1.0f;
            break;
        case 5:  // ARMONÍA (tonal)
            c.tonal.curve = 1;
            c.tonal.lowDb = 2.0f;
            break;
        case 6:  // PULSO (dynamics)
            c.dynamics.compRatio = 2.0f;
            c.dynamics.compThresholdDb = -12.0f;
            break;
        default:
            break;
    }
    c.dynamics.safety = 1.0f;  // limiter siempre activo (ver P1)
    c.clamp();
    return c;
}

// SALA VIVA + operador `op` (0 NEURO, 1 ORBE, 2 HOLOS).
FusedControls salaPlusControls(int op) {
    FusedControls c = operatorOnlyControls(op);
    c.listenerRoom.roomWet = 0.22f;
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
                     const char* label) {
    GenOptions opt;
    opt.seed = 0;
    opt.variant = Variant::Mono;
    const Signal ref = generate_case(caseId, opt);
    const size_t n = ref.frames();
    const size_t winStart = residualWindowStart(ref);
    // Resumen denso desde 2 s antes de la ventana (la cola es lo que
    // importa); antes, un resumen cada 1 s.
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
        const size_t period = dense ? 48 : 384;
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
    std::printf("[PROBE] ===== caso %s =====\n", caseId.c_str());
    const ProbeResult ivanna = runProbe(caseId, engagedControls(), "ivanna");
    const ProbeResult sala = runProbe(caseId, operatorOnlyControls(3), "op_sala_viva");
    FusedControls noRoom = engagedControls();
    noRoom.listenerRoom.roomWet = 0.0f;
    noRoom.clamp();
    const ProbeResult dry = runProbe(caseId, noRoom, "ivanna_sin_sala");
    const ProbeResult sn = runProbe(caseId, salaPlusControls(0), "sala+neuro");
    const ProbeResult sh = runProbe(caseId, salaPlusControls(2), "sala+holos");
    const ProbeResult so = runProbe(caseId, salaPlusControls(1), "sala+orbe");
    std::printf(
        "[PROBE] %s COMPARACION residuales: ivanna=%.3f sala=%.3f "
        "sin_sala=%.3f sala+neuro=%.3f sala+holos=%.3f sala+orbe=%.3f "
        "(guarda -90 dBFS)\n",
        caseId.c_str(), ivanna.residualDb, sala.residualDb, dry.residualDb,
        sn.residualDb, sh.residualDb, so.residualDb);
    std::printf(
        "[PROBE] %s COMPARACION cierres: ivanna=%llu sala=%llu "
        "sala+neuro=%llu sala+holos=%llu sala+orbe=%llu "
        "(gateInVentana ivanna=%.1f dBFS, umbral -80)\n",
        caseId.c_str(),
        static_cast<unsigned long long>(ivanna.closedCount),
        static_cast<unsigned long long>(sala.closedCount),
        static_cast<unsigned long long>(sn.closedCount),
        static_cast<unsigned long long>(sh.closedCount),
        static_cast<unsigned long long>(so.closedCount),
        ivanna.gateInPeakWindowDb);
}

}  // namespace

TEST(SdrfGateProbe, Bass) {
    probeCase("bass_01");
    FAIL() << "SONDA-DIAGNOSTICO: este test falla a proposito para que CTest "
              "(--output-on-failure) publique sus mediciones en "
              "ctest_last.log; se revierte entero con el fix.";
}

TEST(SdrfGateProbe, HotMix) {
    probeCase("hotmix_01");
    FAIL() << "SONDA-DIAGNOSTICO: este test falla a proposito para que CTest "
              "(--output-on-failure) publique sus mediciones en "
              "ctest_last.log; se revierte entero con el fix.";
}
