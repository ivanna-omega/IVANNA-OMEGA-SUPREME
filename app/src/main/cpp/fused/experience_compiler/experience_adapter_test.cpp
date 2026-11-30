// experience_adapter_test.cpp — Tests host de P8.4.
//
// Standalone (propio main(), sin gtest), mismo patrón que
// experience_compiler_test.cpp. Cubre la tabla §8 del diseño
// P8.4-DISENO.md (T1–T16), con dos huecos del diseño documentados
// en el test que los fija (no parcheados):
//   · HUECO-1 (§6 paso 9 vs §4.5/T8): la referencia de distancia es
//     el punto EFECTIVAMENTE aplicado; T8 lo verifica.
//   · HUECO-2 (T16 paso 3): la convergencia sala→voces se detiene
//     en SALA VIVA 0.40 (residuo 0.10 < 0.20), no llega a 0.30 en la
//     3ª pista; T16 fija el comportamiento real y documenta la
//     contradicción aritmética del diseño.
#include "experience_adapter.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

using namespace ivanna::fused::experience_compiler;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool cond, const char* name) {
    ++g_checks;
    if (cond) {
        std::printf("  PASS %s\n", name);
    } else {
        ++g_failures;
        std::printf("  FAIL %s\n", name);
    }
}

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

ExperienceVector vec(std::array<double, 7> vals, double unc = 0.5) {
    ExperienceVector e;
    e.v = vals;
    e.uncertainty.fill(unc);
    return e;
}

ExperienceVector salaVec() {
    return vec({0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5});
}
ExperienceVector vocesVec() {
    return vec({0.9, 0.5, 0.3, 0.7, 0.6, 0.9, 0.5});
}
ExperienceVector agresVec() {
    return vec({0.6, 0.4, 0.7, 0.9, 0.9, 0.7, 0.6});
}

bool amountsEqual(const std::array<double, 7>& a,
                  const std::array<double, 7>& b) {
    for (std::size_t i = 0; i < 7; ++i) {
        if (a[i] != b[i]) return false;  // bit-idéntico
    }
    return true;
}

bool amountsIn01(const std::array<double, 7>& a) {
    for (double x : a) {
        if (!std::isfinite(x) || x < 0.0 || x > 1.0) return false;
    }
    return true;
}

double maxAbsDelta(const std::array<double, 7>& a,
                   const std::array<double, 7>& b) {
    double m = 0.0;
    for (std::size_t i = 0; i < 7; ++i) m = std::fmax(m, std::fabs(a[i] - b[i]));
    return m;
}

// Estado con sala ya aplicada en la pista dada (primera aplicación,
// sin rate-limit: lo aplicado es compile(sala)).
AdapterState stateWithSala(std::uint64_t trackId) {
    AdapterState st;
    ReachableRegion region;
    const CompileResult c = compile(salaVec(), region);
    return recordApplied(st, c, trackId, 0);
}

// Aplica una decisión kRecompileAndApply como lo haría el llamador:
// compila (determinista), recorta si ya había algo aplicado, registra.
AdapterState applyDecision(const AdapterState& st,
                           const ExperienceVector& target,
                           std::uint64_t trackId, std::uint64_t nowMs) {
    ReachableRegion region;
    const CompileResult cand = compile(target, region);
    CompileResult applied = cand;
    if (st.hasApplied) {
        applied = rateLimitedResult(cand, st.lastApplied.amounts, 0.20);
    }
    return recordApplied(st, applied, trackId, nowMs);
}

}  // namespace

int main() {
    std::printf("P8.4 experience_adapter\n");
    const ReachableRegion region;  // [0,1] completo, sin medir (P8.2)
    const AdapterConfig cfg;       // defaults del diseño §4

    // ── Utilidades puras ─────────────────────────────────────────────
    {
        check(near(meanUncertainty(vec({0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}, 0.5)),
                   0.5, 1e-12),
              "util: incertidumbre media 0.5");
        ExperienceVector def;
        check(near(meanUncertainty(def), 1.0, 1e-12),
              "util: incertidumbre por defecto 1.0 (fail-closed)");
        // trimForAppliedAmounts == trim de compile() con mapa diagonal.
        const CompileResult cs = compile(salaVec(), region);
        check(near(trimForAppliedAmounts(cs.amounts), cs.trimDb, 1e-12),
              "util: trim sobre lo aplicado == trim del compilador");
        // rateLimitAmounts: recorta a ±0.20 por operador.
        const auto lim = rateLimitAmounts(vocesVec().v, salaVec().v, 0.20);
        check(near(lim[0], 0.70, 1e-12) && near(lim[1], 0.70, 1e-12) &&
                  near(lim[2], 0.60, 1e-12),
              "util: rate-limit ORBE/HOLOS/SALA VIVA a 0.20 exacto");
        check(near(maxAbsDelta(lim, salaVec().v), 0.20, 1e-12),
              "util: ningun |Δamount| supera 0.20 tras recortar");
    }

    // ── T1: movimiento 2 m durante una pista (sin entrada de posición) ──
    {
        AdapterState st = stateWithSala(1);
        const auto before = st.lastApplied.amounts;
        const double trimBefore = st.lastApplied.trimDb;
        const auto d = evaluate(salaVec(), region, 1, false, st, cfg);
        check(d == AdapterDecision::kKeep, "T1: mismo E, misma pista -> kKeep");
        check(amountsEqual(st.lastApplied.amounts, before) &&
                  st.lastApplied.trimDb == trimBefore,
              "T1: amounts y trim bit-identicos (0 re-aplicaciones)");
    }

    // ── T2: sin sensor no hay camino movimiento -> E (test de ausencia) ──
    // evaluate() NO tiene parámetro de movimiento (ver header §7): la
    // única forma de que el adaptador se mueva es una E nueva declarada.
    // 50 evaluaciones con la misma E (el oyente "se movió" 2 m entre
    // ellas, sin que nada cambie en las entradas) no mueven nada.
    {
        AdapterState st = stateWithSala(1);
        int reapplies = 0;
        for (int i = 0; i < 50; ++i) {
            if (evaluate(salaVec(), region, 1, false, st, cfg) ==
                AdapterDecision::kRecompileAndApply) {
                ++reapplies;
            }
        }
        check(reapplies == 0,
              "T2: 50 evaluaciones sin E nueva -> 0 re-aplicaciones "
              "(no existe camino movimiento->E)");
        check(amountsEqual(st.lastApplied.amounts, salaVec().v),
              "T2: amounts intactos tras 50 evaluaciones");
    }

    // ── T3: cambio de pista, misma intención ──────────────────────────
    {
        AdapterState st = stateWithSala(1);
        const auto d = evaluate(salaVec(), region, 2, true, st, cfg);
        check(d == AdapterDecision::kKeep,
              "T3: cambio de pista, misma intencion -> kKeep");
        check(amountsEqual(st.lastApplied.amounts, salaVec().v),
              "T3: amounts y trim identicos");
    }

    // ── T4: cambio de pista, intención nueva pequeña (distancia 0.10) ──
    {
        AdapterState st = stateWithSala(1);
        ExperienceVector small = salaVec();
        small.v[6] = 0.6;  // distancia 0.10 < 0.20
        check(near(distance(small, salaVec()), 0.10, 1e-12),
              "T4: distancia de control 0.10");
        check(evaluate(small, region, 2, true, st, cfg) ==
                  AdapterDecision::kKeep,
              "T4: distancia 0.10 < 0.20 -> kKeep (0 re-aplicaciones)");
    }

    // ── T5: cambio de pista, intención nueva grande (sala -> voces) ───
    {
        AdapterState st = stateWithSala(1);
        check(near(distance(vocesVec(), salaVec()), 0.7937, 1e-3),
              "T5: distancia sala->voces ~0.79");
        const auto d = evaluate(vocesVec(), region, 2, true, st, cfg);
        check(d == AdapterDecision::kRecompileAndApply,
              "T5: distancia 0.79 > 0.20 en cambio de pista -> "
              "kRecompileAndApply");
        const CompileResult cand = compile(vocesVec(), region);
        const CompileResult applied =
            rateLimitedResult(cand, st.lastApplied.amounts, 0.20);
        check(near(applied.amounts[2], 0.60, 1e-12),
              "T5: SALA VIVA 0.8 -> 0.3 pide -0.50, recortada a 0.60");
        check(maxAbsDelta(applied.amounts, st.lastApplied.amounts) <=
                      0.20 + 1e-12,
              "T5: cada |Δamount| <= 0.20");
        check(std::fabs(applied.netGainDb) <= 1e-9,
              "T5: |neta| <= 1e-9 dB con trim recomputado");
        check(amountsIn01(applied.amounts), "T5: amounts en [0,1]");
    }

    // ── T6: cambio de nivel (sin efecto sobre amounts) ────────────────
    // evaluate() NO tiene entrada de nivel (§5.3): el evento se registra
    // en telemetría del llamador y no mueve amounts. Mismo E, misma
    // pista -> kKeep, bit-idéntico.
    {
        AdapterState st = stateWithSala(1);
        const auto before = st.lastApplied.amounts;
        check(evaluate(salaVec(), region, 1, false, st, cfg) ==
                  AdapterDecision::kKeep,
              "T6: cambio de nivel, mismo E -> kKeep");
        check(amountsEqual(st.lastApplied.amounts, before),
              "T6: amounts bit-identicos (nivel no mueve amounts)");
    }

    // ── T7: sin bombeo — oscilación ±0.15, 50 evaluaciones ────────────
    {
        AdapterState st = stateWithSala(1);
        const AdapterState initial = st;
        int reapplies = 0;
        for (int i = 0; i < 50; ++i) {
            ExperienceVector osc = salaVec();
            osc.v[0] = (i % 2 == 0) ? 0.65 : 0.35;  // ±0.15 de distancia
            if (evaluate(osc, region, 1, false, st, cfg) ==
                AdapterDecision::kRecompileAndApply) {
                ++reapplies;
            }
        }
        check(reapplies == 0, "T7: oscilacion +-0.15, 50 evals -> 0 re-aplicaciones");
        check(amountsEqual(st.lastApplied.amounts, initial.lastApplied.amounts) &&
                  st.reappliedInCurrentTrack ==
                      initial.reappliedInCurrentTrack,
              "T7: estado final identico al inicial");
    }

    // ── T8: ida y vuelta 0.25 (caso límite del `>` estricto) ──────────
    // HUECO-1: la segunda distancia se mide DESDE LO APLICADO (0.70),
    // no desde el punto compilado (0.75): 0.20 exacto no dispara.
    {
        AdapterState st = stateWithSala(1);
        ExperienceVector away = salaVec();
        away.v[6] = 0.75;  // distancia 0.25
        check(near(distance(away, salaVec()), 0.25, 1e-12),
              "T8: distancia de control 0.25");
        // La ida ocurre en pista nueva (trackChanged=true): sala se aplicó
        // en la pista 1 y la una-por-pista ya se consumió ahí.
        check(evaluate(away, region, 2, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T8: ida 0.25 > 0.20 -> kRecompileAndApply");
        st = applyDecision(st, away, 2, 1000);
        check(near(st.lastApplied.amounts[6], 0.70, 1e-12),
              "T8: Δ aplicado = 0.20 exacto (0.5 -> 0.70, recortado)");
        check(near(distance(salaVec(), st.lastTargetE), 0.20, 1e-12),
              "T8: distancia desde lo aplicado = 0.20 exacto");
        check(evaluate(salaVec(), region, 2, false, st, cfg) ==
                  AdapterDecision::kKeep,
              "T8: vuelta: 0.20 no es > 0.20 -> kKeep (total 1 re-aplicacion)");
    }

    // ── T9: dos cambios justificados en la misma pista ────────────────
    {
        AdapterState st = stateWithSala(1);
        // Pista 2: sala -> voces aplica (primera de la pista).
        check(evaluate(vocesVec(), region, 2, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T9: sala->voces en pista nueva -> kRecompileAndApply");
        st = applyDecision(st, vocesVec(), 2, 1000);
        check(near(distance(agresVec(), st.lastTargetE), 0.5385, 1e-3),
              "T9: distancia aplicada->agresividad ~0.54 (> 0.20)");
        // Misma pista 2: voces -> agresividad se difiere.
        check(evaluate(agresVec(), region, 2, false, st, cfg) ==
                  AdapterDecision::kDeferToNextTrack,
              "T9: segundo cambio en la misma pista -> kDeferToNextTrack");
        // Pista 3: se re-evalúa y aplica con rate-limit 0.20.
        check(evaluate(agresVec(), region, 3, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T9: al cambiar la pista se re-evalua y aplica");
        const CompileResult cand = compile(agresVec(), region);
        const CompileResult applied =
            rateLimitedResult(cand, st.lastApplied.amounts, 0.20);
        check(maxAbsDelta(applied.amounts, st.lastApplied.amounts) <=
                      0.20 + 1e-12,
              "T9: aplicacion diferida con |Δamount| <= 0.20");
        check(std::fabs(applied.netGainDb) <= 1e-9,
              "T9: |neta| <= 1e-9 dB en la aplicacion diferida");
    }

    // ── T10: modo seguro por incertidumbre ────────────────────────────
    {
        AdapterState st = stateWithSala(1);
        const auto before = st.lastApplied.amounts;
        ExperienceVector unsure = vocesVec();
        unsure.uncertainty.fill(0.90);  // media 0.90 > 0.80
        check(evaluate(unsure, region, 2, true, st, cfg) ==
                  AdapterDecision::kKeep,
              "T10: incertidumbre media 0.90 > 0.80 -> kKeep (modo seguro)");
        check(amountsEqual(st.lastApplied.amounts, before),
              "T10: estado sin cambios (no se compila nada nuevo)");
    }

    // ── T11: modo seguro por NaN ──────────────────────────────────────
    {
        AdapterState st = stateWithSala(1);
        ExperienceVector nan = vocesVec();
        nan.v[2] = std::nan("");
        check(evaluate(nan, region, 2, true, st, cfg) ==
                  AdapterDecision::kKeep,
              "T11: componente NaN -> kKeep");
        check(amountsIn01(st.lastApplied.amounts),
              "T11: ningun NaN llega a los controles");
    }

    // ── T12: rate-limit, salto extremo ────────────────────────────────
    {
        AdapterState st = stateWithSala(1);
        ExperienceVector opposite =
            vec({1.0, 0.0, 0.0, 1.0, 1.0, 0.0, 1.0});
        check(evaluate(opposite, region, 2, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T12: salto extremo justificado -> kRecompileAndApply");
        const CompileResult cand = compile(opposite, region);
        const CompileResult applied =
            rateLimitedResult(cand, st.lastApplied.amounts, 0.20);
        bool allExact = true;
        for (std::size_t i = 0; i < 7; ++i) {
            if (!near(std::fabs(applied.amounts[i] -
                                st.lastApplied.amounts[i]),
                      0.20, 1e-12)) {
                allExact = false;
            }
        }
        check(allExact, "T12: cada |Δamount| = 0.20 exacto");
        check(std::fabs(applied.netGainDb) <= 1e-9,
              "T12: |neta| <= 1e-9 dB con trim recomputado");
    }

    // ── T13: cambio insignificante (puerta §4.3 vía región medida) ────
    // Con mapa diagonal la puerta es redundante (§4.3): una distancia
    // en E de 0.20 implica max|Δ| >= 0.076. Solo cobra sentido si la
    // región medida clava el punto más cercano: aquí la región mide
    // [sala, sala] en los 7 componentes, así que el candidato es el
    // aplicado aunque el objetivo esté a 0.79.
    {
        AdapterState st = stateWithSala(1);
        ReachableRegion measured;
        for (std::size_t i = 0; i < 7; ++i) {
            measured.min[i] = salaVec().v[i];
            measured.max[i] = salaVec().v[i];
            measured.measured[i] = true;
        }
        check(near(distance(vocesVec(), salaVec()), 0.7937, 1e-3),
              "T13: distancia en E 0.79 > 0.20 (pasa la puerta 1)");
        const CompileResult cand = compile(vocesVec(), measured);
        check(maxAbsDelta(cand.amounts, st.lastApplied.amounts) < 0.01,
              "T13: candidato clavado por la region: max|Δamount| < 0.01");
        check(evaluate(vocesVec(), measured, 2, true, st, cfg) ==
                  AdapterDecision::kKeep,
              "T13: max|Δamount| < 0.01 -> kKeep por la puerta 4.3");
    }

    // ── T14: primera aplicación ───────────────────────────────────────
    {
        AdapterState st;  // virgen
        check(evaluate(salaVec(), region, 1, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T14: estado virgen -> kRecompileAndApply sin rate-limit");
        const CompileResult cand = compile(salaVec(), region);
        st = recordApplied(st, cand, 1, 0);
        check(amountsEqual(st.lastApplied.amounts, cand.amounts),
              "T14: amounts = compilado (sin recorte en la primera)");
        check(near(st.lastApplied.trimDb, cand.trimDb, 1e-12) &&
                  std::fabs(st.lastApplied.netGainDb) <= 1e-9,
              "T14: trim = -Σg·amounts, |neta| <= 1e-9 dB");
        check(st.hasApplied && st.reappliedInCurrentTrack,
              "T14: estado marca hasApplied y re-aplicado en pista");
    }

    // ── T15: determinismo y pureza ────────────────────────────────────
    {
        const AdapterState st = stateWithSala(1);
        const auto d1 = evaluate(vocesVec(), region, 2, true, st, cfg);
        const auto d2 = evaluate(vocesVec(), region, 2, true, st, cfg);
        check(d1 == d2 && d1 == AdapterDecision::kRecompileAndApply,
              "T15: mismas entradas dos veces -> misma decision");
        check(amountsEqual(st.lastApplied.amounts, salaVec().v),
              "T15: evaluate() no toca el estado (pura, sin globales)");
    }

    // ── T16: convergencia en pistas sucesivas (HUECO-2) ──────────────
    // El diseño §8 T16 afirma SALA VIVA 0.60 -> 0.40 -> 0.30 en 3
    // pistas. Eso es aritméticamente imposible con el umbral 0.20:
    // tras la 2ª pista el residuo es |0.40 - 0.30| = 0.10 < 0.20 y la
    // 3ª evaluación es kKeep. Este test fija el comportamiento REAL
    // (§4.5 + §6 con referencia al punto aplicado) y documenta el
    // hueco: cerrar la convergencia exige una enmienda de diseño
    // (regla de "convergencia pendiente"), no implementada aquí.
    {
        AdapterState st = stateWithSala(1);
        check(evaluate(vocesVec(), region, 2, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T16: pista 2 aplica sala->voces");
        st = applyDecision(st, vocesVec(), 2, 1000);
        check(near(st.lastApplied.amounts[2], 0.60, 1e-12),
              "T16: tras la 1a pista SALA VIVA en 0.60 (recorte)");
        check(evaluate(vocesVec(), region, 3, true, st, cfg) ==
                  AdapterDecision::kRecompileAndApply,
              "T16: pista 3 aplica (residuo 0.41 > 0.20)");
        st = applyDecision(st, vocesVec(), 3, 2000);
        check(near(st.lastApplied.amounts[2], 0.40, 1e-12),
              "T16: tras la 2a pista SALA VIVA en 0.40");
        check(near(distance(vocesVec(), st.lastTargetE), 0.10, 1e-12),
              "T16-HUECO-2: residuo 0.10 < 0.20 (no 0.30 en la 3a pista)");
        check(evaluate(vocesVec(), region, 4, true, st, cfg) ==
                  AdapterDecision::kKeep,
              "T16-HUECO-2: pista 4 -> kKeep, SALA VIVA se queda en 0.40");
        check(near(st.lastApplied.amounts[2], 0.40, 1e-12),
              "T16-HUECO-2: SALA VIVA sigue en 0.40 (convergencia detenida "
              "por el umbral; exige enmienda de diseno, no parche)");
    }

    std::printf("P8.4: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
