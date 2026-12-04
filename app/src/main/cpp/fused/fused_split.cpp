// fused_split.cpp — SPLIT ESTRUCTURAL HPSS (v2.5.522, FORMATO .ivanna).
// Ver fused_split.hpp para el contrato (semántica, latencia, bypass).
// Implementación: STFT propia N=512/hop=128 (rejilla TΩ), Hann
// periódica, median filtering Fitzgerald 2010, máscaras de Wiener,
// OLA con normalización 1/1.5 (Σw² con solape 75%). Sin malloc en el
// camino caliente: todos los buffers son miembros de tamaño fijo.
#include "fused/fused_split.hpp"

#include "fused/unified_field_kernel.hpp"  // fftRadix2Double (double, N ≤ 512)

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ivanna::fused {

namespace {
// Σ w² con Hann periódica y hop N/4 (75% de solape) es 1.5 constante:
// la OLA se normaliza por su inverso.
constexpr double kOlaNorm = 1.0 / 1.5;
// Epsilon de las máscaras de Wiener (sobre magnitudes al cuadrado).
constexpr double kMaskEps = 1e-12;
}  // namespace

void FusedSplit::prepare(double sampleRate) noexcept {
    if (!std::isfinite(sampleRate) || sampleRate < 8000.0 ||
        sampleRate > 768000.0) {
        sampleRate = 48000.0;
    }
    sampleRate_ = sampleRate;
    // Fase 3 (v2.5.525): por encima de 96 kHz la etapa se bypasea (la
    // ventana N=512 colapsa y la FFT se multiplica ×8). Solo prepare()
    // cambia este flag; reset() no lo toca.
    rateBypassed_ = (sampleRate_ > kHpssMaxSampleRate);
    // Hann periódica w[n] = 0.5·(1 − cos(2πn/N)).
    for (int n = 0; n < kFftN; ++n) {
        win_[static_cast<std::size_t>(n)] =
            0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 *
                                  static_cast<double>(n) /
                                  static_cast<double>(kFftN)));
    }
    wetStep_ = 1.0 / (kWetFadeSeconds * sampleRate_);
    reset();
}

void FusedSplit::setControls(const SplitControls& c) noexcept {
    const bool wasActive = targetActive_;
    controls_ = c;
    controls_.clamp();
    // Fase 3: con bypass por tasa la etapa nunca se activa, aunque los
    // controles no sean neutros (isNeutral() también lo refleja).
    targetActive_ = !controls_.isNeutral() && !rateBypassed_;
    // Al activarse, la historia es rancia (del bypass o de una señal
    // vieja): se resetea para que las medianas partan de la señal
    // nueva. El wet arranca en 0, así los primeros frames parciales
    // no suenan (el fundido los tapa).
    if (targetActive_ && !wasActive) {
        magHistCount_ = 0;
        magHistWp_ = 0;
        for (auto& frame : magHist_) frame = {};
        histL_.fill(0.0);
        histR_.fill(0.0);
        olaL_.fill(0.0);
        olaR_.fill(0.0);
        olaTransL_.fill(0.0);
        olaTransR_.fill(0.0);
        olaTonalL_.fill(0.0);
        olaTonalR_.fill(0.0);
        inPendCount_ = 0;
        outRp_ = outWp_ = outLen_ = 0;
    }
}

void FusedSplit::reset() noexcept {
    controls_ = SplitControls{};
    targetActive_ = false;
    wet_ = 0.0;
    histL_.fill(0.0);
    histR_.fill(0.0);
    olaL_.fill(0.0);
    olaR_.fill(0.0);
    olaTransL_.fill(0.0);
    olaTransR_.fill(0.0);
    olaTonalL_.fill(0.0);
    olaTonalR_.fill(0.0);
    specL_.fill(std::complex<double>(0.0, 0.0));
    specR_.fill(std::complex<double>(0.0, 0.0));
    magL_.fill(0.0);
    magR_.fill(0.0);
    for (auto& frame : magHist_) frame = {};
    magHistWp_ = 0;
    magHistCount_ = 0;
    maskTransL_.fill(0.0);
    maskTransR_.fill(0.0);
    synth_.fill(std::complex<double>(0.0, 0.0));
    inPendL_.fill(0.0);
    inPendR_.fill(0.0);
    inPendCount_ = 0;
    outL_.fill(0.0);
    outR_.fill(0.0);
    outTransL_.fill(0.0);
    outTransR_.fill(0.0);
    outTonalL_.fill(0.0);
    outTonalR_.fill(0.0);
    outRp_ = outWp_ = outLen_ = 0;
}

double FusedSplit::medianOf(const double* v, int n) noexcept {
    // n impar ≤ 17: ordenación por inserción sobre copia en stack.
    double tmp[17];
    for (int i = 0; i < n; ++i) tmp[i] = v[i];
    for (int i = 1; i < n; ++i) {
        const double x = tmp[i];
        int j = i - 1;
        while (j >= 0 && tmp[j] > x) {
            tmp[j + 1] = tmp[j];
            --j;
        }
        tmp[j + 1] = x;
    }
    return tmp[n / 2];
}

void FusedSplit::runFrame(int mode) noexcept {
    // 1. Desplazar la historia y anexar el hop entrante (128 muestras).
    std::memmove(histL_.data(), histL_.data() + kHop,
                 static_cast<std::size_t>(kFftN - kHop) * sizeof(double));
    std::memmove(histR_.data(), histR_.data() + kHop,
                 static_cast<std::size_t>(kFftN - kHop) * sizeof(double));
    std::memcpy(histL_.data() + (kFftN - kHop), inPendL_.data(),
                static_cast<std::size_t>(kHop) * sizeof(double));
    std::memcpy(histR_.data() + (kFftN - kHop), inPendR_.data(),
                static_cast<std::size_t>(kHop) * sizeof(double));

    // 2. Ventana + FFT por canal.
    for (int n = 0; n < kFftN; ++n) {
        const double w = win_[static_cast<std::size_t>(n)];
        specL_[static_cast<std::size_t>(n)] =
            std::complex<double>(histL_[static_cast<std::size_t>(n)] * w, 0.0);
        specR_[static_cast<std::size_t>(n)] =
            std::complex<double>(histR_[static_cast<std::size_t>(n)] * w, 0.0);
    }
    apex::fftRadix2Double(specL_.data(), kFftN, /*inverse=*/false);
    apex::fftRadix2Double(specR_.data(), kFftN, /*inverse=*/false);

    // 3. Magnitudes + historia (anillo causal: solo frames pasados y el
    // vigente; la mediana temporal nunca mira al futuro).
    for (int k = 0; k < kBins; ++k) {
        const std::size_t kk = static_cast<std::size_t>(k);
        magL_[kk] = std::abs(specL_[kk]);
        magR_[kk] = std::abs(specR_[kk]);
        magHist_[static_cast<std::size_t>(magHistWp_)][0][kk] = magL_[kk];
        magHist_[static_cast<std::size_t>(magHistWp_)][1][kk] = magR_[kk];
    }
    magHistWp_ = (magHistWp_ + 1) % kTimeMedianLen;
    if (magHistCount_ < kTimeMedianLen) ++magHistCount_;

    // 4. Máscaras por canal: T = mediana temporal, R = mediana
    // frecuencial; M_tonal = T²/(T²+R²+eps), M_trans = 1 − M_tonal.
    const int halfFreq = kFreqMedianLen / 2;
    for (int ch = 0; ch < 2; ++ch) {
        const std::array<double, kBins>& mag = (ch == 0) ? magL_ : magR_;
        std::array<double, kBins>& maskTrans =
            (ch == 0) ? maskTransL_ : maskTransR_;
        for (int k = 0; k < kBins; ++k) {
            // Mediana temporal sobre los frames del anillo.
            double timeVals[kTimeMedianLen];
            for (int f = 0; f < magHistCount_; ++f) {
                timeVals[f] =
                    magHist_[static_cast<std::size_t>(f)][static_cast<std::size_t>(ch)]
                            [static_cast<std::size_t>(k)];
            }
            const double t = medianOf(timeVals, magHistCount_);
            // Mediana frecuencial centrada (bordes replicados).
            double freqVals[kFreqMedianLen];
            for (int j = -halfFreq; j <= halfFreq; ++j) {
                const int kk = std::clamp(k + j, 0, kBins - 1);
                freqVals[j + halfFreq] = mag[static_cast<std::size_t>(kk)];
            }
            const double r = medianOf(freqVals, kFreqMedianLen);
            const double t2 = t * t;
            const double r2 = r * r;
            const double mTonal = t2 / (t2 + r2 + kMaskEps);
            maskTrans[static_cast<std::size_t>(k)] = 1.0 - mTonal;
        }
    }

    // 5. Síntesis + OLA. La máscara es real y simétrica: el bin k > 256
    // usa la máscara del bin N−k (el espectro ya es conjugado-simétrico
    // por ser la entrada real).
    const double tGain = static_cast<double>(controls_.transientAmount);
    const double hGain = static_cast<double>(controls_.tonalAmount);
    for (int ch = 0; ch < 2; ++ch) {
        const std::array<std::complex<double>, kFftN>& spec =
            (ch == 0) ? specL_ : specR_;
        const std::array<double, kBins>& maskTrans =
            (ch == 0) ? maskTransL_ : maskTransR_;
        if (mode == 0) {
            // Una sola IFFT con la máscara mezclada por las ganancias.
            for (int k = 0; k < kFftN; ++k) {
                const int kk = (k <= kBins - 1) ? k : kFftN - k;
                const double mT = maskTrans[static_cast<std::size_t>(kk)];
                const double g = tGain * mT + hGain * (1.0 - mT);
                synth_[static_cast<std::size_t>(k)] =
                    spec[static_cast<std::size_t>(k)] * g;
            }
            apex::fftRadix2Double(synth_.data(), kFftN, /*inverse=*/true);
            std::array<double, kFftN>& ola = (ch == 0) ? olaL_ : olaR_;
            for (int n = 0; n < kFftN; ++n) {
                const std::size_t nn = static_cast<std::size_t>(n);
                ola[nn] += synth_[nn].real() * win_[nn] * kOlaNorm;
            }
        } else {
            // Dos IFFT: una por corriente (solo tests/diagnóstico).
            for (int k = 0; k < kFftN; ++k) {
                const int kk = (k <= kBins - 1) ? k : kFftN - k;
                const double mT = maskTrans[static_cast<std::size_t>(kk)];
                synth_[static_cast<std::size_t>(k)] =
                    spec[static_cast<std::size_t>(k)] * mT;
            }
            apex::fftRadix2Double(synth_.data(), kFftN, /*inverse=*/true);
            std::array<double, kFftN>& olaT =
                (ch == 0) ? olaTransL_ : olaTransR_;
            for (int n = 0; n < kFftN; ++n) {
                const std::size_t nn = static_cast<std::size_t>(n);
                olaT[nn] += synth_[nn].real() * win_[nn] * kOlaNorm;
            }
            for (int k = 0; k < kFftN; ++k) {
                const int kk = (k <= kBins - 1) ? k : kFftN - k;
                const double mT = maskTrans[static_cast<std::size_t>(kk)];
                synth_[static_cast<std::size_t>(k)] =
                    spec[static_cast<std::size_t>(k)] * (1.0 - mT);
            }
            apex::fftRadix2Double(synth_.data(), kFftN, /*inverse=*/true);
            std::array<double, kFftN>& olaH =
                (ch == 0) ? olaTonalL_ : olaTonalR_;
            for (int n = 0; n < kFftN; ++n) {
                const std::size_t nn = static_cast<std::size_t>(n);
                olaH[nn] += synth_[nn].real() * win_[nn] * kOlaNorm;
            }
        }
    }

    // 6. Emitir el hop más viejo de cada OLA (ya completo: este frame
    // era su último contribuyente) y desplazar. Los 4 anillos de salida
    // comparten UN solo puntero de escritura: cada emit escribe kHop
    // muestras en su anillo en la misma posición; el puntero avanza UNA
    // sola vez por frame (avanzarlo por emit lo descuadraría).
    auto emitHop = [&](std::array<double, kFftN>& ola,
                       std::array<double, kOutRingSize>& out) noexcept {
        for (int i = 0; i < kHop; ++i) {
            out[static_cast<std::size_t>((outWp_ + i) % kOutRingSize)] =
                ola[static_cast<std::size_t>(i)];
        }
        std::memmove(ola.data(), ola.data() + kHop,
                     static_cast<std::size_t>(kFftN - kHop) * sizeof(double));
        for (int n = kFftN - kHop; n < kFftN; ++n)
            ola[static_cast<std::size_t>(n)] = 0.0;
    };
    if (mode == 0) {
        emitHop(olaL_, outL_);
        emitHop(olaR_, outR_);
    } else {
        emitHop(olaTransL_, outTransL_);
        emitHop(olaTransR_, outTransR_);
        emitHop(olaTonalL_, outTonalL_);
        emitHop(olaTonalR_, outTonalR_);
    }
    outWp_ = (outWp_ + kHop) % kOutRingSize;
    outLen_ += kHop;
}

void FusedSplit::process(double* left, double* right, int frames) noexcept {
    if (!left || !right || frames <= 0) return;
    // El drenaje va ENTRELAZADO con la alimentación (una muestra de
    // salida por muestra de entrada, en cuanto hay algo emitido): el
    // anillo de salida es de 1024 muestras y una llamada larga (p. ej.
    // 48000 muestras = 375 hops) lo desbordaría si se alimentara todo
    // antes de drenar — las muestras viejas se sobrescribirían antes de
    // leerse y un click/impulso saldría en 0.0. La salida va 384 muestras
    // por detrás de la entrada, así el seco left[outPos] aún está
    // intacto cuando se mezcla (in-place seguro: la escritura siempre
    // va ≥384 muestras por detrás de la lectura).
    const double target = targetActive_ ? 1.0 : 0.0;
    // Si prepare() nunca corrió, wetStep_ es 0 y el wet no se movería:
    // fallback a 48 kHz (fail-closed: el fundido dura 20 ms igual).
    const double step =
        (wetStep_ > 0.0) ? wetStep_ : (1.0 / (kWetFadeSeconds * 48000.0));
    int outPos = 0;  // próxima muestra de salida a escribir
    for (int i = 0; i < frames; ++i) {
        const std::size_t ii = static_cast<std::size_t>(i);
        const double l = std::isfinite(left[ii]) ? left[ii] : 0.0;
        const double r = std::isfinite(right[ii]) ? right[ii] : 0.0;
        inPendL_[static_cast<std::size_t>(inPendCount_)] = l;
        inPendR_[static_cast<std::size_t>(inPendCount_)] = r;
        ++inPendCount_;
        if (inPendCount_ >= kHop) {
            inPendCount_ = 0;
            // En bypass no corre la STFT: la historia se queda fría y el
            // enganche la resetea en setControls (sin coste en régimen).
            if (targetActive_ || wet_ > 0.0) runFrame(0);
        }
        // Bypass bit-exacto: no tocar el buffer (in-place: dejarlo como
        // está). La alimentación del hop sigue corriendo para que el
        // enganche no pierda muestras.
        if (!targetActive_ && wet_ <= 0.0) continue;
        // Drenar lo emitido con el fundido wet por muestra: seco sin
        // retrasar (el fundido es continuo, sin salto de retardo) + STFT
        // retrasada 384 muestras. Sin STFT disponible aún (cebado), la
        // muestra pasa en seco.
        while (outLen_ > 0 && outPos < frames) {
            const std::size_t oo = static_cast<std::size_t>(outPos);
            // Avanzar el wet hacia el objetivo (un paso por muestra).
            if (wet_ < target) {
                wet_ += step;
                if (wet_ > target) wet_ = target;
            } else if (wet_ > target) {
                wet_ -= step;
                if (wet_ < target) wet_ = target;
            }
            const double sL = outL_[static_cast<std::size_t>(outRp_)];
            const double sR = outR_[static_cast<std::size_t>(outRp_)];
            outRp_ = (outRp_ + 1) % kOutRingSize;
            --outLen_;
            const double w = wet_;
            // El seco también se sanitiza: un NaN en la entrada cruda
            // contaminaría la mezcla aunque el feed lo haya puesto a 0.
            const double dryL = std::isfinite(left[oo]) ? left[oo] : 0.0;
            const double dryR = std::isfinite(right[oo]) ? right[oo] : 0.0;
            left[oo] = (1.0 - w) * dryL + w * sL;
            right[oo] = (1.0 - w) * dryR + w * sR;
            ++outPos;
        }
    }
}

void FusedSplit::separate(double* left, double* right,
                          double* transL, double* transR,
                          double* tonalL, double* tonalR,
                          int frames) noexcept {
    if (!left || !right || !transL || !transR || !tonalL || !tonalR ||
        frames <= 0) {
        return;
    }
    // Misma alimentación que process(), sin línea de seco ni fundido:
    // las corrientes salen puras, con la latencia de 384 muestras.
    // Las primeras 384 muestras salen en 0.0 (cebado de la STFT).
    // El drenaje va ENTRELAZADO con la alimentación (mismo motivo que
    // en process(): el anillo de salida es de 1024 y una llamada larga
    // lo desbordaría antes de drenar).
    int outPos = 0;  // próxima muestra de salida a escribir
    for (int i = 0; i < frames; ++i) {
        const std::size_t ii = static_cast<std::size_t>(i);
        const double l = std::isfinite(left[ii]) ? left[ii] : 0.0;
        const double r = std::isfinite(right[ii]) ? right[ii] : 0.0;
        inPendL_[static_cast<std::size_t>(inPendCount_)] = l;
        inPendR_[static_cast<std::size_t>(inPendCount_)] = r;
        ++inPendCount_;
        if (inPendCount_ >= kHop) {
            inPendCount_ = 0;
            runFrame(1);
        }
        while (outLen_ > 0 && outPos < frames) {
            const std::size_t oo = static_cast<std::size_t>(outPos);
            transL[oo] = outTransL_[static_cast<std::size_t>(outRp_)];
            transR[oo] = outTransR_[static_cast<std::size_t>(outRp_)];
            tonalL[oo] = outTonalL_[static_cast<std::size_t>(outRp_)];
            tonalR[oo] = outTonalR_[static_cast<std::size_t>(outRp_)];
            outRp_ = (outRp_ + 1) % kOutRingSize;
            --outLen_;
            ++outPos;
        }
    }
    // Cola sin emitir (la STFT va 384 muestras por detrás; y si frames
    // no es múltiplo del hop, el hop parcial queda pendiente): en 0.0.
    for (int i = outPos; i < frames; ++i) {
        const std::size_t ii = static_cast<std::size_t>(i);
        transL[ii] = 0.0;
        transR[ii] = 0.0;
        tonalL[ii] = 0.0;
        tonalR[ii] = 0.0;
    }
}

}  // namespace ivanna::fused
