// test_modal_resonator.cpp — CUERPO RESONANTE (2.5.532), medido en host.
// Qué mide (host x86-64, no el teléfono): bypass bit-exacto con amount 0,
// silencio sin auto-oscilación, decaimiento del golpe (T60 de diseño),
// acumulación de energía entre golpes (los estados persisten), acotación
// (sin blow-up ni NaN en 10 s de golpes) y disparo del detector con un
// transiente real. Un verde NO prueba nada en el teléfono: solo acota el
// núcleo DSP en host.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "../spatial/ModalResonator.hpp"

using ivanna::spatial::ModalResonator;
using ivanna::spatial::ResonatorMaterial;
using ivanna::spatial::ResonatorParams;

namespace {

constexpr double kFs = 48000.0;
constexpr int kBlock = 128;

ResonatorParams OnParams() {
    ResonatorParams p;
    p.amount = 1.0f;
    p.material = static_cast<int>(ResonatorMaterial::Membrane);
    p.resonance = 0.5f;
    p.brightness = 0.5f;
    p.bodyHz = 120.0f;
    p.mix = 1.0f;
    return p;
}

// Energía media de un rango [first, last) de un buffer.
double MeanEnergy(const std::vector<double>& x, int first, int last) {
    double s = 0.0;
    for (int i = first; i < last; ++i) s += x[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(i)];
    return s / static_cast<double>(last - first);
}

double MaxAbs(const std::vector<double>& x, int first, int last) {
    double m = 0.0;
    for (int i = first; i < last; ++i) m = std::max(m, std::fabs(x[static_cast<std::size_t>(i)]));
    return m;
}

// Corre `seconds` de silencio (o de la señal dada) por el resonador en
// bloques de 128 y devuelve la salida L.
std::vector<double> RunResonator(ModalResonator& res, const std::vector<double>& in, double seconds) {
    const int n = static_cast<int>(seconds * kFs);
    std::vector<double> l(n, 0.0), rr(n, 0.0);
    for (int i = 0; i < n && i < static_cast<int>(in.size()); ++i) {
        l[static_cast<std::size_t>(i)] = in[static_cast<std::size_t>(i)];
        rr[static_cast<std::size_t>(i)] = in[static_cast<std::size_t>(i)];
    }
    for (int off = 0; off < n; off += kBlock) {
        const int chunk = std::min(kBlock, n - off);
        res.process(l.data() + off, rr.data() + off, chunk);
    }
    return l;
}

}  // namespace

TEST(ModalResonator, BypassBitExact) {
    ModalResonator r;
    r.prepare(48000.0f);
    ResonatorParams p = OnParams();
    p.amount = 0.0f;
    r.setParams(p);
    std::vector<double> in(4800);
    for (std::size_t i = 0; i < in.size(); ++i) {
        in[i] = 0.7 * std::sin(2.0 * M_PI * 440.0 * static_cast<double>(i) / kFs);
    }
    const std::vector<double> out = RunResonator(r, in, 0.1);
    for (std::size_t i = 0; i < in.size(); ++i) {
        EXPECT_DOUBLE_EQ(out[i], in[i]) << "muestra " << i;
    }
}

TEST(ModalResonator, SilenceInSilenceOut) {
    ModalResonator r;
    r.prepare(48000.0f);
    r.setParams(OnParams());
    const std::vector<double> out = RunResonator(r, {}, 1.0);
    for (double v : out) EXPECT_DOUBLE_EQ(v, 0.0);
    EXPECT_FALSE(r.hasActiveTail());
}

TEST(ModalResonator, StrikeRingsAndDecays) {
    ModalResonator r;
    r.prepare(48000.0f);
    r.setParams(OnParams());
    r.strikeForTest(1.0);
    const std::vector<double> out = RunResonator(r, {}, 2.0);
    // Membrana, resonance 0.5: T60 fundamental = 0.5 s * 1.4 = 0.7 s.
    // Ventana temprana (50-100 ms): el cuerpo suena fuerte.
    const double early = MeanEnergy(out, 2400, 4800);
    // Ventana tardía (1.5-2.0 s): ~2 T60 del fundamental -> ~0.
    const double late = MeanEnergy(out, 72000, 96000);
    EXPECT_GT(early, 1e-4) << "el golpe debe sonar";
    EXPECT_LT(late, early * 1e-6) << "la cola debe haber decaído";
    EXPECT_FALSE(r.hasActiveTail());
}

TEST(ModalResonator, SecondStrikeAddsEnergy) {
    // Instancia A: golpe en t=0 y golpe en t=100 ms.
    ModalResonator a;
    a.prepare(48000.0f);
    a.setParams(OnParams());
    a.strikeForTest(1.0);
    std::vector<double> outA = RunResonator(a, {}, 0.1);
    (void)outA;
    a.strikeForTest(1.0);
    outA = RunResonator(a, {}, 0.05);
    // Instancia B: solo el golpe en t=0, misma duración total.
    ModalResonator b;
    b.prepare(48000.0f);
    b.setParams(OnParams());
    b.strikeForTest(1.0);
    (void)RunResonator(b, {}, 0.1);
    const std::vector<double> outB = RunResonator(b, {}, 0.05);
    // En la ventana tras el 2º golpe, A debe superar a la cola sola de B:
    // los estados persisten, la energía se acumula.
    EXPECT_GT(MaxAbs(outA, 0, 2400), 1.5 * MaxAbs(outB, 0, 2400));
}

TEST(ModalResonator, NoBlowUpTenSecondsOfStrikes) {
    ModalResonator r;
    r.prepare(48000.0f);
    r.setParams(OnParams());
    const int total = static_cast<int>(10.0 * kFs);
    std::vector<double> l(total, 0.0), rr(total, 0.0);
    double peak = 0.0;
    for (int off = 0; off < total; off += kBlock) {
        const int chunk = std::min(kBlock, total - off);
        // Golpe cada 50 ms (2400 muestras) a velocidad máxima.
        if ((off % 2400) == 0) r.strikeForTest(1.0);
        r.process(l.data() + off, rr.data() + off, chunk);
        for (int i = 0; i < chunk; ++i) {
            const double v = l[static_cast<std::size_t>(off + i)];
            EXPECT_TRUE(std::isfinite(v)) << "NaN/inf en muestra " << off + i;
            peak = std::max(peak, std::fabs(v));
        }
    }
    EXPECT_LT(peak, 2.0) << "el cuerpo nunca debe superar el clamp de diseño";
}

TEST(ModalResonator, ParamsClamp) {
    ModalResonator r;
    r.prepare(48000.0f);
    ResonatorParams p;
    p.amount = 5.0f;
    p.material = 99;
    p.resonance = -1.0f;
    p.brightness = 2.0f;
    p.bodyHz = 10.0f;
    p.mix = -0.5f;
    r.setParams(p);
    const ResonatorParams q = r.params();
    EXPECT_FLOAT_EQ(q.amount, 1.0f);
    EXPECT_EQ(q.material, 4);
    EXPECT_FLOAT_EQ(q.resonance, 0.0f);
    EXPECT_FLOAT_EQ(q.brightness, 1.0f);
    EXPECT_FLOAT_EQ(q.bodyHz, 60.0f);
    EXPECT_FLOAT_EQ(q.mix, 0.0f);
}

TEST(ModalResonator, DetectorFiresOnRealTransient) {
    ModalResonator r;
    r.prepare(48000.0f);
    r.setParams(OnParams());
    // 0.5 s de silencio, transiente de 5 ms (seno 100 Hz, amplitud 0.9),
    // luego silencio hasta 1.0 s. El detector debe disparar solo.
    const int n = static_cast<int>(1.0 * kFs);
    std::vector<double> in(static_cast<std::size_t>(n), 0.0);
    for (int i = 24000; i < 24240; ++i) {
        in[static_cast<std::size_t>(i)] =
            0.9 * std::sin(2.0 * M_PI * 100.0 * static_cast<double>(i) / kFs);
    }
    const std::vector<double> out = RunResonator(r, in, 1.0);
    // Ventana 0.55-0.8 s: el seco ya es 0; si el detector disparó, el cuerpo
    // sigue sonando; si no disparó, la salida es 0 exacto.
    const double energy = MeanEnergy(out, 26400, 38400);
    EXPECT_GT(energy, 1e-4) << "el detector debe disparar con un transiente real";
}
