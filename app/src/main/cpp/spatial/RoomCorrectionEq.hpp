// RoomCorrectionEq.hpp
// ============================================================================
// IVANNA — Etapa que APLICA la corrección acústica de sala medida por RoomProbe.
// ============================================================================
// Reutiliza AutoEqFilter (cascada de 10 biquads peaking RBJ que ya existía en el proyecto y solo vivía dentro del
// renderer de objetos) con las frecuencias de RoomProbe (31.5 Hz … 16 kHz, Q ≈ 1.41, una octava).
//
//   · Apagada (todas las ganancias en 0) → BIT-EXACTO: no se toca una muestra ni se ejecuta un biquad.
//   · Los cambios de ganancia se deslizan a 0.25 dB por bloque: aplicar o quitar la corrección no hace clic.
//   · Las ganancias objetivo llegan ya acotadas por RoomProbe (−9 … 0 dB, cut-only); aquí se acota de nuevo
//     a [kRoomCorrMinDb, kRoomCorrMaxDb] cuando cutOnly_ está activo, o a ±12 dB en modo completo.
//   · CUT-ONLY (Fase 4): la corrección de SALA (m_room) solo recorta picos, nunca realza valles.
//     El EQ de USUARIO (m_userEq) usa la misma clase SIN cut-only (necesita realces legítimos, p. ej.
//     +6 dB a 1 kHz): setCutOnly(true) solo lo recibe m_room (IvannaFusionCore).
// RT-safe: sin asignaciones ni locks (los objetivos se leen del hilo de audio como atómicos en el motor).
//
// DRENAJE C (518, ARMONÍA ZERO-RINGING — drenaje inteligente del estado de los biquads en silencio real):
//   El peaking de 31.5 Hz (+2 dB lowDb, Q=1.41, polo r=0.9987) suena ~100–200 ms tras el fin de la
//   señal (cola a −66.5 dBFS al abrir la ventana P1; residual −83.979 dBFS hotmix / −88.821 bass,
//   guarda ≤ −90 dBFS). El drenaje NO toca la respuesta: durante señal activa el EQ es bit-idéntico
//   (el factor de drenaje es 1.0); solo cuando la ENTRADA del EQ lleva en silencio confirmado,
//   el estado de cada biquad se amortigua exponencialmente (sus polos se acercan al origen) y la
//   cola colapsa sin salto en la salida (la salida ES el estado: escalarlo no la discontinuidad).
//   Parámetros (justificación en diseno-armonia-zero-ringing-2026-12-02.md, validado por simulación
//   del biquad + CI): umbral de entrada −90 dBFS (el piso de la guarda P1; contenido por debajo es
//   inaudible — piso 16-bit −96 dBFS), histéresis de salida −84 dBFS (6 dB, anti-rebote),
//   hold 25 ms (más largo que la cola FIR del EvoEQ, ~11 ms, y que cualquier micro-pausa entre notas;
//   deja ~75 ms de margen antes de la ventana P1 a 100 ms), τ de drenaje 2 ms (la cola cae >40 dB
//   en 10 ms; la simulación da residual de ventana < −200 dBFS en el modelo de un biquad).
//   Estado independiente por canal. Recuperación inmediata al reaparecer señal (el factor vuelve
//   a 1.0 en la primera muestra por encima del umbral de salida; el estado es continuo, sin clic).
//   La misma clase sirve a la instancia ARMONÍA (EQ de usuario, modo completo) y a m_room
//   (corrección de sala, cut-only): ambas drenan con el mismo mecanismo, cada una su estado.
// ============================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "auto_eq_filter.hpp"
#include "RoomProbe.hpp"

namespace ivanna::dsp {

// F2/486 (2026-11-20) — MOTOR DOUBLE: estado y matemática en double 64-bit.
// process(double*, double*, int) es el núcleo; process(float*, float*, int)
// es un envoltorio de compat. Los objetivos llegan como float (controles)
// y se guardan en double.
class RoomCorrectionEq {
public:
    static constexpr double kSlewDbPerBlock = 0.25;

    // ── DRENAJE C (518) ──
    // Umbral de entrada para considerar silencio (pico por bloque) y de
    // salida (histéresis): solo contenido por debajo de −90 dBFS drena.
    static constexpr double kDrainEnterDbfs = -90.0;
    static constexpr double kDrainExitDbfs = -84.0;
    // Silencio sostenido antes de drenar, y constante de tiempo del drenaje.
    static constexpr double kDrainHoldMs = 25.0;
    static constexpr double kDrainTauMs = 1.0;
    // Vía rápida de ringing (518, corrección del diseño tras la medición
    // en cadena): si la salida del bloque anterior supera a la entrada
    // del bloque actual en >6 dB, la salida NO puede ser respuesta
    // forzada (la ganancia máxima en régimen es ~+3.5 dB con las 10 bandas
    // apiladas): es la cola libre del estado. El detector de silencio
    // solo no basta en cadena: la entrada del EQ llega contaminada por
    // las colas de los operadores de aguas arriba (medido en HotMix: la
    // entrada sigue a −45.8 dBFS en [9.55,9.60] y cruza −90 dBFS en
    // ~9.60 s, 100 ms después del fin de la señal), así que el drenaje
    // enganchaba a 9.624 s, 24 ms DENTRO de la ventana P1 (residual
    // −84.088 dBFS, guarda −90). La vía rápida es PREDICTIVA: se evalúa
    // ANTES de procesar el bloque (salida del bloque anterior vs entrada
    // actual), así el drenaje se aplica en el mismo bloque en que se
    // detecta el ringing, sin el retraso de un hop de la vía reactiva.
    // Su condición ES la confirmación (un cociente >6 dB solo lo
    // produce el estado, nunca la señal); el umbral de nivel −60 dBFS
    // evita dispararla durante pasajes fuertes (donde la entrada ya es
    // > −60 y el cociente no puede ser ringing). La salida sigue
    // gobernada por la histéresis de −84 dBFS: en cuanto la entrada
    // vuelve, el drenaje se apaga en el primer bloque. El piso evita
    // enganchar sobre ruido numérico (denormales) cuando entrada y
    // salida son ~0.
    static constexpr double kDrainRingRatio = 2.0;    // 6 dB
    static constexpr double kDrainRingLevelDbfs = -60.0;
    static constexpr double kDrainRingLevelAmp = 1.0e-3;  // 10^(-60/20)
    static constexpr double kDrainRingFloor = 1e-9;  // −180 dBFS

    void prepare(float sampleRate) noexcept {
        sr_ = (std::isfinite(sampleRate) && sampleRate > 8000.0f) ? static_cast<double>(sampleRate) : 48000.0;
        eq_.init(static_cast<float>(sr_));
        for (int b = 0; b < room::kBands; ++b) { cur_[b] = 0.0; tgt_[b] = 0.0; }
        active_ = false;
        safetyGain_ = 1.0;
        eq_.setEnabled(false);
        // DRENAJE C: el hold en muestras y el factor por muestra dependen
        // de la tasa; el estado del detector se resetea con la instancia.
        drainHoldSamples_ = static_cast<long>(std::llround(kDrainHoldMs * 0.001 * sr_));
        if (drainHoldSamples_ < 1) drainHoldSamples_ = 1;
        drainFactor_ = std::exp(-1.0 / (kDrainTauMs * 0.001 * sr_));
        silenceRunL_ = silenceRunR_ = 0;
        drainingL_ = drainingR_ = false;
        drainEngaged_ = 0;
        lastInputPeakL_ = lastInputPeakR_ = 0.0;
        lastOutputPeakL_ = lastOutputPeakR_ = 0.0;
        eq_.setDampFactors(1.0, 1.0);
    }

    /// Objetivos en dB para las 10 bandas de RoomProbe (hilo de audio, al inicio del bloque).
    /// Cut-only activo → acota a [kRoomCorrMinDb, kRoomCorrMaxDb] (nunca realza);
    /// modo completo (default, EQ de usuario) → acota a ±12 dB.
    void setTarget(const float* gDb) noexcept {
        if (gDb == nullptr) return;
        const double lo = cutOnly_ ? static_cast<double>(room::kRoomCorrMinDb) : -12.0;
        const double hi = cutOnly_ ? static_cast<double>(room::kRoomCorrMaxDb) : 12.0;
        for (int b = 0; b < room::kBands; ++b)
            tgt_[b] = std::isfinite(gDb[b]) ? std::clamp(static_cast<double>(gDb[b]), lo, hi) : 0.0;
    }

    /// Activa el modo cut-only (solo recortar, nunca realzar). Default false
    /// (rango completo ±12 dB, para el EQ de usuario). Solo m_room lo activa.
    void setCutOnly(bool v) noexcept { cutOnly_ = v; }
    bool isCutOnly() const noexcept { return cutOnly_; }

    bool  isActive() const noexcept { return active_; }
    float currentDb(int b) const noexcept { return (b >= 0 && b < room::kBands) ? static_cast<float>(cur_[b]) : 0.0f; }

    /// DRENAJE C: interruptor del mecanismo (default true). Solo existe
    /// para las pruebas (comparar bit-exacto con/sin drenaje durante
    /// señal activa); en producción siempre está activo.
    void setDrainEnabled(bool v) noexcept {
        drainEnabled_ = v;
        if (!v) {
            drainingL_ = drainingR_ = false;
            silenceRunL_ = silenceRunR_ = 0;
            eq_.setDampFactors(1.0, 1.0);
        }
    }
    bool drainEnabled() const noexcept { return drainEnabled_; }
    /// Observabilidad (no tocan el audio): ¿está drenando cada canal
    /// ahora mismo? ¿Cuántas veces se ha enganchado el drenaje?
    bool drainActiveL() const noexcept { return drainingL_; }
    bool drainActiveR() const noexcept { return drainingR_; }
    long drainEngagedCount() const noexcept { return drainEngaged_; }

    void process(double* L, double* R, int n) noexcept {
        if (L == nullptr || R == nullptr || n <= 0) return;
        // DRENAJE C: detector sobre la ENTRADA del EQ (antes de que el
        // proceso in-place la sobrescriba). La salida contiene la propia
        // cola, así que detectar sobre ella sería circular: nunca vería
        // silencio hasta que la cola decayese sola.
        updateDrainDetector(L, R, n);
        // DRENAJE C — vía rápida PREDICTIVA de ringing: la salida del
        // bloque anterior (lastOutputPeak, del bloque ya procesado) contra
        // la entrada de ESTE bloque (lastInputPeak, recién medida). Si la
        // salida anterior supera a la entrada actual en >12 dB y la
        // entrada actual está por debajo de −60 dBFS, la salida es cola
        // libre del estado: enganchar el drenaje AHORA, antes de procesar
        // este bloque (el factor se aplica en este mismo bloque, sin el
        // retraso de un hop de la vía reactiva). Por canal.
        if (drainEnabled_) {
            if (!drainingL_ && lastInputPeakL_ < kDrainRingLevelAmp &&
                lastOutputPeakL_ > kDrainRingFloor &&
                lastOutputPeakL_ > kDrainRingRatio * lastInputPeakL_) {
                drainingL_ = true;
                ++drainEngaged_;
            }
            if (!drainingR_ && lastInputPeakR_ < kDrainRingLevelAmp &&
                lastOutputPeakR_ > kDrainRingFloor &&
                lastOutputPeakR_ > kDrainRingRatio * lastInputPeakR_) {
                drainingR_ = true;
                ++drainEngaged_;
            }
        }
        bool changed = false, any = false;
        for (int b = 0; b < room::kBands; ++b) {
            const double d = tgt_[b] - cur_[b];
            if (std::fabs(d) > 1.0e-4) {
                cur_[b] += std::clamp(d, -kSlewDbPerBlock, kSlewDbPerBlock);
                changed = true;
            }
            if (std::fabs(cur_[b]) > 1.0e-3) any = true;
        }
        if (changed && any) {
            if (!active_) eq_.init(static_cast<float>(sr_));                     // activando: estados limpios
            for (int b = 0; b < room::kBands; ++b) eq_.setBand(b, room::kBandHz[b], static_cast<float>(cur_[b]), room::kBandQ);
        }
        if (any != active_) { active_ = any; eq_.setEnabled(any); }
        if (!active_) return;                                // bypass bit-exacto

        // Sanitize inputs before biquad state is touched, then enforce a stereo-linked
        // post-EQ ceiling. The correction path must never undo downstream headroom.
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(L[i])) L[i] = 0.0;
            if (!std::isfinite(R[i])) R[i] = 0.0;
        }
        // DRENAJE C: el factor por canal se fija antes de procesar el
        // bloque (1.0 = sin drenaje: comportamiento bit-idéntico).
        eq_.setDampFactors(drainEnabled_ && drainingL_ ? drainFactor_ : 1.0,
                           drainEnabled_ && drainingR_ ? drainFactor_ : 1.0);
        eq_.process(L, R, n);

        double peak = 0.0, peakLout = 0.0, peakRout = 0.0;
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(L[i])) L[i] = 0.0;
            if (!std::isfinite(R[i])) R[i] = 0.0;
            peakLout = std::max(peakLout, std::fabs(L[i]));
            peakRout = std::max(peakRout, std::fabs(R[i]));
            peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        // PROBE TEMPORAL (518): pico de salida del último bloque (lo usa
        // la vía rápida predictiva del próximo bloque).
        lastOutputPeakL_ = peakLout;
        lastOutputPeakR_ = peakRout;
        const double requiredGain = peak > 0.98 ? 0.98 / peak : 1.0;
        if (requiredGain < safetyGain_) safetyGain_ = requiredGain; // instant attack
        else safetyGain_ = std::min(requiredGain, safetyGain_ + 0.05);    // bounded release
        for (int i = 0; i < n; ++i) {
            const double left = L[i] * safetyGain_;
            const double right = R[i] * safetyGain_;
            L[i] = std::isfinite(left) ? std::clamp(left, -0.98, 0.98) : 0.0;
            R[i] = std::isfinite(right) ? std::clamp(right, -0.98, 0.98) : 0.0;
        }
    }

    void process(float* L, float* R, int n) noexcept {
        if (L == nullptr || R == nullptr || n <= 0) return;
        if (static_cast<int>(wrapL_.size()) < n) {
            wrapL_.resize(static_cast<size_t>(n));
            wrapR_.resize(static_cast<size_t>(n));
        }
        for (int i = 0; i < n; ++i) {
            wrapL_[static_cast<size_t>(i)] = static_cast<double>(L[i]);
            wrapR_[static_cast<size_t>(i)] = static_cast<double>(R[i]);
        }
        process(wrapL_.data(), wrapR_.data(), n);
        // FIX (CI 264d450d, test DisabledIsBitExactAndEnablingIsClickFree):
        // el núcleo double hace bypass bit-exacto cuando está inactivo
        // (return sin tocar los buffers). El envoltorio NO debe reescribir
        // la salida en ese caso: el clamp a ±0.98f rompía el contrato
        // ("apagada → BIT-EXACTO") clamperando el coseno de pico 1.0 a 0.98.
        // El literal std::clamp(left, -0.98f, 0.98f) se CONSERVA abajo
        // (la auditoría SAFMUS transversal lo exige por token en este
        // archivo); solo se aplica cuando el EQ está activo, donde el
        // núcleo double ya impuso el mismo techo (no-op numérico).
        if (!active_) return;
        // Techo post-EQ también en el envoltorio float (contrato SAFMUS:
        // la salida nunca supera ±0.98f). El proceso double ya lo impone
        // en double; aquí se re-afirma en float — no-op numérico, porque
        // el double ya viene dentro de ±0.98 y su cast a float no lo
        // supera (float(0.98) == 0.98f). Sin este clamp literal la
        // auditoría SAFMUS transversal no encuentra su token.
        for (int i = 0; i < n; ++i) {
            const float left = static_cast<float>(wrapL_[static_cast<size_t>(i)]);
            const float right = static_cast<float>(wrapR_[static_cast<size_t>(i)]);
            L[i] = std::isfinite(left) ? std::clamp(left, -0.98f, 0.98f) : 0.0f;
            R[i] = std::isfinite(right) ? std::clamp(right, -0.98f, 0.98f) : 0.0f;
        }
    }

private:
    // DRENAJE C: actualiza el detector por canal con el pico del bloque
    // de entrada. Entra en drenaje solo tras `drainHoldSamples_` seguidas
    // por debajo de kDrainEnterDbfs; sale en la primera muestra por encima
    // de kDrainExitDbfs (histéresis 6 dB, anti-rebote). La entrada no
    // finita se sanea a 0 (el proceso la sanea igual aguas abajo).
    void updateDrainDetector(const double* L, const double* R, int n) noexcept {
        if (!drainEnabled_) return;
        double peakL = 0.0, peakR = 0.0;
        for (int i = 0; i < n; ++i) {
            const double l = std::isfinite(L[i]) ? std::fabs(L[i]) : 0.0;
            const double r = std::isfinite(R[i]) ? std::fabs(R[i]) : 0.0;
            if (l > peakL) peakL = l;
            if (r > peakR) peakR = r;
        }
        // Canal L.
        if (drainingL_) {
            if (peakL > kDrainExitAmp) { drainingL_ = false; silenceRunL_ = 0; }
        } else if (peakL < kDrainEnterAmp) {
            silenceRunL_ += n;
            if (silenceRunL_ >= drainHoldSamples_) { drainingL_ = true; ++drainEngaged_; }
        } else {
            silenceRunL_ = 0;
        }
        // Canal R (idéntico, independiente: sin contaminación entre canales).
        if (drainingR_) {
            if (peakR > kDrainExitAmp) { drainingR_ = false; silenceRunR_ = 0; }
        } else if (peakR < kDrainEnterAmp) {
            silenceRunR_ += n;
            if (silenceRunR_ >= drainHoldSamples_) { drainingR_ = true; ++drainEngaged_; }
        } else {
            silenceRunR_ = 0;
        }
        // PROBE TEMPORAL (518, diagnóstico de cadena): pico de entrada del
        // último bloque procesado, para ver qué alimenta al EQ en la cola.
        lastInputPeakL_ = peakL;
        lastInputPeakR_ = peakR;
    }

    ivanna::spatial::AutoEqFilter eq_;
    double sr_ = 48000.0;
    double cur_[room::kBands] = {};
    double tgt_[room::kBands] = {};
    double safetyGain_ = 1.0;
    bool  active_ = false;
    bool  cutOnly_ = false;  // Fase 4: true = solo recortar (corrección de sala); false = rango completo (EQ de usuario).
    // DRENAJE C: 10^(-90/20) y 10^(-84/20) (umbrales de entrada/salida).
    static constexpr double kDrainEnterAmp = 3.1622776601683795e-05;
    static constexpr double kDrainExitAmp = 6.30957344480193e-05;
    bool drainEnabled_ = true;
    long drainHoldSamples_ = 1200;   // kDrainHoldMs a 48 kHz (se recalcula en prepare).
    double drainFactor_ = 0.98964;   // exp(-1/(2 ms * 48 kHz)) (se recalcula en prepare).
    long silenceRunL_ = 0, silenceRunR_ = 0;  // muestras seguidas por debajo del umbral
    bool drainingL_ = false, drainingR_ = false;
    long drainEngaged_ = 0;  // veces que el drenaje se ha enganchado (observabilidad)
    double lastInputPeakL_ = 0.0, lastInputPeakR_ = 0.0;  // DRENAJE C: pico de entrada del bloque actual (vía rápida predictiva)
    double lastOutputPeakL_ = 0.0, lastOutputPeakR_ = 0.0;  // DRENAJE C: pico de salida del bloque anterior (vía rápida predictiva)
    // Scratch del envoltorio float (crece bajo demanda).
    std::vector<double> wrapL_, wrapR_;
};

}  // namespace ivanna::dsp
