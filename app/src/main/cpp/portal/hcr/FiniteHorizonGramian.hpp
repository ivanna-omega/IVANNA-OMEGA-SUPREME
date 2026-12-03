// FiniteHorizonGramian.hpp — PHA-6 V2 Holografía Causal Resonante, PASO 1 (§17).
//
// Gramianos de horizonte finito, pseudoinversa truncada y apertura temporal
// dual ξ (LATD, V2 §2.1). Fuente de verdad: V2 §10 + V2.1 M1.
//
// Wc — EXACTAMENTE la suma ZOH del Python §10 (la que fija M1):
//   Ad, Bd = expm([[A, B], [0, 0]]·dt)  (ZOH exacto, matriz aumentada)
//   Wc(T)  = Σ_{j=0}^{K-1} Ad^j · Bd·Bdᵀ · (Ad^j)ᵀ,  K = T/dt
// Con el modelo sintético §10 reproduce los valores singulares M1
// (kS10SingularValues) con tolerancia relativa 1e-6 y los ratios
// 0.11858475 / 0.06569729 / 0.04845157 (T005). Wc es la Gramiana de entrada
// ZOH (energía de secuencias de entrada constantes por tramo), NO la
// integral continua ∫ e^{Aτ}BBᵀe^{Aᵀτ}dτ: difieren en O(dt) y la referencia
// fijada es la suma ZOH.
//
// Wo — integral continua EXACTA de §2.1 D, particionada por paso:
//   Wo(T) = ∫₀ᵀ e^{Aᵀτ} CᵀC e^{Aτ} dτ = Σ_j (Ad^j)ᵀ · Wd · Ad^j
//   Wd    = ∫₀^dt e^{Aᵀs} CᵀC e^{As} ds, exacto vía expm de la matriz
//           aumentada [[-Aᵀ, CᵀC], [0, A]] (Wd = Adᵀ · X, X bloque
//           superior-derecho). Verificado contra solve_continuous_lyapunov
//           (Winf − e^{AᵀT}·Winf·e^{AT}): diferencia relativa ~5e-15.
//
// ξ (LATD §2.1 E):
//   x_perp = (I − Wc·Wc†)·x_d ;  Emin = x_dᵀ·Wc†·x_d
//   χ_c = exp(−Emin/(E_budget+ε)) · max(0, 1 − ‖x_perp‖²/(‖x_d‖²+ε))
//   χ_o = (1/n)·Σ_i λ_i(Wo)/(λ_i(Wo)+λ_noise)
//   ξ   = clamp(χ_c · χ_o · Q_conf, 0, 1)
// Wc† es la pseudoinversa truncada: autovalores λ_i ≤ relTol·λ_max se
// tratan como cero (direcciones no alcanzables). x_perp NUNCA se oculta:
// unreachableResidual lo devuelve explícito (T006).
//
// Escala de Emin: Wc §10 es ~1e-6, así que Emin de un x_d unitario es
// ~1e5–1e6. E_budget debe darse en esas mismas unidades (energía de la
// suma discreta Σ‖u_k‖²); un presupuesto de 1e6 da ξ ≈ 0.34–0.38 a
// 20–120 ms con Q_conf=0.9 y λ_noise=1e-3 (T009).
//
// Todo off-RT (puede alocar); doble precisión; matrices row-major.
// expm: scaling-and-squaring Padé-13 (Higham 2005, como scipy).
// Autovalores simétricos: Jacobi cíclico. Sin I/O, sin JNI.

#pragma once

#include <cstddef>
#include <cstdint>

namespace portal::hcr {

// Discretización ZOH exacta de un paso dt: Ad = e^{A·dt},
// Bd = ∫₀^dt e^{Aτ}·B dτ, vía expm de la matriz aumentada.
// adOut n×n, bdOut n×m, row-major. false si args inválidos.
bool zohDiscretize(const double* a, const double* b, uint32_t n, uint32_t m,
                   double dtS, double* adOut, double* bdOut) noexcept;

// Wc(T) por suma ZOH (§10). horizonS debe ser múltiplo entero de dtS
// (dentro de 1e-6 relativo); wcOut n×n row-major, simetrizada.
bool computeControllabilityGramian(const double* a, const double* b,
                                   uint32_t n, uint32_t m, double horizonS,
                                   double dtS, double* wcOut) noexcept;

// Wo(T), integral continua exacta (§2.1 D). c es p×n row-major (mapa
// modal→medición); woOut n×n row-major, simetrizada.
bool computeObservabilityGramian(const double* a, const double* c,
                                 uint32_t n, uint32_t p, double horizonS,
                                 double dtS, double* woOut) noexcept;

// Autovalores de W simétrica, descendentes (λ_0 ≥ λ_1 ≥ ...).
// false si W no es finita o n == 0. No se recortan: T004 ve los
// negativos (error numérico) tal cual.
bool gramianEigenvalues(const double* w, uint32_t n,
                        double* lambdaOut) noexcept;

// Valores singulares de W simétrica PSD, descendentes: = autovalores
// recortados a ≥ 0. Para Wc/Wo (PSD) coinciden con los de §10.
bool gramianSingularValues(const double* w, uint32_t n,
                           double* sOut) noexcept;

// λ_min/λ_max (§10: 0.11858475 / 0.06569729 / 0.04845157).
// 0.0 si W inválida, n == 0 o λ_max ≤ 0.
double gramianConditionRatio(const double* w, uint32_t n) noexcept;

// Rango numérico: nº de valores singulares > relTol · s_max.
// 0 si W inválida. (Python §10 usa relTol = 1e-10.)
uint32_t gramianRank(const double* w, uint32_t n, double relTol) noexcept;

// Pseudoinversa truncada W† = Q·Λ†·Qᵀ: Λ†_ii = 1/λ_i si
// λ_i > relTol·λ_max, 0 en caso contrario. wInvOut n×n row-major.
bool truncatedPseudoinverse(const double* w, uint32_t n, double relTol,
                            double* wInvOut) noexcept;

// Residuo no alcanzable y energía mínima (§2.1 B/C):
//   x_perp = (I − W·W†)·x_d ;  Emin = x_dᵀ·W†·x_d
// xPerpOut n-vector (puede ser nullptr si solo interesa Emin);
// eMinOut puede ser nullptr. false si args inválidos.
bool unreachableResidual(const double* w, const double* xTarget, uint32_t n,
                         double relTol, double* xPerpOut,
                         double* eMinOut) noexcept;

// Resultado de la apertura temporal dual ξ (§2.1 E).
struct HcrAperture {
    double xi = 0.0;                  // clamp(χ_c·χ_o·Q_conf, 0, 1)
    double chiC = 0.0;                // alcanzabilidad (control)
    double chiO = 0.0;                // observabilidad media
    double eMin = 0.0;                // energía mínima (unidades suma ZOH)
    double xPerpNorm = 0.0;           // ‖x_perp‖ (nunca oculto)
    double xTargetNorm = 0.0;         // ‖x_d‖
    double unreachableFraction = 0.0;  // ‖x_perp‖²/‖x_d‖²
    uint32_t rank = 0;                // rango numérico de Wc (relTol)
    bool valid = false;
};

// ξ LATD (§2.1 E). energyBudget > 0 (mismas unidades que Emin, ver
// nota de escala arriba); confidence Q_conf en [0,1]; lambdaNoise ≥ 0
// (ruido de sensor en unidades de λ(Wo)); relTol para W† y rango.
bool evaluateAperture(const double* wc, const double* wo,
                      const double* xTarget, uint32_t n, double energyBudget,
                      double confidence, double lambdaNoise, double relTol,
                      HcrAperture* out) noexcept;

}  // namespace portal::hcr
