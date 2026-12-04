#pragma once
// fused_split.hpp — SPLIT ESTRUCTURAL HPSS (v2.5.522, FORMATO .ivanna).
//
// Separación armónico/percusiva por STFT (median filtering, Fitzgerald
// 2010 — la misma familia que usa Eventide SplitEQ, sin copiar su
// implementación): la magnitud del espectrograma se filtra con una
// mediana en TIEMPO por bin (lo estable en tiempo es tonal) y una
// mediana en FRECUENCIA por frame (lo estable en frecuencia es
// transitorio: un click es ancho en frecuencia, estrecho en tiempo).
// Máscaras suaves tipo Wiener por bin: M_tonal = T²/(T²+R²),
// M_trans = 1 − M_tonal (suman 1 siempre → reconstrucción perfecta
// cuando ambas ganancias están en 1.0).
//
// Diseño: analysis-ivanna/STRUCTURAL_SPLIT_DISENO_2026-11-19.md.
// La FFT la aporta fftRadix2Double (fused/unified_field_kernel.hpp,
// N ≤ 512, double, sin malloc). STFT propia, compacta y RT-segura:
// N=512, hop=128 (la misma rejilla que la STFT TΩ de la cadena),
// ventana Hann periódica, OLA con normalización 1/1.5.
//
// Posición: ETAPA DE ACONDICIONAMIENTO a la entrada de FusedChain
// (antes de NEURO·Ω). NO es un 8º operador: no reordena los 7
// canónicos (NEURO → ORBE → HOLOS → SALA → VOLTERRA → ARMONÍA →
// PULSO) y no tiene wet por operador ni telemetría de operador.
//
// Semántica (fused_controls.hpp, SplitControls):
//   salida = transientAmount · T + tonalAmount · H, con T + H = entrada.
//   (0.0, 1.0) = BYPASS bit-exacto (el split no corre; default).
//
// Reglas duras:
//  - Bypass bit-exacto: con controles neutros process() NO toca el
//    buffer (in-place: lo deja como está). Sin STFT, sin FFT. El
//    enganche parte con el wet en 0 y la historia reseteada, así los
//    primeros frames parciales no suenan.
//  - Protección de tasa (v2.5.525 Fase 3, 384 kHz — auditoría Gemini
//    §4): a fs > 96 kHz la ventana N=512 cae a <5.33 ms (1.33 ms a
//    384k, resolución frecuencial 8× peor) y la FFT corre 8× más
//    veces por segundo; N no puede escalar (kMaxUnifiedFft = 512).
//    Por encima de 96 kHz la etapa se BYPASEA (bit-exacto, sin STFT):
//    process() es passthrough y isNeutral() es true aunque los
//    controles no sean neutros. Los controles se siguen guardando
//    (readback intacto) y al volver a ≤96 kHz la etapa se re-activa
//    con prepare(). A 96 kHz exactos sigue activa (el umbral es
//    estrictamente mayor).
//  - Latencia mientras está ACTIVO: N − hop = 384 muestras (~8 ms
//    @ 48 kHz), constante. El enganche/desenganche se funde con un wet
//    por muestra (~20 ms) contra el seco SIN retrasar (mismo patrón que
//    el wet de cadena: seco vs procesado con retardo), así no hay clic
//    ni salto de retardo audible. En bypass la latencia es 0
//    (passthrough directo, sin retardo).
//  - Sin malloc / locks / I-O en process(). Todos los buffers son
//    miembros de tamaño fijo, reservados en prepare().
//  - Fail-closed: entrada no finita → 0.0; sample rate inválido → 48 kHz.
//  - La historia de magnitudes se resetea al activarse (nunca se mezcla
//    historia rancia del bypass con la señal nueva).
//
// Lo que NO es (fuera de este pase, queda en la tabla de cobertura):
// trans_eq/tonal_eq (EQ por corriente), trans_dyn/tonal_dyn
// (dinámica por corriente) y solo_trans/solo_tonal del diseño §4.
// Este pase honra transient_amount/tonal_amount del .ivanna.json,
// que es lo que el formato promete.

#include "fused/fused_controls.hpp"

#include <array>
#include <complex>
#include <cstddef>

namespace ivanna::fused {

class FusedSplit {
public:
    // STFT: N=512, hop=128 (misma rejilla que TΩ), 257 bins.
    static constexpr int kFftN = 512;
    static constexpr int kHop = 128;
    static constexpr int kBins = kFftN / 2 + 1;
    // Mediana temporal: 9 frames causales (~24 ms @ 48 kHz, hop 128).
    static constexpr int kTimeMedianLen = 9;
    // Mediana frecuencial: 17 bins centrados (~1.6 kHz de ancho).
    static constexpr int kFreqMedianLen = 17;
    // Tasa máxima con HPSS activo (v2.5.525 Fase 3): por encima, bypass.
    static constexpr double kHpssMaxSampleRate = 96000.0;
    // Latencia de la etapa activa, en muestras (N − hop).
    static constexpr int kLatencySamples = kFftN - kHop;  // 384
    // Fundido de enganche/desenganche del wet, en segundos.
    static constexpr double kWetFadeSeconds = 0.020;

    FusedSplit() = default;
    FusedSplit(const FusedSplit&) = delete;
    FusedSplit& operator=(const FusedSplit&) = delete;

    void prepare(double sampleRate) noexcept;
    void setControls(const SplitControls& c) noexcept;
    SplitControls controls() const noexcept { return controls_; }
    void process(double* left, double* right, int frames) noexcept;
    // Solo tests/diagnóstico: escribe las dos corrientes por separado
    // (transitoria y tonal, sin mezcla wet ni ganancias de control
    // aplicadas como mezcla: cada salida es su corriente pura, con la
    // misma latencia de 384 muestras). Misma pipeline que process().
    void separate(double* left, double* right,
                  double* transL, double* transR,
                  double* tonalL, double* tonalR, int frames) noexcept;
    bool isNeutral() const noexcept { return controls_.isNeutral() || rateBypassed_; }
    // Bypass por tasa vigente (Fase 3): true si prepare() vio fs > 96 kHz.
    // Lo lee FusedChain/tests para saber que el split no corre aunque los
    // controles no sean neutros. Solo lo cambia prepare().
    bool rateBypassed() const noexcept { return rateBypassed_; }
    // Wet vigente del fundido (0 = seco, 1 = split pleno). Lo lee
    // FusedChain para saber si aún hay cola de fundido.
    double wet() const noexcept { return wet_; }
    int latencySamples() const noexcept { return kLatencySamples; }
    void reset() noexcept;
    static const char* name() noexcept { return "SPLIT"; }

private:
    // Un frame STFT (un hop): analiza 128 muestras nuevas, emite 128.
    // mode: 0 = combinado (una IFFT con la máscara mezclada por las
    // ganancias de control), 1 = separado (dos IFFT, una por corriente).
    void runFrame(int mode) noexcept;
    // Mediana de `n` valores (n impar, n ≤ 17): ordenación por inserción
    // sobre una copia en stack. Sin malloc.
    static double medianOf(const double* v, int n) noexcept;

    SplitControls controls_{};
    double sampleRate_ = 48000.0;
    // Bypass por tasa (Fase 3): true si fs > 96 kHz. Lo fija prepare();
    // reset() NO lo toca (es función de la tasa preparada, no del estado).
    bool rateBypassed_ = false;
    double wet_ = 0.0;       // fundido vigente 0..1 (por muestra)
    double wetStep_ = 0.0;   // paso por muestra hacia el objetivo
    bool targetActive_ = false;

    // Ventana Hann periódica (análisis y síntesis, misma tabla).
    std::array<double, kFftN> win_{};
    // Historia de entrada (últimas N muestras por canal, lineal con
    // desplazamiento por hop) y acumulador OLA (mismo esquema).
    std::array<double, kFftN> histL_{}, histR_{};
    std::array<double, kFftN> olaL_{}, olaR_{};
    std::array<double, kFftN> olaTransL_{}, olaTransR_{};
    std::array<double, kFftN> olaTonalL_{}, olaTonalR_{};
    // Espectro del frame vigente (complejo, por canal) + magnitudes.
    std::array<std::complex<double>, kFftN> specL_{}, specR_{};
    std::array<double, kBins> magL_{}, magR_{};
    // Historia de magnitudes para la mediana temporal: anillo de
    // kTimeMedianLen frames × kBins × 2 canales.
    std::array<std::array<std::array<double, kBins>, 2>, kTimeMedianLen> magHist_{};
    int magHistWp_ = 0;      // próxima ranura del anillo
    int magHistCount_ = 0;   // frames válidos en el anillo (≤ 9)
    // Máscaras del frame vigente (por bin, por canal).
    std::array<double, kBins> maskTransL_{}, maskTransR_{};
    // Buffer de síntesis IFFT (reutilizado por ambas corrientes).
    std::array<std::complex<double>, kFftN> synth_{};
    // Hop entrante parcial (0..127 muestras por canal) y FIFO de salida
    // (anillo, hasta 1024 muestras por canal: un frame emite 128 y el
    // llamador puede pedir menos).
    std::array<double, kHop> inPendL_{}, inPendR_{};
    int inPendCount_ = 0;
    static constexpr int kOutRingSize = 1024;
    std::array<double, kOutRingSize> outL_{}, outR_{};
    std::array<double, kOutRingSize> outTransL_{}, outTransR_{};
    std::array<double, kOutRingSize> outTonalL_{}, outTonalR_{};
    int outRp_ = 0, outWp_ = 0, outLen_ = 0;
    // NOTA: el fundido wet mezcla el seco SIN retrasar (la entrada
    // vigente) con la salida STFT retrasada 384 muestras — el mismo
    // patrón del wet de cadena (seco vs procesado con retardo). No hay
    // línea de seco retrasado: el fundido es continuo (sin salto de
    // retardo) y en bypass la latencia es 0.
};

}  // namespace ivanna::fused
