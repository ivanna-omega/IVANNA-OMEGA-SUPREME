// © 2026 Luis Uriel Pimentel Pérez — GORE TNS. All rights reserved.
// fused_field.cpp — OPERADOR DE CAMPO UNIFICADO (#2 de la Fusión Magistral).
// Envuelve SIN TOCAR: HolosOperator (núcleo, Fase B −102.79 dB intacta) →
// OmniField → HyperStateOperator (Phi, XTC interno apagado).
// Ver fused_field.hpp para el mapeo completo de controles.
#include "fused/fused_field.hpp"

namespace ivanna::fused {

void FusedField::prepare(double sampleRate) noexcept {
    const double sr = (std::isfinite(sampleRate) && sampleRate >= 8000.0 &&
                       sampleRate <= 192000.0)
                          ? sampleRate
                          : 48000.0;
    sampleRate_ = sr;
    holos_.prepare(static_cast<float>(sr));
    omni_.prepare(static_cast<float>(sr));
    phi_.prepare(static_cast<float>(sr));
    prepared_ = true;
    pushParamsToEngines();
}

void FusedField::setControls(const FieldControls& c) noexcept {
    controls_ = c;
    controls_.clamp();
    pushParamsToEngines();
}

void FusedField::setOutputMode(OmegaOutputMode mode) noexcept {
    // PARCHE v2.6: escribe en controls_.mode (única fuente de verdad);
    // outputMode_ queda como espejo. UNKNOWN (0) fail-closed a HEADPHONES.
    // GENEZI se conserva como tal (evol-holos): el holograma pasa en
    // Genezi; solo SPEAKERS lo apaga (isSpeakers()).
    const OmegaOutputMode m = (mode == OmegaOutputMode::SPEAKERS)
                      ? OmegaOutputMode::SPEAKERS
                      : (mode == OmegaOutputMode::GENEZI)
                          ? OmegaOutputMode::GENEZI
                          : OmegaOutputMode::HEADPHONES;
    controls_.mode = m;
    outputMode_ = m;
    pushParamsToEngines();
}

void FusedField::pushParamsToEngines() noexcept {
    // ── HOLOS (núcleo; se envuelve, no se toca) ──────────────────────────
    HolosParams hp;
    // Puerta Genezi (Fallo 3a): en SPEAKERS el GreenKernel binaural
    // (ITD/ILD + pinna, renderBins) y la cola difusa rir_ (Master Studio,
    // decorrelación tardía entre oídos) no tienen sentido: amount → 0
    // deja a HolosOperator en passthrough tras su fade de salida, y
    // diffuse → 0 corta la alimentación del término difuso. En
    // HEADPHONES, valores vivos de siempre (amount del usuario,
    // diffuse del campo — ATREVIDA 502, directiva Esse 2026-11-24).
    // Unificación 2.5.509 (paso 5): diffuse ya NO es un 0.85f fijo aquí;
    // lo manda FieldControls.diffuse (default 0.85, mismo valor vivo).
    hp.amount = isSpeakers() ? 0.0f : controls_.amount;
    hp.diffuse = isSpeakers() ? 0.0f : controls_.diffuse;
    // 518-V1 (F4): en bocinas (SPEAKERS/GENEZI) el núcleo Green va a
    // identidad (ver HolosParams::greenBypass): re-renderizar dirección
    // binaural sobre bocinas colapsa el ILD (6→3.34 dB medido). En
    // audífonos Green sigue vivo.
    hp.greenBypass = ivanna::omega_output_is_speakers_like(controls_.mode);
    // 518-V1-B3: en bocinas el estimador de azimut θ de HOLOS va a 0
    // (spread 0 → θ=0 en todas las bandas → ITD 0, sin re-render de
    // dirección). Medido (test 20g G1, HolosOperator directo, tono 1 kHz
    // ILD 6 dB): con spread 1.2 el estimador fija θ ≈ −60°..−90° por
    // banda (b07 −1.571 rad) y la rotación ITD por banda inyecta un IPD
    // que el mezclado κ=0.3 convierte en ILD percibido 12.42 dB (neutro
    // 3.14 dB) y genera THD+N directo −47.42 dB por la θ no uniforme
    // entre bandas; con spread 0: ILD percibido 3.14 dB (= neutro) y
    // THD+N directo −75.52 dB. En bocinas la dirección ya la trae la
    // escena y la sala la vuelve a mezclar (misma física que F4: la
    // pre-compensación correcta es dipolar/XTC, no binaural); en
    // audífonos spread sigue en 1.2, como siempre.
    hp.spread = ivanna::omega_output_is_speakers_like(controls_.mode)
                    ? 0.0f
                    : controls_.spread;
    // v2.5.522 (D4): distancia/proximidad/ancho del usuario (antes
    // quedaban los defaults de HolosParams y los sliders eran
    // decorativos). Sin puerta extra de bocinas (como warmth/gamma):
    // con greenBypass el núcleo Green ya no re-renderiza ILD ni
    // proximidad en bocinas; el operador decide el resto. Defaults =
    // HolosParams (0.35 m / 6.0 dB / 1.0): sin cambio de sonido.
    hp.distanceM = controls_.distanceM;
    hp.proximityDb = controls_.proximityDb;
    hp.width = controls_.width;
    hp.gamma = controls_.gamma;
    hp.roomRt60 = controls_.roomRt60;
    // Guarda validada (v2.5.411): el K nunca recibe más de 0.002.
    // 518-V1-B3 (modo sombra en bocinas): el término K es
    // intrínsecamente generador de IMD — medido (test 20g G2, Holos
    // directo, bitono SMPTE): IMD −71.85 dB con harmonics 0.002,
    // −125.56 dB con harmonics 0; en cadena aporta +0.54 dB de IMD
    // (−61.48 → −62.02 dB, G4 HARM0) con ILD/THD+N/mono/ganancia/
    // bandas/P8 bit-idénticos y 0 efecto en el transitorio s1 (G5).
    // A 0.002 su aporte audible es prácticamente nulo (cabecera de
    // HolosOperator.hpp), así que en bocinas va a 0; en audífonos
    // sigue en 0.002, como siempre (audífonos no se tocan).
    hp.harmonics = ivanna::omega_output_is_speakers_like(controls_.mode)
                       ? 0.0f
                       : std::clamp(controls_.harmonics, 0.0f, kHolosHarmonicsMaxValidated);
    hp.warmth = controls_.warmth;
    // Bombeo CERO: pumping=0 → dynamics=1.0 (Γ dinámica de HOLOS como
    // hoy, sin compresión extra); pumping=1 → dynamics=0 (Γ dinámica off).
    hp.dynamics = 1.0f - controls_.pumping;
    // Defaults ATREVIDA 502 (directiva Esse 2026-11-24): distanceM 0.35,
    // spread 1.2, proximityDb 6.0, diffuse 0.85, width 1.0, headTracking
    // true, bandCount 24, EQ plano.
    holos_.setParams(hp);

    // ── OmniField (campo unificado IVANNA, después de HOLOS) ─────────────
    // Unificación 2.5.509 (paso 5): OmniField tiene su propio amount
    // (FieldControls.omniAmount, default 1.0 = valor vivo); antes tomaba
    // el amount de HOLOS. Ver nota de comportamiento en fused_controls.hpp.
    ivanna::omnifield::OmniParams op;
    op.amount = controls_.omniAmount;  // amount propio de OmniField
    op.headTracking = false;       // sin pose: la escena se auto-estima
    omni_.setParams(op);

    // ── Phi (después de HOLOS+Omni, como en la cadena viva) ──────────────
    phi_.setAmount(controls_.phiAmount);
    phi_.setRoutePreset(static_cast<ivanna::spatial::HyperRoutePreset>(controls_.phiPreset));
    // XTC interno APAGADO: la cancelación de diafonía vive en el
    // Operador Espacial (#1); aquí duplicarla pelearía con Γ.
    phi_.setXtcEnabled(false);
}

void FusedField::process(double* left, double* right, int frames) noexcept {
    if (left == nullptr || right == nullptr || frames <= 0) return;
    if (isNeutral()) return;  // bit-transparente, ganancia exactamente 1.0
    if (!prepared_) return;   // fail-closed: prepare() primero

    // F2/486: los tres motores corren en double extremo a extremo; ya no
    // hay conversión double→float→double por bloque. Motores en serie, en
    // trozos de 128 frames como la cadena viva.
    int remaining = frames;
    int offset = 0;
    while (remaining > 0) {
        const int chunk = std::min(remaining, kFusedMaxBlockFrames);
        for (int off = 0; off < chunk; off += kChunkFrames) {
            const int m = std::min(kChunkFrames, chunk - off);
            double* l = left + offset + off;
            double* r = right + offset + off;
            holos_.process(l, r, m);
            omni_.process(l, r, m);
            phi_.processBlock(l, r, m);
        }
        // Saneo fail-closed (no-finito → 0.0) sobre la salida double.
        for (int i = 0; i < chunk; ++i) {
            const double l = left[offset + i];
            const double r = right[offset + i];
            left[offset + i] = std::isfinite(l) ? l : 0.0;
            right[offset + i] = std::isfinite(r) ? r : 0.0;
        }
        offset += chunk;
        remaining -= chunk;
    }
}

void FusedField::reset() noexcept {
    holos_.reset();
    omni_.reset();
    phi_.reset();
}

}  // namespace ivanna::fused
