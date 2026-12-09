// HcrRenderer.cpp — PHA-6 V2 §9.3 / §6.2 / §6.4 / §9.8: render RT.
// Mecánica reutilizada de PortalRenderer v1.0 (doble slot + generación
// atómica, crossfade 20 ms, historia en anillo preasignado, process() sin
// alloc): adaptada al contrato HCR (HcrPlan con checksum, mix/xi, tiers).
// El archivo v1.0 NO se conserva: esta es su sustitución HCR.
//
// Notas de diseño:
// - Detección de plan nuevo en process() con previousPlan_ como testigo:
//   previousPlan_.generation == generación que se renderiza (o a la que
//   se crossfadea). Al arrancar un crossfade se conserva el FIR viejo en
//   previousPlan_ pero se marca su generation con la del plan destino; al
//   terminar, previousPlan_ = plan activo. Una segunda publicación en
//   mitad de un crossfade reinicia el fundido desde el plan más viejo.
// - Mezcla: out = dry·(1−m) + fir·m, con m = mix del plan × factor de
//   tier, interpolada con slew de 5 ms (anti-zipper, T019). Durante el
//   crossfade se mezclan FIR viejo/nuevo con rampa lineal y luego se
//   aplica m. Con m == 0 la salida es la entrada exacta (sin click al
//   entrar/salir de bypass o al llegar al tier 5).
// - Telemetría: media/p95/p99 del tiempo de bloque sobre un anillo de
//   128 muestras (atómicos, sin locks); el cálculo (copia + ordenación
//   local) ocurre en telemetry(), fuera de RT. xi/minReserveDb salen del
//   plan activo; el resto de campos de HcrTelemetryV2 que dependen del
//   compilador/observador (rank, energías, errores de presión/flujo/
//   curvatura/fase) quedan en 0 y los llena quien los mide, no el renderer.
#include "HcrRenderer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace portal::hcr {
namespace {

float sanitizeSample(float v) noexcept {
    return std::isfinite(v) ? v : 0.0f;
}

uint32_t crossfadeFrames(float sampleRate) noexcept {
    const uint32_t n = static_cast<uint32_t>(kHcrCrossfadeMs * 0.001f *
                                                  sampleRate +
                                              0.5f);
    return n == 0 ? 1 : n;
}

// Factor de mezcla HCR por tier (§6.4): el tier baja la ambición del
// portal, nunca sube un límite ni toca la cadena de seguridad.
float tierMixFactor(HcrTier tier) noexcept {
    switch (tier) {
        case HcrTier::kFull:
        case HcrTier::kObserverSlow:
            return 1.0f;
        case HcrTier::kFewerModes:
            return 0.5f;
        case HcrTier::kNoCurvatureFlux:
            return 0.25f;
        case HcrTier::kNoBoundary:
            return 0.1f;
        case HcrTier::kOff:
            return 0.0f;
    }
    return 0.0f;
}

}  // namespace

HcrRenderer::HcrRenderer() noexcept {
    plans_[0].setIdentity(0.0f, 0.0f);
    plans_[0].generation = 0;
    plans_[0].seal();
    plans_[1] = HcrPlan{};
    previousPlan_ = plans_[0];
}

bool HcrRenderer::prepare(const portal::PortalLayout& layout, float sampleRate,
                          uint32_t maxFrames) noexcept {
    const bool kindOk =
        layout.kind == portal::PortalLayoutKind::kAuto ||
        layout.kind == portal::PortalLayoutKind::kStereo2_0 ||
        layout.kind == portal::PortalLayoutKind::kStereo2_1;
    // Genezi N1 es 2.1 topológico (3 altavoces incl. sub) con 2 salidas DSP.
    if (!kindOk || layout.inputChannels != 2 || layout.outputChannels != 2 ||
        layout.speakerCount < 2 ||
        layout.speakerCount > portal::kMaxSpeakers ||
        !std::isfinite(sampleRate) || sampleRate < 8000.0f ||
        sampleRate > 192000.0f || maxFrames == 0) {
        return false;
    }
    layout_ = layout;
    sampleRate_ = sampleRate;
    maxFrames_ = maxFrames;
    prepared_ = true;
    plans_[0].setIdentity(0.0f, 0.0f);
    plans_[0].generation = 0;
    plans_[0].seal();
    plans_[1] = HcrPlan{};
    activeSlot_.store(0, std::memory_order_release);
    activeGeneration_.store(0, std::memory_order_release);
    previousPlan_ = plans_[0];
    crossfadeRemaining_ = 0;
    crossfadeTotal_ = 0;
    for (uint32_t i = 0; i < 2; ++i)
        for (uint32_t t = 0; t < kHcrMaxFirTaps; ++t) history_[i][t] = 0.0f;
    historyPos_ = 0;
    mixCurrent_.store(0.0f, std::memory_order_relaxed);
    xruns_.store(0, std::memory_order_relaxed);
    framesProcessed_.store(0, std::memory_order_relaxed);
    blockMsIndex_.store(0, std::memory_order_relaxed);
    blockCount_.store(0, std::memory_order_relaxed);
    for (uint32_t i = 0; i < kHcrTimingRingSize; ++i)
        blockMsRing_[i].store(0.0f, std::memory_order_relaxed);
    bypass_.store(1, std::memory_order_release);  // seguro por defecto
    tier_.store(static_cast<uint32_t>(HcrTier::kFull),
                std::memory_order_release);
    return true;
}

bool HcrRenderer::publishPlan(const HcrPlan& plan) noexcept {
    if (!plan.isValid() || plan.generation == 0) return false;
    const uint32_t curGen = activeGeneration_.load(std::memory_order_acquire);
    if (plan.generation <= curGen) return false;  // generación mayor
    const uint32_t inactive = 1u - activeSlot_.load(std::memory_order_acquire);
    plans_[inactive] = plan;  // copia al slot inactivo (off-RT)
    // Orden de publicación: slot primero, generación después (release);
    // el hilo RT lee generación (acquire) y luego el slot.
    activeSlot_.store(inactive, std::memory_order_release);
    activeGeneration_.store(plan.generation, std::memory_order_release);
    return true;
}

void HcrRenderer::setBypass(bool bypass) noexcept {
    bypass_.store(bypass ? 1u : 0u, std::memory_order_release);
}

void HcrRenderer::reset() noexcept {
    for (uint32_t i = 0; i < 2; ++i)
        for (uint32_t t = 0; t < kHcrMaxFirTaps; ++t) history_[i][t] = 0.0f;
    historyPos_ = 0;
    crossfadeRemaining_ = 0;
    crossfadeTotal_ = 0;
    mixCurrent_.store(0.0f, std::memory_order_relaxed);
    // 2.5.537: la bifurcación vuelve a Focus (m=0) y la reserva a frío.
    bifurcation_.reset();
    reserve_.reset();
    reserveGainCurrent_ = 1.0f;
    previousPlan_ = plans_[activeSlot_.load(std::memory_order_acquire)];
    framesProcessed_.store(0, std::memory_order_relaxed);
}

bool HcrRenderer::planActive() const noexcept {
    return prepared_ && activeGeneration_.load(std::memory_order_acquire) != 0;
}

void HcrRenderer::setTier(HcrTier tier) noexcept {
    uint32_t t = static_cast<uint32_t>(tier);
    if (t >= kHcrTierCount) t = kHcrTierCount - 1;  // fail-closed: Off
    tier_.store(t, std::memory_order_release);
}

HcrTier HcrRenderer::tier() const noexcept {
    return static_cast<HcrTier>(tier_.load(std::memory_order_acquire));
}

bool HcrRenderer::degradeOneStep() noexcept {
    const uint32_t t = tier_.load(std::memory_order_acquire);
    if (t >= kHcrTierCount - 1) return false;
    tier_.store(t + 1, std::memory_order_release);
    return true;
}

bool HcrRenderer::recoverOneStep() noexcept {
    const uint32_t t = tier_.load(std::memory_order_acquire);
    if (t == 0) return false;
    tier_.store(t - 1, std::memory_order_release);
    return true;
}

uint32_t HcrRenderer::activeModes() const noexcept {
    switch (tier()) {
        case HcrTier::kFull:
        case HcrTier::kObserverSlow:
            return kHcrModesFull;
        case HcrTier::kFewerModes:
        case HcrTier::kNoCurvatureFlux:
        case HcrTier::kNoBoundary:
            return kHcrModesReduced;
        case HcrTier::kOff:
            return 0;
    }
    return 0;
}

bool HcrRenderer::curvatureActive() const noexcept {
    return tier() < HcrTier::kNoCurvatureFlux;
}

bool HcrRenderer::fluxActive() const noexcept {
    return tier() < HcrTier::kNoCurvatureFlux;
}

bool HcrRenderer::boundaryActive() const noexcept {
    return tier() < HcrTier::kNoBoundary;
}

HcrBassResolution HcrRenderer::bassResolution() const noexcept {
    HcrBassResolution r{};
    if (!prepared_) return r;
    const HcrPlan& active = plans_[activeSlot_.load(std::memory_order_acquire)];
    if (activeGeneration_.load(std::memory_order_acquire) == 0) return r;
    r.subPresent = active.bassSubPresent;
    r.crossoverOwner = active.bassCrossoverOwner;
    r.crossoverHz = active.bassCrossoverHz;
    return r;
}

HcrTelemetryV2 HcrRenderer::telemetry() const noexcept {
    HcrTelemetryV2 t{};
    t.experimental = kHcrExperimental;
    t.thermalTier = tier_.load(std::memory_order_relaxed);
    t.xruns = xruns_.load(std::memory_order_relaxed);
    if (prepared_) {
        const HcrPlan& active = plans_[activeSlot_.load(std::memory_order_acquire)];
        const bool hasPlan =
            activeGeneration_.load(std::memory_order_acquire) != 0;
        if (hasPlan) {
            t.profileLevel = active.profileLevel;
            t.xiMean = active.xi;
            t.xiMin = active.xi;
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
            t.minReserveDb = (maxRowGain > 0.0)
                                 ? static_cast<float>(-20.0 * std::log10(maxRowGain))
                                 : 0.0f;
        }
        const bool rendering =
            hasPlan && bypass_.load(std::memory_order_relaxed) == 0 &&
            t.thermalTier != static_cast<uint32_t>(HcrTier::kOff) &&
            mixCurrent_.load(std::memory_order_relaxed) > 0.0f;
        t.activeOutputs = rendering ? 2u : 0u;
        t.hcrActive = rendering ? 1u : 0u;
    }
    // Estadísticos del tiempo de bloque (cálculo off-RT sobre copia local).
    const uint32_t count = blockCount_.load(std::memory_order_relaxed);
    const uint32_t n = count < kHcrTimingRingSize ? count : kHcrTimingRingSize;
    if (n > 0) {
        float samples[kHcrTimingRingSize];
        double sum = 0.0;
        for (uint32_t i = 0; i < n; ++i) {
            samples[i] = blockMsRing_[i].load(std::memory_order_relaxed);
            sum += static_cast<double>(samples[i]);
        }
        std::sort(samples, samples + n);
        const auto pct = [&samples, n](double p) -> float {
            uint32_t idx = static_cast<uint32_t>(p * static_cast<double>(n));
            if (idx >= n) idx = n - 1;
            return samples[idx];
        };
        t.callbackMeanMs = static_cast<float>(sum / static_cast<double>(n));
        t.callbackP95Ms = pct(0.95);
        t.callbackP99Ms = pct(0.99);
    }
    return t;
}

void HcrRenderer::process(const float* const* input, float* const* output,
                          uint32_t inputChannels, uint32_t outputChannels,
                          uint32_t frames) noexcept {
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
    const uint32_t nFrames = frames > maxFrames_ ? maxFrames_ : frames;

    const uint32_t activeSlot = activeSlot_.load(std::memory_order_acquire);
    const uint32_t activeGen = activeGeneration_.load(std::memory_order_acquire);
    const HcrPlan& activePlan = plans_[activeSlot];
    const HcrTier tier = static_cast<HcrTier>(tier_.load(std::memory_order_acquire));
    const bool bypass = bypass_.load(std::memory_order_acquire) == 1;

    // ── 2.5.537: Bifurcación Focus↔Halo (controles 26/27) + Reserva (30)
    // Parámetros del plan activo (por bloque; baratos, sin alloc).
    // Sin plan, los defaults del struct (26=0, 27=50, 30=70).
    if (activeGen != 0) {
        BifurcationParams bp{};
        bp.transition = static_cast<double>(activePlan.bifurcationTransition);
        bp.hysteresis = static_cast<double>(activePlan.bifurcationHysteresis);
        bifurcation_.setParams(bp);
        reserve_.setReserveMargin(activePlan.reserveMargin);
    }
    // Pre-paso del bloque (solo con plan activo y 2×2): contraste
    // mid/side → campo h de la bifurcación, y pico/RMS para la reserva.
    // h: mono → −2 (foco), ancho → +2 (halo). La máquina avanza un paso
    // por bloque y su estado m modula la mezcla (m>0 más halo, m<0 más
    // foco). Con transición=0 (default) step() es no-op (m=0) y la
    // mezcla no cambia: el sonido no cambia.
    // La reserva se actualiza con el pico/RMS del bloque de ENTRADA
    // (la salida no puede superarlos: fila FIR Σ|·|=1.0 y mezcla
    // convexa ⇒ es un proxy conservador).
    float bifurMixScale = 1.0f;
    float reserveTarget = 1.0f;
    if (inputChannels == 2 && outputChannels == 2 && activeGen != 0 &&
        !bypass && tier != HcrTier::kOff && input != nullptr &&
        input[0] != nullptr && input[1] != nullptr && nFrames > 0 &&
        sampleRate_ > 0.0f) {
        double midE = 0.0, sideE = 0.0, peak = 0.0, rmsAcc = 0.0;
        for (uint32_t n = 0; n < nFrames; ++n) {
            const double l = static_cast<double>(sanitizeSample(input[0][n]));
            const double r = static_cast<double>(sanitizeSample(input[1][n]));
            const double mid = 0.5 * (l + r);
            const double side = 0.5 * (l - r);
            midE += mid * mid;
            sideE += side * side;
            const double a = std::max(std::abs(l), std::abs(r));
            if (a > peak) peak = a;
            rmsAcc += l * l + r * r;
        }
        const double denom = midE + sideE + 1e-12;
        const double h = std::clamp(2.0 * (sideE - midE) / denom, -2.0, 2.0);
        const double dt =
            static_cast<double>(nFrames) / static_cast<double>(sampleRate_);
        const double m = bifurcation_.step(h, dt);
        bifurMixScale =
            static_cast<float>(std::clamp(1.0 + 0.5 * m, 0.0, 1.5));
        reserve_.update(static_cast<float>(peak),
                        static_cast<float>(std::sqrt(rmsAcc / (2.0 * nFrames))),
                        static_cast<float>(dt));
        // 2.5.537-fix2: la reserva en el camino de audio es guarda de
        // RECORTE (pico), no de potencia. El límite RMS/térmico es lento
        // (lo llevan los tiers y la telemetría); aplicar allowGain() por
        // RMS a cada bloque enmudece progresivamente señales normales:
        // DC 0.5 (RMS justo en el límite −6 dBFS) caía a 0.987 y DC 1.0
        // a ~0.48 por el derating térmico (T_ss → T_max). La ganancia
        // solo se aplica cuando el pico del bloque supera el límite DURO
        // de pico estático (0 dBFS, sin derating); el VALOR sigue siendo
        // allowGain() (RMS manda: DC 1.5 → 0.334 → salida 0.50).
        const float staticPeakLimit =
            std::pow(10.0f, reserve_.limits().maxPeakDbfs / 20.0f);
        reserveTarget =
            (static_cast<float>(peak) > staticPeakLimit)
                ? reserve_.allowGain()
                : 1.0f;
    }

    // Mezcla objetivo: 0 sin plan, con bypass, o en tier 5 (PHA OFF).
    // Con mezcla efectiva 0 y sin crossfade pendiente, la salida es la
    // entrada exacta: se toma la copia legacy (sin click, m ya es 0).
    float targetMix = 0.0f;
    if (activeGen != 0 && !bypass && tier != HcrTier::kOff) {
        targetMix = activePlan.mix * tierMixFactor(tier) * bifurMixScale;
        if (targetMix > 1.0f) targetMix = 1.0f;
        if (targetMix < 0.0f) targetMix = 0.0f;
    }
    const bool firPath = inputChannels == 2 && outputChannels == 2 &&
                         activeGen != 0 &&
                         (mixCurrent_.load(std::memory_order_relaxed) > 0.0f ||
                          targetMix > 0.0f || crossfadeRemaining_ > 0);
    if (!firPath) {
        // Ruta legacy / bypass bit-exacto: copia con saneado de no-finitos.
        const uint32_t chans =
            inputChannels < outputChannels ? inputChannels : outputChannels;
        for (uint32_t c = 0; c < chans; ++c) {
            if (input[c] == nullptr || output[c] == nullptr) continue;
            for (uint32_t n = 0; n < frames; ++n) {
                output[c][n] = sanitizeSample(input[c][n]);
            }
        }
        for (uint32_t c = chans; c < outputChannels; ++c) {
            if (output[c] == nullptr) continue;
            for (uint32_t n = 0; n < frames; ++n) output[c][n] = 0.0f;
        }
        framesProcessed_.fetch_add(frames, std::memory_order_relaxed);
        const auto t1 = std::chrono::steady_clock::now();
        const float ms = static_cast<float>(
            std::chrono::duration<double, std::milli>(t1 - t0).count());
        const uint32_t idx =
            blockMsIndex_.fetch_add(1, std::memory_order_relaxed);
        blockMsRing_[idx % kHcrTimingRingSize].store(ms, std::memory_order_relaxed);
        blockCount_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    // Detección de plan nuevo: arranca crossfade 20 ms desde
    // previousPlan_ (FIR viejo) hacia el plan activo. La historia en
    // anillo NO se toca: fase continua entre planes (T019).
    if (activeGen != previousPlan_.generation) {
        previousPlan_.generation = activeGen;  // marca destino; FIR viejo
        crossfadeTotal_ = crossfadeFrames(sampleRate_);
        crossfadeRemaining_ = crossfadeTotal_;
    }
    const uint32_t taps = activePlan.taps;
    // Slew de pesos: paso por muestra para un recorrido completo en 5 ms.
    const float slewStep =
        (sampleRate_ > 0.0f)
            ? 1.0f / (kHcrMixSlewMs * 0.001f * sampleRate_)
            : 1.0f;
    float mix = mixCurrent_.load(std::memory_order_relaxed);

    for (uint32_t n = 0; n < nFrames; ++n) {
        // Interpolar pesos con slew limitado (un paso por muestra).
        if (mix < targetMix) {
            mix += slewStep;
            if (mix > targetMix) mix = targetMix;
        } else if (mix > targetMix) {
            mix -= slewStep;
            if (mix < targetMix) mix = targetMix;
        }
        // 2.5.537 — Reserva (control 30): la ganancia objetivo es
        // allowGain() (1.0 en operación normal; <1 solo para devolver
        // la señal al límite duro). Slew igual que la mezcla (5 ms)
        // para no hacer click. En operación normal es 1.0 exacto y la
        // salida no cambia.
        if (reserveGainCurrent_ < reserveTarget) {
            reserveGainCurrent_ += slewStep;
            if (reserveGainCurrent_ > reserveTarget)
                reserveGainCurrent_ = reserveTarget;
        } else if (reserveGainCurrent_ > reserveTarget) {
            reserveGainCurrent_ -= slewStep;
            if (reserveGainCurrent_ < reserveTarget)
                reserveGainCurrent_ = reserveTarget;
        }
        float inS[2];
        for (uint32_t i = 0; i < 2; ++i) {
            inS[i] = (input[i] != nullptr) ? sanitizeSample(input[i][n])
                                           : 0.0f;
        }
        float firNew[2] = {0.0f, 0.0f};
        float firOld[2] = {0.0f, 0.0f};
        const bool crossfading = crossfadeRemaining_ > 0;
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
                        (historyPos_ + kHcrMaxFirTaps - t) % kHcrMaxFirTaps;
                    const float past = history_[i][idx];
                    accNew += static_cast<double>(activePlan.fir[o][i][t]) *
                              static_cast<double>(past);
                    if (crossfading) {
                        accOld +=
                            static_cast<double>(previousPlan_.fir[o][i][t]) *
                            static_cast<double>(past);
                    }
                }
            }
            firNew[o] = static_cast<float>(accNew);
            firOld[o] = static_cast<float>(accOld);
        }
        // Empujar la muestra actual al anillo DESPUÉS de convolucionar.
        for (uint32_t i = 0; i < 2; ++i) history_[i][historyPos_] = inS[i];
        historyPos_ = (historyPos_ + 1) % kHcrMaxFirTaps;

        if (crossfadeRemaining_ > 0) {
            const float wNew =
                1.0f - static_cast<float>(crossfadeRemaining_) /
                           static_cast<float>(crossfadeTotal_);
            const float wOld = 1.0f - wNew;
            for (uint32_t o = 0; o < 2; ++o) {
                const float firBlend = firOld[o] * wOld + firNew[o] * wNew;
                const float v = inS[o] * (1.0f - mix) + firBlend * mix;
                output[o][n] = sanitizeSample(v * reserveGainCurrent_);
            }
            --crossfadeRemaining_;
            if (crossfadeRemaining_ == 0) {
                previousPlan_ = activePlan;  // fundido completo
            }
        } else {
            for (uint32_t o = 0; o < 2; ++o) {
                const float v = inS[o] * (1.0f - mix) + firNew[o] * mix;
                output[o][n] = sanitizeSample(v * reserveGainCurrent_);
            }
        }
    }
    mixCurrent_.store(mix, std::memory_order_relaxed);
    // Frames más allá de maxFrames_: copia legacy saneada.
    for (uint32_t c = 0; c < 2 && nFrames < frames; ++c) {
        if (input[c] == nullptr || output[c] == nullptr) continue;
        for (uint32_t n = nFrames; n < frames; ++n) {
            output[c][n] = sanitizeSample(input[c][n]);
        }
    }
    framesProcessed_.fetch_add(frames, std::memory_order_relaxed);
    const auto t1 = std::chrono::steady_clock::now();
    const float ms = static_cast<float>(
        std::chrono::duration<double, std::milli>(t1 - t0).count());
    const uint32_t idx = blockMsIndex_.fetch_add(1, std::memory_order_relaxed);
    blockMsRing_[idx % kHcrTimingRingSize].store(ms, std::memory_order_relaxed);
    blockCount_.fetch_add(1, std::memory_order_relaxed);
    // NOTA: NO se cuenta xrun por tiempo de bloque. El tiempo medido
    // aquí es wall-clock e incluye descheduling del hilo (bajo carga se
    // vieron bloques de 55 ms con un DSP real de ~7 us); contarlos como
    // xruns del portal es falso. Los xruns del renderer son solo
    // punteros nulos y bloques mayores que maxFrames_. El anillo de
    // tiempos (media/p95/p99 en telemetry()) es la señal real de budget.
}

}  // namespace portal::hcr
