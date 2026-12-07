// © 2026 Luis Uriel Pimentel Pérez — GORE TNS. All rights reserved.
// ModalResonator — implementación. Ver ModalResonator.hpp.
//
// Resonador de 2 polos por modo. Derivación de los coeficientes (ganancia
// unidad en resonancia): H(z) = b0 / (1 - 2R cosθ z^-1 + R^2 z^-2).
// En z = e^{jθ}, |denominador| = 2(1-R) sinθ (para R -> 1), así que
// b0 = 2(1-R) sinθ da |H| = 1 en la resonancia. R = exp(-ln(1000)/(T60*Fs))
// da -60 dB de amplitud en T60 segundos. Polos dentro del círculo unidad
// por construcción (0 < R < 1): estable siempre, sin blow-up.
#include "spatial/ModalResonator.hpp"

#include <algorithm>
#include <cmath>

namespace ivanna::spatial {

namespace {

// Relaciones entre modos (f_n / f_1) y ganancia de excitación por modo.
// Membrana: ceros de Bessel de la membrana circular. Madera: parciales de
// barra libre (n+1/2)^2. Metal: parciales de placa. Campana: parciales
// inarmónicos (hum, prime, tierce, quint, nominal...). Híbrido: media
// geométrica membrana <-> metal (se interpola en rebuildModes).
struct MaterialTable {
    double ratio[ModalResonator::kNumModes];
    double gain[ModalResonator::kNumModes];
    double t60Base;  // segundos, en el fundamental, con resonance = 0.5
};

constexpr MaterialTable kTables[5] = {
    // Madera / barra.
    {{1.00, 2.76, 5.40, 8.93, 13.34, 18.64, 24.82, 31.89},
     {1.00, 0.55, 0.35, 0.25, 0.18, 0.13, 0.10, 0.08},
     0.35},
    // Membrana / tambor.
    {{1.00, 1.59, 2.14, 2.30, 2.65, 3.00, 3.50, 3.99},
     {1.00, 0.70, 0.50, 0.45, 0.35, 0.30, 0.22, 0.18},
     0.50},
    // Metal / placa.
    {{1.00, 1.85, 2.65, 3.90, 4.80, 6.10, 7.40, 8.90},
     {1.00, 0.80, 0.60, 0.50, 0.40, 0.32, 0.26, 0.20},
     1.20},
    // Campana.
    {{1.00, 2.02, 2.74, 3.36, 4.07, 5.01, 5.89, 6.92},
     {1.00, 0.60, 0.50, 0.40, 0.30, 0.22, 0.16, 0.12},
     2.50},
    // Híbrido (se interpola en rebuildModes; estos valores no se usan).
    {{1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00},
     {1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00, 1.00},
     0.80},
};

constexpr double kLn1000 = 6.907755278982137;  // ln(1000): -60 dB de amplitud
constexpr double kTailSilence = 1e-9;          // -180 dB: cola silenciada
constexpr double kDenormalFlush = 1e-18;

double flushDenormal(double v) noexcept {
    return (v > -kDenormalFlush && v < kDenormalFlush) ? 0.0 : v;
}

}  // namespace

void ResonatorParams::clamp() noexcept {
    amount = std::clamp(amount, 0.0f, 1.0f);
    material = std::clamp(material, 0, 4);
    resonance = std::clamp(resonance, 0.0f, 1.0f);
    brightness = std::clamp(brightness, 0.0f, 1.0f);
    bodyHz = std::clamp(bodyHz, 60.0f, 400.0f);
    mix = std::clamp(mix, 0.0f, 1.0f);
}

ModalResonator::ModalResonator() { rebuildModes(); }

void ModalResonator::prepare(float sr) {
    sampleRate_ = (sr >= 8000.0f && sr <= 192000.0f) ? sr : 48000.0f;
    tailGainStep_ = 1.0 / (0.030 * static_cast<double>(sampleRate_));
    prepared_ = true;
    rebuildModes();
}

void ModalResonator::reset() noexcept {
    for (auto& m : modesL_) m.s1 = m.s2 = 0.0;
    for (auto& m : modesR_) m.s1 = m.s2 = 0.0;
    bodyL_.s1 = bodyL_.s2 = 0.0;
    bodyR_.s1 = bodyR_.s2 = 0.0;
    envFast_ = envSlow_ = 0.0;
    refractory_ = 0;
    strikeArmed_ = false;
    strikePeak_ = 0.0;
    strikeCountdown_ = 0;
    for (auto& v : impulseL_) v = 0.0;
    for (auto& v : impulseR_) v = 0.0;
    tailGain_ = 0.0;
    tailActive_ = false;
}

void ModalResonator::setParams(const ResonatorParams& p) noexcept {
    params_ = p;
    params_.clamp();
    rebuildModes();
}

void ModalResonator::setAmount(float amount) noexcept {
    params_.amount = std::clamp(amount, 0.0f, 1.0f);
}

double ModalResonator::modeEnergy(const Mode& m) noexcept {
    return m.s1 * m.s1 + m.s2 * m.s2;
}

bool ModalResonator::hasActiveTail() const noexcept {
    for (const auto& m : modesL_) {
        if (modeEnergy(m) > kTailSilence) return true;
    }
    for (const auto& m : modesR_) {
        if (modeEnergy(m) > kTailSilence) return true;
    }
    if (modeEnergy(bodyL_) > kTailSilence) return true;
    if (modeEnergy(bodyR_) > kTailSilence) return true;
    return false;
}

void ModalResonator::rebuildModes() noexcept {
    const double sr = static_cast<double>(sampleRate_);
    const int mat = std::clamp(params_.material, 0, 4);
    // Escala de T60 por el macro Resonancia: 0 -> 0.3x, 0.5 -> 1.4x, 1 -> 2.5x.
    const double t60Scale = 0.3 + 2.2 * static_cast<double>(params_.resonance);
    const double t60Base = kTables[mat].t60Base * t60Scale;

    for (int i = 0; i < kNumModes; ++i) {
        double ratio;
        double gain;
        if (mat == static_cast<int>(ResonatorMaterial::Hybrid)) {
            // Media geométrica membrana <-> metal.
            ratio = std::sqrt(kTables[1].ratio[i] * kTables[2].ratio[i]);
            gain = std::sqrt(kTables[1].gain[i] * kTables[2].gain[i]);
        } else {
            ratio = kTables[mat].ratio[i];
            gain = kTables[mat].gain[i];
        }
        // Brillo: pesa los modos altos en el excitador (0.5 = plano).
        const double brightW = 0.5 + static_cast<double>(params_.brightness);
        exciteGain_[static_cast<std::size_t>(i)] =
            gain * (0.5 + brightW * 0.5 * (static_cast<double>(i) / 7.0));
        const double freq = static_cast<double>(params_.bodyHz) * ratio;
        // Los modos altos mueren antes: T60 ~ 1/sqrt(ratio).
        const double t60 = t60Base / std::sqrt(ratio);
        const double theta = 2.0 * M_PI * freq / sr;
        const double r = std::exp(-kLn1000 / (t60 * sr));
        const double a1 = 2.0 * r * std::cos(theta);
        const double a2 = -r * r;
        const double b0 = 2.0 * (1.0 - r) * std::sin(theta);
        for (auto* bank : {&modesL_, &modesR_}) {
            Mode& m = (*bank)[static_cast<std::size_t>(i)];
            // Al reconstruir (cambio de parámetros) se conservan los
            // estados: un cambio de material no corta la cola que suena.
            m.a1 = a1;
            m.a2 = a2;
            m.b0 = b0;
            m.sinTheta = std::sin(theta);
            m.freq = freq;
            m.t60 = t60;
        }
    }
    // Resonador corporal en el fundamental: lo alimenta el 10% de la suma
    // modal y su salida se suma con 0.5. Un solo cuerpo, no 8 modos sueltos.
    {
        const double theta = 2.0 * M_PI * static_cast<double>(params_.bodyHz) / sr;
        const double r = std::exp(-kLn1000 / (t60Base * 1.5 * sr));
        bodyL_.a1 = bodyR_.a1 = 2.0 * r * std::cos(theta);
        bodyL_.a2 = bodyR_.a2 = -r * r;
        bodyL_.b0 = bodyR_.b0 = 2.0 * (1.0 - r) * std::sin(theta);
        bodyL_.sinTheta = bodyR_.sinTheta = std::sin(theta);
        bodyL_.freq = bodyR_.freq = static_cast<double>(params_.bodyHz);
        bodyL_.t60 = bodyR_.t60 = t60Base * 1.5;
    }
}

void ModalResonator::strike(double velocity) noexcept {
    // Impulso por modo: amplitud = velocidad * ganancia * sin(theta) * 0.7.
    // La respuesta al impulso del resonador es
    // y[n] = A * R^n * sin((n+1)theta)/sin(theta), así que el pico del modo
    // queda en ~0.7 * velocidad * ganancia, independiente de T60 y de la
    // frecuencia. Signo aleatorio por modo y canal (xorshift32): cada golpe
    // suena distinto sin cambiar el nivel. La ráfaga de ruido no se usa:
    // el impulso directo da ataque inmediato (el resonador estrecho tarda
    // ~1/ancho de banda en cargarse con ruido).
    const double v = std::clamp(velocity, 0.0, 1.0);
    for (int i = 0; i < kNumModes; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        const double amp = 0.7 * v * exciteGain_[k];
        rngL_ ^= rngL_ << 13;
        rngL_ ^= rngL_ >> 17;
        rngL_ ^= rngL_ << 5;
        rngR_ ^= rngR_ << 13;
        rngR_ ^= rngR_ >> 17;
        rngR_ ^= rngR_ << 5;
        const double signL = (rngL_ & 1u) ? 1.0 : -1.0;
        const double signR = (rngR_ & 1u) ? 1.0 : -1.0;
        impulseL_[k] = signL * amp * modesL_[k].sinTheta;
        impulseR_[k] = signR * amp * modesR_[k].sinTheta;
    }
    tailActive_ = true;
}

void ModalResonator::strikeForTest(double velocity) noexcept { strike(velocity); }

void ModalResonator::process(double* l, double* r, int n) noexcept {
    if (l == nullptr || r == nullptr || n <= 0) return;
    if (!prepared_) prepare(48000.0f);
    const double sr = static_cast<double>(sampleRate_);
    const double targetGain =
        static_cast<double>(params_.amount) * static_cast<double>(params_.mix);
    // Slew de 30 ms hacia el objetivo (patrón de la casa).
    const double step = tailGainStep_;
    // Constantes del detector (por muestra).
    const double fastDecay = std::exp(-1.0 / (0.002 * sr));   // 2 ms
    const double slowAlpha = 1.0 - std::exp(-1.0 / (0.500 * sr));  // 500 ms
    const int refractorySamples = static_cast<int>(0.030 * sr);  // 30 ms

    for (int i = 0; i < n; ++i) {
        const double dryL = l[i];
        const double dryR = r[i];

        // --- Detector de transientes (mono, por muestra). Corre SIEMPRE,
        // incluso con amount 0: envSlow_ debe seguir a la música para no
        // disparar un golpe falso al enganchar. El golpe solo se inyecta
        // con el operador activo (targetGain > 0).
        // envFast_: seguidor de pico con caída de 2 ms. envSlow_: un polo
        // con ataque LENTO (500 ms): una subida brusca deja envFast_ muy
        // por encima de envSlow_ (flujo); un crescendo lento los mueve
        // juntos y no dispara. (Un seguidor de pico en ambos NO sirve:
        // los dos suben igual con el transiente y el flujo es 0.)
        const double d = 0.5 * (std::fabs(dryL) + std::fabs(dryR));
        envFast_ = std::max(d, envFast_ * fastDecay);
        envSlow_ += slowAlpha * (d - envSlow_);
        if (refractory_ > 0) --refractory_;
        const double flux = envFast_ - envSlow_;
        const double threshold = std::max(0.08, 0.25 * envSlow_);
        if (strikeArmed_) {
            // Seguir el pico durante 5 ms; inyectar con la velocidad del
            // pico real (no del flujo al cruce).
            strikePeak_ = std::max(strikePeak_, envFast_);
            if (--strikeCountdown_ <= 0) {
                strikeArmed_ = false;
                if (targetGain > 0.0) {
                    const double velocity =
                        std::clamp((strikePeak_ - envSlow_) * 1.5, 0.05, 1.0);
                    strike(velocity);
                }
                refractory_ = refractorySamples;
            }
        } else if (targetGain > 0.0 && refractory_ == 0 && flux > threshold) {
            strikeArmed_ = true;
            strikePeak_ = envFast_;
            strikeCountdown_ = static_cast<int>(0.005 * sr);  // 5 ms
        }

        // --- Nada que renderizar: passthrough sin tocar nada.
        // tailActive_ cubre también el impulso pendiente (strike() lo pone
        // a true al mismo tiempo que los impulsos).
        if (tailGain_ == 0.0 && targetGain == 0.0 && !tailActive_) {
            continue;
        }

        // --- Slew de la ganancia de cola hacia el objetivo.
        if (tailGain_ < targetGain) {
            tailGain_ = std::min(targetGain, tailGain_ + step);
        } else if (tailGain_ > targetGain) {
            tailGain_ = std::max(targetGain, tailGain_ - step);
        }

        // --- Banco modal (2 canales, 8 modos) + cuerpo.
        double sumL = 0.0;
        double sumR = 0.0;
        for (int m = 0; m < kNumModes; ++m) {
            const std::size_t k = static_cast<std::size_t>(m);
            Mode& mL = modesL_[k];
            Mode& mR = modesR_[k];
            // Impulso de excitación (una muestra: strike() lo pone, aquí se
            // consume). La recurrencia homogénea hace el resto del anillo.
            double yL = mL.a1 * mL.s1 + mL.a2 * mL.s2 + impulseL_[k];
            double yR = mR.a1 * mR.s1 + mR.a2 * mR.s2 + impulseR_[k];
            impulseL_[k] = 0.0;
            impulseR_[k] = 0.0;
            mL.s2 = flushDenormal(mL.s1);
            mL.s1 = flushDenormal(yL);
            mR.s2 = flushDenormal(mR.s1);
            mR.s1 = flushDenormal(yR);
            sumL += yL;
            sumR += yR;
        }
        // Cuerpo: lo alimenta el 10% de la suma modal.
        {
            const double inL = 0.1 * sumL;
            const double inR = 0.1 * sumR;
            double yL = bodyL_.b0 * inL + bodyL_.a1 * bodyL_.s1 + bodyL_.a2 * bodyL_.s2;
            double yR = bodyR_.b0 * inR + bodyR_.a1 * bodyR_.s1 + bodyR_.a2 * bodyR_.s2;
            bodyL_.s2 = flushDenormal(bodyL_.s1);
            bodyL_.s1 = flushDenormal(yL);
            bodyR_.s2 = flushDenormal(bodyR_.s1);
            bodyR_.s1 = flushDenormal(yR);
            sumL += 0.5 * yL;
            sumR += 0.5 * yR;
        }
        // Seguridad: clamp duro del cuerpo (nunca más de 1.5 lineal).
        sumL = std::clamp(sumL, -1.5, 1.5);
        sumR = std::clamp(sumR, -1.5, 1.5);
        l[i] = dryL + tailGain_ * sumL;
        r[i] = dryR + tailGain_ * sumR;
        // La cola solo decae mientras se procesa: actualizar el flag aquí.
        if (tailActive_ && !hasActiveTail()) tailActive_ = false;
    }
}

void ModalResonator::process(float* l, float* r, int n) noexcept {
    if (l == nullptr || r == nullptr || n <= 0) return;
    // Envoltorio float: convierte, procesa en double, devuelve.
    // (Bloques de 512: scratch en stack, sin malloc.)
    constexpr int kChunk = 512;
    double bufL[kChunk];
    double bufR[kChunk];
    int done = 0;
    while (done < n) {
        const int chunk = std::min(kChunk, n - done);
        for (int i = 0; i < chunk; ++i) {
            bufL[i] = static_cast<double>(l[done + i]);
            bufR[i] = static_cast<double>(r[done + i]);
        }
        process(bufL, bufR, chunk);
        for (int i = 0; i < chunk; ++i) {
            l[done + i] = static_cast<float>(bufL[i]);
            r[done + i] = static_cast<float>(bufR[i]);
        }
        done += chunk;
    }
}

}  // namespace ivanna::spatial
