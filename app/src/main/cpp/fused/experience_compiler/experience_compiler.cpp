// experience_compiler.cpp — P8.1 + P8.2 + P8.3 (ver header).
#include "experience_compiler.hpp"

#include <algorithm>  // 518-V1 (F5): std::clamp para el cap del trim
#include <cmath>
#include <cstdio>
#include <limits>

namespace ivanna::fused::experience_compiler {

namespace {

// Mapa diagonal NOMINAL E → operador (ver header): el componente i
// alimenta el operador i. Documentado como punto de partida por
// razonamiento, no como calibración.
inline constexpr std::size_t kComponentToOperator[kNumComponents] = {
    0,  // I imagen        -> ORBE
    1,  // D profundidad   -> HOLOS
    2,  // S escala        -> SALA VIVA
    3,  // T textura       -> VOLTERRA
    4,  // M microdinámica -> ARMONÍA
    5,  // F fidelidad temporal -> PULSO
    6,  // A atención/fatiga    -> NEURO
};

// Coeficientes de ganancia (dB por unidad de amount), MEDIDOS en la
// cadena real (fix #1432, 2026-11-25), NO por razonamiento. Método:
// tono dual-mono 1 kHz −3 dBFS, 2 s, HEADPHONES, setVolumetricEnabled
// ON (la configuración exacta del test #1432), régimen (2º segundo).
// Cada coeficiente es el marginal leave-one-out en la configuración
// ALL7 (quitar ese operador de los 7 a 1.0 y medir cuánto cambia la
// ganancia neta media L/R) — es la derivada parcial en el punto de
// operación all-1.0, no el marginal sobre ORBE (que sobreestima la
// pérdida porque NEURO/PULSO dependen del nivel: sobre ORBE NEURO
// pierde −14.38 dB, en ALL7 solo −11.15 dB, porque la señal ya llega
// atenuada). Suma de los 7 marginales leave-one-out: −9.766 dB; la
// pérdida total medida ALL7 es −14.182 dB (media L/R). La diferencia
// (−4.416 dB) es el término de interacción del modelo lineal (la
// cadena no es aditiva) y se carga a NEURO, el operador dominante y
// el responsable de la dependencia de nivel.
// PULSO — ABSORCIÓN DEL TRIM: el trim vive en la etapa tonal (5ª) y
// PULSO/dinámica (6ª, última) es nivel-dependiente: al subir el trim,
// su compresor empuja hacia atrás y absorbe parte de la compensación.
// Medido (probe-p8-trimsweep / probe-p8-pulso): sin PULSO el trim es
// 100% efectivo (trim +14.182 dB -> neto +0.009 dB); con PULSO a 1.0
// el trim +14.182 dB solo deja neto −2.668 dB y hacen falta +19.482 dB
// para neto ~0 dB. Por eso el coeficiente de PULSO NO es su ganancia
// standalone (−0.008 dB) sino su contribución EFECTIVA en all-1.0:
// −0.008 (ganancia) − 5.300 (absorción del trim) = −5.308 dB. La suma
// de los 7 coeficientes es −19.482 dB, así el trim P8 a 1.0 es
// +19.482 dB y la ganancia neta medida queda ~0 dB (peor canal
// ~0.08 dB por el desbalance residual −0.153 dB, < 0.10 dB del test).
// Son coeficientes EFECTIVOS calibrados en el punto all-1.0 (el modelo
// P8 es lineal y la cadena no lo es); en otros amounts son
// aproximados. Sonda y números en
// ~/workspace/corona-d10/logs/fix-1432/ (probe-p8-netgain2-after-centroid.log,
// probe-p8-trimsweep.log, probe-p8-pulso.log).
// El desbalance L/R residual de la cadena (−0.153 dB, ALL7) lo corrige
// el level-match por canal de OmniField (conservación del centroide);
// el trim escalar solo centra la media.
// RE-DERIVACIÓN 2026-11-26 (phone-loop, puerta HRTF): la puerta cierra
// la HRTF cuando ORBE está a 0, así que el run sin-ORBE ya no renderiza
// la HRTF de reserva y el marginal ORBE pasa de −6.336 a +0.022 dB (la
// reserva costaba ~6.36 dB a 1 kHz en ese run). La interacción se mueve
// en la misma cantidad (+2.445 → −3.915) y NEURO se re-deriva a −15.067 dB
// (LOO −11.150 + interacción −3.915 = −15.065 medido; −15.067 ajusta la
// suma a exactamente −19.482 dB). El total ALL7 no cambia (−14.178 dB)
// y el trim sigue en +19.482 dB. La calibración intermedia (ORBE −6.336,
// NEURO −8.709) queda superada: describía la descomposición con la HRTF
// de reserva activa, configuración que la puerta elimina.
// RE-DERIVACIÓN 2026-11-30 (headTracking ON por defecto, release/2.5.514,
// commit 33053ef, fix ORBE v2.5.513): con el flag ON, FusedSpatial::
// applyPose() alimenta la pose viva del tracker a la escena y el render
// de ORBE pasa por el camino con pose: el marginal ORBE pasa de +0.022
// a −6.281 dB (medido 2 corridas, clang++-18, 0 diffs; verificado en
// runtime en este worktree: suma LOO −16.589, total ALL7 −14.190,
// interacción +2.398, NEURO LOO −11.162). La interacción se mueve en la
// misma cantidad (−3.915 → +2.398) y NEURO se re-deriva a −8.764 dB
// (LOO −11.162 + interacción +2.398 = −8.764 medido; la suma queda en
// exactamente −19.482 dB sin ajuste adicional). El total ALL7 no cambia
// (−14.190 dB) y el trim sigue en +19.482 dB. Solo cambia la ATRIBUCIÓN
// entre ORBE y la interacción, mismo patrón que las dos re-derivaciones
// anteriores. Los demás marginales quedan en su valor sonda #1432
// (HOLOS +0.057, SALA −0.044, VOLTERRA 0.000, ARMONÍA +0.858,
// PULSO −5.308 efectivo): sus residuales contra el run con flag ON
// (HOLOS +0.047, ARMONÍA +0.860) son ≤ 0.010 dB, ruido dentro de la
// tolerancia ±1.0 dB del test, y no se tocan — el precedente (2026-11-26)
// solo re-deriva ORBE y NEURO. La calibración con puerta HRTF (ORBE
// +0.022, NEURO −15.067) queda superada: describía la descomposición
// con headTracking OFF, configuración que el default ON elimina.
// TABLA GENEZI 2026-12-01 (rama fix/p8-tabla-genezi, base
// release/2.5.514 @ 636deda): la tabla de arriba es HEADPHONES y NO
// cierra en GENEZI — medida: con su trim (+19.482 dB) el neto en GENEZI
// queda en +2.060 dB (test_fusion_button, barrido de trim). En GENEZI
// la HRTF tiene wet efectivo 0, así que ORBE apenas cuesta (+0.020 dB
// en vez de −6.281) y la interacción cambia de signo (+2.398 → −1.465);
// el marginal NEURO es EL MISMO en los dos modos (−11.162 dB — el
// "+11.162" del prototipo Fusión es el mismo número en la convención
// contraria loo−all7, no una inconsistencia). Derivación apareada con
// los valores MEDIDOS en GENEZI en esta base (LOO, trim 0, tono 1 kHz
// −3 dBFS, mismo método que #1432; re-medido 2026-12-01, idéntico al
// prototipo en 98b2213 a 3 decimales): ALL7 −11.754; contribuciones
// ORBE +0.020, HOLOS +0.045, SALA −0.043, VOLTERRA +0.000,
// ARMONÍA +0.859, PULSO −0.008, NEURO −11.162; suma −10.289,
// interacción −1.465; NEURO efectivo −12.627 (LOO + interacción).
// Barrido de trim en GENEZI (sonda TrimSweepGeneziProbeTemporal,
// borrada tras medir): sin PULSO el trim +11.754 deja neto +0.008 dB
// (100% efectivo en el punto de operación, como en HEADPHONES); con
// PULSO a 1.0 el trim* que cierra neto 0.0 dB es +14.652 dB (neto
// −0.000 dB; bisección 6 pasos) y la absorción total en ese punto es
// 2.898 dB — se carga a PULSO, mismo precedente que HEADPHONES
// (allí 5.300 dB): PULSO efectivo −2.906 dB. La suma queda en
// exactamente −14.652 dB y el trim GENEZI en +14.652 dB. Los
// coeficientes son EFECTIVOS en el punto all-1.0 (el modelo P8 es
// lineal y la cadena no lo es); en otros amounts son aproximados,
// igual que la tabla HEADPHONES.
// RE-DERIVACIÓN 2026-12-01 (fix31-shard3, CI del PR #25, shard-3-slow-a):
// la tabla HEADPHONES de 518-V1 (+6.689 dB) NO cierra 1 kHz en la cadena
// con F1: con trim +6.689 dB el neto medido a 1 kHz es −1.703 dB (media
// L/R; −1.791/−1.615) en P1P4Ablation.CompiledTrimClosesOnly1kHz Y en
// D10Corona.MatchedLufsInvariantAcross7Operators (mismo número, dos
// tests). La hipótesis F5 ("absorción ~0 con trims nuevos") quedó
// REFUTADA por medición: el trim es solo ~50% efectivo (pendiente
// 0.5026 dB/dB: +6.689 dB de trim dan +3.362 dB netos; absorción
// 3.327 dB), porque el trim pasa por el compresor PULSO 2:1 ANTES del
// techo — la misma pendiente que la bisección D5 en GENEZI (0.5025).
// Re-medición HEADPHONES completa (CI, mismo método P1P4 — tono 1 kHz
// −3 dBFS, trim 0, 2º segundo, convención all7−sin-op; reproducida
// idéntica en RUN-p1p4-b2/b3): ALL7 −5.065 dB; marginales ORBE −3.414,
// HOLOS −0.039, SALA −0.035, VOLTERRA +0.000, ARMONÍA −0.000,
// PULSO −0.293, NEURO −2.037; suma −5.818, interacción +0.752; NEURO
// efectivo −1.285 (LOO + interacción; el vínculo P8 cierra con brecha
// −0.014 dB contra el nominal viejo −1.271, dentro de ±0.05).
// El trim que cierra neto 0.0 dB es +10.077 dB (−5.065/0.5026); la
// absorción en ese punto es 5.012 dB y se carga a PULSO, mismo
// precedente que HEADPHONES viejo (−5.308) y GENEZI (−2.829): PULSO
// efectivo −5.305 dB. La suma queda en −10.078 dB, trim +10.078 dB
// (bajo el cap +12 dB). Predicción: neto a 1 kHz +0.000 dB; el pico
// de salida queda en −3.01 dBFS (tono −3 dBFS + neto 0), lejos del
// techo −0.1 dBFS: el limitador no muerde en este punto. La tabla
// vieja (+6.689) queda SUPERADA: describía la cadena con el AGC de
// NEURO sin makeup (pérdida −11.15 dB) y sin absorción medida.
inline constexpr double kNominalGainDb[kNumOperators] = {
    -3.414,   // ORBE     (marginal −3.414 medido en CI 2026-12-01 con
              //           headTracking ON; era −6.281 en la cadena vieja:
              //           con F1 la señal llega ~9 dB más caliente al
              //           compresor PULSO y la compresión diferencial
              //           entre el run ALL7 y el run sin-ORBE mueve el
              //           marginal +2.867 dB)
    -0.039,   // HOLOS    (leave-one-out medido; era +0.057)
    -0.035,   // SALA VIVA (leave-one-out medido; era −0.044)
    +0.000,   // VOLTERRA (idéntico a la base: ganancia 0.000 dB)
    +0.000,   // ARMONÍA  (leave-one-out medido −0.000; era +0.858 en la
              //           cadena vieja — la curva Harman ancla ~0 dB a
              //           1 kHz y el compresor PULSO, que ahora engancha,
              //           absorbe el resto; mecanismo exacto sin atribuir,
              //           ver p1p4_golden_rule.md §8)
    -5.305,   // PULSO    (−0.293 ganancia LOO − 5.012 absorción del trim
              //           en el punto de operación (trim +10.077 dB,
              //           pendiente 0.5026 dB/dB); era −0.008 en 518-V1
              //           por la hipótesis de absorción ~0, refutada)
    -1.285,   // NEURO    (−2.037 leave-one-out + 0.752 de interacción
              //           = −1.285 medido; era −1.271 = −8.764 + 7.493
              //           por delta GENEZI sin re-medición HEADPHONES;
              //           la suma queda en −10.078 dB, trim +10.078 dB)
};

// Tabla GENEZI (ver el comentario largo de arriba): coeficientes
// EFECTIVOS medidos en GENEZI, punto all-1.0. Suma −5.149 dB.
// RE-DERIVACIÓN 518-V1 (2026-12-01, fixes F1/F2/F3/F4: makeup del AGC del
// cerebro, puerta Genezi de OmniField, armónicos NHO 0.2→0.02, bypass
// de ganancias Green en bocinas; método P1P4 — tono 1 kHz −3 dBFS,
// trim 0, convención all7−sin-op, PUNTO COMPILADO (roomWet=1.0,
// punch=1.0, vía del compilador), medido por test_fusion_button
// LooEnGeneziConTrimCompilado + ronda D5 del arnés 518):
// ALL7 −2.575 dB (trim 0); marginales ORBE +0.001, HOLOS −0.001,
// SALA −0.063, VOLTERRA +0.000, ARMONÍA +0.000, PULSO −0.254,
// NEURO −2.034; suma −2.352, interacción −0.223; NEURO efectivo −2.257
// (LOO + interacción, precedente de las re-derivaciones). PULSO
// efectivo −2.829 = marginal −0.254 − absorción 2.575 dB: el trim es
// solo ~50% efectivo en el punto compilado (pendiente 0.5025 dB/dB,
// D5: trim +5.176 dB cierra neto 0) porque PULSO con punch=1.0
// comprime ~2:1 y empuja hacia atrás. El trim que cierra neto 0 es
// +5.149 dB (bisección D5: +5.176 dB). El trim viejo (+14.652 dB)
// recortaba el 29.7% de las muestras con la cadena vieja y el 53.6%
// con la cadena corregida: queda PROHIBIDO por el cap de
// applyCompiledExperience (+12 dB).
// NOTA: una primera versión de esta tabla usó el punto DEFAULTS
// (roomWet=0.22, punch=0; trim +0.782 dB) — INCORRECTA para el
// compilador, que siempre opera en el punto compilado (roomWet=1.0,
// punch=1.0). El test LooEnGeneziConTrimCompilado la delató (neto
// −2.182 dB con trim +0.782); la tabla correcta es esta.
inline constexpr double kNominalGainDbGenezi[kNumOperators] = {
    +0.001,   // ORBE     (marginal +0.001, punto compilado)
    -0.001,   // HOLOS    (marginal −0.001, punto compilado, sin OmniField)
    -0.063,   // SALA VIVA (marginal −0.063, punto compilado)
    +0.000,   // VOLTERRA (idéntico a la base: ganancia 0.000 dB)
    +0.000,   // ARMONÍA  (marginal +0.000, punto compilado; la curva
              //           Harman no cuesta a 1 kHz con amount 1.0)
    -2.829,   // PULSO    (−0.254 marginal − 2.575 absorción del trim
              //           en el punto compilado, punch=1.0 ~2:1)
    -2.257,   // NEURO    (−2.034 leave-one-out − 0.223 de interacción
              //           = −2.257; el makeup del AGC quitó ~7.5 dB de
              //           la pérdida: quedan OHC/NHO/lateral)
};

double clamp01(double x) noexcept {
    if (!std::isfinite(x)) return 0.0;
    if (x < 0.0) return 0.0;
    if (x > 1.0) return 1.0;
    return x;
}

}  // namespace

bool ExperienceVector::isValid() const noexcept {
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (!std::isfinite(v[i]) || v[i] < 0.0 || v[i] > 1.0) return false;
        if (!std::isfinite(uncertainty[i]) || uncertainty[i] < 0.0 ||
            uncertainty[i] > 1.0) {
            return false;
        }
    }
    return true;
}

void ExperienceVector::clampInPlace() noexcept {
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (!std::isfinite(v[i])) {
            v[i] = 0.0;
            uncertainty[i] = 1.0;
            continue;
        }
        if (v[i] < 0.0) v[i] = 0.0;
        if (v[i] > 1.0) v[i] = 1.0;
        if (!std::isfinite(uncertainty[i])) {
            uncertainty[i] = 1.0;
            continue;
        }
        if (uncertainty[i] < 0.0) uncertainty[i] = 0.0;
        if (uncertainty[i] > 1.0) uncertainty[i] = 1.0;
    }
}

double distance(const ExperienceVector& a, const ExperienceVector& b) noexcept {
    double sum = 0.0;
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (!std::isfinite(a.v[i]) || !std::isfinite(b.v[i])) {
            return std::numeric_limits<double>::infinity();
        }
        double d = a.v[i] - b.v[i];
        sum += d * d;
    }
    return std::sqrt(sum);
}

std::string serialize(const ExperienceVector& e) {
    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "E=%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f;"
        "U=%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f",
        e.v[0], e.v[1], e.v[2], e.v[3], e.v[4], e.v[5], e.v[6],
        e.uncertainty[0], e.uncertainty[1], e.uncertainty[2],
        e.uncertainty[3], e.uncertainty[4], e.uncertainty[5],
        e.uncertainty[6]);
    return std::string(buf);
}

bool parse(const std::string& text, ExperienceVector* out) noexcept {
    if (out == nullptr) return false;
    ExperienceVector tmp;
    double vals[14];
    int n = std::sscanf(
        text.c_str(),
        "E=%lf,%lf,%lf,%lf,%lf,%lf,%lf;U=%lf,%lf,%lf,%lf,%lf,%lf,%lf",
        &vals[0], &vals[1], &vals[2], &vals[3], &vals[4], &vals[5],
        &vals[6], &vals[7], &vals[8], &vals[9], &vals[10], &vals[11],
        &vals[12], &vals[13]);
    if (n != 14) return false;
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        tmp.v[i] = vals[i];
        tmp.uncertainty[i] = vals[7 + i];
    }
    if (!tmp.isValid()) return false;
    *out = tmp;
    return true;
}

Reachability classify(const ExperienceVector& target,
                      const ReachableRegion& region) noexcept {
    bool anyUnmeasured = false;
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        double x = target.v[i];
        if (!std::isfinite(x) || x < 0.0 || x > 1.0) {
            return Reachability::kUnreachable;
        }
        if (!region.measured[i]) {
            anyUnmeasured = true;
            continue;
        }
        if (x < region.min[i] || x > region.max[i]) {
            return Reachability::kUnreachable;
        }
    }
    return anyUnmeasured ? Reachability::kUnknown
                         : Reachability::kAchievable;
}

double nominalGainDbPerUnit(std::size_t operatorIndex,
                            NominalTable table) noexcept {
    if (operatorIndex >= kNumOperators) return 0.0;
    return table == NominalTable::kGenezi
               ? kNominalGainDbGenezi[operatorIndex]
               : kNominalGainDb[operatorIndex];
}

double nominalGainDbPerUnit(std::size_t operatorIndex) noexcept {
    return nominalGainDbPerUnit(operatorIndex, NominalTable::kDefault);
}

CompileResult compileForTable(const ExperienceVector& target,
                              const ReachableRegion& region,
                              NominalTable table) noexcept {
    CompileResult result;
    // Punto más cercano: el objetivo clampado a [0,1] (y, donde el
    // rango esté medido, clampado además a [min,max]).
    ExperienceVector nearest = target;
    nearest.clampInPlace();
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (region.measured[i]) {
            if (nearest.v[i] < region.min[i]) nearest.v[i] = region.min[i];
            if (nearest.v[i] > region.max[i]) nearest.v[i] = region.max[i];
        }
    }
    result.nearestPoint = nearest;
    result.distanceToTarget = distance(target, nearest);
    result.reachability = classify(target, region);
    // Si el objetivo tiene algún NaN, distance es +inf y el punto más
    // cercano es el clamp (NaN → 0). Se compila el punto más cercano,
    // nunca el NaN: fail-closed.
    if (!std::isfinite(result.distanceToTarget)) {
        result.distanceToTarget = 0.0;
        for (std::size_t i = 0; i < kNumComponents; ++i) {
            if (!std::isfinite(target.v[i])) result.distanceToTarget += 1.0;
        }
        result.reachability = Reachability::kUnreachable;
    }
    // Mapa diagonal nominal E → amounts, desde el punto más cercano.
    result.amounts.fill(0.0);
    for (std::size_t c = 0; c < kNumComponents; ++c) {
        result.amounts[kComponentToOperator[c]] = clamp01(nearest.v[c]);
    }
    // Restricción dura: ganancia neta 0.0 dB. Trim = −Σ g_i·amount_i,
    // con la tabla nominal del modo pedido (GENEZI o default HEADPHONES).
    double gain = 0.0;
    for (std::size_t o = 0; o < kNumOperators; ++o) {
        gain += nominalGainDbPerUnit(o, table) * result.amounts[o];
    }
    // 518-V1 (F5): CAP DE SEGURIDAD del trim (mismo que en
    // FusedChain::applyCompiledExperience, para que el trim reportado y
    // el aplicado coincidan): el trim nunca pasa de +12 dB. Un trim mayor
    // significa tabla obsoleta (el trim viejo era +14.652/+19.482 dB y
    // recortaba); con el cap, el resultado es infra-compensar (seguro),
    // nunca recortar. netGainDb refleja el cap (ya no es 0.0 exacto si
    // el cap muerde: eso es lo que debe verse en telemetría).
    result.trimDb = std::clamp(-gain, -24.0, 12.0);
    result.netGainDb = gain + result.trimDb;
    // HALLAZGO-04 (513): ok=false solo si la entrada es TOTALMENTE no
    // finita (NaN total, el caso del header). Antes ok era siempre true y
    // la guarda `!compiled.ok` de FusedChain::applyCompiledExperience()
    // era código muerto (el diseño P8.4 §6 paso 5 también la asumía).
    // Un solo componente NaN sigue compilando (ok=true, Unreachable,
    // punto más cercano en 0): lo fija el test "intencion con NaN".
    bool anyFinite = false;
    for (std::size_t i = 0; i < kNumComponents; ++i) {
        if (std::isfinite(target.v[i])) { anyFinite = true; break; }
    }
    result.ok = anyFinite;
    return result;
}

CompileResult compile(const ExperienceVector& target,
                      const ReachableRegion& region) noexcept {
    return compileForTable(target, region, NominalTable::kDefault);
}

const char* componentName(Component c) noexcept {
    switch (c) {
        case Component::kImage: return "imagen";
        case Component::kDepth: return "profundidad";
        case Component::kScale: return "escala";
        case Component::kTexture: return "textura";
        case Component::kMicrodynamics: return "microdinamica";
        case Component::kTemporalFidelity: return "fidelidad-temporal";
        case Component::kAttention: return "atencion";
    }
    return "desconocida";
}

}  // namespace ivanna::fused::experience_compiler
