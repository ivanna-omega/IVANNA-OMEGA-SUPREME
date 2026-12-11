// fused_listener_room.cpp — OPERADOR #3, MODELO OYENTE+SALA ("SALA VIVA").
// Ver fused_listener_room.hpp para el mapeo de motores.
#include "fused/fused_listener_room.hpp"

#include "fused/living_room/living_room.hpp"
#include "spatial/RirDataset.hpp"

#include <algorithm>
#include <mutex>
#include <vector>

namespace ivanna::fused {

namespace {

// 518-V1-B4 — FUGA DE LAZO DEL CAMPO DIFUSO CON IR (ver diffuseRirWet):
// con difusión pura (g=1) el SDRF atrapa la energía del arranque y los
// productos de su propia modulación lenta sin decaer (THD+N -60.6 dB
// @1 kHz en la sala con BRIR, medido ronda H5). La fuga es un RT60
// largo, proporcional al RT60 de la sala, para que la cola RIR siga
// mandando en el decaimiento temprano y el carácter/RT60 no cambien
// (verificado en la ronda H6: cola tras ráfaga).
constexpr float kDiffuseLeakMultiple = 3.0f;  // fuga RT60 = mult × rt60Sec
constexpr float kDiffuseLeakMinSec = 1.0f;
constexpr float kDiffuseLeakMaxSec = 4.5f;
// 518-V1-B4 — CORRELACIÓN DEL WET SIN IR (ver processChunk): el SDRF
// alimentado por el seco es un all-pass casi prompt, coherente con el
// seco (Re(H) ≈ 0.94 a 1 kHz, medido ronda H2); la mezcla de potencia
// constante supone wet descorrelado y suma en amplitud (+1.46 dB).
constexpr double kWetCoherenceRho0 = 0.7;

// Perfil auditivo para HearingAdaptationEngine. El motor solo tiene dos
// mandos reales: el sellado (ganancia de graves) y la pérdida en 4/8 kHz
// (ganancia de agudos); ver recalculate() en HearingAdaptationEngine.hpp:
//   lowGain  = 1 + (1 - seal) * 0.75
//   highGain = clamp(10^(avgLoss4k8k / 40), 0.8, 2.0) * (1 - fatiga*0.25)
// HARMAN es una aproximación con esos dos mandos, no una curva Harman
// medida; CUSTOM es un audiograma moderado fijo hasta que la superficie
// de control tenga entrada de audiograma real.
ivanna::spatial::AudiogramProfile profileFor(int hearingProfile) noexcept {
    ivanna::spatial::AudiogramProfile p{};
    p.ear_tip_seal_factor = 1.0f;  // FLAT: lowGain 1.0, highGain 1.0
    if (hearingProfile == 1) {     // HARMAN
        p.ear_tip_seal_factor = 0.47f;  // lowGain 1.40 (+2.9 dB graves)
        p.loss_4khz_db = 2.0f;
        p.loss_8khz_db = 2.0f;  // highGain 10^(2/40) = 1.12 (+1.0 dB)
    } else if (hearingProfile == 2) {  // CUSTOM (placeholder)
        p.ear_tip_seal_factor = 0.70f;  // lowGain 1.225 (+1.8 dB graves)
        p.loss_4khz_db = 4.0f;
        p.loss_8khz_db = 6.0f;  // highGain 10^(5/40) = 1.33 (+2.5 dB)
    }
    return p;
}

}  // namespace

FusedListenerRoom::FusedListenerRoom() : bio_(0.5, 2.0) {
    controls_.clamp();
    applyControls();
}

void FusedListenerRoom::prepare(double sampleRate) noexcept {
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 &&
                   sampleRate <= 384000.0)
                      ? sampleRate
                      : 48000.0;
    // Scratch pre-reservado (hilo de control; process() no aloca).
    dryL_.assign(kFusedMaxBlockFrames, 0.0);
    dryR_.assign(kFusedMaxBlockFrames, 0.0);
    // Scratch del campo difuso SDRF (trozos de kChunkFrames).
    diffuseInL_.assign(kChunkFrames, 0.0);
    diffuseInR_.assign(kChunkFrames, 0.0);
    diffuseOutL_.assign(kChunkFrames, 0.0);
    diffuseOutR_.assign(kChunkFrames, 0.0);
    diffuse_.prepare(sampleRate_);
    rir_.setSampleRate(static_cast<int>(sampleRate_));
    roomEq_.prepare(static_cast<float>(sampleRate_));
    modalNotch_.prepare(sampleRate_);
    applyControls();
    // FALLO 5: la BRIR sintetizada se horneó con la SR vigente en su
    // momento (p. ej. 48 kHz por defecto en el ctor); si prepare() corre
    // a otra SR, se re-hornea a la SR vigente — igual que
    // HolosOperator::prepare, que sintetiza a su SR de prepare(). Solo
    // pre-stream (!processed_): a mitad de stream la BRIR queda como
    // está, igual que en HOLOS·Ω (que jamás re-sintetiza tras prepare()).
    // Una IR de dataset (setRir) nunca se sobrescribe aquí.
    // AUDIT P2: salvo si el prepare anterior fue el fallback de process()
    // (fallbackPrepared_): entonces un prepare() real SÍ re-hornea.
    if ((!processed_ || fallbackPrepared_) && rirSynthesized_ &&
        rir_.needsMasterStudioBrirSynthesis(synthRt60_,
                                            static_cast<int>(sampleRate_))) {
        rir_.synthesizeMasterStudioBrir(synthRt60_,
                                        static_cast<int>(sampleRate_));
        rirWarmed_ = false;
    }
    // RIR REAL (2026-12-03): si la IR vigente es de dataset y cambia la
    // SR (pre-stream), se recarga re-resampleada a la SR vigente — mismo
    // patrón que la BRIR de arriba. Sin esto la IR quedaría a la SR vieja
    // y su RT60 efectivo cambiaría. Solo pre-stream, igual que arriba.
    if ((!processed_ || fallbackPrepared_) && !rirSynthesized_ && datasetRt60_ > 0.0f &&
        static_cast<int>(sampleRate_) != datasetSr_) {
        tryLoadDatasetRoom(datasetRt60_, static_cast<float>(sampleRate_));
    }
    if (rir_.isLoaded() && !rirWarmed_ && (!processed_ || fallbackPrepared_)) warmupRir();
    fallbackPrepared_ = false;  // este prepare() fue real, no fallback
    prepared_ = true;
}

void FusedListenerRoom::setControls(const ListenerRoomControls& c) noexcept {
    controls_ = c;
    controls_.clamp();
    applyControls();
}

void FusedListenerRoom::reset() noexcept {
    hearing_.reset();
    bio_.reset();
    diffuse_.reset();
    diffuseActive_ = false;
    roomEq_.prepare(static_cast<float>(sampleRate_));
    modalNotch_.reset();
    applyControls();  // prepare() resetea los targets del EQ; reponerlos
}

void FusedListenerRoom::setRir(const float* irL, const float* irR, int irLen) noexcept {
    if (!irL || !irR || irLen <= 0) return;
    rir_.load(irL, irR, irLen);
    // Una IR de dataset reemplaza a la BRIR sintetizada: prepare() no
    // debe re-sintetizar por encima de ella (FALLO 5).
    rirSynthesized_ = false;
    synthRt60_ = -1.0f;
    rirWarmed_ = false;
    // Warm-up pre-stream (sin audio real corriendo): asienta wetNow_ a 1.0
    // para que la recuperación del wet sea exacta desde el primer bloque.
    if (!processed_) warmupRir();
}

// FALLO 5 (Fusión Magistral, 2026-11-18): misma BRIR Master Studio
// determinista que HolosOperator::prepare (RirConvolver::
// synthesizeMasterStudioBrir — seeds fijos, taps tempranos ITU-R BS.1116
// y cola con decaimiento exp(-60 dB en rt60)); mismo (rt60, sr) da la
// IR bit-idéntica a la que suena en HOLOS·Ω. Hilo de control.
bool FusedListenerRoom::synthesizeMasterStudioBrir(float rt60S) noexcept {
    const float rt60 = std::clamp(std::isfinite(rt60S) ? rt60S : 0.34f,
                                  0.18f, 1.80f);
    // No-op si esa (rt60, sr) ya está cargada: las llamadas repetidas del
    // snapshot (mismo RT60) no cuestan nada y nunca realocan.
    if (!rir_.needsMasterStudioBrirSynthesis(rt60,
                                             static_cast<int>(sampleRate_))) {
        return rir_.isLoaded();
    }
    rir_.synthesizeMasterStudioBrir(rt60, static_cast<int>(sampleRate_));
    synthRt60_ = rt60;
    rirSynthesized_ = true;
    // La IR vigente ya no es de dataset (la BRIR la reemplazó).
    datasetRt60_ = -1.0f;
    datasetSr_ = 0;
    rirWarmed_ = false;
    // Warm-up pre-stream, igual que setRir().
    if (!processed_) warmupRir();
    return rir_.isLoaded();
}

// RIR REAL (2026-12-03): ver fused_listener_room.hpp. El dataset es
// perezoso y compartido por todas las salas fusionadas del proceso
// (daemon + Ruta A): el CSV se parsea una sola vez; cada WAV se carga
// bajo demanda (uno por sala). La selección es por RT60 puro
// (findNearestByRT60): el RT60 es el criterio que define la sala que
// suena; el volumen y la distancia ya están codificados en la RIR medida.
bool FusedListenerRoom::tryLoadDatasetRoom(float rt60S, float sampleRateHz) noexcept {
    const float rt60 = std::isfinite(rt60S) ? rt60S : 0.34f;
    const int sr = (sampleRateHz >= 8000.0f && sampleRateHz <= 384000.0f)
                       ? static_cast<int>(sampleRateHz)
                       : 48000;
    // No-op: esa (rt60, sr) de dataset ya está cargada.
    if (!rirSynthesized_ && datasetRt60_ == rt60 && datasetSr_ == sr) {
        return rir_.isLoaded();
    }
    static Ivanna::RirDataset dataset;
    static std::mutex datasetMutex;
    static bool datasetTried = false;
    static bool datasetLoaded = false;
    std::vector<float> irL, irR;
    int wavSr = 0;
    size_t idx = 0;
    {
        std::lock_guard<std::mutex> lock(datasetMutex);
        if (!datasetTried) {
            datasetTried = true;
            datasetLoaded = dataset.load("/data/adb/ivanna_omega/rir");
        }
        if (!datasetLoaded || dataset.roomCount() == 0) return false;
        idx = dataset.findNearestByRT60(rt60);
        // Sin sala cercana el dataset no representa el RT60 pedido:
        // false y manda la BRIR sintetizada (que sí sintetiza cualquier
        // RT60). El rango embebido es 0.4255–0.7263 s.
        if (std::fabs(dataset.meta(idx).rt60S - rt60) > 0.15f) return false;
        if (!dataset.loadImpulseResponse(idx, irL, irR, wavSr) ||
            irL.empty()) {
            return false;
        }
    }
    if (wavSr != sr) {
        Ivanna::RirDataset::resampleLinear(irL, wavSr, sr);
        Ivanna::RirDataset::resampleLinear(irR, wavSr, sr);
    }
    // El convolver trunca duro a MAX_IR_TOTAL (66048 muestras = 344 ms
    // @192 kHz, 1.376 s @48 kHz; a 16 kHz cabe la IR completa de 1.0 s).
    // La ventana T20 (-5..-25 dB) de estas salas cae dentro de los
    // primeros ~300 ms, así que el RT60 percibido se conserva aunque la
    // cola se recorte.
    const int irLen = static_cast<int>(std::min<size_t>(
        irL.size(), static_cast<size_t>(Ivanna::RirConvolver::MAX_IR_TOTAL)));
    if (irLen <= 0) return false;
    setRir(irL.data(), irR.data(), irLen);
    datasetRt60_ = rt60;
    datasetSr_ = sr;
    return rir_.isLoaded();
}

void FusedListenerRoom::applyControls() noexcept {
    // 1. Perfil auditivo.
    hearing_.setProfile(profileFor(controls_.hearingProfile));

    // 3. Corrección de sala, instancia propia, cut-only (Fase 4).
    roomEq_.setCutOnly(true);
    roomEq_.setTarget(controls_.roomCorrDb);

    // 3b. Notch modal P1 (Frente B 517): pico 171.5 Hz de la sala de Esse.
    // La geometría es la de SALA VIVA (living_room: 7.0 x 4.0 m, altura
    // nominal 2.5 m): la doble coincidencia (4,0,0)+(0,7,0) en 171.5 Hz
    // no depende de la altura; si la altura real es 3.0 m la triple
    // coincide en el mismo 171.5 Hz. Sin prominencia medida el spec es
    // inválido y el notch queda OFF (bypass bit-exacto).
    {
        living_room::RoomGeometry salaViva;
        const living_room::ModalNotchSpec spec = living_room::modalNotchSpec(
            salaViva, static_cast<double>(controls_.modalPeakProminenceDb),
            static_cast<double>(controls_.modalPeakTempC));
        if (spec.valid) {
            modalNotch_.setTarget(spec.freqHz, spec.q, spec.gainDb);
        } else {
            modalNotch_.setTarget(171.5, 26.4, 0.0);
        }
    }

    // 6. Geometría: roomSizeM = profundidad de la sala; el layout de
    //    referencia (3.83 x 7.00 x 2.83 m) se escala proporcionalmente para
    //    que oyente y altavoces queden dentro de la sala.
    geometry_ = ivanna::spatial::RoomGeometryConfig{};
    const float scale = controls_.roomSizeM / 7.0f;
    geometry_.roomWidthM *= scale;
    geometry_.roomDepthM *= scale;
    geometry_.roomHeightM *= scale;
    geometry_.listenerX *= scale;
    geometry_.listenerY *= scale;
    geometry_.listenerZ *= scale;
    for (int i = 0; i < ivanna::spatial::RoomGeometryConfig::kNumSpeakers; ++i) {
        geometry_.speakerX[static_cast<std::size_t>(i)] *= scale;
        geometry_.speakerY[static_cast<std::size_t>(i)] *= scale;
        geometry_.speakerZ[static_cast<std::size_t>(i)] *= scale;
    }
    schroederHz_ = geometry_.schroederFrequencyHz(controls_.rt60Sec);
    // Limitador físico del wet: sala viva (T60>=1.2 s) -> wet 0; sala seca
    // (T60<=0.5 s) -> wet íntegro; entre medias, rampa lineal.
    effectiveWet_ = ivanna::spatial::RoomGeometryConfig::
        limitSyntheticReverbWetForRoomT60(controls_.roomWet, controls_.rt60Sec);

    // 4. SAF: el latente dorado SOFA (214 sujetos, horneado) acopla el
    //    convolver (claridad temprana, decorrelación tardía, delta RT60,
    //    escala del wet). Idempotente: el mismo latente siempre.
    rir_.applySofaCoupling(ivanna::master::kMasterSafGoldenQ);
    rir_.setSampleRate(static_cast<int>(sampleRate_));
}

void FusedListenerRoom::warmupRir() noexcept {
    if (!rir_.isLoaded()) return;
    // Dos búferes separados: process() escribe L y luego lee R; con el
    // mismo búfer, R leería la salida de L.
    // PART1-FIX (stack-overflow HrtfGateWhenOrbeOff, 2026-12-10): eran
    // double zL[512]/zR[512] EN PILA (8192 B); el compilador los inlinaba
    // en prepare()/setRir()/synthesizeMasterStudioBrir() y la cadena
    // rebasaba los 8 MB de pila. En heap no cuestan pila.
    std::vector<double> zL(512, 0.0), zR(512, 0.0);
    rir_.setWetDry(1.0f);
    // wetNow_ es un one-pole por muestra con ws = exp(-1/(sr*0.010))
    // (AUDIT P2: antes era fijo a 48k). 0.17 s lo asientan a 1 - e^-17
    // (~4e-8 de residuo) a toda SR: 8192 muestras @48k (idéntico),
    // 32640 @192k.
    const int warmSamples =
        std::max(8192, static_cast<int>(std::ceil(0.17 * sampleRate_)));
    for (int i = 0; i < warmSamples; i += 512) rir_.process(zL.data(), zR.data(), 512);
    rirWarmed_ = true;
}

void FusedListenerRoom::processChunk(double* l, double* r, const double* dryL,
                                     const double* dryR, int n) noexcept {
    // 5. BioControl 5D: sin sensor (Fase 0) es identidad exacta; el lazo se
    //    mantiene alimentado con etaStar = eta0 (su fail-closed §3.4).
    bio_.update(static_cast<double>(n) / sampleRate_, bio_.eta0());

    // 2. RIR + campo difuso SDRF (la sala):
    // El campo difuso es la red unitaria SDRF (guías Weil/GUE + reflexión
    // Householder + all-pass Gray-Markel + Kerr + techo softReflect ≤0.95),
    // alimentada con los controles que YA hay: effectiveWet_ es la puerta
    // y la mezcla de potencia constante (igual que el RIR); rt60Sec es el
    // decaimiento del lazo solo sin IR cargada (con IR la cola RIR ya
    // decae y el campo solo la difunde, con fuga de lazo finita RT60
    // ~3× rt60Sec — 518-V1-B4, ver diffuseRirWet); ρ_E = effectiveWet_.
    // Con effectiveWet_ = 0 el campo no corre y su estado se limpia: la
    // cadena con todo apagado sigue bit-exacta (Regla de Oro).
    if (effectiveWet_ > 0.0f) {
        const double ws = rir_.isLoaded()
            ? std::max(1e-6, static_cast<double>(rir_.wetScale())) : 1.0;
        if (rir_.isLoaded()) {
            rir_.setWetDry(1.0f);
            rir_.process(l, r, n);
            // out = 0.32*in + 0.82*ws*wet. Recuperar el wet puro, difundirlo
            // (con fuga de lazo finita, 518-V1-B4) y recomponer con la
            // misma forma.
            diffuseRirWet(l, r, dryL, dryR, n, ws);
        } else {
            // Sin IR cargada el campo difuso ES la sala: el seco alimenta
            // la red y su salida es el wet (con decaimiento RT60 propio).
            // out = 0.32*dry + 0.82*wetDifuso (misma forma que el convolver).
            diffuseFromDry(l, r, dryL, dryR, n);
        }
        // Mezcla de potencia constante gDry^2 + gWet^2 = 1 (sin cambios:
        // la fórmula es la misma porque el wet llega con la misma forma).
        // 518-V1-B4: SIN IR cargada la mezcla es de potencia CORRELADA
        // (ver abajo); con IR la mezcla de potencia es correcta y no se
        // toca (el test RirConstantPowerMix pincha esa ley con ruido).
        double gWet = static_cast<double>(effectiveWet_);
        double gDry = std::sqrt(std::max(0.0, 1.0 - gWet * gWet));
        if (!rir_.isLoaded()) {
            // El wet sin IR es el SDRF alimentado por el seco: un all-pass
            // casi prompt (|H| ~0.98, fase ~16° @1 kHz, medido ronda H2),
            // es decir, COHERENTE con el seco — la mezcla de potencia
            // constante (que supone wet descorrelado) suma en amplitud:
            // +1.46 dB @1 kHz en la sala sola (+1.5 dB plano <2 kHz) y
            // +3.36 dB con TΩ en cadena, recortando el tono a -3 dBFS
            // (35,896 muestras en techo). Con IR cargada el wet es la
            // cola RIR (retardada, descorrelada) y la mezcla de potencia
            // ya es correcta (+0.07 dB medido): ahí NO se corrige.
            // Corrección: escalar (gDry, gWet) por
            //   s = 1/sqrt(1 + 2·gDry·gWet·rho0),
            // la mezcla de potencia para un wet con correlación rho0 con
            // el seco (rho0 = Re(H_SDRF) a 1 kHz ≈ 0.94, medido H2).
            // Barrido medido (test 20h + test 20): rho0 0.0/0.7/0.8/0.9
            // da sala sola a 1 kHz +1.46/+0.32/+0.18/+0.04 dB y s1 a
            // roomWet 0.22 118/40/35/17 muestras en techo. Se elige 0.7:
            // 0.8 y 0.9 tumban la ablación NO_BRAIN a 100 Hz a -64.6/
            // -64.5 dB (bajo el listón -70 dB); 0.7 la deja en -82.23 dB
            // y la media multitono en -0.18 dB. A 1 kHz la ablación
            // NO_BRAIN cae de -93.61 a ~-82.8 dB con CUALQUIER rho0>0
            // (cancelación fortuita entre campo y sala que el cambio de
            // nivel deshace; sigue pasando el listón con margen).
            // Preserva el cociente wet/dry y el RT60/cola (solo baja el
            // nivel absoluto ~1.1 dB); la ganancia neta a 1 kHz queda
            // ~0 dB y la sala sola deja de recortar.
            const double s =
                1.0 / std::sqrt(1.0 + 2.0 * gDry * gWet * kWetCoherenceRho0);
            gWet *= s;
            gDry *= s;
        }
        const double b = gWet / (0.82 * ws);
        const double a = gDry - 0.32 * b;
        for (int i = 0; i < n; ++i) {
            l[i] = a * dryL[i] + b * l[i];
            r[i] = a * dryR[i] + b * r[i];
        }
        diffuseActive_ = true;
    } else if (diffuseActive_) {
        diffuse_.reset();
        diffuseActive_ = false;
    }

    // 3. Corrección de sala cut-only (no-op bit-exacto si targets en 0).
    roomEq_.process(l, r, n);

    // 3b. Notch modal P1 (171.5 Hz): no-op bit-exacto si está OFF.
    modalNotch_.process(l, r, n);
}

// Recupera el wet puro del convolver, lo difunde con el campo SDRF (con
// fuga de lazo finita RT60 ~3× rt60Sec, 518-V1-B4: drena la energía
// atrapada sin tocar el decaimiento temprano de la cola RIR) y recompone
// la salida con la misma forma (0.32*in + 0.82*ws*wetDifuso), in-place
// sobre l/r.
void FusedListenerRoom::diffuseRirWet(double* l, double* r, const double* dryL,
                                      const double* dryR, int n, double ws) noexcept {
    // 518-V1-B4: fuga de lazo finita en vez de difusión pura (g=1). Medido
    // (ronda H5, test 20h): con g=1 el SDRF atrapa la energía del arranque
    // y los productos de su propia modulación lenta (AURA/Kerr/eta-KK) sin
    // decaer — THD+N -60.6 dB @1 kHz en la sala con BRIR (directa) y
    // -64.33 dB en cadena SOLO_ROOM, independiente del nivel (no es
    // saturación) y con decaimiento lento (~3.5 s). El SDRF directo con
    // g=1 da -46.43 dB y con rt60 0.34 s da -84.63 dB: el lazo sin pérdida
    // es la causa. La fuga (RT60 largo, ~3× el RT60 de la sala) drena esa
    // energía atrapada sin tocar el decaimiento temprano: la cola RIR
    // (0.34 s) sigue mandando en los primeros ~0.34 s y el carácter/RT60
    // medido se verifica en la ronda H6 (cola tras ráfaga).
    diffuse_.setRt60(std::clamp(kDiffuseLeakMultiple * controls_.rt60Sec,
                                kDiffuseLeakMinSec, kDiffuseLeakMaxSec));
    diffuse_.setDensity(effectiveWet_);
    for (int i = 0; i < n; ++i) {
        diffuseInL_[static_cast<std::size_t>(i)] =
            (l[i] - 0.32 * dryL[i]) / (0.82 * ws);
        diffuseInR_[static_cast<std::size_t>(i)] =
            (r[i] - 0.32 * dryR[i]) / (0.82 * ws);
    }
    diffuse_.process(diffuseInL_.data(), diffuseInR_.data(),
                     diffuseOutL_.data(), diffuseOutR_.data(), n);
    for (int i = 0; i < n; ++i) {
        l[i] = 0.32 * dryL[i] + 0.82 * ws * diffuseOutL_[static_cast<std::size_t>(i)];
        r[i] = 0.32 * dryR[i] + 0.82 * ws * diffuseOutR_[static_cast<std::size_t>(i)];
    }
}

// Sin IR: el seco alimenta el campo (con decaimiento RT60 propio) y la
// salida toma la forma del convolver (0.32*dry + 0.82*wetDifuso).
void FusedListenerRoom::diffuseFromDry(double* l, double* r, const double* dryL,
                                       const double* dryR, int n) noexcept {
    diffuse_.setRt60(controls_.rt60Sec);
    diffuse_.setDensity(effectiveWet_);
    diffuse_.process(dryL, dryR, diffuseOutL_.data(), diffuseOutR_.data(), n);
    for (int i = 0; i < n; ++i) {
        l[i] = 0.32 * dryL[i] + 0.82 * diffuseOutL_[static_cast<std::size_t>(i)];
        r[i] = 0.32 * dryR[i] + 0.82 * diffuseOutR_[static_cast<std::size_t>(i)];
    }
}

void FusedListenerRoom::process(double* left, double* right, int frames) noexcept {
    if (!left || !right || frames <= 0) return;
    if (isNeutral()) {
        // Bit-transparente, ganancia exactamente 1.0. Si el campo difuso
        // tenía estado (se apagó el wet), limpiarlo aquí (hilo de audio):
        // nunca libera energía almacenada como golpe al re-enganchar.
        if (diffuseActive_) {
            diffuse_.reset();
            diffuseActive_ = false;
        }
        return;
    }
    // AUDIT P2: el fallback a 48k queda marcado: si luego llega un
    // prepare() real, prepare() re-hornea/recarga/warmup una vez
    // (fallbackPrepared_) en vez de congelar la sala a 48k.
    if (!prepared_) { prepare(48000.0); fallbackPrepared_ = true; }  // una vez; aloca el scratch
    if (dryL_.size() < static_cast<std::size_t>(kFusedMaxBlockFrames) ||
        dryR_.size() < static_cast<std::size_t>(kFusedMaxBlockFrames) ||
        diffuseInL_.size() < static_cast<std::size_t>(kChunkFrames) ||
        diffuseInR_.size() < static_cast<std::size_t>(kChunkFrames) ||
        diffuseOutL_.size() < static_cast<std::size_t>(kChunkFrames) ||
        diffuseOutR_.size() < static_cast<std::size_t>(kChunkFrames)) {
        return;  // fail-closed: sin scratch no se procesa
    }

    // F2/486: proceso directo en double sobre los buffers del llamador
    // (sin conversión double<->float). El dry post-hearing se guarda
    // en dryL_/dryR_ para la mezcla RIR de potencia constante.
    int remaining = frames;
    int offset = 0;
    while (remaining > 0) {
        const int n = std::min(remaining, kFusedMaxBlockFrames);
        // 1. Perfil auditivo (FLAT = bypass: no se llama al motor).
        if (controls_.hearingProfile != 0) {
            hearing_.process(left + offset, right + offset,
                             static_cast<std::size_t>(n));
        }

        // PART1-3 (auditoría 2026-12-10, E-NAN-2): sanear la entrada
        // ANTES de guardar el dry. dryL_/dryR_ se guardan crudos y la
        // mezcla final de processChunk los usa tal cual
        // (l[i] = a*dryL[i] + b*l[i]): un NaN de entrada salía como NaN
        // aunque los sub-motores saneen sus propias entradas.
        for (int i = 0; i < n; ++i) {
            double& xl = left[offset + i];
            double& xr = right[offset + i];
            if (!std::isfinite(xl)) xl = 0.0;
            if (!std::isfinite(xr)) xr = 0.0;
        }

        // Dry post-hearing para la mezcla RIR de potencia constante.
        std::memcpy(dryL_.data(), left + offset,
                    static_cast<std::size_t>(n) * sizeof(double));
        std::memcpy(dryR_.data(), right + offset,
                    static_cast<std::size_t>(n) * sizeof(double));

        // Bio 5D + RIR + corrección de sala, en trozos de 128 frames.
        for (int c = 0; c < n; c += kChunkFrames) {
            const int m = std::min(kChunkFrames, n - c);
            processChunk(left + offset + c, right + offset + c,
                         dryL_.data() + c, dryR_.data() + c, m);
        }

        offset += n;
        remaining -= n;
    }
    // PART1-3 (E-NAN-2): saneo de salida. Con la entrada saneada la salida
    // debe ser finita; esto cierra la puerta a cualquier NaN generado por
    // un sub-motor (RIR/SDRF/corrección) sin tocar el audio finito.
    for (int i = 0; i < frames; ++i) {
        if (!std::isfinite(left[i])) left[i] = 0.0;
        if (!std::isfinite(right[i])) right[i] = 0.0;
    }
    processed_ = true;
}

}  // namespace ivanna::fused
