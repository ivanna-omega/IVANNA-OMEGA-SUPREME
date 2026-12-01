// test_518_fisica_nueva_20e.cpp — VÍA 1, 518: quinta ronda (ITD/ILD).
//
// Reproduce el Check 4 de test_fusion_button (ItdIldPreservado) y aísla
// por qué el ILD en GENEZI cae a +0.79 dB con entrada ITD+10 / ILD+6.02
// (controles fusionControls: xtc=true, aux=true, brain MANUAL, curve=0,
// phiPreset=1). El ILD se mide como el test: amplitud de la fundamental
// @1 kHz en el 2º segundo (projectFund), no RMS.
// Solo 2.0+ (GENEZI/SPEAKERS). NO lee el snapshot (ABI v18 colisionada).
// Mide e imprime; solo falla por NaN/Inf.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "ivanna_measure.hpp"

using namespace ivanna::fused;
using namespace ivanna::measure;

namespace {

constexpr double kFs = 48000.0;
constexpr std::size_t kSec = 48000;
constexpr std::size_t kDur = 96000;

void projectD(const double* x, std::size_t n, double f, double& a, double& b) {
    double sa = 0.0, sb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double ph = 2.0 * kPi * f * static_cast<double>(i) / kFs;
        sa += x[i] * std::cos(ph);
        sb += x[i] * std::sin(ph);
    }
    a = 2.0 * sa / static_cast<double>(n);
    b = 2.0 * sb / static_cast<double>(n);
}

FusedControls cfgGeneziAtrevida() {
    FusedControls c;
    c.spatial.mode = ivanna::OmegaOutputMode::GENEZI;
    c.field.mode = ivanna::OmegaOutputMode::GENEZI;
    c.clamp();
    return c;
}
// Controles fusionControls() de test_fusion_button (Check 4/5).
FusedControls cfgFusion(ivanna::OmegaOutputMode mode) {
    FusedControls c;
    c.spatial.mode = mode;
    c.spatial.wfsSpread = 0.0f;
    c.spatial.hrtfWet = 1.0f;
    c.spatial.headTracking = true;
    c.spatial.xtcEnabled = true;
    c.spatial.upmixEnabled = false;
    c.spatial.auxEnabled = true;
    c.spatial.parallaxAmount = 1.0f;
    c.field.amount = 1.0f;
    c.field.phiAmount = 0.5f;
    c.field.phiPreset = 1;
    c.field.diffuse = 0.85f;
    c.field.harmonics = 0.002f;
    c.field.coherence = 0.8f;
    c.listenerRoom.roomWet = 0.22f;
    c.transducer.correction = 1.0f;
    c.tonal.curve = 0;
    c.tonal.trimDb = 0.0f;
    c.brain.mode = 1;
    c.brain.adaptation = 0.0f;
    c.clamp();
    return c;
}

struct ItdIld {
    double itd = 0.0;
    double ild = 0.0;
};
ItdIld measure(const FusedControls& c, double itdIn = 10.0, double ildInDb = 6.02) {
    FusedChain chain;
    chain.prepare(kFs);
    chain.setControls(c);
    chain.setVolumetricEnabled(true);
    const double ampR = 0.7071 * std::pow(10.0, -ildInDb / 20.0);
    std::vector<double> l(kDur), r(kDur);
    for (std::size_t i = 0; i < kDur; ++i) {
        const double ph = 2.0 * kPi * 1000.0 * static_cast<double>(i) / kFs;
        l[i] = 0.7071 * std::sin(ph);
        const double phR = 2.0 * kPi * 1000.0 * (static_cast<double>(i) - itdIn) / kFs;
        r[i] = ampR * std::sin(phR);
    }
    chain.process(l.data(), r.data(), static_cast<int>(kDur));
    double aL = 0, pL = 0, aR = 0, pR = 0;
    projectD(l.data() + kSec, kDur - kSec, 1000.0, aL, pL);
    projectD(r.data() + kSec, kDur - kSec, 1000.0, aR, pR);
    const double ampL = std::sqrt(aL * aL + pL * pL);
    const double ampRv = std::sqrt(aR * aR + pR * pR);
    // Fase como projectFund: x = A·sin(wt+θ) con a=A·sinθ, b=A·cosθ → θ=atan2(a,b).
    double dphi = std::atan2(aR, pR) - std::atan2(aL, pL);
    while (dphi > kPi) dphi -= 2.0 * kPi;
    while (dphi < -kPi) dphi += 2.0 * kPi;
    ItdIld res;
    res.itd = -dphi * kFs / (2.0 * kPi * 1000.0);
    res.ild = 20.0 * std::log10((ampL + 1e-12) / (ampRv + 1e-12));
    return res;
}

TEST(Measure518e, ItdIldFusionControls) {
    std::printf("\n=== Ronda E: ITD/ILD estilo FusionButton (ITD+10, ILD+6.02) ===\n");
    auto show = [&](const char* name, const FusedControls& c, double itdIn = 10.0) {
        const ItdIld v = measure(c, itdIn);
        std::printf("[E] %-28s ITD %+6.2f muestras | ILD %+6.2f dB\n", name, v.itd, v.ild);
    };
    show("FUSION GENEZI", cfgFusion(ivanna::OmegaOutputMode::GENEZI));
    show("FUSION SPEAKERS", cfgFusion(ivanna::OmegaOutputMode::SPEAKERS));
    show("ATR GENEZI (ITD 10)", cfgGeneziAtrevida(), 10.0);
    show("ATR GENEZI (ITD 0)", cfgGeneziAtrevida(), 0.0);
    FusedControls c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.spatial.amount = 0.0f; c.spatial.headTracking = false; c.spatial.hrtfWet = 0.0f; c.clamp();
    show("FUSION GENEZI NO_SPATIAL", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    show("FUSION GENEZI NO_FIELD", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.spatial.xtcEnabled = false; c.clamp();
    show("FUSION GENEZI XTC_OFF", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.spatial.auxEnabled = false; c.clamp();
    show("FUSION GENEZI AUX_OFF", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.brain.mode = 0; c.brain.adaptation = 1.0f; c.clamp();
    show("FUSION GENEZI BRAIN_AUTO", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.field.omniAmount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
    show("FUSION GENEZI HOLOS_CORE_SOLO", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.field.amount = 0.0f; c.field.omniAmount = 0.0f; c.clamp();
    show("FUSION GENEZI PHI_SOLO", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.field.diffuse = 0.0f; c.clamp();
    show("FUSION GENEZI DIFFUSE0", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.field.amount = 0.0f; c.field.phiAmount = 0.0f; c.clamp();
    show("FUSION GENEZI OMNI_SOLO", c);
    c = cfgFusion(ivanna::OmegaOutputMode::GENEZI);
    c.field.dynamics = 0.0f; c.clamp();
    show("FUSION GENEZI DYN0", c);
}

}  // namespace
