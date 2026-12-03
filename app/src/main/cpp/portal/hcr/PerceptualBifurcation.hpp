// PerceptualBifurcation.hpp — PHA-6 V2, Ley VI (LBPRF), PASO 7 (§17).
//
// Parámetro de orden m(t) ∈ [−1,1] (m<0 foco/centro, m>0 envolvencia) con
// potencial doble V(m) = (a/4)m⁴ − (b/2)m² − h(t)m y dinámica
//     τ_m · dm/dt = −dV/dm = −a·m³ + b·m + h(t).
// Con a>0 y b>0 pueden existir dos mínimos estables; la histéresis evita
// que el sistema oscile entre foco y halo por cambios pequeños de h.
//
// REGLAS DURAS (spec §2 LBPRF + §3.3 + §8, fijadas en V2.1):
//  - a, b, τ_m y umbrales se estiman por sujeto/sistema con comparaciones
//    ciegas — NO son constantes universales. Los valores por defecto de
//    aquí son INICIALES CONSERVADORES (a=b=1, τ_m=0.5 s, histéresis 0.5),
//    documentados como tales; solo valen hasta que el ABX de Esse los
//    estime. Ningún valor de este archivo es un resultado perceptual.
//  - La preferencia NUNCA compensa una violación física (§3.3: J_preference
//    no compensa un límite físico). No existe vía de aprendizaje en esta
//    clase: no hay estado de preferencia, no hay actualización por uso.
//    HcrControlsV2::sanitize() fuerza preferenceLearning=0 en la 520.
//  - En la 520 la transición (perceptualTransition) queda en 0: con
//    transition=0 el estado NO se mueve solo (step() es no-op sobre m).
//    La dinámica solo corre cuando el control 26 se habilita tras A/B
//    explícito (spec §7.26: "solo después de A/B").
//
// RT: sin alloc/lock/IO/JNI; todo noexcept; doubles en el estado interno.
// El control 26 (perceptualTransition, 0–100) escala la velocidad de la
// dinámica; el control 27 (transitionHysteresis, 0–100) fija el umbral de
// cambio de régimen como fracción de la posición del mínimo estable.

#pragma once

#include <algorithm>
#include <cmath>

#include "PortalHcrTypes.hpp"  // HcrControlsV2 (contrato compartido, no editar)

namespace portal::hcr {

// Régimen perceptual estable actual (latch con histéresis, no función de m).
enum class PerceptualRegime : uint32_t {
    kFocus = 0,  // m < 0: foco/centro
    kHalo = 1,   // m > 0: envolvencia
};

// Parámetros de la dinámica. Todos se validan por clamp en setParams():
// a>0, b>0, tauM>0, hysteresis∈[0,1], transition∈[0,1].
struct BifurcationParams {
    double a = 1.0;           // curvatura del pozo (a>0); inicial conservador
    double b = 1.0;           // profundidad del doble pozo (b>0); inicial conservador
    double tauM = 0.5;        // constante de tiempo de m, segundos; inicial conservador
    double hysteresis = 0.5;  // umbral de cambio de régimen, fracción de mStar (control 27 / 100)
    double transition = 0.0;  // puerta de la dinámica (control 26 / 100); 0 = congelado (520)

    [[nodiscard]] BifurcationParams sanitized() const noexcept {
        BifurcationParams p = *this;
        if (!std::isfinite(p.a) || p.a <= 0.0) p.a = 1.0;
        if (!std::isfinite(p.b) || p.b <= 0.0) p.b = 1.0;
        if (!std::isfinite(p.tauM) || p.tauM <= 0.0) p.tauM = 0.5;
        if (!std::isfinite(p.hysteresis)) p.hysteresis = 0.5;
        p.hysteresis = std::clamp(p.hysteresis, 0.0, 1.0);
        if (!std::isfinite(p.transition)) p.transition = 0.0;
        p.transition = std::clamp(p.transition, 0.0, 1.0);
        return p;
    }
};

class PerceptualBifurcation {
public:
    // Valores iniciales conservadores (ver cabecera: NO son universales).
    static constexpr double kDefaultA = 1.0;
    static constexpr double kDefaultB = 1.0;
    static constexpr double kDefaultTauMSeconds = 0.5;
    static constexpr double kDefaultHysteresis = 0.5;  // control 27 = 50
    static constexpr double kDefaultTransition = 0.0;  // control 26 = 0 (520)
    // Campo h fuera de este rango se recorta (fail-closed, sin NaN).
    static constexpr double kMaxField = 2.0;
    // Paso de integración máximo aceptado por step() (s); dt mayor se recorta.
    static constexpr double kMaxDtSeconds = 0.1;

    PerceptualBifurcation() noexcept = default;
    explicit PerceptualBifurcation(const BifurcationParams& params) noexcept
        : params_(params.sanitized()) {}

    // Construye desde los controles HCR (0–100) del spec §7.26/§7.27.
    // preferenceLearning NO se lee: no existe vía de aprendizaje (sanitize
    // lo fuerza a 0); esta clase no guarda preferencia alguna.
    [[nodiscard]] static PerceptualBifurcation fromControls(
        float perceptualTransition, float transitionHysteresis) noexcept {
        BifurcationParams p{};
        const double t = std::isfinite(perceptualTransition)
                             ? static_cast<double>(perceptualTransition) : 0.0;
        const double h = std::isfinite(transitionHysteresis)
                             ? static_cast<double>(transitionHysteresis) : 50.0;
        p.transition = std::clamp(t / 100.0, 0.0, 1.0);
        p.hysteresis = std::clamp(h / 100.0, 0.0, 1.0);
        return PerceptualBifurcation(p);
    }

    void setParams(const BifurcationParams& params) noexcept {
        params_ = params.sanitized();
    }
    [[nodiscard]] const BifurcationParams& params() const noexcept { return params_; }

    // Estado inicial. m0 se recorta a [−1,1]; el régimen inicial sigue el
    // signo de m0 (m0==0 → Focus, el régimen de arranque conservador).
    void reset(double m0 = 0.0) noexcept {
        m_ = std::isfinite(m0) ? std::clamp(m0, -1.0, 1.0) : 0.0;
        regime_ = (m_ > 0.0) ? PerceptualRegime::kHalo : PerceptualRegime::kFocus;
    }

    // Un paso de la dinámica con campo h y paso dt (s).
    //   dm/dt = transition · (−a·m³ + b·m + h) / τ_m   (Euler explícito)
    // Con transition=0 (520) m no se mueve: devuelve m sin tocarlo.
    // h no finito → 0; dt<=0 → no-op; dt>kMaxDtSeconds se recorta.
    // m se recorta a [−1,1] tras el paso. El régimen solo cambia cuando m
    // cruza el umbral ±hysteresis·mStar (histéresis, no cambio por cruzar 0).
    // Devuelve m tras el paso.
    double step(double h, double dt) noexcept {
        if (params_.transition <= 0.0) return m_;
        if (!(dt > 0.0) || !std::isfinite(dt)) return m_;
        const double hh = std::isfinite(h) ? std::clamp(h, -kMaxField, kMaxField) : 0.0;
        const double dtc = std::min(dt, kMaxDtSeconds);
        m_ += dtc * params_.transition * dmDt(m_, hh) ;
        m_ = std::clamp(m_, -1.0, 1.0);
        updateRegime();
        return m_;
    }

    [[nodiscard]] double state() const noexcept { return m_; }
    [[nodiscard]] PerceptualRegime regime() const noexcept { return regime_; }
    [[nodiscard]] bool isHalo() const noexcept {
        return regime_ == PerceptualRegime::kHalo;
    }

    // Posición del mínimo estable con h=0: mStar = √(b/a) (>0 con a,b>0).
    [[nodiscard]] double minimaLocation() const noexcept {
        return std::sqrt(params_.b / params_.a);
    }
    // Campo crítico: |h| < hCrit ⇒ dos mínimos estables; |h| > hCrit ⇒ uno.
    // hCrit = (2b/3)·√(b/3a).
    [[nodiscard]] double criticalField() const noexcept {
        return (2.0 * params_.b / 3.0) *
               std::sqrt(params_.b / (3.0 * params_.a));
    }
    // Umbral de cambio de régimen en m: ±hysteresis·mStar.
    [[nodiscard]] double regimeThreshold() const noexcept {
        return params_.hysteresis * minimaLocation();
    }
    // Potencial V(m) = (a/4)m⁴ − (b/2)m² − h·m.
    [[nodiscard]] double potential(double m, double h) const noexcept {
        const double m2 = m * m;
        return (params_.a / 4.0) * m2 * m2 - (params_.b / 2.0) * m2 - h * m;
    }
    // dm/dt sin la puerta transition: (−a·m³ + b·m + h)/τ_m.
    [[nodiscard]] double dmDt(double m, double h) const noexcept {
        return (-params_.a * m * m * m + params_.b * m + h) / params_.tauM;
    }

private:
    void updateRegime() noexcept {
        const double th = regimeThreshold();
        if (regime_ == PerceptualRegime::kFocus && m_ >= th)
            regime_ = PerceptualRegime::kHalo;
        else if (regime_ == PerceptualRegime::kHalo && m_ <= -th)
            regime_ = PerceptualRegime::kFocus;
    }

    BifurcationParams params_{};
    double m_ = 0.0;
    PerceptualRegime regime_ = PerceptualRegime::kFocus;
};

}  // namespace portal::hcr
