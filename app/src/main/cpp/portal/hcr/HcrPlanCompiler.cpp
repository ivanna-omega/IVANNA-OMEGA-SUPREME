// HcrPlanCompiler.cpp — PHA-6 V2 HCR, PASO 3 (§17).
//
// Ver HcrPlanCompiler.hpp para el contrato. Reúso v1.0: la validación
// (Paso 4 de PortalCompiler.cpp) y la lección medida de que el ajuste FIR
// sin H medida cae a identidad. Nada de ese archivo se conserva: la
// validación aquí es propia, endurecida (headroom Σ|fir| ≤ 1.0 por salida)
// y opera sobre HcrPlan, no sobre PortalPlan.
//
// Off-RT: puede alocar (std::vector) y usar doble precisión. Sin I/O,
// sin JNI, sin excepciones (noexcept en toda la API).

#include "HcrPlanCompiler.hpp"

#include <atomic>
#include <cmath>
#include <vector>

namespace portal::hcr {
namespace {

// ── Constantes del cerrojo ─────────────────────────────────────────────────
constexpr double kMinSampleRateHz = 8000.0;
constexpr double kMaxSampleRateHz = 192000.0;
constexpr double kMaxRowL1 = 1.0;      // headroom: Σ|fir| por salida ≤ 1.0
constexpr double kEps = 1e-6;          // tolerancia numérica en los techos
constexpr double kMinDirectTap = 0.5;  // tap 0 diagonal: camino directo vivo
constexpr double kMinMonoDc = 0.7;     // v1.0: perder > -3 dB de mono es degradar
constexpr double kMaxMonoDc = 1.0;     // sin ganancia mayor que la unidad
constexpr double kMinSideDc = 0.5;     // v1.0: perder > -6 dB de side es degradar
constexpr double kMaxSmoothJump = 0.35;  // v1.0, Paso 4: salto entre bins
constexpr uint32_t kSmoothBins = 16;     // bins log 63 Hz–8 kHz (v1.0)
constexpr double kSmoothFreqLoHz = 63.0;
constexpr double kSmoothFreqHiHz = 8000.0;
constexpr double kPi = 3.14159265358979323846;

// Generación global del compilador (como v1.0: sNextGeneration). Crece en
// cada plan construido, incluido el fallback a identidad.
std::atomic<uint64_t> sNextGeneration{1};

[[nodiscard]] double clamp01(double v) noexcept {
    if (!std::isfinite(v)) return 0.0;
    if (v < 0.0) return 0.0;
    if (v > 1.0) return 1.0;
    return v;
}

[[nodiscard]] bool sampleRateOk(float sampleRate) noexcept {
    return std::isfinite(sampleRate) &&
           static_cast<double>(sampleRate) >= kMinSampleRateHz &&
           static_cast<double>(sampleRate) <= kMaxSampleRateHz;
}

// Ganancia DC de una ruta: Σ_t fir[o][i][t] (respuesta a frecuencia 0).
[[nodiscard]] double dcGain(const HcrPlan& plan, uint32_t o, uint32_t i) noexcept {
    double s = 0.0;
    for (uint32_t t = 0; t < plan.taps; ++t)
        s += static_cast<double>(plan.fir[o][i][t]);
    return s;
}

// Magnitud de la respuesta de una ruta a una frecuencia dada.
[[nodiscard]] double responseMag(const HcrPlan& plan, uint32_t o, uint32_t i,
                                 double freqHz, double sampleRate) noexcept {
    const double w = 2.0 * kPi * freqHz / sampleRate;
    double re = 0.0;
    double im = 0.0;
    for (uint32_t t = 0; t < plan.taps; ++t) {
        const double c = static_cast<double>(plan.fir[o][i][t]);
        const double a = w * static_cast<double>(t);
        re += c * std::cos(a);
        im -= c * std::sin(a);
    }
    return std::sqrt(re * re + im * im);
}

}  // namespace

HcrPlan makeIdentityPlan(float mix, float xi, uint32_t profileLevel) {
    HcrPlan plan{};
    plan.profileLevel = profileLevel;
    plan.setIdentity(clamp01(static_cast<double>(mix)),
                     clamp01(static_cast<double>(xi)));
    plan.generation = sNextGeneration.fetch_add(1, std::memory_order_relaxed);
    plan.seal();
    return plan;
}

double computePlanXi(const RoomModalStateSpace& model, double horizonS) noexcept {
    if (!model.isValid()) return 0.0;
    if (!std::isfinite(horizonS) || !(horizonS > 0.0) || horizonS > 0.5) return 0.0;
    const uint32_t n = model.stateDim();
    const uint32_t m = model.inputDim();
    if (n == 0 || n > 2 * kHcrMaxModes || m == 0 || m > kHcrMaxInputs) return 0.0;
    // Cuantiza el horizonte a la rejilla ZOH del §10 (múltiplo de 0.25 ms).
    const double steps = horizonS / kS10DtS;
    const double k = std::floor(steps + 0.5);
    if (!(k >= 1.0)) return 0.0;
    const double horizonSnapped = k * kS10DtS;
    std::vector<double> wc(static_cast<size_t>(n) * n, 0.0);
    if (!computeControllabilityGramian(model.a(), model.b(), n, m,
                                      horizonSnapped, kS10DtS, wc.data()))
        return 0.0;
    const double ratio = gramianConditionRatio(wc.data(), n);
    if (!std::isfinite(ratio)) return 0.0;
    return clamp01(ratio);
}

bool validatePlan(const HcrPlan& plan, float sampleRate) {
    if (!sampleRateOk(sampleRate)) return false;
    // Checksum, taps en rango, mezcla/ξ en [0,1], coeficientes finitos
    // (t < taps). El checksum cubre [generation .. fir]: un plan sin
    // sellar o manipulado tras sellar no pasa.
    if (!plan.isValid()) return false;
    // Finitud en TODA la matriz (isValid solo cubre t < taps): un NaN
    // fuera del rango activo hoy sería un NaN dentro mañana, al subir taps.
    for (uint32_t o = 0; o < 2; ++o)
        for (uint32_t i = 0; i < 2; ++i)
            for (uint32_t t = 0; t < kHcrMaxFirTaps; ++t)
                if (!std::isfinite(plan.fir[o][i][t])) return false;
    // Causalidad estructural: el FIR solo tiene taps t ≥ 0 por layout
    // (no existe almacenamiento de pre-ringing); el cerrojo exigible es
    // que el camino directo viva en tap 0 en ambas diagonales.
    for (uint32_t o = 0; o < 2; ++o)
        if (!(std::fabs(static_cast<double>(plan.fir[o][o][0])) >= kMinDirectTap))
            return false;
    // Headroom: Σ|fir| por salida ≤ 1.0 (sin ganancia mayor que la unidad).
    // Implica max|tap| ≤ 1.0 por ruta.
    for (uint32_t o = 0; o < 2; ++o) {
        double l1 = 0.0;
        for (uint32_t i = 0; i < 2; ++i)
            for (uint32_t t = 0; t < plan.taps; ++t)
                l1 += std::fabs(static_cast<double>(plan.fir[o][i][t]));
        if (!(l1 <= kMaxRowL1 + kEps) || !std::isfinite(l1)) return false;
    }
    // Preservación de mono/centro en DC (v1.0, Paso 4): la ganancia mono
    // de cada salida es la suma de su fila; la side, la diferencia.
    // Mono fuera de [0.7, 1.0], mono invertido o side < 0.5 es degradar
    // la música, no corregir el campo.
    for (uint32_t o = 0; o < 2; ++o) {
        const double mono = dcGain(plan, o, 0) + dcGain(plan, o, 1);
        const double side = dcGain(plan, o, 0) - dcGain(plan, o, 1);
        if (!std::isfinite(mono) || !std::isfinite(side)) return false;
        if (!(mono >= kMinMonoDc) || !(mono <= kMaxMonoDc + kEps)) return false;
        if (mono <= 0.0) return false;  // centro con polaridad invertida
        if (!(std::fabs(side) >= kMinSideDc)) return false;
    }
    // Suavidad espectral (v1.0, Paso 4): saltos de magnitud entre bins
    // logarítmicos adyacentes ≤ 0.35 por ruta. Un FIR que oscila entre
    // bins es un ajuste que el oído oye como coloración.
    const double sr = static_cast<double>(sampleRate);
    double freqHi = kSmoothFreqHiHz;
    const double nyquistGuard = 0.45 * sr;
    if (freqHi > nyquistGuard) freqHi = nyquistGuard;
    if (freqHi > kSmoothFreqLoHz) {
        const double logLo = std::log(kSmoothFreqLoHz);
        const double logHi = std::log(freqHi);
        for (uint32_t o = 0; o < 2; ++o) {
            for (uint32_t i = 0; i < 2; ++i) {
                double prevMag = 0.0;
                for (uint32_t k = 0; k < kSmoothBins; ++k) {
                    const double f = std::exp(
                        logLo + (logHi - logLo) * static_cast<double>(k) /
                                    static_cast<double>(kSmoothBins - 1));
                    const double mag = responseMag(plan, o, i, f, sr);
                    if (!std::isfinite(mag)) return false;
                    if (k > 0 && std::fabs(mag - prevMag) > kMaxSmoothJump)
                        return false;
                    prevMag = mag;
                }
            }
        }
    }
    return true;
}

HcrPlan compileN0Plan(float sampleRate) {
    if (!sampleRateOk(sampleRate)) return makeIdentityPlan(0.0f, 0.0f, 0);
    HcrControlsV2 controls = HcrControlsV2::defaultsActive20();
    controls.sanitize(0, 0.0f);  // N0: apertura bloqueada en 60 ms
    const RoomModalStateSpace model = RoomModalStateSpace::syntheticPrior();
    const double xi = computePlanXi(
        model, static_cast<double>(controls.temporalApertureMs) / 1000.0);
    HcrPlan plan{};
    plan.profileLevel = 0;
    plan.setIdentity(kHcrN0Mix, static_cast<float>(xi));
    plan.generation = sNextGeneration.fetch_add(1, std::memory_order_relaxed);
    plan.seal();
    if (!validatePlan(plan, sampleRate)) return makeIdentityPlan(0.0f, 0.0f, 0);
    return plan;
}

bool compile(const HcrControlsV2& controls, const RoomModalStateSpace& model,
             float sampleRate, HcrPlan& out) {
    out = makeIdentityPlan(0.0f, 0.0f, 0);  // fail-closed por defecto
    if (!controls.isValid()) return false;
    if (!model.isValid()) return false;
    if (!sampleRateOk(sampleRate)) return false;
    if (controls.transducerGuard != 1) return false;  // guarda que no se negocia

    const bool active =
        controls.enabled != 0 &&
        controls.mode != static_cast<uint32_t>(HcrMode::kReference);
    const double xi =
        active ? computePlanXi(model, static_cast<double>(
                                           controls.temporalApertureMs) /
                                           1000.0)
               : 0.0;
    double mix = 0.0;
    if (active) {
        mix = clamp01(static_cast<double>(controls.temporalMix) / 100.0);
        // Degradación M2: ξ por debajo del umbral → la mezcla baja hacia
        // referencia en proporción ξ/umbral. Con ξ = 0 la mezcla es 0.
        const double threshold =
            static_cast<double>(controls.reachabilityThreshold);
        if (mix > 0.0 && threshold > 0.0 && xi < threshold)
            mix *= xi / threshold;
    }

    // Candidato FIR de la 520: identidad. Sin H medida no existe ajuste
    // FIR válido (lección v1.0 medida: el ajuste cae en validación y el
    // camino honesto es identidad, taps=1). El transporte de fase vive en
    // la causalidad del plan (tap 0 = directo, sin pre-ringing) y en el
    // crossfade del renderer (frente 9), no en coeficientes inventados.
    HcrPlan plan{};
    plan.profileLevel = 0;  // compile() no recibe nivel; lo estampa el planificador
    plan.setIdentity(static_cast<float>(mix), static_cast<float>(xi));
    plan.generation = sNextGeneration.fetch_add(1, std::memory_order_relaxed);
    plan.seal();
    if (!validatePlan(plan, sampleRate)) {
        out = makeIdentityPlan(0.0f, 0.0f, 0);
        return false;
    }
    out = plan;
    return true;
}

bool HcrPlanDoubleSlot::publish(const HcrPlan& plan, float sampleRate) noexcept {
    if (!validatePlan(plan, sampleRate)) return false;
    const uint32_t inactive = active_.load(std::memory_order_acquire) ^ 1u;
    slots_[inactive] = plan;  // solo el escritor toca el slot inactivo
    active_.store(inactive, std::memory_order_release);
    return true;
}

bool HcrPlanDoubleSlot::load(HcrPlan& out) const noexcept {
    const uint32_t idx = active_.load(std::memory_order_acquire);
    const HcrPlan copy = slots_[idx];
    if (!copy.isValid()) return false;
    // La guarda real contra una copia rasgada (caso ABA: dos publishes
    // durante la copia) es el checksum del plan: mezclar bytes de dos
    // planes sellados no verifica. El índice se re-lee como rechazo
    // rápido; si volteó, el llamador reintenta o conserva su plan.
    if (active_.load(std::memory_order_acquire) != idx) return false;
    out = copy;
    return true;
}

uint64_t HcrPlanDoubleSlot::generation() const noexcept {
    const uint32_t idx = active_.load(std::memory_order_acquire);
    const HcrPlan copy = slots_[idx];
    if (!copy.isValid()) return 0;
    return copy.generation;
}

}  // namespace portal::hcr
