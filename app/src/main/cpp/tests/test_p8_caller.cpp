// test_p8_caller.cpp — P8.4 llamador real en FusedChain (2026-11-30).
//
// Verifica que la cadena cruza el ExperienceAdapter con los dos eventos
// de producción: intención E declarada (setExperienceTarget) y cambio de
// sesión/pista confirmado por el daemon (noteExperienceSessionChange).
// Todo en host, sin teléfono, sin audio: solo se inspeccionan los
// controles aplicados y el estado del adaptador.
//
// Reglas que se verifican (diseño P8.4 §4/§6, sin tocar el adaptador):
//   · la primera aplicación aplica de inmediato (sin cambio de pista);
//   · un cambio justificado mid-track se difiere (máx. 1 por pista);
//   · el cambio de sesión aplica lo diferido, con rate-limit 0.20;
//   · sin objetivo declarado, el cambio de sesión es solo bookkeeping;
//   · objetivo incierto (U media > 0.80) o inválido (NaN) no aplica nada;
//   · ganancia neta nominal 0.0 dB en todo lo aplicado (trim recomputado);
//   · con el flag OFF no se aplica nada (fail-closed);
//   · el token de pista combina sessionId + sessionGen del daemon.
#include <cmath>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/experience_compiler/experience_adapter.hpp"
#include "../fused/experience_compiler/experience_compiler.hpp"
#include "../fused/fused_chain.hpp"

using namespace ivanna::fused;
namespace ec = ivanna::fused::experience_compiler;

namespace {

// Intenciones P8.5 de referencia (diseño §8): sala → voces → agresividad.
// Incertidumbre 0.0 explícita: con el default 1.0 el modo seguro las
// rechazaría todas (diseño §4.4, fail-closed).
ec::ExperienceVector makeTarget(double i, double d, double s, double t,
                                double m, double f, double a,
                                double u = 0.0) {
    ec::ExperienceVector e;
    e.v = {i, d, s, t, m, f, a};
    e.uncertainty.fill(u);
    return e;
}

ec::ExperienceVector kSala = makeTarget(0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5);
ec::ExperienceVector kVoces = makeTarget(0.9, 0.5, 0.3, 0.7, 0.6, 0.9, 0.5);
ec::ExperienceVector kAgresividad =
    makeTarget(0.6, 0.4, 0.7, 0.9, 0.9, 0.7, 0.6);

// Ganancia neta NOMINAL de los controles aplicados: 0.0 dB por
// construcción (trim = −Σ g·amount). Tolerancia 1e-6: el trim vive en
// tonal.trimDb (float32), mismo criterio que test_fused_chain.
double nominalNetDb(const FusedControls& c) {
    const double amounts[7] = {c.spatial.amount, c.field.amount,
                               c.listenerRoom.roomWet,
                               c.transducer.correction, c.tonal.amount,
                               c.dynamics.punch, c.brain.adaptation};
    double gain = 0.0;
    for (std::size_t o = 0; o < 7; ++o) {
        gain += ec::nominalGainDbPerUnit(o) * amounts[o];
    }
    return gain + static_cast<double>(c.tonal.trimDb);
}

// Igual que nominalNetDb(), con la tabla nominal GENEZI (2026-12-01).
double nominalNetDbGenezi(const FusedControls& c) {
    const double amounts[7] = {c.spatial.amount, c.field.amount,
                               c.listenerRoom.roomWet,
                               c.transducer.correction, c.tonal.amount,
                               c.dynamics.punch, c.brain.adaptation};
    double gain = 0.0;
    for (std::size_t o = 0; o < 7; ++o) {
        gain += ec::nominalGainDbPerUnit(
                    o, ec::NominalTable::kGenezi) *
                amounts[o];
    }
    return gain + static_cast<double>(c.tonal.trimDb);
}

void expectAmounts(const FusedControls& c, const double want[7]) {
    const double got[7] = {c.spatial.amount, c.field.amount,
                           c.listenerRoom.roomWet, c.transducer.correction,
                           c.tonal.amount, c.dynamics.punch,
                           c.brain.adaptation};
    for (std::size_t o = 0; o < 7; ++o) {
        EXPECT_NEAR(got[o], want[o], 1e-6) << "operador " << o;
    }
}

}  // namespace

TEST(P8Caller, TrackTokenCombinesIdAndGen) {
    const std::uint64_t a = FusedChain::experienceTrackToken(297, 5);
    EXPECT_NE(a, FusedChain::experienceTrackToken(297, 6));
    EXPECT_NE(a, FusedChain::experienceTrackToken(14177, 5));
    EXPECT_EQ(a, FusedChain::experienceTrackToken(297, 5));
    // Qobuz reutiliza el ID al reabrir el player: el gen delata la rotación.
    EXPECT_NE(FusedChain::experienceTrackToken(297, 5),
              FusedChain::experienceTrackToken(297, 6));
}

TEST(P8Caller, SessionChangeWithoutTargetIsBookkeepingOnly) {
    FusedChain chain;
    EXPECT_FALSE(chain.hasExperienceTarget());
    const FusedControls before = chain.controls();
    EXPECT_FALSE(chain.noteExperienceSessionChange(
        FusedChain::experienceTrackToken(297, 1)));
    // Sin objetivo no se mueve ningún control (la cadena fresca trae
    // los defaults vivos, no neutro: se compara antes/después).
    const FusedControls after = chain.controls();
    EXPECT_FLOAT_EQ(after.spatial.amount, before.spatial.amount);
    EXPECT_FLOAT_EQ(after.field.amount, before.field.amount);
    EXPECT_FLOAT_EQ(after.tonal.trimDb, before.tonal.trimDb);
    const ec::AdapterState st = chain.experienceAdapterState();
    EXPECT_TRUE(st.hasTrackId);
    EXPECT_EQ(st.lastTrackId, FusedChain::experienceTrackToken(297, 1));
    EXPECT_FALSE(st.hasApplied);
}

TEST(P8Caller, FirstTargetAppliesImmediately) {
    FusedChain chain;
    EXPECT_TRUE(chain.setExperienceTarget(kSala));
    EXPECT_TRUE(chain.hasExperienceTarget());
    const double want[7] = {0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5};
    expectAmounts(chain.controls(), want);
    EXPECT_NEAR(nominalNetDb(chain.controls()), 0.0, 1e-6);
    const ec::AdapterState st = chain.experienceAdapterState();
    EXPECT_TRUE(st.hasApplied);
    EXPECT_TRUE(st.reappliedInCurrentTrack);
    EXPECT_NEAR(chain.experienceLastApplied().trimDb,
                chain.controls().tonal.trimDb, 1e-6);
}

// GENEZI (2026-12-01, tabla nominal por modo): el llamador P8.4 en modo
// GENEZI compila y aplica con la tabla GENEZI, no con la de HEADPHONES.
// La cadena se pone en GENEZI con los DEFAULTS (el fundido de modo se
// vacía procesando 4800 ceros en silencio; no se pasa por neutro, ver
// test_fusion_button::all7ControlsCompiledInMode).
TEST(P8Caller, FirstTargetAppliesInGeneziWithGeneziTrim) {
    FusedChain chain;
    chain.prepare(48000.0);
    FusedControls c = chain.controls();
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    chain.setControls(c);
    std::vector<double> z(4800, 0.0), z2(4800, 0.0);
    chain.process(z.data(), z2.data(), 4800);
    ASSERT_EQ(chain.controls().spatial.mode,
              ivanna::OmegaOutputMode::GENEZI);
    EXPECT_TRUE(chain.setExperienceTarget(kSala));
    const double want[7] = {0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5};
    expectAmounts(chain.controls(), want);
    // Neta NOMINAL con la tabla GENEZI: 0.0 dB. Con la tabla HEADPHONES
    // la misma aplicación daría −3.214 dB: las tablas NO son
    // intercambiables y el llamador debe usar la del modo vigente.
    EXPECT_NEAR(nominalNetDbGenezi(chain.controls()), 0.0, 1e-6);
    EXPECT_GT(std::fabs(nominalNetDb(chain.controls())), 1.0);
    // El trim aplicado en GENEZI para kSala es +3.4425 dB (no +6.657,
    // el de HEADPHONES) y coincide con el registrado (telemetría JNI).
    // (Re-derivación 518-V1, tabla GENEZI suma −5.149 dB: el literal
    // viejo +8.193 describía la tabla pre-F1, suma −14.652 dB, y quedó
    // SUPERADO. El trim es el de la tabla vigente, no un umbral.)
    EXPECT_NEAR(chain.controls().tonal.trimDb, 3.4425, 1e-3);
    EXPECT_NEAR(chain.experienceLastApplied().trimDb,
                chain.controls().tonal.trimDb, 1e-6);
}

TEST(P8Caller, MidTrackChangeDefersAndSessionChangeApplies) {
    FusedChain chain;
    ASSERT_TRUE(chain.setExperienceTarget(kSala));
    // Voces: distancia sala→voces ≈ 0.79 > 0.20, pero misma pista.
    EXPECT_FALSE(chain.setExperienceTarget(kVoces));
    const double sala[7] = {0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5};
    expectAmounts(chain.controls(), sala);
    // Cambio de sesión: aplica lo diferido con rate-limit 0.20 por
    // operador (SALA VIVA 0.8 → 0.6, no 0.3; ORBE 0.5 → 0.7, no 0.9).
    const std::uint64_t track2 = FusedChain::experienceTrackToken(297, 2);
    EXPECT_TRUE(chain.noteExperienceSessionChange(track2));
    const double want[7] = {0.7, 0.7, 0.6, 0.7, 0.6, 0.9, 0.5};
    expectAmounts(chain.controls(), want);
    EXPECT_NEAR(nominalNetDb(chain.controls()), 0.0, 1e-6);
    EXPECT_TRUE(chain.experienceAdapterState().reappliedInCurrentTrack);
}

TEST(P8Caller, OneReapplicationPerTrack) {
    FusedChain chain;
    ASSERT_TRUE(chain.setExperienceTarget(kSala));
    ASSERT_FALSE(chain.setExperienceTarget(kVoces));  // diferido
    ASSERT_TRUE(chain.noteExperienceSessionChange(
        FusedChain::experienceTrackToken(297, 2)));  // aplica (rate-limit)
    // Segunda intención justificada en la MISMA pista: se difiere.
    EXPECT_FALSE(chain.setExperienceTarget(kAgresividad));
    // Repetir el aviso con el MISMO token no es un cambio de pista:
    // sigue diferido (el token no avanzó).
    EXPECT_FALSE(chain.noteExperienceSessionChange(
        FusedChain::experienceTrackToken(297, 2)));
    // Pista nueva: aplica con rate-limit 0.20 por operador (el test
    // verifica |Δ| ≤ 0.20 en los 7 y neta 0.0 dB, no valores fijos).
    const FusedControls before = chain.controls();
    EXPECT_TRUE(chain.noteExperienceSessionChange(
        FusedChain::experienceTrackToken(297, 3)));
    const FusedControls after = chain.controls();
    const double gotBefore[7] = {before.spatial.amount, before.field.amount,
                                 before.listenerRoom.roomWet,
                                 before.transducer.correction,
                                 before.tonal.amount, before.dynamics.punch,
                                 before.brain.adaptation};
    const double gotAfter[7] = {after.spatial.amount, after.field.amount,
                                after.listenerRoom.roomWet,
                                after.transducer.correction, after.tonal.amount,
                                after.dynamics.punch, after.brain.adaptation};
    for (std::size_t o = 0; o < 7; ++o) {
        EXPECT_LE(std::fabs(gotAfter[o] - gotBefore[o]), 0.20 + 1e-9)
            << "operador " << o << " superó el rate-limit 0.20";
    }
    EXPECT_NEAR(nominalNetDb(after), 0.0, 1e-6);
}

TEST(P8Caller, SmallChangeKeeps) {
    FusedChain chain;
    ASSERT_TRUE(chain.setExperienceTarget(kSala));
    // Distancia 0.10 < 0.20: kKeep aunque cambie la sesión después.
    auto near = kSala;
    near.v[0] = 0.6;  // distancia 0.10
    EXPECT_FALSE(chain.setExperienceTarget(near));
    EXPECT_FALSE(chain.noteExperienceSessionChange(
        FusedChain::experienceTrackToken(297, 2)));
    const double sala[7] = {0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5};
    expectAmounts(chain.controls(), sala);
}

TEST(P8Caller, UncertainTargetNeverApplies) {
    FusedChain chain;
    const FusedControls before = chain.controls();
    // Incertidumbre media 0.90 > 0.80 → modo seguro (diseño §4.4).
    const auto uncertain = makeTarget(0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5, 0.9);
    EXPECT_FALSE(chain.setExperienceTarget(uncertain));
    EXPECT_TRUE(chain.hasExperienceTarget());  // guardado, no aplicado
    EXPECT_FALSE(chain.noteExperienceSessionChange(
        FusedChain::experienceTrackToken(297, 2)));
    EXPECT_FALSE(chain.experienceAdapterState().hasApplied);
    const FusedControls after = chain.controls();
    EXPECT_FLOAT_EQ(after.spatial.amount, before.spatial.amount);
    EXPECT_FLOAT_EQ(after.field.amount, before.field.amount);
    EXPECT_FLOAT_EQ(after.tonal.trimDb, before.tonal.trimDb);
}

TEST(P8Caller, InvalidTargetIsNotStored) {
    FusedChain chain;
    auto bad = kSala;
    bad.v[0] = std::nan("");
    EXPECT_FALSE(chain.setExperienceTarget(bad));
    EXPECT_FALSE(chain.hasExperienceTarget());
    auto outOfRange = kSala;
    outOfRange.v[1] = 1.5;
    EXPECT_FALSE(chain.setExperienceTarget(outOfRange));
    EXPECT_FALSE(chain.hasExperienceTarget());
}

TEST(P8Caller, FlagOffAppliesNothing) {
    FusedChain chain;
    const FusedControls before = chain.controls();
    chain.setExperienceCompilerEnabled(false);
    EXPECT_FALSE(chain.setExperienceTarget(kSala));
    const FusedControls afterOff = chain.controls();
    EXPECT_FLOAT_EQ(afterOff.spatial.amount, before.spatial.amount);
    EXPECT_FLOAT_EQ(afterOff.field.amount, before.field.amount);
    EXPECT_FLOAT_EQ(afterOff.tonal.trimDb, before.tonal.trimDb);
    EXPECT_FALSE(chain.experienceAdapterState().hasApplied);
    // Con el flag de nuevo ON, el objetivo guardado aplica en la
    // siguiente evaluación (primera aplicación, sin cambio de pista).
    chain.setExperienceCompilerEnabled(true);
    EXPECT_TRUE(chain.setExperienceTarget(kSala));
    const double sala[7] = {0.5, 0.9, 0.8, 0.5, 0.5, 0.8, 0.5};
    expectAmounts(chain.controls(), sala);
}
