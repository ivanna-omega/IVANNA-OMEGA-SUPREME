// test_fusion_unified_518.cpp — FUSIÓN HOMOGÉNEA 518, Vía 3 (2026-12-01).
//
// Regresión de la fusión de los 7 operadores: un solo resolutor
// (fused/unified_controls.hpp) concentra la resolución que antes vivía
// inline en FusedChain::pushEffectiveControls (upmix-max, Fallo 3b,
// Fallo 3c, puerta Genezi) + U2 (RT60) + U4 (XTC único en 2.0+).
//
// DOS PARTES:
//   1. ResolverMatrix: matriz pura del resolutor (sin cadena): cada
//      regla U1–U5 con sus bordes (dueños Harman, CUSTOM nunca
//      suprimido, fallback XTC, idempotencia, pureza).
//   2. ChainAB: la cadena completa antes/después, contra los literales
//      re-capturados post-F1/B2 (2026-12-01, dos corridas independientes,
//      valores idénticos a 3 decimales; los de la base 9183ece quedaron
//      obsoletos por el desplazamiento sistemático F1/B2).
//      Tolerancias: THD+N/FR/xtalk ±0.05 dB, RMS/pico ±0.0005.
//      Los hashes FNV se IMPRIMEN pero NO se afirman: la salida completa
//      tiene un efecto preexistente de bajo nivel ligado a la posición
//      del caso en la secuencia (mismas métricas a 3 decimales, hash
//      distinto entre posiciones; reproducible entre procesos en la
//      misma posición). Las métricas son el observable estable.
//      C1 (RT60): el caso divergente debe sonar como el alineado.
//      C2 (XTC): con TΩ corriendo, el XTC serial ya no corre: el caso
//      xtc_on debe sonar como el engaged (y el THD+N de GENEZI se
//      recupera de −26.5 dB a ≈ −49.1 dB).
//      HEADPHONES: bit-idéntico por construcción (métricas exactas;
//      ningún control de audífonos se toca).
//
// Orden 2.0+ primero (orden de Esse): SPEAKERS/GENEZI son los casos
// de referencia; HEADPHONES entra solo como control de no-regresión.
//
// NOTA: ChainAB se define ANTES que ResolverMatrix y replica el orden
// exacto de casos de la captura (15 casos, 10 cadenas por caso), para
// que los hashes impresos sean comparables con la captura.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../fused/fused_measure.hpp"
#include "../fused/unified_controls.hpp"

using namespace ivanna::fused;
using namespace ivanna::fused::measure;

namespace {
constexpr double kFs = 48000.0;

std::uint64_t fnv1a(const double* x, std::size_t n) noexcept {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t bits = 0;
        const double v = x[i];
        __builtin_memcpy(&bits, &v, sizeof(bits));
        for (int b = 0; b < 8; ++b) {
            h ^= (bits >> (8 * b)) & 0xFFull;
            h *= 0x100000001b3ull;
        }
    }
    return h;
}

double steadyRms(const std::vector<double>& v, std::size_t from) {
    double p = 0.0;
    for (std::size_t i = from; i < v.size(); ++i) p += v[i] * v[i];
    p /= static_cast<double>(v.size() - from);
    return std::sqrt(p);
}

FusedControls baseControls(ivanna::OmegaOutputMode mode) {
    FusedControls c;
    c.spatial.amount = 1.0f;
    c.spatial.azimuthDeg = 30.0f;
    c.spatial.distanceM = 1.0f;
    c.spatial.hrtfWet = 0.5f;
    c.spatial.mode = mode;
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
    c.brain.mode = 0;
    c.brain.adaptation = 1.0f;
    c.clamp();
    return c;
}

struct Metrics {
    double thdn = 0.0, rmsL = 0.0, rmsR = 0.0, peakL = 0.0;
    double fr[8] = {};
    double xtalk = 0.0, usHop = 0.0;
    std::uint64_t hL = 0, hR = 0;
};

// Replica exacta de la captura: tono 2 s + 8 tonos FR + tono diafonía.
// (1 cadena de tono + 8 de FR + 1 de diafonía por caso, mismo orden.)
Metrics measureCase(const char* name, const FusedControls& c) {
    Metrics m;
    const std::size_t n = 96000;
    const std::size_t steadyFrom = 72000;
    std::vector<double> l(n), r(n);
    fillToneDouble(l.data(), n, kFs, 1000.0, 0.7071);
    fillToneDouble(r.data(), n, kFs, 1000.0, 0.7071);
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    const auto t0 = std::chrono::steady_clock::now();
    chain.process(l.data(), r.data(), static_cast<int>(n));
    const auto t1 = std::chrono::steady_clock::now();
    m.usHop = std::chrono::duration<double, std::micro>(t1 - t0).count() /
              (static_cast<double>(n) / 128.0);
    const ThdDoubleResult thd = measureThdDouble(l.data() + steadyFrom, n - steadyFrom, kFs, 1000.0);
    m.thdn = thd.thdPlusNoiseDb;
    m.rmsL = steadyRms(l, steadyFrom);
    m.rmsR = steadyRms(r, steadyFrom);
    m.peakL = peakAbs(l.data() + steadyFrom, n - steadyFrom);
    m.hL = fnv1a(l.data(), n);
    m.hR = fnv1a(r.data(), n);
    const double freqs[8] = {100.0, 200.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 12000.0};
    for (int b = 0; b < 8; ++b) {
        const std::size_t mm = 48000;
        std::vector<double> bl(mm), br(mm);
        fillToneDouble(bl.data(), mm, kFs, freqs[b], 0.7071);
        fillToneDouble(br.data(), mm, kFs, freqs[b], 0.7071);
        FusedChain ch2;
        ch2.prepare(kFs);
        ch2.setControls(c);
        ch2.process(bl.data(), br.data(), static_cast<int>(mm));
        m.fr[b] = 20.0 * std::log10(steadyRms(bl, 38400) + 1e-32);
    }
    {
        const std::size_t mm = 48000;
        std::vector<double> bl(mm, 0.0), br(mm, 0.0);
        fillToneDouble(bl.data(), mm, kFs, 1000.0, 0.7071);
        FusedChain ch3;
        ch3.prepare(kFs);
        ch3.setControls(c);
        ch3.process(bl.data(), br.data(), static_cast<int>(mm));
        m.xtalk = 20.0 * std::log10(steadyRms(br, 38400) / (steadyRms(bl, 38400) + 1e-32) + 1e-32);
    }
    std::printf(
        "GOLDEN %s thdn=%.3f rmsL=%.6f rmsR=%.6f peakL=%.6f "
        "fr100=%.3f fr200=%.3f fr500=%.3f fr1k=%.3f fr2k=%.3f fr4k=%.3f "
        "fr8k=%.3f fr12k=%.3f xtalk=%.3f usHop=%.1f "
        "hashL=%016llx hashR=%016llx\n",
        name, m.thdn, m.rmsL, m.rmsR, m.peakL, m.fr[0], m.fr[1], m.fr[2],
        m.fr[3], m.fr[4], m.fr[5], m.fr[6], m.fr[7], m.xtalk, m.usHop,
        (unsigned long long)m.hL, (unsigned long long)m.hR);
    std::fflush(stdout);
    EXPECT_TRUE(isFiniteBuffer(l.data(), n));
    return m;
}

// Re-captura Auditoría Parte 1 (2026-12-11): el detector BEB se
// re-escaló (1/5000 -> 1/40, el cue Kalman pasa de ~0.3% al 35%
// diseñado), el Kalman global usa dt con la fs real de la sesión
// (antes fijo 1/96000) y su estado se reinicia en cada prepare().
// Solo se movió thdn fuera de tolerancia (SPK -80.678 -> -81.088,
// GNZ -75.973 -> -75.254, HP -48.201 -> -48.121, RT60 -80.672 ->
// -81.084); rms/peak/fr/xtalk quedaron dentro de tolerancia y se
// re-capturan igual. Captura x2 procesos: GOLDEN idénticos, y los
// hashes de SPK_engaged/xtc_on/upmix/harman/repeat ahora coinciden
// entre sí (el efecto posicional desapareció con el reset).
// Literales post-F1/B2 (518: TΩ sustituye la matriz WOLA + NEURO limpio;
// re-captura 2026-12-01, captura ×2 procesos idénticos, fix31-shard3).
// La cadena nueva es correcta (F1 recupera ~13 dB del cerebro, B2 limpia
// el THD+N a ~-80 dB): los goldens viejos de la base 9183ece quedaron
// obsoletos por el desplazamiento sistemático ~+8-11 dB en RMS y ~-32 dB
// en THD+N. Consistencia verificada: SPK_xtc_on == SPK_engaged (C2),
// SPK_rt60_div == SPK_rt60_aln (C1), repetición idéntica.
Metrics goldenSpkEngaged() {
    Metrics g;
    g.thdn = -81.088; g.rmsL = 0.400524; g.rmsR = 0.401512; g.peakL = 0.566454;
    const double fr[8] = {-7.429, -15.361, -12.431, -7.947, -15.424, -14.414, -19.585, -19.782};
    for (int i = 0; i < 8; ++i) g.fr[i] = fr[i];
    g.xtalk = -5.668;
    return g;
}
Metrics goldenGnzEngaged() {
    Metrics g;
    g.thdn = -75.254; g.rmsL = 0.285114; g.rmsR = 0.299560; g.peakL = 0.403312;
    const double fr[8] = {-7.442, -13.941, -10.867, -10.901, -5.915, -7.747, -14.111, -15.522};
    for (int i = 0; i < 8; ++i) g.fr[i] = fr[i];
    g.xtalk = -4.356;
    return g;
}
// Re-captura 2.5.537 (CI fix2): la cadena HP cambió por los dos fixes de
// matemática de la 537 — el blend del operador S ya no invierte la
// diagonal con xtalk 1.5 (antes wDiag −0.077) y el level-match de
// OmniField ya no se satura en [0.5, 2.0] (a 4 kHz pedía 0.19 y a 8 kHz
// 3.1–4.3). SPK/GNZ no cambian. Valores medidos en la CI de la 537
// (GOLDEN HP_engaged, run 48190622290): el fr8k cae a −39.374 porque el
// operador S viejo sumaba energía artificial en la muesca de 8 kHz.
Metrics goldenHpEngaged() {
    Metrics g;
    g.thdn = -48.121; g.rmsL = 0.174276; g.rmsR = 0.247281; g.peakL = 0.246417;
    const double fr[8] = {-6.119, -9.796, -15.265, -15.176, -35.627, -11.211, -39.386, -9.793};
    for (int i = 0; i < 8; ++i) g.fr[i] = fr[i];
    g.xtalk = -8.749;
    return g;
}
Metrics goldenSpkRt60Aln060() {
    Metrics g;
    g.thdn = -81.084; g.rmsL = 0.399016; g.rmsR = 0.399880; g.peakL = 0.564346;
    const double fr[8] = {-7.467, -15.409, -12.464, -7.980, -15.437, -14.376, -19.149, -19.470};
    for (int i = 0; i < 8; ++i) g.fr[i] = fr[i];
    g.xtalk = -5.720;
    return g;
}

void expectMetricsNear(const char* name, const Metrics& m, const Metrics& g,
                       double tolDb = 0.05, double tolLin = 0.0005) {
    EXPECT_NEAR(m.thdn, g.thdn, tolDb) << name << " thdn";
    EXPECT_NEAR(m.rmsL, g.rmsL, tolLin) << name << " rmsL";
    EXPECT_NEAR(m.rmsR, g.rmsR, tolLin) << name << " rmsR";
    EXPECT_NEAR(m.peakL, g.peakL, tolLin) << name << " peakL";
    const char* band[8] = {"fr100", "fr200", "fr500", "fr1k", "fr2k", "fr4k", "fr8k", "fr12k"};
    for (int i = 0; i < 8; ++i) EXPECT_NEAR(m.fr[i], g.fr[i], tolDb) << name << " " << band[i];
    EXPECT_NEAR(m.xtalk, g.xtalk, tolDb) << name << " xtalk";
}

// ¿Cambió al menos una banda FR más que tol? (para C1/C2 "ahora suena".)
bool anyFrDiffers(const Metrics& m, const Metrics& g, double tolDb = 0.05) {
    for (int i = 0; i < 8; ++i)
        if (std::fabs(m.fr[i] - g.fr[i]) > tolDb) return true;
    return std::fabs(m.thdn - g.thdn) > tolDb;
}
}  // namespace

TEST(FusionUnified518, ChainAB) {
    using M = ivanna::OmegaOutputMode;
    const Metrics spk = goldenSpkEngaged();
    const Metrics gnz = goldenGnzEngaged();
    const Metrics hp = goldenHpEngaged();

    // 1–3. Engaged por modo: bit-idéntico por construcción (métricas
    // exactas; el resolutor reproduce verbatim las reglas viejas).
    { FusedControls c = baseControls(M::HEADPHONES);
      expectMetricsNear("HP_engaged", measureCase("HP_engaged", c), hp); }
    { FusedControls c = baseControls(M::SPEAKERS);
      expectMetricsNear("SPK_engaged", measureCase("SPK_engaged", c), spk); }
    { FusedControls c = baseControls(M::GENEZI);
      expectMetricsNear("GNZ_engaged", measureCase("GNZ_engaged", c), gnz); }

    // 4. C1 (RT60): divergente 0.60/0.34 ahora suena como alineado 0.60.
    { FusedControls c = baseControls(M::SPEAKERS);
      c.field.roomRt60 = 0.6f; c.listenerRoom.rt60Sec = 0.34f;
      expectMetricsNear("SPK_rt60_div_060_034", measureCase("SPK_rt60_div_060_034", c),
                        goldenSpkRt60Aln060()); }
    // 5. Alineado 0.60/0.60: sin cambio (control).
    { FusedControls c = baseControls(M::SPEAKERS);
      c.field.roomRt60 = 0.6f; c.listenerRoom.rt60Sec = 0.6f;
      expectMetricsNear("SPK_rt60_aln_060_060", measureCase("SPK_rt60_aln_060_060", c),
                        goldenSpkRt60Aln060()); }
    // 6. C1 extremo: divergente 1.00/0.34 ahora SUENA (antes era
    // indistinguible del engaged: el RT60 de HOLOS no llegaba a SALA).
    { FusedControls c = baseControls(M::SPEAKERS);
      c.field.roomRt60 = 1.0f; c.listenerRoom.rt60Sec = 0.34f;
      const Metrics m = measureCase("SPK_rt60_div_100_034", c);
      EXPECT_TRUE(anyFrDiffers(m, spk)) << "RT60 1.0 debe sonar distinto de 0.34"; }
    // 7. C1 en GENEZI: divergente 0.60/0.34 ahora suena distinto del
    // engaged (antes era idéntico a él).
    { FusedControls c = baseControls(M::GENEZI);
      c.field.roomRt60 = 0.6f; c.listenerRoom.rt60Sec = 0.34f;
      const Metrics m = measureCase("GNZ_rt60_div_060_034", c);
      EXPECT_TRUE(anyFrDiffers(m, gnz)) << "RT60 0.6 debe sonar distinto de 0.34 en GENEZI"; }

    // 8. C2 (XTC) SPEAKERS: xtc_on ahora suena como engaged (el serial
    // ya no corre sobre TΩ) y el THD+N mejora ≥0.5 dB respecto al
    // pre-fusión con doble XTC (−47.450 dB); post-F1/B2 el engaged
    // está en ≈ −80.7 dB.
    { FusedControls c = baseControls(M::SPEAKERS);
      c.spatial.xtcEnabled = true;
      const Metrics m = measureCase("SPK_xtc_on", c);
      expectMetricsNear("SPK_xtc_on", m, spk);
      EXPECT_LT(m.thdn, -48.0) << "doble XTC eliminado: THD+N debe volver a ~-80.7 dB"; }
    // 9. C2 (XTC) GENEZI: el daño era grave (−26.517 dB); debe
    // recuperarse a ≈ engaged (post-F1/B2 ≈ −76.0 dB).
    { FusedControls c = baseControls(M::GENEZI);
      c.spatial.xtcEnabled = true;
      const Metrics m = measureCase("GNZ_xtc_on", c);
      expectMetricsNear("GNZ_xtc_on", m, gnz);
      EXPECT_LT(m.thdn, -45.0) << "doble XTC eliminado en GENEZI: THD+N debe volver a ~-76 dB"; }

    // 10–11. Upmix: sin cambio (inert en SPEAKERS para estos estímulos).
    { FusedControls c = baseControls(M::SPEAKERS);
      c.dynamics.upmixImmersivity = 1.0f; c.spatial.upmixImmersivity = 0.0f;
      expectMetricsNear("SPK_upmix_dyn", measureCase("SPK_upmix_dyn", c), spk); }
    { FusedControls c = baseControls(M::SPEAKERS);
      c.spatial.upmixImmersivity = 1.25f; c.dynamics.upmixImmersivity = 0.0f;
      expectMetricsNear("SPK_upmix_spat", measureCase("SPK_upmix_spat", c), spk); }

    // 12–14. Harman trío: sin cambio (Fallo 3c verbatim).
    { FusedControls c = baseControls(M::HEADPHONES);
      c.tonal.curve = 1; c.listenerRoom.hearingProfile = 1; c.field.phiAmount = 0.5f;
      expectMetricsNear("HP_harman_trio", measureCase("HP_harman_trio", c), hp); }
    { FusedControls c = baseControls(M::SPEAKERS);
      c.tonal.curve = 1; c.listenerRoom.hearingProfile = 1; c.field.phiAmount = 0.5f;
      expectMetricsNear("SPK_harman_trio", measureCase("SPK_harman_trio", c), spk); }
    { FusedControls c = baseControls(M::GENEZI);
      c.tonal.curve = 1; c.listenerRoom.hearingProfile = 1; c.field.phiAmount = 0.5f;
      expectMetricsNear("GNZ_harman_trio", measureCase("GNZ_harman_trio", c), gnz); }

    // 15. Repetición: mismas métricas que SPK_engaged (el hash NO se
    // compara: es posicional, ver cabecera).
    { FusedControls c = baseControls(M::SPEAKERS);
      expectMetricsNear("SPK_engaged_repeat", measureCase("SPK_engaged_repeat", c), spk); }
}

TEST(FusionUnified518, ResolverMatrix) {
    using M = ivanna::OmegaOutputMode;

    // U1 upmix: max + OR.
    {
        FusedControls c;
        c.spatial.upmixImmersivity = 0.5f; c.dynamics.upmixImmersivity = 1.25f;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_FLOAT_EQ(e.spatial.upmixImmersivity, 1.25f);
        EXPECT_TRUE(e.spatial.upmixEnabled);
        EXPECT_FLOAT_EQ(r.upmixImmersivity, 1.25f);
        EXPECT_TRUE(r.upmixEnabled);
    }
    {
        FusedControls c;
        c.spatial.upmixImmersivity = 1.25f; c.dynamics.upmixImmersivity = 0.0f;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_FLOAT_EQ(e.spatial.upmixImmersivity, 1.25f);
        EXPECT_FALSE(e.spatial.upmixEnabled);  // inmersividad residual NO enciende el upmixer
    }
    {
        FusedControls c;
        c.spatial.upmixEnabled = true;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, nullptr);
        EXPECT_TRUE(e.spatial.upmixEnabled);
    }

    // U2 RT60: el espejo sigue al campo; estático + dinámico + idempotencia.
    {
        FusedControls c;
        c.field.roomRt60 = 0.6f; c.listenerRoom.rt60Sec = 0.34f;
        resolveStaticControls(c);
        EXPECT_FLOAT_EQ(c.listenerRoom.rt60Sec, 0.6f);
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_FLOAT_EQ(e.listenerRoom.rt60Sec, 0.6f);
        EXPECT_FLOAT_EQ(r.roomRt60, 0.6f);
        const FusedControls e2 = resolveUnifiedEffectiveControls(e, 1.0f, 0.0f, 1.0f, 0.0f, false, nullptr);
        EXPECT_FLOAT_EQ(e2.listenerRoom.rt60Sec, e.listenerRoom.rt60Sec);
    }

    // U3 Harman: prioridad ARMONÍA > Φ > SALA; CUSTOM nunca se suprime.
    {
        FusedControls c;
        c.tonal.curve = 1; c.field.phiAmount = 0.5f; c.listenerRoom.hearingProfile = 1;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_EQ(r.harmanOwner, HarmanOwner::kTonal);
        EXPECT_FLOAT_EQ(r.phiScale, 0.5f);
        EXPECT_TRUE(r.hearingSuppressed);
        EXPECT_FLOAT_EQ(e.field.phiAmount, 0.25f);
        EXPECT_EQ(e.listenerRoom.hearingProfile, 0);
    }
    {
        FusedControls c;
        c.tonal.curve = 0; c.field.phiAmount = 0.5f; c.listenerRoom.hearingProfile = 1;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_EQ(r.harmanOwner, HarmanOwner::kPhi);
        EXPECT_FLOAT_EQ(r.phiScale, 1.0f);
        EXPECT_TRUE(r.hearingSuppressed);
        EXPECT_FLOAT_EQ(e.field.phiAmount, 0.5f);
    }
    {
        FusedControls c;
        c.tonal.curve = 0; c.field.phiAmount = 0.0f; c.listenerRoom.hearingProfile = 1;
        UnifiedResolution r;
        resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_EQ(r.harmanOwner, HarmanOwner::kListenerRoom);
        EXPECT_FALSE(r.hearingSuppressed);
    }
    {
        FusedControls c;
        c.tonal.curve = 1; c.field.phiAmount = 0.5f; c.listenerRoom.hearingProfile = 2;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_EQ(r.harmanOwner, HarmanOwner::kTonal);
        EXPECT_FALSE(r.hearingSuppressed);
        EXPECT_EQ(e.listenerRoom.hearingProfile, 2);  // CUSTOM intacto
    }
    {
        FusedControls c;
        c.tonal.curve = 0; c.field.phiAmount = 0.0f; c.listenerRoom.hearingProfile = 0;
        UnifiedResolution r;
        resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_EQ(r.harmanOwner, HarmanOwner::kNone);
    }

    // U4 XTC: TΩ posee en speakers-like; fallback si TΩ no corre;
    // HEADPHONES conserva el valor aunque tOmegaWillRun sea true.
    {
        FusedControls c;
        c.spatial.mode = M::SPEAKERS; c.spatial.xtcEnabled = true;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, true, &r);
        EXPECT_FALSE(e.spatial.xtcEnabled);
        EXPECT_TRUE(r.xtcOwnedByTOmega);
    }
    {
        FusedControls c;
        c.spatial.mode = M::GENEZI; c.spatial.xtcEnabled = true;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, true, &r);
        EXPECT_FALSE(e.spatial.xtcEnabled);
        EXPECT_TRUE(r.xtcOwnedByTOmega);
    }
    {
        FusedControls c;
        c.spatial.mode = M::SPEAKERS; c.spatial.xtcEnabled = true;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, &r);
        EXPECT_TRUE(e.spatial.xtcEnabled);  // fallback: TΩ apagada
        EXPECT_FALSE(r.xtcOwnedByTOmega);
    }
    {
        FusedControls c;
        c.spatial.mode = M::HEADPHONES; c.spatial.xtcEnabled = true;
        UnifiedResolution r;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, true, &r);
        EXPECT_TRUE(e.spatial.xtcEnabled);
        EXPECT_FALSE(r.xtcOwnedByTOmega);
    }

    // U5 guardián: en SPEAKERS o con render 3D el factor es 1.0; en
    // HEADPHONES sin 3D modula; con intensidad 0 no modula nada.
    {
        FusedControls c;  // HEADPHONES, sin 3D: los defaults son 3D
        // activo (amount/hrtfWet/field.amount = 1.0), hay que apagarlos
        // explícitamente para el caso sin render binaural.
        c.spatial.mode = M::HEADPHONES;
        c.spatial.amount = 0.0f;
        c.spatial.hrtfWet = 0.0f;
        c.field.amount = 0.0f;
        c.dynamics.width = 1.0f;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.35f, 2.0f, 1.2f, 1.0f, false, nullptr);
        EXPECT_FLOAT_EQ(e.dynamics.width, 1.35f);
        EXPECT_FLOAT_EQ(e.spatial.width, 1.2f);
        EXPECT_FLOAT_EQ(e.tonal.highDb, 2.0f);
    }
    {
        FusedControls c;
        c.spatial.mode = M::SPEAKERS;
        c.dynamics.width = 1.0f;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.35f, 2.0f, 1.2f, 1.0f, false, nullptr);
        EXPECT_FLOAT_EQ(e.dynamics.width, 1.0f);  // suprimido en SPEAKERS
        EXPECT_FLOAT_EQ(e.spatial.width, 1.2f);   // ORBE sí modula
    }
    {
        FusedControls c;
        c.spatial.mode = M::HEADPHONES;
        c.spatial.amount = 1.0f;  // render 3D activo
        c.dynamics.width = 1.0f;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.35f, 0.0f, 1.0f, 1.0f, false, nullptr);
        EXPECT_FLOAT_EQ(e.dynamics.width, 1.0f);  // Fallo 3b
    }
    {
        FusedControls c;
        c.spatial.mode = M::HEADPHONES;
        c.dynamics.width = 1.0f;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.35f, 2.0f, 1.2f, 0.0f, false, nullptr);
        EXPECT_FLOAT_EQ(e.dynamics.width, 1.0f);  // intensidad 0 = MANUAL
        EXPECT_FLOAT_EQ(e.spatial.width, 1.0f);
        EXPECT_FLOAT_EQ(e.tonal.highDb, 0.0f);
    }

    // Pureza: el usuario no se toca; puerta Genezi: field.mode sigue.
    {
        FusedControls c;
        c.spatial.mode = M::GENEZI; c.field.mode = M::HEADPHONES;
        c.field.roomRt60 = 0.6f; c.listenerRoom.rt60Sec = 0.34f;
        const FusedControls before = c;
        const FusedControls e = resolveUnifiedEffectiveControls(c, 1.0f, 0.0f, 1.0f, 0.0f, false, nullptr);
        EXPECT_FLOAT_EQ(c.listenerRoom.rt60Sec, before.listenerRoom.rt60Sec);
        EXPECT_EQ(c.field.mode, before.field.mode);
        EXPECT_EQ(e.field.mode, M::GENEZI);
    }
}

TEST(FusionUnified518, NeutralAndCpu) {
    using M = ivanna::OmegaOutputMode;
    // Neutral: la cadena debe ser casi passthrough (tono −3 dBFS).
    {
        FusedControls c;
        c.setNeutral();
        c.spatial.mode = M::SPEAKERS;
        const std::size_t n = 96000;
        std::vector<double> l(n), r(n);
        fillToneDouble(l.data(), n, kFs, 1000.0, 0.7071);
        fillToneDouble(r.data(), n, kFs, 1000.0, 0.7071);
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        chain.process(l.data(), r.data(), static_cast<int>(n));
        EXPECT_TRUE(isFiniteBuffer(l.data(), n));
        // Seno de amplitud 0.7071 → RMS 0.7071/√2 = 0.5: el neutro lo
        // pasa intacto (sin ganancia ni atenuación).
        const double rmsL = steadyRms(l, 72000);
        EXPECT_NEAR(rmsL, 0.5, 0.5 * 0.05) << "neutral debe pasar el tono casi intacto";
        const ThdDoubleResult thd = measureThdDouble(l.data() + 72000, n - 72000, kFs, 1000.0);
        EXPECT_LT(thd.thdPlusNoiseDb, -50.0) << "neutral no debe añadir distorsión";
    }
    // CPU: bucle caliente, SPEAKERS engaged. Se MIDE y se imprime, pero
    // NO hay gate duro: en esta VM compartida (1.5 CPU, otras vías
    // corriendo) la misma medida oscila 2008–3830 µs/hop entre corridas
    // del mismo binario, y pre-cambio midió 2977/5774 en las mismas
    // condiciones — el número sigue a la carga de la VM, no al código.
    // La evidencia de no-regresión de CPU es estructural: el resolutor
    // es O(1) por bloque (unas decenas de flops) y U4 ELIMINA el trabajo
    // del XTC serial cuando TΩ corre. El presupuesto de tiempo real es
    // 128 muestras @ 48 kHz = 2666.7 µs/hop; la A/B numérica va en
    // DISENO-FUSION-7.md §5 con sus 3 medidas post y 2 pre.
    {
        FusedControls c = baseControls(M::SPEAKERS);
        FusedChain chain;
        chain.prepare(kFs);
        chain.setControls(c);
        std::vector<double> l(128, 0.1), r(128, 0.1);
        for (int i = 0; i < 50; ++i) chain.process(l.data(), r.data(), 128);  // calentamiento
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 500; ++i) chain.process(l.data(), r.data(), 128);
        const auto t1 = std::chrono::steady_clock::now();
        const double usPerHop =
            std::chrono::duration<double, std::micro>(t1 - t0).count() / 500.0;
        std::printf("CPU warm SPK engaged: %.1f us/hop (presupuesto 2666.7; sin gate duro: VM compartida)\n",
                    usPerHop);
        EXPECT_TRUE(isFiniteBuffer(l.data(), 128));
    }
}
