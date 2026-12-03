// PortalRenderer.cpp — PHA-6 §6.3, §9.2, §9.7: render RT.
// Entrada/salida multicanal planar, FIR causal 2×2, crossfade de planes,
// protección y telemetría. RT-SAFE: process() no asigna, no bloquea, no
// hace I/O, no loguea, no llama JNI. El plan vive en 2 slots
// preasignados; el planificador publica solo una generación atómica en
// límite de bloque. Sin plan válido, sin controles, o con bypass =>
// copia bit-exacta (T01). Muestras no finitas a la entrada => 0.0f
// (fail-closed, sin propagar NaN).
//
// Notas de diseño (sin tocar el header):
// - La detección de plan nuevo en process() usa previousPlan_ como
//   testigo: previousPlan_.generation == generación que se está
//   renderizando (o a la que se está crossfadeando). Al arrancar un
//   crossfade se conserva el FIR viejo en previousPlan_ pero se marca
//   su generation con la del plan destino; al terminar el crossfade
//   previousPlan_ se sobrescribe con el plan activo. Así no hace falta
//   ningún miembro extra y una segunda publicación en mitad de un
//   crossfade reinicia el fundido desde el plan más viejo, no desde un
//   intermedio.
// - La historia de entrada vive en history_[0][in][*] como anillo de
//   kMaxFirTaps muestras por canal de entrada; historyPos_ es la
//   próxima posición de escritura. Retardo d (1..127) =
//   anillo[(historyPos_ - d) mod 128]. FIR causal: tap 0 = muestra
//   actual, resto = historia. Sin plan nuevo no se toca el anillo más
//   que para escribir (el bypass no necesita historia, pero escribirla
//   mantiene el estado listo si el portal se activa en mitad de un
//   bloque: no hay transitorio por historia vacía).
// - Telemetría: χ se recalcula off-RT en telemetry() con
//   HolographicReachability::analyze (sin estado RT); latencyMs =
//   tiempo medido del último bloque process() (steady_clock, vDSO, sin
//   alloc/lock/IO) + 20 ms mientras hay crossfade activo; cpuLoad =
//   ese tiempo / duración de un bloque de 128 frames a sampleRate_.
//   El tiempo de bloque se guarda en un atómico file-static porque el
//   header no reserva un miembro para él (telemetría aproximada, no
//   camino de audio).
#include "PortalRenderer.hpp"

#include <atomic>
#include <chrono>
#include <cmath>

#include "HolographicReachability.hpp"

namespace portal {
namespace {

std::atomic<float> sLastBlockMs{0.0f};

float sanitizeSample(float v) noexcept {
    return std::isfinite(v) ? v : 0.0f;
}

uint32_t crossfadeFrames(float sampleRate) noexcept {
    const uint32_t n =
        static_cast<uint32_t>(0.02f * sampleRate + 0.5f);  // 20 ms
    return n == 0 ? 1 : n;
}

}  // namespace

PortalRenderer::PortalRenderer() noexcept {
    plans_[0].setIdentity();
    plans_[0].generation = 0;
    plans_[1] = PortalPlan{};
    previousPlan_ = plans_[0];
}

bool PortalRenderer::prepare(const PortalLayout& layout, float sampleRate,
                             uint32_t maxFrames) noexcept {
    const bool is2_0 =
        (layout.kind == PortalLayoutKind::kStereo2_0 ||
         (layout.kind == PortalLayoutKind::kAuto && layout.speakerCount == 2 &&
          layout.inputChannels == 2 && layout.outputChannels == 2)) &&
        layout.speakerCount == 2 && layout.inputChannels == 2 &&
        layout.outputChannels == 2;
    if (!is2_0 || !std::isfinite(sampleRate) || sampleRate < 8000.0f ||
        sampleRate > 192000.0f || maxFrames == 0) {
        return false;
    }
    layout_ = layout;
    sampleRate_ = sampleRate;
    maxFrames_ = maxFrames;
    prepared_ = true;
    plans_[0].setIdentity();
    plans_[0].generation = 0;
    plans_[1] = PortalPlan{};
    activeSlot_.store(0, std::memory_order_release);
    activeGeneration_.store(0, std::memory_order_release);
    previousPlan_ = plans_[0];
    crossfadeRemaining_ = 0;
    crossfadeTotal_ = 0;
    for (uint32_t a = 0; a < 2; ++a)
        for (uint32_t b = 0; b < 2; ++b)
            for (uint32_t t = 0; t < kMaxFirTaps; ++t) history_[a][b][t] = 0.0f;
    historyPos_ = 0;
    xruns_.store(0, std::memory_order_relaxed);
    framesProcessed_.store(0, std::memory_order_relaxed);
    {
        const std::lock_guard<std::mutex> lock(controlsMutex_);
        controlsPending_ = PortalControlSnapshot::defaults();
        controlsActive_ = controlsPending_;
    }
    controlsGeneration_.store(0, std::memory_order_release);
    appliedControlsGeneration_.store(0, std::memory_order_release);
    bypass_.store(1, std::memory_order_release);  // seguro por defecto
    lastReachability_.store(0.0f, std::memory_order_relaxed);
    return true;
}

bool PortalRenderer::publishPlan(const PortalPlan& plan) noexcept {
    if (plan.valid != 1 || plan.taps == 0 || plan.taps > kMaxFirTaps ||
        plan.inputChannels != 2 || plan.outputChannels != 2 ||
        plan.generation == 0 || !plan.isFinite()) {
        return false;
    }
    const uint32_t curGen = activeGeneration_.load(std::memory_order_acquire);
    if (plan.generation <= curGen) return false;  // generación mayor
    const uint32_t inactive = 1u - activeSlot_.load(std::memory_order_acquire);
    plans_[inactive] = plan;  // copia al slot inactivo (off-RT)
    activeSlot_.store(inactive, std::memory_order_release);
    activeGeneration_.store(plan.generation, std::memory_order_release);
    return true;
}

void PortalRenderer::setControls(
    const PortalControlSnapshot& controls) noexcept {
    PortalControlSnapshot clean = controls;
    if (!clean.sanitize()) {
        clean = PortalControlSnapshot::defaults();  // fail-closed: OFF
    }
    {
        const std::lock_guard<std::mutex> lock(controlsMutex_);
        controlsPending_ = clean;
    }
    controlsGeneration_.fetch_add(1, std::memory_order_release);
}

void PortalRenderer::setEnabled(bool enabled) noexcept {
    {
        const std::lock_guard<std::mutex> lock(controlsMutex_);
        controlsPending_.enabled = enabled ? 1 : 0;
    }
    controlsGeneration_.fetch_add(1, std::memory_order_release);
}

void PortalRenderer::setMode(PortalMode mode) noexcept {
    {
        const std::lock_guard<std::mutex> lock(controlsMutex_);
        controlsPending_.mode = static_cast<uint8_t>(mode);
    }
    controlsGeneration_.fetch_add(1, std::memory_order_release);
}

PortalControlSnapshot PortalRenderer::controls() const noexcept {
    const std::lock_guard<std::mutex> lock(controlsMutex_);
    return controlsPending_;
}

void PortalRenderer::setBypass(bool bypass) noexcept {
    bypass_.store(bypass ? 1u : 0u, std::memory_order_release);
}

void PortalRenderer::reset() noexcept {
    for (uint32_t a = 0; a < 2; ++a)
        for (uint32_t b = 0; b < 2; ++b)
            for (uint32_t t = 0; t < kMaxFirTaps; ++t) history_[a][b][t] = 0.0f;
    historyPos_ = 0;
    crossfadeRemaining_ = 0;
    crossfadeTotal_ = 0;
    previousPlan_ = plans_[activeSlot_.load(std::memory_order_acquire)];
    framesProcessed_.store(0, std::memory_order_relaxed);
}

bool PortalRenderer::isEnabled() const noexcept {
    const std::lock_guard<std::mutex> lock(controlsMutex_);
    return controlsPending_.isEnabled() && bypass_.load(std::memory_order_acquire) == 0;
}

PortalTelemetry PortalRenderer::telemetry() const noexcept {
    PortalTelemetry t{};
    if (prepared_) {
        const float freqs[8] = {63.0f, 125.0f, 250.0f, 500.0f,
                                1000.0f, 2000.0f, 4000.0f, 8000.0f};
        ReachabilityResult reach{};
        if (HolographicReachability::analyze(layout_, freqs, 8, 0.0f,
                                             reach) &&
            reach.valid) {
            t.reachabilityMean = reach.chiMean;
            t.reachabilityMin = reach.chiMin;
            const float debt = reach.holographicDebt;
            t.pressureResidualDb =
                10.0f * std::log10(debt > 1e-12f ? debt : 1e-12f);
        }
        t.confidenceLevel =
            static_cast<uint32_t>(controls().confidence());
        const PortalPlan& active = plans_[activeSlot_.load(std::memory_order_acquire)];
        const bool rendering = isEnabled() && active.valid == 1 &&
                               bypass_.load(std::memory_order_acquire) == 0;
        t.activeOutputs = rendering ? 2u : 0u;
        if (active.valid == 1) {
            // Headroom: -20·log10(ganancia máxima por fila del FIR).
            // Identidad => 0 dB (sin boost, sin pérdida).
            double maxRowGain = 0.0;
            for (uint32_t o = 0; o < 2; ++o) {
                double row = 0.0;
                for (uint32_t i = 0; i < 2; ++i)
                    for (uint32_t tt = 0; tt < active.taps; ++tt)
                        row += std::fabs(static_cast<double>(active.fir[o][i][tt]));
                if (row > maxRowGain) maxRowGain = row;
            }
            t.headroomMinDb = (maxRowGain > 0.0)
                                  ? static_cast<float>(-20.0 *
                                                       std::log10(maxRowGain))
                                  : 0.0f;
        }
    }
    const float blockMs = sLastBlockMs.load(std::memory_order_relaxed);
    t.latencyMs = blockMs + (crossfadeRemaining_ > 0 ? 20.0f : 0.0f);
    const float blockDurationMs =
        (sampleRate_ > 0.0f) ? (128.0f / sampleRate_ * 1000.0f) : 0.0f;
    t.cpuLoad = (blockDurationMs > 0.0f)
                    ? (blockMs / blockDurationMs > 1.0f
                           ? 1.0f
                           : blockMs / blockDurationMs)
                    : 0.0f;
    t.xruns = xruns_.load(std::memory_order_relaxed);
    t.thermalTier = 0;
    return t;
}

void PortalRenderer::process(const float* const* input,
                             float* const* output, uint32_t inputChannels,
                             uint32_t outputChannels, uint32_t frames) noexcept {
    const auto t0 = std::chrono::steady_clock::now();
    if (input == nullptr || output == nullptr || inputChannels == 0 ||
        outputChannels == 0 || frames == 0 || !prepared_) {
        if (prepared_ && (input == nullptr || output == nullptr)) {
            xruns_.fetch_add(1, std::memory_order_relaxed);
        }
        return;
    }
    if (frames > maxFrames_) {
        xruns_.fetch_add(1, std::memory_order_relaxed);
    }
    const uint32_t nFrames =
        frames > maxFrames_ ? maxFrames_ : frames;

    // Aplicar controles pendientes (sin locks en RT: el escritor off-RT
    // publica bajo mutex y sube la generación DESPUÉS de escribir).
    const uint32_t ctlGen = controlsGeneration_.load(std::memory_order_acquire);
    if (ctlGen != appliedControlsGeneration_.load(std::memory_order_relaxed)) {
        controlsActive_ = controlsPending_;  // copia POD, un solo lector RT
        appliedControlsGeneration_.store(ctlGen, std::memory_order_relaxed);
    }

    // Ruta legacy / bypass bit-exacto: canales != 2×2, bypass, controles
    // OFF, o sin plan válido. Copia con saneado de no-finitos a 0.
    const uint32_t activeSlot = activeSlot_.load(std::memory_order_acquire);
    const uint32_t activeGen = activeGeneration_.load(std::memory_order_acquire);
    const PortalPlan& activePlan = plans_[activeSlot];
    const bool portalOn = inputChannels == 2 && outputChannels == 2 &&
                          bypass_.load(std::memory_order_acquire) == 0 &&
                          controlsActive_.isEnabled() &&
                          activePlan.valid == 1 && activeGen != 0;
    // Nota: activeGen != 0 exige un plan publicado. El plan identidad de
    // prepare() (gen 0) solo se renderiza tras publishPlan() explícito;
    // antes de eso el portal es bypass aunque enabled esté a 1.
    if (!portalOn) {
        const uint32_t chans =
            inputChannels < outputChannels ? inputChannels : outputChannels;
        for (uint32_t c = 0; c < chans; ++c) {
            if (input[c] == nullptr || output[c] == nullptr) continue;
            for (uint32_t n = 0; n < nFrames; ++n) {
                output[c][n] = sanitizeSample(input[c][n]);
            }
        }
        for (uint32_t c = chans; c < outputChannels; ++c) {
            if (output[c] == nullptr) continue;
            for (uint32_t n = 0; n < nFrames; ++n) output[c][n] = 0.0f;
        }
        // Frames más allá de maxFrames_: copia legacy también.
        for (uint32_t c = 0; c < chans && nFrames < frames; ++c) {
            if (input[c] == nullptr || output[c] == nullptr) continue;
            for (uint32_t n = nFrames; n < frames; ++n) {
                output[c][n] = sanitizeSample(input[c][n]);
            }
        }
        framesProcessed_.fetch_add(frames, std::memory_order_relaxed);
        const auto t1 = std::chrono::steady_clock::now();
        sLastBlockMs.store(
            static_cast<float>(
                std::chrono::duration<double, std::milli>(t1 - t0).count()),
            std::memory_order_relaxed);
        return;
    }

    // Detección de plan nuevo: arranca crossfade 20 ms desde
    // previousPlan_ (FIR viejo) hacia el plan activo.
    if (activeGen != previousPlan_.generation) {
        previousPlan_.generation = activeGen;  // marca destino; FIR viejo
        crossfadeTotal_ = crossfadeFrames(sampleRate_);
        crossfadeRemaining_ = crossfadeTotal_;
    }
    const bool crossfading = crossfadeRemaining_ > 0;
    const uint32_t taps = activePlan.taps;

    for (uint32_t n = 0; n < nFrames; ++n) {
        float inS[2];
        for (uint32_t i = 0; i < 2; ++i) {
            inS[i] = (input[i] != nullptr) ? sanitizeSample(input[i][n])
                                           : 0.0f;
        }
        float outNew[2] = {0.0f, 0.0f};
        float outOld[2] = {0.0f, 0.0f};
        for (uint32_t o = 0; o < 2; ++o) {
            double accNew = 0.0;
            double accOld = 0.0;
            for (uint32_t i = 0; i < 2; ++i) {
                accNew += static_cast<double>(activePlan.fir[o][i][0]) *
                          static_cast<double>(inS[i]);
                if (crossfading) {
                    accOld += static_cast<double>(previousPlan_.fir[o][i][0]) *
                              static_cast<double>(inS[i]);
                }
                for (uint32_t t = 1; t < taps; ++t) {
                    const uint32_t idx =
                        (historyPos_ + kMaxFirTaps - t) % kMaxFirTaps;
                    const float past = history_[0][i][idx];
                    accNew += static_cast<double>(activePlan.fir[o][i][t]) *
                              static_cast<double>(past);
                    if (crossfading) {
                        accOld +=
                            static_cast<double>(previousPlan_.fir[o][i][t]) *
                            static_cast<double>(past);
                    }
                }
            }
            outNew[o] = static_cast<float>(accNew);
            outOld[o] = static_cast<float>(accOld);
        }
        // Empujar la muestra actual al anillo DESPUÉS de convolucionar.
        for (uint32_t i = 0; i < 2; ++i) history_[0][i][historyPos_] = inS[i];
        historyPos_ = (historyPos_ + 1) % kMaxFirTaps;

        if (crossfadeRemaining_ > 0) {
            const float wNew =
                1.0f - static_cast<float>(crossfadeRemaining_) /
                           static_cast<float>(crossfadeTotal_);
            const float wOld = 1.0f - wNew;
            for (uint32_t o = 0; o < 2; ++o) {
                const float v = outOld[o] * wOld + outNew[o] * wNew;
                output[o][n] = sanitizeSample(v);
            }
            --crossfadeRemaining_;
            if (crossfadeRemaining_ == 0) {
                previousPlan_ = activePlan;  // fundido completo
            }
        } else {
            for (uint32_t o = 0; o < 2; ++o) {
                output[o][n] = sanitizeSample(outNew[o]);
            }
        }
    }
    // Frames más allá de maxFrames_: copia legacy saneada.
    for (uint32_t c = 0; c < 2 && nFrames < frames; ++c) {
        if (input[c] == nullptr || output[c] == nullptr) continue;
        for (uint32_t n = nFrames; n < frames; ++n) {
            output[c][n] = sanitizeSample(input[c][n]);
        }
    }
    framesProcessed_.fetch_add(frames, std::memory_order_relaxed);
    const auto t1 = std::chrono::steady_clock::now();
    sLastBlockMs.store(
        static_cast<float>(
            std::chrono::duration<double, std::milli>(t1 - t0).count()),
        std::memory_order_relaxed);
}

}  // namespace portal
