// experience_adapter.hpp — P8.4 Reglas de adaptación del Compilador de
// Experiencia (Frente E, 2026-11-30).
//
// Implementación del diseño `~/workspace/ivanna-omega/P8.4-DISENO.md` (§3-§6).
// El compilador P8.3 (`experience_compiler.hpp`) es una función pura sin
// memoria: dada una intención E devuelve amounts. Este módulo es la capa
// que decide CUÁNDO vale la pena re-compilar y CUÁNTO puede moverse lo
// aplicado. NO modifica el compilador, NO procesa audio, NO toca buffers,
// NO hace I/O, NO llama al MPC (que sigue en sombra) y NO depende de
// FusedChain ni de audio: funciones puras + estado mínimo explícito.
//
// REGLAS (diseño §4, todas con su justificación ahí):
//   · Re-compilar solo si distance(nuevoE, últimoEaplicado) > 0.20
//     (estricto; un paso completo del MPC).
//   · |Δamount| ≤ 0.20 por operador y re-compilación (herencia MPC).
//   · Si max|Δamount| < 0.01, mantener (histéresis MPC).
//   · Incertidumbre media > 0.80 (confianza < 0.20) → modo seguro: kKeep.
//   · Máximo UNA re-aplicación por pista; lo demás se difiere a la
//     próxima pista (kDeferToNextTrack) y se re-evalúa entonces.
//   · Ganancia neta 0.0 dB como restricción dura: el trim se recomputa
//     sobre los amounts EFECTIVAMENTE aplicados, nunca sobre el
//     candidato sin recortar.
//   · Fuera de la región se declara inalcanzable y se aplica el punto
//     más cercano con rate-limit; nunca se fuerza lo inalcanzable.
//   · Regla provisional (§7): NO se re-compila en vivo por movimiento.
//     `evaluate()` NO tiene entrada de movimiento: sin sensor de
//     traslación (§5.1) ni mapa posición→E (P8.2, pendiente), cualquier
//     persecución sería inventada. La v1 solo reacciona a intenciones E
//     nuevas declaradas por el llamador, y solo en cambios de pista.
//
// DESVIACIÓN DOCUMENTADA DEL DISEÑO (HUECO-1, §6 paso 9 vs §4.5 / T8):
//   El paso 9 del §6 dice `lastTargetE = candidato.nearestPoint` (el
//   punto compilado). Pero el §4.5 dice literalmente que al volver "la
//   distancia del punto aplicado al objetivo original es exactamente
//   0.20", y el test T8 exige que la segunda evaluación sea kKeep por
//   esa distancia 0.20. Con lastTargetE = nearestPoint (0.75 en T8) la
//   distancia al volver sería 0.25 > 0.20 y T8 daría 2 re-aplicaciones,
//   no 1: el §6 paso 9 contradice al §4.5 y a T8. El §3.3 define
//   lastTargetE como "objetivo E de lastApplied" (el E DE LO APLICADO),
//   que apunta al punto aplicado, no al compilado.
//   Implementado: lastTargetE = el punto EFECTIVAMENTE aplicado
//   (amounts recortados, vueltos a E por el mapa diagonal), como dicen
//   §3.3, §4.5 y T8. La razón del paso 9 (no perseguir un punto fuera
//   de la región) SE CONSERVA: el punto aplicado está siempre entre el
//   aplicado anterior y el candidato (ambos dentro de la región por
//   construcción del compilador), así que nunca sale de ella; con el
//   mapa diagonal vigente amounts ≡ componentes E. Si un futuro mapa
//   no diagonal (P8.2 medido) desacopla amounts de E, esta traducción
//   deberá revisarse: queda registrado aquí, no escondido.
//   Ver test T8 y T16-HUECO-2.
//
// HUECO-2 (T16 paso 3): el diseño §8 T16 afirma que sala→voces
//   converge en 3 pistas (SALA VIVA 0.60 → 0.40 → 0.30). Con el umbral
//   0.20 eso es aritméticamente imposible: tras la 2ª pista el
//   residuo es |0.40 − 0.30| = 0.10 < 0.20 y la 3ª evaluación es kKeep
//   (SALA VIVA se queda en 0.40). El test T16 fija el comportamiento
//   real (0.60 → 0.40 → kKeep) y documenta el hueco. Cerrar la
//   convergencia exigiría una enmienda de diseño (p. ej. regla de
//   "convergencia pendiente" que exima del umbral a un objetivo ya
//   recortado una vez): NO implementada aquí, porque inventaría una
//   regla que el diseño no contiene. Pendiente de decisión de Esse /
//   consejo.
//
// CONTRATO DEL LLAMADOR (sin llamador hoy: nadie invoca
// compileExperience()/applyCompiledExperience() fuera de tests):
//   1. El llamador construye un AdapterState por sesión y lo conserva.
//   2. En cada evento (intención E nueva, cambio de pista) llama a
//      evaluate() con el trackId opaco y trackChanged.
//   3. Ante kRecompileAndApply: compila el mismo objetivo (compile()
//      es determinista: devuelve lo mismo que evaluó evaluate()),
//      aplica rateLimitedResult() si ya había algo aplicado, aplica
//      por FusedChain::applyCompiledExperience() y actualiza el estado
//      con recordApplied().
//   4. Ante kKeep o kDeferToNextTrack CON cambio de pista: el llamador
//      DEBE llamar a noteTrackChange(), o el flag
//      reappliedInCurrentTrack quedaría rancio y la pista siguiente
//      diferiría lo que ya podía aplicar.
//   5. Nivel y movimiento NO son entradas de evaluate(): un cambio de
//      nivel se registra en telemetría del llamador y no mueve amounts
//      (§5.3); el movimiento no existe como entrada (§5.1, §7).
#pragma once

#include <array>
#include <cstdint>

#include "experience_compiler.hpp"

namespace ivanna::fused::experience_compiler {

// Decisión del adaptador. kKeep es el default: ante cualquier duda,
// mantener lo aplicado; no re-compilar ni re-aplicar.
enum class AdapterDecision : std::uint8_t {
    kKeep = 0,               // mantener lo aplicado
    kRecompileAndApply = 1,  // compilar el objetivo nuevo y aplicar
                             // (con rate-limit)
    kDeferToNextTrack = 2,   // el cambio justifica re-compilar, pero no
                             // en esta pista: se aplica en el próximo
                             // cambio de pista (re-evaluado entonces)
};

// Estado mínimo. Todo lo demás se deriva en cada evaluate().
struct AdapterState {
    CompileResult lastApplied{};  // última compilación APLICADA
    // Objetivo E de lastApplied: el punto EFECTIVAMENTE aplicado
    // (amounts recortados vueltos a E por el mapa diagonal). Ver
    // HUECO-1 en el encabezado: NO es candidato.nearestPoint.
    ExperienceVector lastTargetE{};
    std::uint64_t lastTrackId = 0;  // token opaco de pista (§5.2)
    bool hasTrackId = false;        // false hasta la primera pista vista
    bool reappliedInCurrentTrack = false;  // true si ya se re-aplicó
                                           // en esta pista
    std::uint64_t lastDecisionTimeMs = 0;  // reloj monótono, SOLO
                                           // telemetría (§3.4): ninguna
                                           // regla de la v1 lo usa
    bool hasApplied = false;  // false hasta la primera aplicación
};

// Configuración: todos los números con su justificación en diseño §4.
struct AdapterConfig {
    double distanceThreshold = 0.20;  // §4.1: distancia en E que
                                      // justifica re-compilar (estricto)
    double maxDeltaPerRecompile = 0.20;  // §4.2: |Δamount| máx. por
                                         // operador y re-compilación
    double minMeaningfulAmountDelta = 0.01;  // §4.3: Δamount mínimo
                                             // para mover algo
    double maxMeanUncertainty = 0.80;  // §4.4: sobre esto → modo seguro
};

// Incertidumbre media de un objetivo E en [0,1]. NaN en alguna
// incertidumbre → +inf (el modo seguro la intercepta antes).
double meanUncertainty(const ExperienceVector& e) noexcept;

// Decisión pura (§6): ¿vale la pena re-compilar el objetivo nuevo?
// No muta el estado; el llamador aplica recordApplied()/noteTrackChange()
// según la decisión. El orden de las puertas es normativo (§6 pasos 1-8):
// pista → modo seguro → primera aplicación → umbral de distancia → compilar
// → puerta de Δ mínimo → una-por-pista → aplicar con rate-limit.
AdapterDecision evaluate(const ExperienceVector& newTargetE,
                         const ReachableRegion& region,
                         std::uint64_t trackId, bool trackChanged,
                         const AdapterState& state,
                         const AdapterConfig& cfg) noexcept;

// Aplica el rate-limit a los amounts candidatos respecto a los aplicados:
// cada |Δamount| ≤ maxDelta; el resto queda pendiente (nunca se fuerza).
std::array<double, kNumOperators> rateLimitAmounts(
    const std::array<double, kNumOperators>& candidate,
    const std::array<double, kNumOperators>& applied,
    double maxDelta) noexcept;

// Recomputa el trim sobre los amounts EFECTIVAMENTE aplicados (como
// applyCompiledExperience): trimDb = −Σ g_i·amount_i, neta 0.0 dB por
// construcción. Recortar amounts sin recomputar el trim rompería la
// restricción dura (§6 paso 8).
double trimForAppliedAmounts(
    const std::array<double, kNumOperators>& applied) noexcept;

// Construye el resultado a aplicar (§6 paso 8): el candidato con los
// amounts recortados por rateLimitAmounts y el trim recomputado sobre
// ellos; reachability / nearestPoint / distanceToTarget se heredan del
// candidato (describen el objetivo, no el recorte). netGainDb = 0.0 por
// construcción. Si el candidato no es ok, se devuelve tal cual.
CompileResult rateLimitedResult(
    const CompileResult& candidate,
    const std::array<double, kNumOperators>& appliedAmounts,
    double maxDelta) noexcept;

// Transición de estado al aplicar (§6 paso 9): lastApplied = aplicado,
// lastTargetE = punto aplicado (ver HUECO-1), reappliedInCurrentTrack =
// true, hasApplied = true, lastTrackId = trackId, lastDecisionTimeMs =
// nowMs (telemetría). No toca el audio: solo devuelve el estado nuevo.
AdapterState recordApplied(const AdapterState& state,
                           const CompileResult& applied,
                           std::uint64_t trackId,
                           std::uint64_t nowMs) noexcept;

// Transición de estado al cambiar de pista sin aplicar (§6 paso 1):
// lastTrackId = trackId, reappliedInCurrentTrack = false. El cambio de
// pista autoriza una aplicación, no obliga a ninguna.
AdapterState noteTrackChange(const AdapterState& state,
                             std::uint64_t trackId) noexcept;

}  // namespace ivanna::fused::experience_compiler
