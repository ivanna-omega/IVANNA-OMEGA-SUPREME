// PerceptualBifurcation.cpp — PHA-6 V2, Ley VI (LBPRF), PASO 7 (§17).
//
// La implementación vive en el header (funciones inline, sin estado global,
// sin alloc): este TU existe para que el frente 12 pueda compilar la unidad
// como parte de un target y para anclar las aserciones de tiempo de
// compilación de los valores iniciales conservadores. La dinámica, la
// histéresis y las reglas duras están documentadas en PerceptualBifurcation.hpp:
//  - a, b, τ_m y umbrales son iniciales conservadores, NO universales
//    (se estiman por sujeto/sistema con comparaciones ciegas);
//  - transition=0 (control 26 en la 520) congela el estado: sin A/B no hay
//    transición Focus↔Halo;
//  - no hay vía de aprendizaje: preferenceLearning está forzado a 0 por
//    HcrControlsV2::sanitize() y esta clase no guarda preferencia alguna;
//  - la preferencia nunca compensa una violación física.

#include "PerceptualBifurcation.hpp"

#include <type_traits>

namespace portal::hcr {
namespace {

// Valores iniciales conservadores: simetría a=b=1 ⇒ mínimos en m=±1,
// campo crítico 2/(3√3) ≈ 0.3849, umbral de régimen 0.5 con histéresis 0.5.
static_assert(PerceptualBifurcation::kDefaultA == 1.0, "a inicial = 1");
static_assert(PerceptualBifurcation::kDefaultB == 1.0, "b inicial = 1");
static_assert(PerceptualBifurcation::kDefaultTauMSeconds == 0.5, "tau_m inicial = 0.5 s");
static_assert(PerceptualBifurcation::kDefaultHysteresis == 0.5, "histeresis inicial = 0.5");
static_assert(PerceptualBifurcation::kDefaultTransition == 0.0,
              "transition inicial = 0 (520: sin A/B no hay transicion)");
static_assert(std::is_standard_layout_v<BifurcationParams>,
              "BifurcationParams debe seguir siendo POD");
static_assert(std::is_nothrow_default_constructible_v<PerceptualBifurcation>,
              "construccion sin excepciones (RT)");

}  // namespace
}  // namespace portal::hcr
