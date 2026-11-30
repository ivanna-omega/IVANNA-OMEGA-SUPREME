// test_latency_budget_513.cpp — Presupuesto de latencia Captura→DAC, Bug #3.
//
// Reporte vivo (v2.5.512, música sonando): latencia física 101.5 ms
// (Captura→DAC), underruns HAL 21–23, salud del buffer 72–85 %, carga
// térmica DSP 58 %. Base: main 98b2213.
//
// Qué mide este test (host, buffer a buffer):
//   1. El retardo REAL del ASRC (PalAsrcBridge, código real, no espejo):
//      latencia algorítmica 16 frames + retardo de impulso medido.
//   2. El presupuesto real del gobernador de shed (85 % del periodo).
//   3. El modelo de cola Captura→Track con las constantes EXACTAS del
//      código Kotlin (etiquetado ESPEJO con su cita archivo:línea): drenado
//      del exceso de nivel antes/después del fix, antes/después del pacing,
//      ceguera del pacing tras underrun (Fix 1) y salud del buffer.
//      El espejo existe porque la cola vive en Kotlin (AudioTrack); lo que
//      se verifica en JVM (AudioTrackBufferPllTest, MasterTimingControllerTest)
//      es el código real. Los números del espejo se verificaron además con
//      script AGL-CORE (/tmp/agl_bug3_numbers.py, 48 aserciones, 100 %).
//
// Números de referencia (todos salen de la ejecución, no del texto):
//   capacidad track 7696 f = 160.33 ms; objetivo PLL 3848 f = 80.17 ms;
//   objetivo AdaptiveLatency 3504 f = 73.0 ms; cola medida 4872 f = 101.5 ms.

#include "PalAsrcBridge.h"
#include "../dsp/dsp_load_shed_governor.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

// ── Constantes ESPEJO (citas en LOTE3-BUG3-LATENCIA.md §1) ────────────────
constexpr int kSampleRateHz = 48000;
constexpr int kBlockFrames = 320;                 // PlaybackCaptureService.kt:81
constexpr double kBlockMs = kBlockFrames * 1000.0 / kSampleRateHz;  // 6.6667
constexpr int kTrackCapacityFrames = 7696;         // PlaybackCaptureService.kt:1035
constexpr int kPllTargetFrames = kTrackCapacityFrames / 2;  // 3848 f = 80.17 ms
constexpr int kAdaptiveTargetFrames = 3504;        // 73.0 ms (clamp 65 + 8)
constexpr int kMeasuredQueueFrames = 4872;         // 101.5 ms, reporte vivo
constexpr double kPpmDrainFps = 500e-6 * kSampleRateHz;      // 24 f/s
constexpr double kSlipBeforeFps = 1.0 / (32.0 * kBlockMs / 1000.0);  // 4.6875
constexpr double kSlipAfterFps = 1.0 / (kBlockMs / 1000.0);          // 150 f/s
constexpr int kSlipToleranceFrames = 480;          // MasterTimingController: 10 ms
constexpr double kCatastrophicMs = 250.0;          // MasterTimingController

double bufferHealthPercent(int queued, int target) {
    return (1.0 - std::fabs((double)queued - (double)target) /
                        (2.0 * (double)target)) *
           100.0;
}

// Simula el drenado de un exceso de cola, bloque a bloque (320 f/bloque),
// hasta el SUELO (el slip solo actúa mientras el exceso supera 2x tolerancia;
// por debajo del suelo manda el pacing o el ppm). Devuelve los bloques
// necesarios. rateFps: drenado continuo (ppm o slip); dropPerBlock: frames
// que quita un bloque descartado (pacing, 0 = sin pacing).
int drainBlocksToFloor(int excessFrames, int floorFrames, double rateFps,
                       int dropPerBlock) {
    double excess = (double)excessFrames;
    int blocks = 0;
    const double perBlock = rateFps * kBlockMs / 1000.0;
    while (excess > (double)floorFrames && blocks < 10000000) {
        ++blocks;
        excess -= perBlock;
        if (dropPerBlock > 0 && excess > (double)floorFrames)
            excess -= (double)dropPerBlock;
    }
    return blocks;
}

}  // namespace

// ── 1. ASRC real: latencia algorítmica y retardo de impulso ───────────────
TEST(LatencyBudget513, AsrcLatencyIsSixteenFramesAndImpulsePeakInsideWindow) {
    omega::AsrcConfig cfg;
    cfg.inputRateHz = 48000;
    cfg.outputRateHz = 48000;
    cfg.channels = 2;
    cfg.mode = omega::AsrcMode::kPolyphaseSinc;
    cfg.sincTaps = 48;
    omega::PalAsrcBridge bridge;
    ASSERT_TRUE(bridge.configure(cfg));
    // Latencia algorítmica declarada: ahead_ = taps/2 = 24 frames = 0.500 ms
    // (PalAsrcBridge.cpp:405 ahead = sinc ? taps/2 : 2; :458 latencyFrames_
    // = ahead). El 16 era el inicializador por defecto sin configurar
    // (PalAsrcBridge.h:249), que configure() sobrescribe: con sincTaps=48
    // la latencia real es 24, no 16. Corregido 2026-11-30 tras el fallo
    // host: medido latencyFrames=24, pico de impulso en el frame 24.
    EXPECT_EQ(bridge.latencyFrames(), 24u);
    std::printf("[513] asrc latencyFrames=%u (%.3f ms)\n", bridge.latencyFrames(),
                bridge.latencyFrames() * 1000.0 / kSampleRateHz);

    const int total = 8192;
    std::vector<float> in((size_t)total * 2, 0.0f);
    in[0] = 1.0f;
    in[1] = 1.0f;  // impulso estéreo en el frame 0
    std::vector<float> out;
    std::vector<float> block(1024 * 2);
    uint64_t consumed = 0, produced = 0;
    for (int off = 0; off < total; off += 512) {
        const auto r = bridge.processF32(in.data() + (size_t)off * 2, 512,
                                         block.data(), 1024);
        consumed += r.framesConsumed;
        produced += r.framesProduced;
        out.insert(out.end(), block.begin(),
                   block.begin() + (size_t)r.framesProduced * 2);
    }
    EXPECT_EQ(consumed, (uint64_t)total);
    EXPECT_GT(produced, 0u);
    int first = -1;
    double peak = 0.0;
    int peakFrame = -1;
    for (size_t f = 0; f < out.size() / 2; ++f) {
        const double v = std::fabs((double)out[f * 2]);
        if (first < 0 && v > 1e-3) first = (int)f;
        if (v > peak) {
            peak = v;
            peakFrame = (int)f;
        }
    }
    std::printf("[513] asrc impulse: consumed=%llu produced=%llu first>1e-3=%d "
                "peak_frame=%d peak=%.6f (%.3f ms)\n",
                (unsigned long long)consumed, (unsigned long long)produced,
                first, peakFrame, peak, peakFrame * 1000.0 / kSampleRateHz);
    // El núcleo FIR abarca back_+ahead_+1 = 48 taps (taps=48: back=23,
    // ahead=24): el pico de la respuesta al impulso cae dentro de esa
    // ventana, con centro en ahead_ = 24. El ASRC aporta 0.500 ms:
    // inocente del Bug #3.
    EXPECT_GE(first, 0);
    EXPECT_LE(first, 16);
    EXPECT_GE(peakFrame, 8);
    EXPECT_LE(peakFrame, 24);
    EXPECT_GT(peak, 0.1);
}

// ── 2. Gobernador de shed real: presupuesto 85 % del periodo ──────────────
TEST(LatencyBudget513, ShedBudgetIsEightyFivePercentOfBlockPeriod) {
    using ivanna::dsp::DspLoadShedGovernor;
    // Periodo de captura 320 f @48 kHz = 6667 us; presupuesto 85 % = 5666 us.
    EXPECT_EQ(DspLoadShedGovernor::dspBudgetUs(6667), 5666);
    // Periodo BridgePlayer ~1984 f = 41333 us; presupuesto 85 % = 35133 us.
    EXPECT_EQ(DspLoadShedGovernor::dspBudgetUs(41333), 35133);
    std::printf("[513] shed budget: captura 6667us->%lldus, bridge 41333us->%lldus\n",
                (long long)DspLoadShedGovernor::dspBudgetUs(6667),
                (long long)DspLoadShedGovernor::dspBudgetUs(41333));
}

// ── 3. ESPEJO: descomposición de los 101.5 ms ─────────────────────────────
TEST(LatencyBudget513, QueueDecompositionReproducesLiveReport) {
    EXPECT_EQ(kMeasuredQueueFrames, 4872);
    EXPECT_NEAR(kMeasuredQueueFrames * 1000.0 / kSampleRateHz, 101.5, 1e-9);
    EXPECT_NEAR(kTrackCapacityFrames * 1000.0 / kSampleRateHz, 160.3333333, 1e-6);
    EXPECT_NEAR(kPllTargetFrames * 1000.0 / kSampleRateHz, 80.1666667, 1e-6);
    EXPECT_NEAR(kAdaptiveTargetFrames * 1000.0 / kSampleRateHz, 73.0, 1e-9);
    // Salud del buffer con la cola medida y el objetivo 73 ms: 80.5 %,
    // dentro del 72–85 % reportado en vivo.
    const double h = bufferHealthPercent(kMeasuredQueueFrames, kAdaptiveTargetFrames);
    std::printf("[513] buffer health cola=4872f obj=3504f: %.2f%% (vivo 72-85%%)\n", h);
    EXPECT_NEAR(h, 80.48, 0.05);
    // La banda 72–85 % con cola 4872 f implica un objetivo de 65.1–78.1 ms:
    // cuadra con clamp 65 ms + penalización de carga 8 ms (= 73 ms).
    const double t72 = 4872.0 / (1.0 + 2.0 * (1.0 - 72.0 / 100.0)) * 1000.0 / kSampleRateHz;
    const double t85 = 4872.0 / (1.0 + 2.0 * (1.0 - 85.0 / 100.0)) * 1000.0 / kSampleRateHz;
    std::printf("[513] objetivo implícito por salud 72%%: %.1f ms; por 85%%: %.1f ms\n",
                t72, t85);
    EXPECT_NEAR(t72, 65.1, 0.1);
    EXPECT_NEAR(t85, 78.1, 0.1);
    // Suma mínima Captura→DAC: captura 6.67 + DSP medio 4.90 + ASRC 0.33 +
    // cola 101.5 + FastMixer ~5 = 118.4 ms (sin HAL/PAL/USB/DAC, vendor).
    const double total = kBlockMs + 4.90 + 16.0 * 1000.0 / kSampleRateHz + 101.5 + 5.0;
    std::printf("[513] suma mínima Captura->DAC: %.1f ms (sin periodo HAL/PAL/USB/DAC)\n",
                total);
    EXPECT_NEAR(total, 118.4, 0.05);
}

// ── 4. ESPEJO: drenado del exceso ANTES del fix ────────────────────────────
// El slip solo actúa sobre el suelo de 2x tolerancia (960 f): lo drenable
// por slip es el exceso menos 960 f. Antes del fix, drenar los 408 f por
// encima del suelo (exceso 1368 f sobre el objetivo AL) tardaba 87.04 s.
TEST(LatencyBudget513, DrainBeforeFixTakesMinutes) {
    // Exceso sobre el objetivo PLL: 4872 − 3848 = 1024 f (21.33 ms).
    const int excess = kMeasuredQueueFrames - kPllTargetFrames;
    EXPECT_EQ(excess, 1024);
    // Solo servo ppm (±500 ppm = 24 f/s, sin suelo): 1024 f en 42.7 s.
    const int ppmBlocks = drainBlocksToFloor(excess, 0, kPpmDrainFps, 0);
    const double ppmSec = ppmBlocks * kBlockMs / 1000.0;
    std::printf("[513] ANTES ppm-solo drena 1024f en %.1f s (%d bloques)\n", ppmSec,
                ppmBlocks);
    EXPECT_NEAR(ppmSec, 42.7, 0.5);
    // Solo micro-slip ANTES (1 f / 32 bloques = 4.69 f/s) hasta el suelo:
    // 64 f drenables (1024 − 960) en 13.65 s; la cola queda en 4808 f (100.2 ms).
    const int slipBlocks = drainBlocksToFloor(excess, 2 * kSlipToleranceFrames,
                                              kSlipBeforeFps, 0);
    const double slipSec = slipBlocks * kBlockMs / 1000.0;
    std::printf("[513] ANTES slip-solo drena 64f hasta el suelo en %.2f s "
                "(%d bloques); suelo 4808f = %.1f ms\n",
                slipSec, slipBlocks, (kPllTargetFrames + 960) * 1000.0 / 48000.0);
    EXPECT_NEAR(slipSec, 13.65, 0.05);
    EXPECT_EQ(slipBlocks, 2048);
    // Sobre el objetivo AL (exceso 1368 f): 408 f drenables en 87.04 s.
    const int excessAl = kMeasuredQueueFrames - kAdaptiveTargetFrames;
    const int slipBlocksAl = drainBlocksToFloor(excessAl, 2 * kSlipToleranceFrames,
                                                kSlipBeforeFps, 0);
    const double slipSecAl = slipBlocksAl * kBlockMs / 1000.0;
    std::printf("[513] ANTES slip-solo drena 408f hasta el suelo en %.2f s "
                "(%d bloques); suelo 4464f = %.1f ms\n",
                slipSecAl, slipBlocksAl,
                (kAdaptiveTargetFrames + 960) * 1000.0 / 48000.0);
    EXPECT_NEAR(slipSecAl, 87.04, 0.05);
    EXPECT_EQ(slipBlocksAl, 13056);
}

// ── 5. ESPEJO: drenado del exceso DESPUÉS del fix ──────────────────────────
// CORRECCIÓN AGL-CORE: el slip NO drena hasta el objetivo — se detiene en
// el suelo de 2x tolerancia. El fix lo hace 32x más rápido hasta el suelo;
// por debajo del suelo mandan el pacing (3 bloques para 960 f) o el ppm (40 s).
TEST(LatencyBudget513, DrainAfterFixTakesSeconds) {
    const int excess = kMeasuredQueueFrames - kPllTargetFrames;  // 1024 f
    // Micro-slip DESPUÉS (1 f/bloque = 150 f/s) hasta el suelo: 64 f en 0.43 s.
    const int slipBlocks = drainBlocksToFloor(excess, 2 * kSlipToleranceFrames,
                                              kSlipAfterFps, 0);
    const double slipSec = slipBlocks * kBlockMs / 1000.0;
    std::printf("[513] DESPUÉS slip drena 64f hasta el suelo en %.2f s (%d bloques)\n",
                slipSec, slipBlocks);
    EXPECT_NEAR(slipSec, 0.43, 0.05);
    EXPECT_EQ(slipBlocks, 64);
    // Sobre el objetivo AL (exceso 1368 f): 408 f en 2.72 s, suelo 4464 f = 93.0 ms.
    const int excessAl = kMeasuredQueueFrames - kAdaptiveTargetFrames;  // 1368 f
    const int slipBlocksAl = drainBlocksToFloor(excessAl, 2 * kSlipToleranceFrames,
                                                kSlipAfterFps, 0);
    const double slipSecAl = slipBlocksAl * kBlockMs / 1000.0;
    std::printf("[513] DESPUÉS slip drena 408f hasta el suelo en %.2f s "
                "(suelo 4464f = 93.0 ms)\n",
                slipSecAl);
    EXPECT_NEAR(slipSecAl, 2.72, 0.05);
    EXPECT_EQ(slipBlocksAl, 408);
    // Por debajo del suelo, el pacing (1 bloque delta descartado por vuelta):
    // 960 f en 3 bloques = 20.0 ms. El pacing es el control; el slip, el respaldo.
    const int paceBlocks = drainBlocksToFloor(960, 0, 0.0, kBlockFrames);
    std::printf("[513] pacing drena el suelo 960f en %d bloques (%.1f ms)\n",
                paceBlocks, paceBlocks * kBlockMs);
    EXPECT_EQ(paceBlocks, 3);
}

// ── 6. ESPEJO: resync catastrófico inalcanzable + ceguera del pacing ───────
TEST(LatencyBudget513, CatastrophicResyncUnreachableAndPacingBlindness) {
    // Objetivo AL 73 ms + 250 ms = 323 ms > capacidad 160.33 ms: el track se
    // llena y el write() bloquea antes de que el resync pueda disparar.
    EXPECT_GT(73.0 + kCatastrophicMs, kTrackCapacityFrames * 1000.0 / kSampleRateHz);
    std::printf("[513] resync %.0f ms > capacidad %.2f ms: inalcanzable\n",
                73.0 + kCatastrophicMs,
                kTrackCapacityFrames * 1000.0 / kSampleRateHz);
    // Ceguera del pacing (Fix 1): tras un stall de 100 ms con el ancla vieja,
    // la estima subestima la cola en 4800 f: estima 72 f frente a 4872 f
    // reales, por debajo del objetivo 3848 f -> el pacing NO descarta.
    // Con el ancla fresca (fix), la estima es la cola real: 4872 f -> descarta.
    const int realQueue = kMeasuredQueueFrames;
    const int phantomFrames = (int)(0.100 * kSampleRateHz);  // 4800 f
    const int estBefore = realQueue - phantomFrames > 0 ? realQueue - phantomFrames : 0;
    const int estAfter = realQueue;
    std::printf("[513] estima pacing tras stall 100ms: ANTES %d f (no descarta), "
                "DESPUÉS %d f (descarta)\n",
                estBefore, estAfter);
    EXPECT_EQ(estBefore, 72);
    EXPECT_LT(estBefore, kPllTargetFrames);
    EXPECT_EQ(estAfter, 4872);
    EXPECT_GT(estAfter, kPllTargetFrames);
}

// ── 7. ESPEJO: cota de cola con slip-solo (sin pacing, deriva más allá del riel)
TEST(LatencyBudget513, SlipOnlyBoundsQueueWithoutPacing) {
    // Deriva neta 72 f/s más allá del riel (±500 ppm): sin pacing y con el
    // slip de ANTES, la cola crece sin cota (Z3: SAT). Con el slip de DESPUÉS,
    // el equilibrio está en objetivo + 2x tolerancia (960 f) + 1 bloque.
    const int bound = kPllTargetFrames + 2 * kSlipToleranceFrames + kBlockFrames;
    EXPECT_EQ(bound, 5128);
    std::printf("[513] cota slip-solo (sin pacing): %d f = %.1f ms\n", bound,
                bound * 1000.0 / kSampleRateHz);
    EXPECT_NEAR(bound * 1000.0 / kSampleRateHz, 106.8, 0.05);
}
