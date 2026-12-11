#pragma once
// fused_chain.hpp — FUSIÓN MAGISTRAL (2026-11-18, directiva de Esse).
//
// La cadena ÚNICA de los 8 operadores fusionados. Núcleo C++ compartido:
// la MISMA clase corre en Ruta A (app, nativeProcess/JNI, DSPBridge) y en
// Ruta B (efecto en el HAL, omega_process / IvannaFusionEngine). Cada ruta
// instancia su propio FusedChain; los OPERADORES (el código) son los mismos
// en ambas — nada de un operador que solo exista en una ruta.
//
// Orden canónico de la cadena (flujo de señal, igual en ambas rutas):
//   0 NEURO·Ω (cerebro) → 1 ORBE·Ω (espacial) → 2 HOLOS·Ω (campo) →
//   3 SALA VIVA (oyente+sala) → 4 VOLTERRA·Ω (transductor) →
//   5 ARMONÍA (tonal) → 6 PULSO (dinámica)
//
// El cerebro corre primero: su guardián AntiDolby se actualiza con el
// bloque actual y su modulación (widener/EQ/spread) se aplica a los
// operadores que siguen en ese mismo bloque. El control de inmersión del
// upmixer (PULSO.upmixImmersivity) se enruta a ORBE·Ω (el upmixer HOA vive
// ahí, unidad indivisible con el decoder).
//
// Matched-LUFS: ganancia neta 0.0 dB SOLO EN NEUTRO (bit-transparente:
// cada operador no toca el buffer; el puente float↔double es exacto en
// ambos sentidos para valores float) y como objetivo NOMINAL de P8 (el
// trim compensa la pérdida medida). La cadena enganchada sin trim NO es
// 0.0 dB: P0 mide −6.065/−6.274 dB en banda ancha y ALL7 −14.18 dB
// (test_p1p4_ablation.cpp; ver tests/p1p4_golden_rule.md).
//
// NOTA HONESTA — DOUBLE INTERNO EN LOS 8 OPERADORES (v2.5.486, 2026-11-20;
// reemplaza la nota "DOUBLE SOLO EN LAS FRONTERAS" del 2026-11-18, que ya
// NO es cierta): la labor grande pasó el plano de SEÑAL a double 64-bit
// en los 8 operadores (commits b10266c2 + 4c04b26f; CUERPO RESONANTE se
// sumó en 2.5.532, también en double): ORBE·Ω, HOLOS·Ω (Φ/OmniField),
// SALA VIVA, VOLTERRA·Ω, ARMONÍA, PULSO, CUERPO RESONANTE y NEURO·Ω
// corren su matemática interna en double; los envoltorios float de compat
// (X = float histórico bit-idéntico, Xd = double) quedan para la API
// externa y para la ruta Hexagon/DSP (el DSP es float por hardware). El
// plano de CONTROL queda float/cuantizado POR DISEÑO (TinyML,
// clasificador, LSTM int8, tracker, NPE/LIF/EEG de Φ, audiograma,
// geometría, ClosedLoopController, LIFPool32, BiquadEnvelopeBank).
//
// PISOS MEDIDOS (2026-11-20, tests/test_double_floor.cpp, 1 kHz, −3 dBFS,
// 1 s en régimen permanente, medidor con piso ~−310 dB). La meta THD+N
// −200 dB NO se cumple en toda la cadena — y este es el desglose honesto:
//   - Cadena lineal enganchada HEADPHONES (ORBE+SALA+ARMONÍA+PULSO-lineal,
//     campo/VOLTERRA/NEURO fuera por carácter): −180.80 dB. El límite lo
//     pone ORBE: su convolución HRTF corre en double pero los DATOS
//     HRTF/PCA que alimenta son float32 — el piso es el de los datos, no
//     el de la aritmética. 40 dB mejor que el piso float32 (~−140 dB).
//     Subir a −200 dB exigiría HRTF en double (datos + interpolación).
//   - SALA + ARMONÍA solos: −297.35 dB (piso del medidor): la matemática
//     double de la convolución RIR y del EQ es numéricamente perfecta.
//   - SPEAKERS con TΩ apagado: −296.74 dB (el render SPEAKERS es perfecto).
//   - TΩ en SPEAKERS: −40.04 dB — bandas laterales a ±375 Hz (tasa de hop
//     128) con periodo de 3 hops: la etapa espectral modula el tono a la
//     tasa de frame (carácter en tono estacionario, no ruido numérico).
//   - Campo enganchado (amount 0.5/phi 0.5): −17.32 dB — el TONO EMERGENTE
//     de OmniField (convergencia Kuramoto, default ON): un tono real a
//     884 Hz (−17.6 dB) junto al fundamental. Es FUNCIÓN del campo, no
//     error numérico (con convergence=false baja a −75.7 dB; Phi solo
//     −123.37 dB por su bucle cerrado). Por eso el campo queda FUERA del
//     test de piso: con tono puro su carácter domina cualquier medida.
//   - CPU por hop (128 muestras = 2667 µs): p50 ~200 µs/hop en host
//     (13x de margen) — el double cabe sobrado en realtime.
// El −303.89 dB en neutro sigue siendo cadena transparente sin matemática;
// el THD+N activo −5.49/−6.48 dB (ThdAtEngaged) sigue siendo carácter
// intencional, no precisión. Nada de esto vende double donde hay carácter.
//
// F1/472 (2026-11-18) — TΩ CONECTADO, DOBLE EN LA CADENA:
// [F-11, auditoría 2026-12-10: SUPERSEDED 2026-11-20 por la nota v2.5.486
//  de arriba — los operadores seriales pasaron el plano de SEÑAL a
//  double 64-bit; la frase "siguen con matemática interna float32" de
//  abajo ya NO es cierta y se deja solo como registro histórico.]
// La etapa espectral TΩ (ver miembros tOmega* abajo) corre en double
// 64-bit de extremo a extremo: Reloj 2 compila M[k] (T_XTC Kirkeby
// mono-renormalizado × fase mínima cepstral × espacial) y Reloj 1 la
// aplica con 1 FFT + 1 IFFT empaquetadas L+jR, hop 128, 257 bins. En
// SPEAKERS sustituye a la matriz volumétrica WOLA (mismo rol XTC, un
// solo kernel); en HEADPHONES M = I y la etapa se salta a coste cero
// (el render espacial vive en ORBE·Ω/HOLOS·Ω seriales; migrarlo al
// compilador espectral es F3). Los 8 operadores seriales SIGUEN con
// matemática interna float32: sus archivos están fuera del ámbito de
// este ítem (los tiene otro hijo) y NO se tocaron. El THD+N activo NO
// se mueve con el double interno: −5.49/−6.48 dB es carácter intencional
// del procesado (el piso float32 está ~−140 dB), no cuantización; el
// test ThdAtEngaged lo mide y lo reporta tal cual, sin vender mejora.
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

#include "fused/fused_controls.hpp"
#include "fused/unified_controls.hpp"  // FUSIÓN HOMOGÉNEA 518 (Vía 3): resolutor único de controles
#include "fused/acoustic_twin/acoustic_twin.hpp"  // gemelo + calibración P3 (call site)
#include "fused/fused_spatial.hpp"
#include "fused/fused_field.hpp"
#include "fused/fused_listener_room.hpp"
#include "fused/fused_transducer.hpp"
#include "fused/fused_tonal.hpp"
#include "fused/fused_dynamics.hpp"
#include "fused/fused_resonator.hpp"  // 7. CUERPO RESONANTE (2.5.532)
#include "fused/fused_brain.hpp"
#include "fused/fused_split.hpp"  // 6b. Split estructural HPSS (v2.5.522)
#include "fused/ivanna_apex_kernel.hpp"  // IVANNA-APEX: splitter + delay Lagrange
#include "fused/perceptual_conservation.hpp"  // 8. Árbitro de campo (2026-11-21)
#include "fused/total_conservation/total_conservation.hpp"  // P7 (CORONA, cableado 2026-11-24)
#include "fused/experience_compiler/experience_compiler.hpp"  // P8 (CORONA, cableado 2026-11-24)
#include "fused/experience_compiler/experience_adapter.hpp"  // P8.4: el llamador vive aquí (2026-11-30)
#include "fused/living_room/living_room.hpp"  // P9 (CORONA, cableado 2026-11-24, solo modelo/datos)
#include "fused/unified_field_kernel.hpp"  // TΩ: kernel 2×2 64-bit (F1/472)
#include "fused/tenth_dimension_action.hpp"  // CORONA D10 (2026-11-25): kernel LTI + árbitro
#include "portal/hcr/PortalHcrTypes.hpp"  // PHA-6 V2 HCR (2.5.520): contrato (siempre presente)
// PHA-6 V2 — renderer/compiler de los frentes 8–9 (Fase 2): solo si
// existen en el árbol. Sin ellos, el cableado HCR compila en modo
// referencia (HCR OFF, legacy intacto) y se activa solo al entregarse
// los headers, sin tocar este archivo. Las APIs son las fijadas por el
// encargo (HcrRenderer::prepare/publishPlan/process/setBypass/reset/
// telemetry/planActive; compileN0Plan/compile/validatePlan como funciones
// libres en portal::hcr — HcrPlanCompiler NO es una clase);
// si el frente 8–9 las entrega distintas, la compilación falla en alto
// (CI) en vez de cablear en silencio contra otra firma.
#if defined(__has_include)
#  if __has_include("portal/hcr/HcrRenderer.hpp")
#    ifndef IVANNA_HCR_RENDERER_AVAILABLE
#      define IVANNA_HCR_RENDERER_AVAILABLE 1
#    endif
#    include "portal/hcr/HcrRenderer.hpp"
#  endif
#  if __has_include("portal/hcr/HcrPlanCompiler.hpp")
#    ifndef IVANNA_HCR_COMPILER_AVAILABLE
#      define IVANNA_HCR_COMPILER_AVAILABLE 1
#    endif
#    include "portal/hcr/HcrPlanCompiler.hpp"
#  endif
#  if __has_include("portal/hcr/RoomModalStateSpace.hpp")
#    ifndef IVANNA_HCR_MODEL_AVAILABLE
#      define IVANNA_HCR_MODEL_AVAILABLE 1
#    endif
#    include "portal/hcr/RoomModalStateSpace.hpp"
#  endif
#endif

namespace ivanna::fused {

// Telemetría para FotoHolo (módulo propio en Ruta B, NO fusionado — es foto
// holográfica, no audio): lee el ancho espacial de ORBE·Ω, las salidas del
// guardián AntiDolby y el estado por operador. FotoHoloBarkMeter corre su
// propio banco Bark sobre el audio; esta telemetría le da el resto.
struct FusedTelemetry {
    float spatialWidth = 1.0f;       // ancho efectivo de ORBE·Ω
    float guardianWidener = 1.0f;    // guardián AntiDolby (NEURO·Ω)
    float guardianEqBoostDb = 0.0f;
    float guardianSpread = 1.0f;
    float guardianIntensity = 0.0f;
    // Arbitraje del Fallo 3 (pushEffectiveControls): escala de Phi aplicada
    // por el presupuesto tonal (1.0 = sin recorte) y si la aproximación
    // Harman de SALA VIVA quedó suprimida por tener dueño la curva.
    float tonalBudgetPhiScale = 1.0f;
    bool hearingHarmanSuppressed = false;
    // FUSIÓN HOMOGÉNEA 518 (Vía 3): dueño único de la curva Harman tras la
    // resolución unificada (U3): 0 nadie, 1 ARMONÍA, 2 Φ, 3 SALA VIVA.
    HarmanOwner harmanOwner = HarmanOwner::kNone;
    int dominantGenre = 0;           // género del clasificador (NEURO·Ω)
    float genreConfidence = 0.0f;
    bool active[8] = {};             // por operador, en el último bloque (8 con CUERPO, 2.5.532)
    bool brainAuto = true;           // NEURO·Ω en AUTO
    // ── GEMELO ACÚSTICO + CALIBRACIÓN P3 (call site, 2026-11-21) ─────────
    // true si la calibración P3 estimada del Genezi se aplicó en el
    // último bloque (modo SPEAKERS, calibración válida). false en
    // audífonos o si la calibración era inválida (fallback sin calibrar).
    bool twinCalibrationApplied = false;
    // Confianza HONESTA de la calibración aplicada (0.70 en la P3
    // estimada). 0.0 si no se aplicó ninguna calibración.
    float twinCalibrationConfidence = 0.0f;
};

// Contadores de ejecución por operador — verificación dual-ruta: cada
// operador debe ejecutar y medirse en Ruta A y en Ruta B.
struct FusedChainStats {
    std::uint64_t blocksProcessed[8] = {};
    std::uint64_t activeBlocks[8] = {};  // bloques donde el operador NO era neutro
    std::uint64_t totalBlocks = 0;
};

class FusedChain {
public:
    static constexpr int kNumOperators = 8;
    // 0 NEURO·Ω, 1 ORBE·Ω, 2 HOLOS·Ω, 3 SALA VIVA, 4 VOLTERRA·Ω, 5 ARMONÍA, 6 PULSO, 7 CUERPO RESONANTE.
    static const char* operatorName(int i) noexcept {
        switch (i) {
            case 0: return FusedBrain::name();
            case 1: return FusedSpatial::name();
            case 2: return FusedField::name();
            case 3: return FusedListenerRoom::name();
            case 4: return FusedTransducer::name();
            case 5: return FusedTonal::name();
            case 6: return FusedDynamics::name();
            case 7: return FusedResonator::name();
            default: return "?";
        }
    }

    FusedChain() = default;
    // No copiable (los operadores llevan estado y atomics).
    FusedChain(const FusedChain&) = delete;
    FusedChain& operator=(const FusedChain&) = delete;

    void prepare(double sampleRate) noexcept;
    void setControls(const FusedControls& c) noexcept;
    FusedControls controls() const noexcept { return userControls_; }

    // ── S12/510 — FUNDIDO DE APLICACIÓN POR HOP (SLEW) ───────────────────
    // El perfil descargado NO entra en escalón: setControlsRamped()
    // interpola cada parámetro continuo (EQ por banda, trim, amounts de
    // los operadores, compresor…) desde el valor vigente hasta el objetivo
    // en N hops de 128 muestras, ejecutada por el hilo de audio como parte
    // de su trabajo por hop existente (process() parte los chunks en
    // fronteras de hop mientras la rampa está activa; en régimen el coste
    // es cero y el comportamiento es bit-idéntico al anterior).
    //   · hops <= 0 → comportamiento anterior exacto (setControls
    //     inmediato, sin fundido). F3c (v2.5.512): los sliders y los
    //     perfiles ya NO usan este camino — van por setControlsRamped
    //     con 15–30 hops (40–80 ms, FusedRampPolicy); hops <= 0 queda
    //     como fallback (sin cambio que interpolar) y re-push.
    //   · hops > 0 → ese número de hops (acotado a kParamRampMaxHops).
    //   · La rampa es MONÓTONA por campo (lerp lineal entre extremos
    //     clampados) y ACOTADA: como mucho kParamRampMaxHops hops; al
    //     completarse, userControls_ ES el objetivo bit-exacto (snap
    //     final, sin deriva float). Los campos discretos (modo, curva,
    //     presets, bools) NO se interpolan: cambian con el snap final.
    //   · Un setControls() nuevo, setNeutral() o reset() CANCELAN la
    //     rampa y aplican de inmediato (gana el último: el motor termina
    //     en el objetivo más reciente, nunca queda a medias). Una rampa
    //     re-programada re-basa `from` en el valor interpolado vigente.
    //   · Un cambio de modo o de enganche de TΩ NO se rampea: delega en
    //     setControls() y lo cubre el fundido de modo existente (OUT 256
    //     / IN 512 muestras). Tampoco se programa rampa con un fundido
    //     de modo en curso.
    //   · HILO: igual que setControls — la programa el hilo de control
    //     (JNI) y la ejecuta el hilo de audio; miembros planos, sin lock
    //     nuevo (misma convención que userControls_).
    //   · Telemetría S13: paramRampActive()/paramRampRemainingHops() son
    //     el punto de enganche para la puerta A/B «sin clip durante la
    //     ventana de aplicación» — el Organismo debe muestrear
    //     levelMaxDbfs mientras la rampa está activa, no solo después.
    //     PENDIENTE DE MEDICIÓN FÍSICA: levelMaxDbfs + escucha de Esse
    //     en la primera aplicación real de la v1.1 (no medida aquí).
    // Reutiliza el patrón de slew de la casa (fundido de modo en muestras,
    // kModeFadeOutSamples/kModeFadeInSamples; precedente Volterra ~18 ms).
    static constexpr int kParamRampHopSamples = 128;  // hop del motor
    static constexpr float kParamRampMaxDbPerHop = 0.5f;  // tope conservador (§S12)
    static constexpr int kParamRampMaxHops = 32;   // ~85 ms @ 48 kHz
    static constexpr int kParamRampDefaultHops = 7;  // ~18 ms @ 48 kHz
    void setControlsRamped(const FusedControls& target, int hops) noexcept;
    // Hops que pide la regla conservadora §S12 para ir de `from` a `to`:
    // ceil(máx |Δ| en dB / 0.5) sobre trim/EQ por banda/umbral del
    // compresor/corrección de sala; 0 si no hay cambio; kParamRampDefaultHops
    // (~18 ms) si solo cambian parámetros sin unidad dB (amounts…); tope
    // kParamRampMaxHops. La v1.1 (+2/−2 dB por banda, trim −4 dB, umbral del
    // compresor −12 → −24 dB) pide 24: el umbral domina el cálculo.
    static int rampHopsFor(const FusedControls& from,
                           const FusedControls& to) noexcept;
    // Telemetría S13 (solo lectura, sin locks).
    bool paramRampActive() const noexcept { return paramRampTotalHops_ > 0; }
    int paramRampRemainingHops() const noexcept {
        return paramRampTotalHops_ > 0 ? (paramRampTotalHops_ - paramRampHopsDone_) : 0;
    }
    void setNeutral() noexcept;
    bool isNeutral() const noexcept { return userControls_.isNeutral(); }
    // PART1-2 (auditoría 2026-12-10, E-CHAIN-2): puerta del fast-path
    // neutro de Ruta B (IvannaFusionCore::processStereo). isNeutral() solo
    // no basta: con un fundido de modo pendiente, una rampa de parámetros
    // en curso o wets aún en 1.0, saltarse process() congela el fundido /
    // la rampa y la cadena queda en passthrough neutro aunque los controles
    // ya pidan otra cosa. En neutro estable (sin pendiente, sin rampa,
    // wets a 0) devuelve true y el ahorro de CPU se mantiene.
    bool neutralFastPathOk() const noexcept;
    void reset() noexcept;
    void setRouteTag(const char* tag) noexcept;
    const char* routeTag() const noexcept { return routeTag_; }

    // ── IVANNA-APEX (2026-11-18) — camino de transitorios ──────────────────
    // El splitter NLMS separa cada muestra en transitorio/sostenido. El
    // SOSTENIDO pasa por los 8 operadores (orden canónico, sin tocarlos).
    // El TRANSITORIO NO pasa por los operadores (ni STFT ni compresor):
    // se retrasa por la línea de Lagrange con el ITD fraccionario del
    // azimut de ORBE y se SUMA a la salida. Así los ataques no se
    // emborronan por la ventana FFT ni se comprimen. Default TRUE (Esse
    // ordenó cablearlo). Con apexEnabled=false, process() es bit-idéntico
    // al anterior (sin splitter ni suma).
    // La matriz volumétrica SÍ se cablea (2026-11-18, orden de Esse):
    // STFT WOLA al final de la cadena (ver setVolumetricEnabled). El oído
    // híbrido queda como componente verificado por test_ivanna_apex_kernel,
    // listo para la siguiente fase.
    void setApexEnabled(bool on) noexcept { apexEnabled_.store(on, std::memory_order_relaxed); }
    bool apexEnabled() const noexcept { return apexEnabled_.load(std::memory_order_relaxed); }

    // ── IVANNA-APEX: matriz volumétrica (XTC Genezi) ─────────────────────
    // Default TRUE. Con volumetricEnabled=false, process() es bit-idéntico
    // al anterior (sin STFT). La puerta isNeutral() tiene prioridad: en
    // neutro la matriz se salta aunque el flag esté en true.
    // SOLO SPEAKERS (470, crítica externa verificada): la matriz es XTC
    // para altavoces Genezi; en HEADPHONES no se aplica aunque el flag
    // esté en true (no hay diafonía que cancelar). El modo se lee de
    // userControls_.spatial.mode (Ruta A vía JNI, Ruta B vía
    // setFusedOutputMode); default HEADPHONES = matriz apagada (fail-closed).
    // F1/472: la implementación de esta etapa es la TΩ (compileTOmega +
    // applyTOmega, kernel 2×2 64-bit, hop 128 empaquetado); el WOLA
    // volumétrico (applyVolumetric) queda LEGACY — se conserva el código,
    // no se llama. v2.5.523: el interruptor de la etapa ES el slot
    // FusedControls::tOmegaEnabled (default true = sonido 522); este
    // setter directo sigue existiendo para tests y diagnóstico, y
    // setControls/setControlsRamped lo gobiernan desde el struct.
    // v2.5.523: si hay un fundido de modo en curso, el setter directo
    // también reescribe el flag del PENDIENTE (es la instrucción más
    // reciente y debe ganar: sin esto, applyModeFadePending()
    // restauraría el valor del struct y el setter directo quedaría
    // sin efecto — los tests de crosstalk que alternan la matriz con
    // setVolumetricEnabled tras setControls verían on ≡ off).
    void setVolumetricEnabled(bool on) noexcept {
        volumetricEnabled_.store(on, std::memory_order_relaxed);
        if (modeFadePendingValid_) modeFadePending_.tOmegaEnabled = on;
    }
    bool volumetricEnabled() const noexcept { return volumetricEnabled_.load(std::memory_order_relaxed); }

    // ── TΩ (F1/472): telemetría de la etapa espectral ────────────────────
    // Compilaciones Reloj 2 acumuladas (0 = la matriz aún no se compiló)
    // y si la etapa está enganchada ahora mismo (puerta: volumetricEnabled
    // && !neutral && altavoz — bocina plana o Genezi, evol-holos).
    // Solo lectura; sin locks.
    int tOmegaCompiles() const noexcept { return tOmegaCompiles_; }
    bool tOmegaActive() const noexcept {
        return volumetricEnabled_.load(std::memory_order_relaxed) && !isNeutral() &&
               ivanna::omega_output_is_speakers_like(userControls_.spatial.mode);
    }

    // ── PHA-6 V2 HCR — RUTA A (spec §9.4, V2.1 M2/M7, v2.5.520) ──────────
    // setHcrControls(): entrada de controles HCR (la llama el JNI, frente
    // 10). Off-RT: sanitiza (nivel del perfil cargado, ORBIT gated) y
    // recompila el plan. Sin controles explícitos, refreshHcrPlan() usa
    // defaultsActive20() cuando la salida es altavoces 2.0 (M2: ACTIVO).
    // setHcrProfile(): el JNI fija el nivel del perfil cargado (N0–N4) +
    // confianza de trayectoria + APROX en cada push (hcrPushRouteA) ANTES
    // de setHcrControls; sin push rige N1 Genezi (M4), el comportamiento
    // previo. 2.5.527: antes el nivel no viajaba — la cadena sanitizaba a
    // N1 fijo y el plan se estampaba en 0, así que la telemetría reportaba
    // N0 y la UI bloqueaba los sliders N1/N2 aunque el perfil N2 APROX
    // estuviera cargado (526: APK + módulo 526 + archivo instalado).
    // refreshHcrPlan(): compila el plan OFF-RT (plan N0 vía compileN0Plan
    // si los controles efectivos son el N0 activo; plan genérico vía
    // compile() + modelo sintético §10 en cualquier otro caso) +
    // validatePlan (cerrojo) + publishPlan. Lo llama setControls()/
    // prepare() en Ruta A y puede llamarlo el JNI tras un cambio de
    // controles. NUNCA lo llama el hilo de audio: process() solo lee
    // hcrArmed_ (atómico) y llama a process() del renderer. Devuelve false
    // si no hay plan usable (HCR OFF, ruta de referencia). Solo Ruta A
    // compila: en Ruta B setControls corre en omega_process (hilo RT) y el
    // HCR lo posee el renderer propio del efecto (omega_effect.cpp);
    // refreshHcrPlan() es no-op si el tag no es "RutaA". Sin renderer,
    // compilador o modelo (Fase 1: frentes 8–9 pendientes) devuelve false
    // siempre — no se inventa ningún plan. Telemetría HCR (ceros sin plan).
    // NOTA ξ (M2, tensión registrada por el frente 9 en HcrPlanCompiler):
    // el plan N0 publica ξ ≈ 0.06 (< 0.65) y NO se degrada: es el plan
    // activo especificado (mezcla 0.35). La degradación ξ < umbral vive
    // DENTRO de compile() para planes genéricos; el cableado NO la
    // re-aplica (doble degradación) ni la aplica al N0.
    void setHcrControls(const portal::hcr::HcrControlsV2& c) noexcept;
    // 2.5.527 — fija el perfil vigente para sanitize/estampado (ver
    // setHcrProfile en fused_chain.cpp). Solo hilo de control (JNI,
    // off-RT); el hilo de audio nunca lee estos miembros (el plan
    // publicado lleva el nivel estampado).
    void setHcrProfile(uint32_t profileLevel, float trajectoryConfidence,
                       bool aproxProfile) noexcept;
    portal::hcr::HcrControlsV2 hcrControls() const noexcept { return hcrControls_; }
    bool refreshHcrPlan() noexcept;
    portal::hcr::HcrTelemetryV2 hcrTelemetry() const noexcept;
    // 2.5.531: resolución de graves RESUELTA del renderer (sub presente,
    // dueño del cruce, cruce Hz); sin plan publicado: 0/0/80 Hz.
    portal::hcr::HcrBassResolution hcrBassResolution() const noexcept;
    bool hcrArmed() const noexcept {
        return hcrArmed_.load(std::memory_order_acquire);
    }
    // true solo con renderer + compilador presentes (Fase 2).
    bool hcrAvailable() const noexcept {
#if defined(IVANNA_HCR_RENDERER_AVAILABLE) && defined(IVANNA_HCR_COMPILER_AVAILABLE)
        return true;
#else
        return false;
#endif
    }

    // Camino en double (núcleo). En neutro ningún operador toca el buffer.
    void process(double* left, double* right, int frames) noexcept;
    // Puente float para las rutas vivas (FusionEngine Ruta B, JNI Ruta A).
    // En neutro es bit-exacto en float (float→double→float es exacto).
    void processFloat(float* left, float* right, int frames) noexcept;

    FusedChainStats stats() const noexcept { return stats_; }
    FusedTelemetry telemetry() const noexcept { return telemetry_; }
    // ── BUG #2 release 513 (FÉLIX) ─────────────────────────────────────────
    // Operadores activos en el ÚLTIMO bloque procesado (telemetry_.active,
    // lo fija process() en cada bloque). Es la respuesta de la cadena a
    // "¿se está aplicando algo?": con controles enganchados es > 0 cuando
    // process() corre. Antes nadie lo leía fuera de tests: la UI mostraba
    // el contador ADE (Ruta A) como si fuera la cadena. Solo lectura.
    int appliedOperatorCount() const noexcept {
        int n = 0;
        for (int i = 0; i < kNumOperators; ++i)
            n += telemetry_.active[static_cast<std::size_t>(i)] ? 1 : 0;
        return n;
    }
    void resetStats() noexcept;

    // Acceso directo a los operadores (telemetría / tests).
    FusedBrain& brain() noexcept { return brain_; }
    FusedSpatial& spatial() noexcept { return spatial_; }
    FusedField& field() noexcept { return field_; }
    FusedListenerRoom& listenerRoom() noexcept { return listenerRoom_; }

    // ── Sala firma (slot JNI 62, ListenerRoomControls::signatureRoom) ──
    // Aplica el id al HRTF de ORBE (FusedSpatial::setSignatureRoom).
    // HILO: solo hilo de control (JNI, tras setControls/setControlsRamped).
    // NUNCA desde process(): el .sofa se parsea en el hilo que llama.
    // No toca userControls_ (el JNI ya puso el id ahí); solo el banco
    // HRTF. La rampa NO lo interpola (discreto): el JNI lo aplica en el
    // push, no en el snap final. No-op si el id ya es el vigente; false
    // sin tocar nada si el id es inválido o el .sofa no carga.
    bool applySignatureRoom(int id) noexcept;
    FusedTransducer& transducer() noexcept { return transducer_; }
    FusedTonal& tonal() noexcept { return tonal_; }
    FusedDynamics& dynamics() noexcept { return dynamics_; }
    FusedResonator& resonator() noexcept { return resonator_; }
    // 6b. Split estructural HPSS (acondicionamiento de entrada).
    FusedSplit& split() noexcept { return split_; }
    // Acceso a la capa de conservación (telemetría / Ruta B / tests).
    PerceptualConservation& conservation() noexcept { return conservation_; }
    const PerceptualConservation& conservation() const noexcept { return conservation_; }
    // ── CORONA D10 (2026-11-25) ─────────────────────────────────────────
    // Acceso al motor D10 (kernel LTI + árbitro + observador térmico).
    // Enabled por defecto (orden "todo prendido"); la distancia de
    // escucha viva es 3.0 m (sala documentada). Solo lectura de
    // telemetría en el camino caliente; setConfig es del hilo de UI.
    d10::TenthDimensionActionEngine& d10Engine() noexcept { return d10Engine_; }
    const d10::TenthDimensionActionEngine& d10Engine() const noexcept { return d10Engine_; }

    // ── GEMELO ACÚSTICO + CALIBRACIÓN — CALL SITE (2026-11-21/22) ────────
    // La calibración del Genezi vive embebida en el gemelo. Desde la
    // 2026-11-22 la de por defecto es la MEDIDA desde el barrido Farina
    // de la app (TwinCalibration::geneziPz1dMeasured(), confianza
    // honesta 0.80); la nota de voz (geneziPz1dVoiceNote(), 0.75) y la
    // P3 estimada (geneziPz1dEstimated(), 0.70) quedan como respaldo
    // documentado. FusedChain la consulta en runtime
    // (refreshTwinCalibration, en pushEffectiveControls, por bloque y
    // solo cuando cambia el modo o la calibración) y alimenta su
    // interventionScale a la conservación (applyTwinToConservation), que
    // es el camino vivo que ya consume esa escala en el hilo de audio.
    // El MPC sigue en sombra (sin instancia en el path vivo): su puente
    // (applyTwinToField) queda disponible para cuando el MPC se encienda;
    // la estimación queda expuesta aquí (twinEstimate()) para ese uso.
    //
    // setTwinCalibration: alimenta una calibración distinta (p. ej. una
    // MEDIDA futura: la app carga el JSON en Kotlin y puebla el struct).
    // Sin llamar, se usa la medida en WAV limpio del Genezi. Llamar antes de
    // process() o con la cadena parada (mismo patrón que setControls:
    // el struct se escribe en el hilo de UI y lo lee el de audio).
    // Una calibración inválida NO rompe nada: el refresh cae al estimado
    // sin calibrar (~0.46) y la conservación sigue con esa escala.
    void setTwinCalibration(const acoustic_twin::TwinCalibration& cal) noexcept;
    // Última estimación del gemelo aplicada (o vacía si aún no se
    // refrescó). Solo la escribe el hilo de audio; lectura best-effort.
    const acoustic_twin::AcousticTwinEstimate& twinEstimate() const noexcept {
        return twinEstimate_;
    }

    // ── CORONA P7–P10 — CABLEADO (2026-11-24, rama corona-cableado) ───────
    // P7 Conservación Total: certificado por reproducción, SOLO LECTURA.
    // totalConservationCertificate() construye el StageInput desde los
    // controles efectivos vigentes y devuelve el PlaybackCertificate
    // (estimateDelta por etapa + total). NO toca buffers ni controles y
    // NO cambia el sonido: la cadena no lo llama en el camino caliente;
    // lo lee quien quiera certificar una reproducción (log/UI). El códec
    // y el bit-exacto de la decodificación los aporta el llamador (la
    // cadena no conoce la fuente). Hoy el certificado es un PISO con
    // totalValid=false (3/9 etapas estimadas en neutro lossless): las
    // etapas sin medir quedan "sin estimar", nunca inventadas (ver el
    // header del módulo).
    total_conservation::PlaybackCertificate totalConservationCertificate(
        total_conservation::Codec codec, bool decodeBitExact,
        std::uint64_t trackIndex, std::uint32_t ivannaVersionCode) const noexcept;

    // P8 Compilador de Experiencia: intención → parámetros, tras un flag
    // default ON (orden Esse 2026-11-25, todo activo en la 502).
    // compileExperience() es función pura (compilar no toca el audio) y
    // funciona con el flag en OFF o en ON. applyCompiledExperience() es
    // la única que escribe controles, y SOLO con el flag en ON: con OFF
    // devuelve false y NO cambia nada. Con ON aplica los amounts a los
    // 8 operadores con escalar en FusedControls (ORBE→spatial.amount,
    // HOLOS→field.amount, SALA VIVA→listenerRoom.roomWet,
    // VOLTERRA→transducer.correction, ARMONÍA→tonal.amount (escalar
    // continuo P8, CORONA D10 2026-11-25), PULSO→dynamics.punch — pegada,
    // mapeo nominal —, CUERPO→resonator.amount, NEURO→brain.adaptation)
    // y el trim maestro RECOMPUTADO sobre los 8 aplicados en tonal.trimDb, así la
    // ganancia neta nominal de lo aplicado es 0.0 dB (Regla de Oro).
    // El trim usa la tabla nominal del MODO vigente (2026-12-01):
    // HEADPHONES +19.482 dB, GENEZI +14.652 dB (tablas medidas por
    // separado; la de HEADPHONES NO cierra en GENEZI, medido +2.060 dB
    // de neto). En GENEZI el trim YA NO está bloqueado: el bloqueo
    // interino (trim 0) del prototipo Fusión queda retirado al existir
    // la tabla GENEZI medida.
    // Mientras P8 esté habilitado, tonal.trimDb es el trim del
    // compilador (toma posesión del trim del usuario). En modo MANUAL
    // del cerebro, el clamp existente fuerza adaptation a 0 y el amount
    // NEURO de P8 queda en 0 (semántica vigente, no de P8).
    void setExperienceCompilerEnabled(bool on) noexcept {
        experienceCompilerEnabled_.store(on, std::memory_order_relaxed);
    }
    bool experienceCompilerEnabled() const noexcept {
        return experienceCompilerEnabled_.load(std::memory_order_relaxed);
    }
    experience_compiler::CompileResult compileExperience(
        const experience_compiler::ExperienceVector& target,
        const experience_compiler::ReachableRegion& region) const noexcept;
    bool applyCompiledExperience(
        const experience_compiler::CompileResult& compiled) noexcept;

    // P8.4 — LLAMADOR REAL (2026-11-30, rama feature/p8-caller-nominal).
    // La cadena ES el llamador del adaptador: guarda el estado mínimo
    // (AdapterState) y el objetivo E vigente, y los cruza con los dos
    // eventos que existen en producción:
    //   · setExperienceTarget(E): una intención E nueva declarada por el
    //     llamador (hoy solo por JNI; la UI/P8.5 la alimentará después).
    //     Evalúa con el adaptador y aplica si toca (la PRIMERA aplicación
    //     aplica de inmediato, diseño §6 paso 3; un cambio justificado
    //     mid-track se DIFERA y queda pendiente para el próximo cambio
    //     de sesión). Devuelve true si aplicó ahora. Un objetivo
    //     inválido (NaN / fuera de [0,1]) NO se guarda y devuelve false.
    //     Un objetivo válido pero incierto (incertidumbre media > 0.80)
    //     SÍ se guarda y devuelve false (modo seguro: kKeep).
    //   · noteExperienceSessionChange(trackId): el cambio de sesión/pista
    //     confirmado (el daemon lo publica por GET_STATUS y la app lo
    //     notifica por JNI desde el watchdog de IvannaGlobalEffectManager;
    //     ver experienceTrackToken()). El cambio lo decide el TOKEN:
    //     repetir el aviso con el mismo token no es un cambio de pista.
    //     Re-evalúa el objetivo vigente con trackChanged=true: aplica lo
    //     diferido si sigue justificado y, si no, avanza el token
    //     (noteTrackChange obligatorio aunque la decisión sea kKeep).
    //     Sin objetivo declarado es solo bookkeeping del token.
    //     Devuelve true si aplicó ahora.
    //   · experienceTrackToken(sessionId, sessionGen): token opaco de
    //     pista a partir del par del daemon. El gen delata la rotación
    //     por pista aunque el ID se reutilice (Qobuz reabre el player
    //     con el mismo ID); el ID distingue sesiones con el mismo gen
    //     tras un reinicio del daemon.
    // Reglas del adaptador (diseño §4/§6, sin tocar): distancia en E
    // > 0.20, |Δamount| ≤ 0.20 por operador, Δ mínimo 0.01,
    // incertidumbre media > 0.80 → modo seguro, máximo 1 re-aplicación
    // por pista, trim recomputado sobre lo aplicado (neta 0.0 dB dura),
    // inalcanzable declarado con su punto más cercano, nunca forzado.
    // Sin entrada de movimiento ni de nivel (regla provisional §7).
    // NADA audible sin ABX + decisión de Esse: sin objetivo declarado
    // (el estado inicial) el llamador no aplica nada y la cadena es
    // bit-idéntica a antes.
    static std::uint64_t experienceTrackToken(
        std::int32_t sessionId, std::uint64_t sessionGen) noexcept;
    void setExperienceRegion(
        const experience_compiler::ReachableRegion& region) noexcept;
    bool setExperienceTarget(
        const experience_compiler::ExperienceVector& target) noexcept;
    bool noteExperienceSessionChange(std::uint64_t trackId) noexcept;
    bool hasExperienceTarget() const noexcept {
        return hasExperienceTarget_;
    }
    experience_compiler::ExperienceVector experienceTarget() const noexcept {
        return experienceTarget_;
    }
    experience_compiler::AdapterState experienceAdapterState() const noexcept {
        return experienceAdapterState_;
    }
    experience_compiler::CompileResult experienceLastApplied() const noexcept {
        return experienceAdapterState_.lastApplied;
    }

    // P9 Sala Viva: el simulador es MODELO/DATOS para el gemelo, NO un
    // efecto activo. Estos métodos delegan en las funciones puras del
    // módulo con la geometría por defecto de la sala de Esse (4.0×7.0 m,
    // altura nominal 2.5 m, RT60 0.34 s). Ningún método toca audio y
    // ningún modo de sala se aplica en process(): convertir un modo en
    // efecto activo cambiaría el sonido sin ABX y queda explícitamente
    // NO cableado hasta la escucha en 3 posiciones por modo (gate P9).
    living_room::RoomGeometry livingRoomGeometry() const noexcept;
    living_room::RoomDeltaResult livingRoomDeltaDb(
        double listenerDistanceM) const noexcept;
    living_room::DeltaChangeResult predictLivingRoomDeltaChange(
        double fromM, double toM) const noexcept;
    living_room::ModeInfo livingRoomModeInfo(
        living_room::RoomMode mode) const noexcept;

    // P10 Gemelo Humano: SIN MIEMBRO en FusedChain, a propósito. Es un
    // BANCO DE PRUEBAS (registro por prueba: estímulo, respuesta,
    // tiempo, eje), no una etapa de audio: no procesa señal, no tiene
    // controles y no pertenece a la cadena. Su cableado es el registro
    // de su test en CTest (tests/CMakeLists.txt, test_human_twin) y su
    // .cpp NO se enlaza en los .so de la app. La UI de pruebas en la
    // app queda pendiente de las sesiones de Esse (P10.2).

    // ── Control del gemelo (orden de Esse, 2026-11-21) ───────────────────
    // Con la calibración aplicada, el gemelo CONTROLA la conservación:
    // si el usuario no fijó amount ni energyCap, se usan estos defaults
    // del gemelo. Sin el amount, la escala no haría nada
    // (0 × escala = 0); sin el techo, el solucionador nunca constriñe
    // (la ganancia es siempre 1.0: solo baja si el techo < energía
    // medida) y el control sería un placebo. El amount del usuario
    // (> 0) y un techo fijado por el usuario (< 1.0) siempre mandan.
    // Efectivo con la medida en WAV limpio (2026-11-22): 0.5 × 0.80 = 0.40.
    // El techo 0.8 solo recorta bandas por encima del 80% de energía
    // (exceso genuino); el recorte máximo a fondo de escala es ~3.7%
    // (no recorta de más).
    static constexpr float kTwinCalibratedDefaultConservationAmount = 0.5f;
    static constexpr float kTwinCalibratedDefaultConservationEnergyCap = 0.8f;

private:
    // Calcula los controles efectivos del bloque (usuario + modulación del
    // guardián + enrutado del upmix) y los empuja a los operadores.
    void pushEffectiveControls() noexcept;

    // ── TRONIDOS 493 — fundido de enganche + fundido de modo (2026-11-22) ──
    // Rampa wet por muestra: 30 ms (el doble del patrón de la casa de
    // 15 ms: el transitorio de cebado de los biquads de ARMONÍA — banda
    // grave de 60 Hz, τ ≈ 2.7 ms, con ringing de varios ms — no cabe en
    // 15 ms: con 15 ms ARMONÍA medía +5.3 dB de excess; con 30 ms el wet
    // sigue ≤0.18 en la ventana de medida de 256 muestras y el ringing
    // queda por debajo del slew natural). Paso = 1/(0.030·fs); 0.0 si fs
    // es inválida (el blend salta al objetivo: fail-closed, asignación
    // directa).
    static constexpr double kOpWetRampSeconds = 0.030;
    // Fundido de modo en muestras (no en tiempo: el hop es 128 muestras a
    // cualquier fs): OUT 256 (~5.3 ms @ 48 kHz), IN 512 (~10.7 ms).
    static constexpr int kModeFadeOutSamples = 256;
    static constexpr int kModeFadeInSamples = 512;
    double wetRampStep() const noexcept;
    // Mezcla seco/procesado con el wet del operador `op` (0..6), que avanza
    // por muestra hacia targetActive (1.0 si activo, 0.0 si neutro). dryL/dryR
    // es el seco guardado antes del operador (nullptr = sin seco: salta al
    // objetivo sin mezclar, fail-closed). Al llegar al objetivo, el resto
    // del chunk queda tal cual (bit-exacto: procesado si 1.0, seco si 0.0).
    void blendOperatorWet(double* l, double* r, const double* dryL,
                          const double* dryR, int frames, int op,
                          bool targetActive) noexcept;
    // Alimenta el anillo de historia de TΩ con la señal post-conservación
    // AUNQUE TΩ esté apagado (sin calcular frames): al engancharse, el
    // primer frame usa historia real y no ceros. Sin frames ni FFT: un
    // anillo por muestra, coste despreciable.
    void warmTOmegaHistory(const double* l, const double* r, int frames) noexcept;
    // Aplica los controles pendientes del cambio de modo (distribuye a los
    // operadores, fuerza un frame TΩ en la siguiente muestra si TΩ se
    // engancha) y pasa el fundido a IN. Se llama al llegar la ganancia a 0.
    void applyModeFadePending() noexcept;
    // ── S12/510 — fundido de aplicación por hop (slew) ───────────────────
    // Cancela la rampa (sin tocar userControls_: el motor se queda en el
    // valor interpolado vigente hasta que el llamador fije el nuevo).
    void cancelParamRamp() noexcept;
    // Avanza UN hop de la rampa: userControls_ = lerp(from, to, done/total);
    // al llegar al total, snap exacto a `to` y desactiva la rampa.
    void advanceParamRampHop() noexcept;
    // Reparte userControls_ a los 8 operadores (cuerpo de setControls sin
    // la detección de cambio de modo; lo usan setControls y el pendiente).
    void distributeControls() noexcept;

    // ── GEMELO ACÚSTICO + CALIBRACIÓN — CALL SITE (2026-11-21/22) ────────
    // Consulta la estimación del gemelo para el modo efectivo y alimenta
    // su interventionScale a la conservación. Solo recomputa cuando
    // cambia el modo o la calibración (la estimación es función pura de
    // parámetros estáticos; por bloque sería trabajo inútil).
    //   SPEAKERS: estimateCalibrated(esseGeneziCalibrated(),
    //     geneziPz1dMeasured()) -> escala 0.80 (confianza honesta).
    //     Calibración inválida -> estimate(esseGenezi()) sin calibrar
    //     (~0.46): la fórmula NO ve los valores derivados, así que no
    //     infla la confianza (eso daría 0.926 y sería mentir).
    //   HEADPHONES (u otro): la calibración del Genezi no aplica;
    //     escala 1.0 (sin cambio, comportamiento actual intacto).
    // Fail-closed en todas las capas: estimación inválida ->
    // applyTwinToConservation pone escala 1.0; amount=0 -> la escala no
    // toca el sonido (0 x escala = 0). Sin malloc/locks/I-O; seguro en
    // el hilo de audio.
    void refreshTwinCalibration(OmegaOutputMode mode) noexcept;
    // Calibración alimentada por la app (setTwinCalibration). Sin ella,
    // se usa la estimada del Genezi. El struct lo escribe el hilo de UI
    // y lo lee el de audio; el flag atómico ordena el traspaso.
    acoustic_twin::TwinCalibration twinCalibrationOverride_{};
    std::atomic<bool> twinCalibrationHasOverride_{false};
    std::atomic<bool> twinCalDirty_{true};  // true = refrescar en el próximo bloque
    bool twinCalReady_ = false;             // solo hilo de audio
    OmegaOutputMode twinCalMode_ = OmegaOutputMode::HEADPHONES;  // solo hilo de audio
    acoustic_twin::AcousticTwinEstimate twinEstimate_{};  // solo hilo de audio

    FusedBrain brain_;
    FusedSpatial spatial_;
    FusedField field_;
    FusedListenerRoom listenerRoom_;
    FusedTransducer transducer_;
    FusedTonal tonal_;
    FusedDynamics dynamics_;
    FusedResonator resonator_;  // 7. CUERPO RESONANTE (2.5.532).
    // ── 6b. SPLIT ESTRUCTURAL HPSS (v2.5.522, FORMATO .ivanna) ─────────
    // Etapa de acondicionamiento a la entrada de la cadena (antes de
    // NEURO·Ω), NO un 9º operador: no reordena los 8 canónicos ni tiene
    // wet por operador. Bypass bit-exacto por defecto (SplitControls
    // neutro); con controles activos corre su STFT (latencia 384
    // muestras mientras está activo, fundido wet ~20 ms).
    FusedSplit split_;
    // ── 8. CONSERVACIÓN PERCEPTUAL (árbitro de campo, 2026-11-21) ─────────
    // NO es un operador: arbitra tras los 8 + APEX, antes de TΩ. Apagado
    // por defecto (amount 0 = no toca el buffer, bit-exacto).
    PerceptualConservation conservation_;

    // ── TRONIDOS 493 — FUNDIDO DE ENGANCHE POR OPERADOR + FUNDIDO DE MODO (2026-11-22) ──
    // Medido en host (test_tronidos_layer_step, 2026-11-22): re-empujar el
    // mismo estado y cambiar UN parámetro con la cadena enganchada NO mete
    // escalón (excess −0.01…+0.03 dB); enganchar una capa desde neutro SÍ:
    // ARMONÍA +18.1, PULSO +14.6, NEURO +12.4, ORBE +11.3, HOLOS +7.1 dB.
    // Y el cambio de modo HEADPHONES→SPEAKERS dejaba la salida EXACTAMENTE
    // en 0 durante 2 bloques (512 muestras: la FIFO de TΩ arranca vacía).
    // El fix sigue el patrón de slew de la casa (per-muestra; 30 ms, ver
    // kOpWetRampSeconds: 15 ms no bastaba para el ringing de ARMONÍA):
    //   (a) WET POR OPERADOR: cada operador tiene un wet (0 = seco, 1 =
    //       procesado) que sube/baja por muestra hacia su objetivo
    //       (1 si el operador NO es neutro tras pushEffectiveControls, 0
    //       si lo es). La salida es seco + wet·(procesado − seco). En
    //       régimen (wet == objetivo) NO se mezcla nada: bit-exacto como
    //       antes, sin coste extra. Solo durante la rampa (15 ms tras un
    //       cambio) se guarda el seco y se mezcla. Si el paso de rampa es
    //       inválido, el wet salta al objetivo sin mezclar (fail-closed:
    //       asignación directa, jamás silenciar).
    //   (b) FUNDIDO DE MODO: un cambio de modo o de enganche de TΩ NO se
    //       aplica de golpe. setControls() lo deja PENDIENTE y la cadena
    //       sigue con los controles viejos mientras la ganancia de salida
    //       baja 1→0 en 256 muestras; al llegar a 0 se aplica el pendiente
    //       (con la historia de TΩ ya caliente — ver warmTOmegaHistory— y
    //       un frame forzado en la siguiente muestra) y la ganancia sube
    //       0→1 en 512 muestras. Sin bloques de 0 exacto y sin escalón en
    //       la frontera (la ganancia ya está en 0 cuando cambia el modo).
    //       Si llega otro cambio de modo durante el fundido, el pendiente
    //       se reemplaza (gana el último) y el fundido sigue desde la
    //       ganancia vigente (nunca se reinicia a 1.0: eso sería un escalón).
    //   (c) WET DE CADENA: misma mezcla sobre la salida final, con objetivo
    //       1 si la cadena no es neutra y 0 si lo es. Cubre el splitter
    //       APEX (engancha con la cadena y su transitorio se suma después
    //       de los operadores, fuera del alcance de los wets por operador).
    double opWet_[kNumOperators] = {};  // wet vigente por operador
    std::vector<double> wetDryL_, wetDryR_;  // seco de entrada por operador (scratch por chunk)
    // Wet a nivel de cadena (cubre lo que los wets por operador no ven:
    // el splitter APEX, que también engancha al pasar de neutro a activo
    // y cuyo transitorio se suma DESPUÉS de los operadores — con APEX
    // apagado el enganche ya es ~0 dB, con APEX es +1.1…1.7 dB). Misma
    // rampa (30 ms) y misma mezcla seco/procesado, sobre la salida final
    // (tras el techo, antes del fundido de modo). Objetivo: 1 si la cadena
    // no es neutra, 0 si lo es. En régimen no se mezcla nada (bit-exacto).
    double chainWet_ = 0.0;  // wet vigente de la cadena
    std::vector<double> chainDryL_, chainDryR_;  // seco de entrada de la cadena (scratch por chunk)
    // RE-SEED Γ (2026-11-26): true = el re-seed de HOLOS ya se pidió para
    // el enganche vigente (un solo re-seed por enganche). Se re-arme a
    // false en cada rampa nueva o fundido de modo; reset() lo deja en
    // true (sin rampa no hay transitorio que retener: los wets saltan
    // a objetivo y el estimador recién reseteado converge solo).
    bool holosReseedDone_ = false;
    // Fundido de modo: fase DONE = sin fundido (ganancia 1.0, sin coste).
    enum class ModeFadePhase { DONE, OUT, IN };
    ModeFadePhase modeFadePhase_ = ModeFadePhase::DONE;
    double modeFadeGain_ = 1.0;              // ganancia de salida del fundido de modo
    FusedControls modeFadePending_;          // controles nuevos en espera (cambio de modo)
    bool modeFadePendingValid_ = false;      // true = hay un pendiente por aplicar
    // ── S12/510 — fundido de aplicación por hop (slew) ───────────────────
    // Estado de la rampa (solo hilo de audio lo avanza; lo programa el hilo
    // de control con setControlsRamped — misma convención que userControls_).
    // totalHops_ == 0 significa SIN rampa (régimen: coste cero en process()).
    FusedControls paramRampFrom_;  // valor vigente al programar (o al re-basar)
    FusedControls paramRampTo_;    // objetivo (ya clampado)
    int paramRampTotalHops_ = 0;
    int paramRampHopsDone_ = 0;
    int paramRampHopPos_ = 0;  // muestras consumidas del hop vigente (0..127)
    // 6.4 (refinamiento 2026-11-26) — fundido al apagar el D10 en caliente.
    // d10EnabledSeen_ recuerda el último valor visto de D10 (process() lo
    // compara para detectar el apagado; default true = default de D10Config).
    // d10DisableFadePending_ = true mientras el fundido de salida por
    // apagado del D10 está en curso: la rama TΩ sigue usando el kernel LTI
    // (caliente, amplitud completa) y solo cambia a la ruta espectral cuando
    // la ganancia llega a 0 (applyModeFadePending limpia el flag): la ruta
    // espectral (WOLA, acumulador frío) se rellena durante el fundido de
    // entrada (512 muestras) en vez de sonar a ~1/4 de amplitud.
    bool d10EnabledSeen_ = true;
    bool d10DisableFadePending_ = false;

    FusedControls userControls_;
    double sampleRate_ = 48000.0;
    double chainTime_ = 0.0;  // tiempo monotónico de la cadena (s), para el tiempo perceptual de la conservación.
    char routeTag_[16] = "shared";
    FusedChainStats stats_;
    FusedTelemetry telemetry_;
    std::vector<double> scratchL_, scratchR_;  // puente float (processFloat)
    // ── IVANNA-APEX: camino de transitorios (ver setApexEnabled) ─────────
    // Splitter NLMS + 2 líneas de retardo Lagrange + workspace APEX.
    // Scratch por chunk (máx kFusedMaxBlockFrames) para trans/sust.
    apex::TransientOrthogonalSplitter64 apexSplitter_;
    apex::FractionalDelayLine64 apexDelayL_, apexDelayR_;
    apex::ApexWorkspace apexWs_;
    std::atomic<bool> apexEnabled_{true};
    std::vector<double> apexTransL_, apexTransR_, apexSustL_, apexSustR_;
    // ── IVANNA-APEX: matriz volumétrica (XTC Genezi, 2026-11-18) ─────────
    // STFT WOLA (N=512, hop=256, Hann solo en análisis, COLA exacta) que
    // aplica la matriz W por bin al FINAL de la cadena (corrección de
    // altavoz, última etapa, tras los 8 operadores y tras la suma de
    // transitorios APEX). W precalculada por bin en prepareVolumetric()
    // (spec Genezi: span 0.90 m, distancia 0.85 m, hw 0.02). Latencia
    // ~512 muestras (~10.7 ms @ 48 kHz) SOLO cuando está activa; en
    // neutro o con volumetricEnabled=false es passthrough bit-exacto sin
    // STFT ni retardo (la puerta se evalúa antes de tocar el buffer).
    // La FIFO de salida desacopla los bloques de hop (256) del tamaño de
    // chunk arbitrario del llamador (hasta kFusedMaxBlockFrames).
    static constexpr int kVolFft = 512;
    static constexpr int kVolHop = 256;
    static constexpr int kVolBins = kVolFft / 2 + 1;
    apex::VolumetricSpeakerSpec volSpec_;
    std::array<apex::Complex2x2, kVolBins> volW_{};
    std::array<double, kVolFft> volWin_{};
    std::array<std::complex<double>, kVolFft> volFftL_, volFftR_;
    std::vector<double> volHistL_, volHistR_;   // anillo historia (N)
    std::vector<double> volOlaL_, volOlaR_;     // acumulador OLA (N)
    std::vector<double> volOutL_, volOutR_;     // FIFO salida (anillo)
    int volHistWp_ = 0;
    long volInTotal_ = 0;        // muestras de entrada recibidas (acumulado)
    long volNextFrameAt_ = 512;  // inTotal al que se procesa el próximo frame
    int volOutWp_ = 0, volOutRp_ = 0, volOutLen_ = 0;
    std::atomic<bool> volumetricEnabled_{true};
    // ── CORONA P8 — flag default ON (orden Esse 2026-11-25) ──────────────
    // Con ON, applyCompiledExperience() aplica la experiencia compilada
    // (ganancia neta nominal 0.0 dB, Regla de Oro). Sin experiencia
    // compilada+aplicada, la cadena es bit-idéntica a antes: el flag
    // solo abre la puerta, no inventa una experiencia. Con OFF, apply
    // es no-op.
    std::atomic<bool> experienceCompilerEnabled_{true};
    // ── CORONA P8.4 — estado del llamador (2026-11-30) ────────────────
    // El adaptador es puro + estado explícito: la cadena guarda ese
    // estado y el objetivo E vigente. Sin objetivo declarado
    // (hasExperienceTarget_ == false) el llamador no aplica nada.
    // nowMs de recordApplied() es 0: lastDecisionTimeMs es SOLO
    // telemetría (§3.4) y ninguna regla de la v1 lo usa; la cadena no
    // inventa un reloj para él.
    experience_compiler::AdapterState experienceAdapterState_{};
    experience_compiler::ExperienceVector experienceTarget_{};
    bool hasExperienceTarget_ = false;
    experience_compiler::ReachableRegion experienceRegion_{};
    // Evalúa el objetivo vigente con el adaptador y aplica según la
    // decisión; persiste recordApplied()/noteTrackChange() según el
    // contrato del adaptador. Devuelve true si aplicó ahora.
    bool evaluateAndApplyExperience(
        const experience_compiler::ExperienceVector& target,
        std::uint64_t trackId, bool trackChanged) noexcept;
    void prepareVolumetric() noexcept;
    void resetVolumetric() noexcept;
    // LEGACY (F1/472): la matriz volumétrica WOLA ya no se llama —
    // la etapa la implementa TΩ (compileTOmega + applyTOmega). Se
    // conserva el código (nunca se borra) para rollback / referencia.
    void applyVolumetric(double* l, double* r, int frames) noexcept;

    // ── TΩ (F1/472): kernel 2×2 64-bit conectado a FusedChain ───────────
    // Reloj 2 (compileTOmega, double 64-bit, SOLO al cambiar controles):
    //   M[k] = T_Transd · T_XTC · T_Eq · T_HOLOS/LGN · T_ORBE (orden no
    //   conmutativo §2.2, de la señal al transductor):
    //     T_Transd = I (sin kernel .ivk1 medido — F4; fail-closed).
    //     T_XTC[k] = Kirkeby computeSpeakersMatrixBin (SPEAKERS, mono
    //       renormalizado <80 Hz) / I (HEADPHONES, sin diafonía).
    //     T_Eq[k] = g_eq[k]·I, fase mínima cepstral en double
    //       (buildMinimumPhaseSpectrum64) de la magnitud neta PROPIA de
    //       TΩ — en F1 plana (0 dB): el tonal lo aplica ARMONÍA serial y
    //       duplicarlo colorearía dos veces. La maquinaria queda cableada
    //       y verificada (tests MinimumPhase); F3 solo alimenta la
    //       magnitud neta Γ cuando el tonal migre a M[k].
    //     T_HOLOS/LGN = T_ORBE = I (el campo y el espacial viven en sus
    //       operadores seriales; migrarlos al compilador es F3).
    //   β(ω): alto <120 Hz y >6 kHz (regMid 0.06, regHigh 0.35, lowRoll
    //   LR4 +4.0 en subgraves — ver computeSpeakersMatrixBin); el soporte
    //   temporal queda |τ| ≤ 64 muestras por fase mínima + regularización
    //   (sin FFT 1024: no hizo falta).
    // Reloj 1 (applyTOmega, hop = N/4, N escala con fs, bins = N/2+1):
    //   1 FFT + 1 IFFT empaquetadas z = L + jR; Y[k] = M[k]·X[k] + T_FDL[k]
    //   (T_FDL = 0 en F1: la cola difusa >80 ms vive en HOLOS·Ω serial);
    //   OLA Hann con ganancia COLA 2.0 a hop N/4 (×0.5 al emitir).
    //   Simetría hermítica exacta en DC y Nyquist (Im{Y[0]} = Im{Y[N/2]} = 0,
    //   residual <1e-14). En host Reloj 1 corre en double (no hay NEON);
    //   la especialización float32-NEON es trabajo F3 para el G85, no F1.
    //   ESCALA CON FS (v2.5.526 Fase 2, tasa master — ver tOmegaFftFor):
    //   N=512/hop=128 @48k, 1024/256 @96k, 2048/512 @192k, 4096/1024 @384k.
    //   La ventana temporal queda en 10.67 ms y los bins en 93.75 Hz a toda
    //   tasa; con N fijo a 512 la ventana caía a 2.67 ms @192k y los bins
    //   a 375 Hz, y el XTC de Kirkeby quedaba submuestreado en graves
    //   (el "colapso" de la auditoría 192k). La matriz volumétrica LEGACY
    //   (kVolFft/kVolHop) NO escala: su N=512 queda congelado.
    static constexpr int kTOmegaHop = 128;
    // FFT de TΩ para una tasa: potencia de 2 que mantiene la ventana en
    // ~10.67 ms (512 muestras @48 kHz). Escala 1/2/4/8 para 48/96/192/384k.
    static constexpr int tOmegaFftFor(double sampleRate) noexcept {
        int scale = 1;
        while (48000.0 * static_cast<double>(scale) < sampleRate && scale < 8)
            scale *= 2;
        return kVolFft * scale;
    }
    apex::UnifiedFieldWorkspace tOmegaWs_;  // M[k] vive en ws.outMatrix
    // ── CORONA D10 (2026-11-25): kernel LTI 2×2 + árbitro ─────────────
    // El kernel LTI (compilado desde tOmegaWs_.outMatrix en
    // compileTOmega) SUSTITUYE la ruta espectral TΩ cuando está
    // enganchado: la matriz fija no modula a la tasa de hop y mata las
    // bandas laterales a ±375 Hz. La ruta espectral (applyTOmega /
    // warmTOmegaHistory) queda LEGACY: se conserva y solo se usa si el
    // kernel NO está enganchado (p. ej. D10 deshabilitado). En
    // HEADPHONES nada cambia (M=I, kernel no-op; la puerta tOmega lo
    // excluye). d10DryL_/R_ son el seco pre-operadores (referencia LUFS
    // del árbitro); effectiveTonalAmount_ es el amount tonal EFECTIVO
    // del bloque (proxy de conservación × tonal.amount, lo fija
    // pushEffectiveControls); d10TelemetryValid_ marca que el árbitro
    // ya corrió al menos un bloque (la telemetría 0.0 inicial NO es una
    // medición: el certificado P7 la exige para poblar Ξ_10).
    d10::TenthDimensionActionEngine d10Engine_;
    std::array<double, kFusedMaxBlockFrames> d10DryL_{};
    std::array<double, kFusedMaxBlockFrames> d10DryR_{};
    // Línea de retardo del seco D10 (fix-2 #1434): el kernel LTI retrasa
    // la salida kFirCenterShift muestras; el seco de referencia del
    // árbitro debe llevar el MISMO retardo o el árbitro compara bloques
    // desalineados y la acción oscila con el batido tono/bloque
    // (dispersión 0.134 vs umbral 0.02 en SymplecticActionMonotonic-
    // Convergence). Se alimenta en cada chunk con D10 habilitado (aunque
    // el kernel no esté enganchado: queda cebada para el enganche); el
    // seco retardado solo se USA cuando el kernel procesa el chunk.
    // Tras un periodo en neutro la línea queda obsoleta (el árbitro no
    // corre en neutro): los 2 primeros chunks tras re-enganchar llevan
    // un seco desalineado — transitorio, sin efecto en régimen.
    std::array<double, d10::TimeInvariantMatrixKernel2x2::kFirCenterShift> d10DryDelayL_{};
    std::array<double, d10::TimeInvariantMatrixKernel2x2::kFirCenterShift> d10DryDelayR_{};
    int d10DryDelayWp_ = 0;
    float effectiveTonalAmount_ = 0.0f;  // solo hilo de audio
    bool d10TelemetryValid_ = false;     // solo hilo de audio
    // Tamaño STFT vigente de TΩ (lo fija prepareTOmega() desde sampleRate_):
    // N = tOmegaFft_, hop = tOmegaHop_ (= N/4), bins = tOmegaBins_ (= N/2+1).
    // A 48k son los valores históricos (512/128/257); a 192k son 2048/512/1025.
    int tOmegaFft_ = kVolFft;
    int tOmegaHop_ = kTOmegaHop;
    int tOmegaBins_ = kVolBins;
    std::vector<std::complex<double>> tOmegaYl_{}, tOmegaYr_{};
    std::vector<std::complex<double>> tOmegaPack_{};
    std::vector<std::complex<double>> tOmegaFdlL_{}, tOmegaFdlR_{};
    std::vector<double> tOmegaWin_{};  // ventana Hann periódica (N vigente)
    std::vector<double> tOmegaHistL_, tOmegaHistR_;  // anillo historia (N)
    std::vector<double> tOmegaOlaL_, tOmegaOlaR_;    // acumulador OLA (N)
    std::vector<double> tOmegaOutL_, tOmegaOutR_;    // FIFO salida (anillo)
    int tOmegaHistWp_ = 0;
    long tOmegaInTotal_ = 0;        // muestras de entrada recibidas (acumulado)
    long tOmegaNextFrameAt_ = 512;  // inTotal al que se procesa el próximo frame
    int tOmegaOutWp_ = 0, tOmegaOutRp_ = 0, tOmegaOutLen_ = 0;
    // Snapshot de lo que la matriz compilada refleja (modo, fs, geometría
    // Genezi). Si cambia, Reloj 2 recompila en el próximo process().
    struct TOmegaSnapshot {
        OmegaOutputMode mode = OmegaOutputMode::HEADPHONES;
        double sampleRate = 48000.0;
        double spanM = 0.90;
        double distanceM = 0.85;
        bool operator==(const TOmegaSnapshot& o) const noexcept {
            return mode == o.mode && sampleRate == o.sampleRate &&
                   spanM == o.spanM && distanceM == o.distanceM;
        }
        bool operator!=(const TOmegaSnapshot& o) const noexcept { return !(*this == o); }
    };
    TOmegaSnapshot tOmegaSnapshot_{};
    bool tOmegaCompiled_ = false;
    int tOmegaCompiles_ = 0;  // acumulado (telemetría; reset() no lo borra)
    void prepareTOmega() noexcept;
    void resetTOmega() noexcept;
    void compileTOmega() noexcept;
    void applyTOmega(double* l, double* r, int frames) noexcept;

    // ── PHA-6 V2 HCR — RUTA A (spec §9.4) ───────────────────────────────
    // Renderer propio de la cadena (miembro, no puntero: su ciclo de vida
    // es el de la cadena). Solo existe con el header del frente 8; sin
    // él, la cadena compila sin HCR (HCR OFF, referencia). El hilo de
    // audio SOLO llama a hcrRenderer_.process(); todo lo demás
    // (prepare/setHcrControls/publishPlan) es off-RT.
    // hcrArmed_: true solo tras una compilación válida + bypass OFF.
    // Es el ÚNICO estado HCR que lee process() (atómico, sin locks ni
    // mutex). El renderer además se auto-protege con su bypass interno:
    // con bypass, process() copia bit-exacto.
    // hcrIn/Out*: scratch float planar por chunk (máx
    // kFusedMaxBlockFrames); la cadena es double y el renderer es float.
    // hcrControls_: vigentes sanitizados (nivel del perfil cargado, ORBIT
    // gated); sin controles explícitos (hcrHasExplicitControls_ == false)
    // rige el plan activo N0 (defaultsActive20) en altavoces 2.0 (V2.1 M2).
    // hcrProfileLevel_/hcrTrajectoryConfidence_/hcrProfileAprox_ (2.5.527):
    // perfil vigente para sanitize y estampado del plan; los fija el JNI
    // en cada push (setHcrProfile). hcrCompiledProfileLevel_: nivel con el
    // que se compiló el plan vigente; un cambio de nivel recompila aunque
    // los controles no cambien (el cambio de N0 a N2 APROX no debe dejar
    // el plan N0 publicado).
    // Layout: el canónico es portal::hcr::geneziN1Layout() (M4); NO se
    // duplica geometría aquí ni en omega_effect.cpp.
#if defined(IVANNA_HCR_RENDERER_AVAILABLE)
    portal::hcr::HcrRenderer hcrRenderer_{};
#endif
    std::atomic<bool> hcrArmed_{false};
    bool hcrPrepared_ = false;
    std::vector<float> hcrInL_, hcrInR_, hcrOutL_, hcrOutR_;
    portal::hcr::HcrControlsV2 hcrControls_{};
    bool hcrHasExplicitControls_ = false;
    portal::hcr::HcrControlsV2 hcrCompiledControls_{};
    bool hcrHasCompiledControls_ = false;
    float hcrCompiledSampleRate_ = 0.0f;
    uint32_t hcrProfileLevel_ =
        static_cast<uint32_t>(portal::hcr::HcrProfileLevel::kN1);
    float hcrTrajectoryConfidence_ = 0.0f;
    bool hcrProfileAprox_ = false;
    uint32_t hcrCompiledProfileLevel_ =
        static_cast<uint32_t>(portal::hcr::HcrProfileLevel::kN1);
};

}  // namespace ivanna::fused
