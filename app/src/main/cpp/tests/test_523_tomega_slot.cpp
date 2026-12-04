// test_523_tomega_slot.cpp — slot TΩ (v2.5.523, orden de Esse 2026-12-04).
//
// La matriz XTC 2×2 de TΩ, siempre activa en GENEZI, cuesta SOLA ~4.0 dB
// de aire y +0.13 de corrLR (medido Fase A, re-afinación 2112). Con TΩ
// prendida los criterios de render (aire ±1 dB, corrLR ±0.05) son
// inalcanzables con knobs de perfil. La 523 añade el interruptor como
// slot 68 JNI (FusedControls::tOmegaEnabled, default true = sonido 522).
//
// Verifica: default true (bit-compat 522); OFF desengancha en GENEZI
// (vía fundido de modo, no de golpe); ON engancha (comportamiento 522);
// en HEADPHONES es no-op; setNeutral() preserva el flag (como el modo);
// neutro con el slot OFF sigue bit-exacto.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_measure.hpp"

using namespace ivanna::fused;
using namespace ivanna::fused::measure;

namespace {
constexpr double kFs = 48000.0;
constexpr double kFreq = 1000.0;
constexpr double kAmp = 0.7071;  // −3 dBFS

std::vector<double> tone(std::size_t n, double amp = kAmp, double freq = kFreq) {
    std::vector<double> v(n);
    fillToneDouble(v.data(), n, kFs, freq, amp);
    return v;
}

// Controles enganchados (no neutros), copia del helper de test_fused_chain.
FusedControls engagedControls() {
    FusedControls c;
    c.spatial.amount = 1.0f;
    c.spatial.azimuthDeg = 30.0f;
    c.spatial.distanceM = 1.0f;
    c.spatial.hrtfWet = 0.5f;
    c.field.amount = 0.5f;
    c.field.omniAmount = 0.5f;
    c.field.phiAmount = 0.5f;
    c.listenerRoom.roomWet = 0.22f;
    c.transducer.correction = 1.0f;
    c.tonal.curve = 1;
    c.tonal.lowDb = 2.0f;
    c.dynamics.compRatio = 2.0f;
    c.dynamics.compThresholdDb = -12.0f;
    c.dynamics.safety = 1.0f;
    c.brain.mode = 0;  // AUTO
    c.brain.adaptation = 1.0f;
    c.clamp();
    return c;
}

// Engancha la cadena en el modo dado con TΩ en el valor dado; procesa
// 1024 muestras para que el fundido de modo complete (TRONIDOS 493).
void engage(FusedChain& chain, ivanna::OmegaOutputMode mode, bool tOmega) {
    FusedControls c = engagedControls();
    c.spatial.mode = mode;
    c.tOmegaEnabled = tOmega;
    c.clamp();
    chain.setControls(c);
    std::vector<double> l = tone(1024), r = tone(1024);
    chain.process(l.data(), r.data(), 1024);
}
}  // namespace

TEST(TomegaSlot523, DefaultTrue) {
    // Default = sonido 522 bit a bit (TΩ siempre ON en GENEZI).
    FusedControls c;
    EXPECT_TRUE(c.tOmegaEnabled) << "el default debe ser true (sonido 522)";
    c.clamp();
    EXPECT_TRUE(c.tOmegaEnabled) << "clamp() no debe tocar el flag";
}

TEST(TomegaSlot523, NeutralPreservesFlag) {
    // setNeutral() preserva el flag (como el modo/azimut): el neutro ya
    // apaga TΩ vía !isNeutral(), y al re-enganchar debe volver el valor
    // del usuario, no el default.
    FusedControls c = engagedControls();
    c.tOmegaEnabled = false;
    c.setNeutral();
    EXPECT_FALSE(c.tOmegaEnabled) << "setNeutral() no debe reescribir el flag";
    FusedControls d = engagedControls();
    d.tOmegaEnabled = true;
    d.setNeutral();
    EXPECT_TRUE(d.tOmegaEnabled);
}

TEST(TomegaSlot523, SlotOnEngagesInGenezi) {
    // Comportamiento 522: TΩ ON en GENEZI engancha la matriz.
    FusedChain chain;
    chain.prepare(kFs);
    engage(chain, ivanna::OmegaOutputMode::GENEZI, true);
    EXPECT_TRUE(chain.controls().tOmegaEnabled);
    EXPECT_TRUE(chain.tOmegaActive()) << "TΩ ON en GENEZI debe enganchar";
}

TEST(TomegaSlot523, SlotOffDisengagesInGenezi) {
    // El interruptor apaga la matriz en GENEZI.
    FusedChain chain;
    chain.prepare(kFs);
    engage(chain, ivanna::OmegaOutputMode::GENEZI, false);
    EXPECT_FALSE(chain.controls().tOmegaEnabled);
    EXPECT_FALSE(chain.tOmegaActive()) << "TΩ OFF en GENEZI debe desenganchar";
}

TEST(TomegaSlot523, ToggleGoesThroughModeFade) {
    // Un cambio de TΩ con la cadena enganchada NO se aplica de golpe:
    // se difiere al fundido de modo (256 out + 512 in). Inmediatamente
    // después del push el control vigente sigue siendo el viejo; tras
    // procesar, el nuevo está aplicado y la matriz desenganchada.
    FusedChain chain;
    chain.prepare(kFs);
    engage(chain, ivanna::OmegaOutputMode::GENEZI, true);
    ASSERT_TRUE(chain.tOmegaActive());

    FusedControls c = engagedControls();
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.tOmegaEnabled = false;
    c.clamp();
    chain.setControls(c);
    EXPECT_TRUE(chain.controls().tOmegaEnabled)
        << "el push con TΩ cambiado debe diferirse (fundido pendiente), "
           "no aplicarse de golpe";
    EXPECT_TRUE(chain.tOmegaActive())
        << "la matriz sigue enganchada durante el fundido de salida";

    std::vector<double> l = tone(1024), r = tone(1024);
    chain.process(l.data(), r.data(), 1024);
    EXPECT_FALSE(chain.controls().tOmegaEnabled)
        << "tras el fundido el flag nuevo debe estar aplicado";
    EXPECT_FALSE(chain.tOmegaActive())
        << "tras el fundido la matriz debe estar desenganchada";
}

TEST(TomegaSlot523, HeadphonesNoOp) {
    // En HEADPHONES la puerta exige modo altavoz: el flag no cambia nada.
    for (bool tOmega : {true, false}) {
        FusedChain chain;
        chain.prepare(kFs);
        engage(chain, ivanna::OmegaOutputMode::HEADPHONES, tOmega);
        EXPECT_EQ(chain.controls().tOmegaEnabled, tOmega);
        EXPECT_FALSE(chain.tOmegaActive())
            << "TΩ nunca engancha en HEADPHONES (tOmegaEnabled=" << tOmega << ")";
    }
}

TEST(TomegaSlot523, NeutralBitExactWithSlotOff) {
    // Neutro + slot OFF sigue bit-exacto en SPEAKERS (la puerta exige
    // !neutral; el flag no mete nada en la señal).
    FusedChain chain;
    chain.prepare(kFs);
    chain.setNeutral();
    FusedControls c;
    c.setNeutral();
    c.spatial.mode = ivanna::OmegaOutputMode::SPEAKERS;
    c.tOmegaEnabled = false;
    c.clamp();
    chain.setControls(c);
    EXPECT_FALSE(chain.tOmegaActive());
    const std::size_t n = 4800;
    std::vector<double> l = tone(n), r = tone(n);
    const std::vector<double> lIn = l, rIn = r;
    chain.process(l.data(), r.data(), static_cast<int>(n));
    const NullResult nl = nullTest(lIn.data(), l.data(), n);
    const NullResult nr = nullTest(rIn.data(), r.data(), n);
    EXPECT_TRUE(nl.bitExact) << "residual L " << nl.residualDb << " dB";
    EXPECT_TRUE(nr.bitExact) << "residual R " << nr.residualDb << " dB";
    EXPECT_EQ(chain.tOmegaCompiles(), 0);
}
