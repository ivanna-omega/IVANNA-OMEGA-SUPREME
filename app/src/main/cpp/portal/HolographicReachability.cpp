// HolographicReachability.cpp — PHA-6 Ley I (LAH), spec §1, §2, §3.5.
// H sintética 2×2 por bin desde geometría manual (campo libre: retardo +
// 1/r), SVD analítica 2×2 en double, rango efectivo con límite de
// condición 1e3, χ para fuente puntual al azimut dado, δ_H = 1 - χ.
// Fuera del hilo RT. Sin alocación, sin excepciones, sin I/O.
//
// Modelo (Fase 1, sin medición):
//   Puntos de control: los dos oídos del oyente, (±0.085, 0, 0) m.
//   H[m][n] = exp(-j·2πf·r_mn/c) / r_mn,  c = 343 m/s.
//   d[m]    = exp(-j·2πf·r_m^d/c) / r_m^d, fuente puntual a 3 m al azimut
//             dado (0° = centro, + = derecha).
//   χ = ||P_H d||² / (||d||² + ε),  P_H = U_r U_r^H, U_r = vectores
//       singulares retenidos (σ_max/σ ≤ 1e3). δ_H = 1 - χ.
//
// Nota honesta: con geometría 2.0 genérica H es 2×2 de rango 2 y χ ≈ 1:
// dos altavoces controlan dos puntos. χ < 1 aparece cuando H está mal
// condicionada (p. ej. altavoces casi coincidentes: el modo diferencial
// cae bajo el umbral de condición y la fuente lateral queda fuera del
// subespacio retenido). Eso es exactamente lo que mide T03.
#include "HolographicReachability.hpp"

#include <cmath>

namespace portal {
namespace {

// Velocidad del sonido (aire, ~20 °C). Constante de diseño Fase 1.
constexpr double kSpeedOfSound = 343.0;
constexpr double kEarHalfSpacingM = 0.085;
constexpr double kTargetDistanceM = 3.0;
constexpr double kPi = 3.14159265358979323846;

// Complejo mínimo en double (sin <complex>: evita sorpresas de ABI y
// mantiene el archivo autocontenido y auditable).
struct Cplx {
    double re = 0.0;
    double im = 0.0;
};
Cplx cadd(Cplx a, Cplx b) { return {a.re + b.re, a.im + b.im}; }
Cplx cmul(Cplx a, Cplx b) {
    return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}
Cplx cconj(Cplx a) { return {a.re, -a.im}; }
Cplx cscale(Cplx a, double s) { return {a.re * s, a.im * s}; }
double cabs2(Cplx a) { return a.re * a.re + a.im * a.im; }
double cabs(Cplx a) { return std::sqrt(cabs2(a)); }

// Onda esférica de campo libre: exp(-j k r) / r.
Cplx freeField(double freqHz, double rM) {
    if (!(rM > 0.0) || !std::isfinite(rM)) return {0.0, 0.0};
    const double k = 2.0 * kPi * freqHz / kSpeedOfSound;
    const double ph = -k * rM;
    const double inv = 1.0 / rM;
    return {std::cos(ph) * inv, std::sin(ph) * inv};
}

double dist3(double x1, double y1, double z1, double x2, double y2,
             double z2) {
    const double dx = x1 - x2;
    const double dy = y1 - y2;
    const double dz = z1 - z2;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Posición de altavoz: geometría manual del layout; si el slot viene en
// (0,0,0) sin distancia se usa el default Genezi 2.0 documentado en
// PortalTypes.hpp (L(-1.30,3,0), R(+1.30,3,0)). Devuelve false si la
// posición sigue siendo inválida.
bool speakerPos(const PortalLayout& layout, uint32_t idx, double& x,
                double& y, double& z) {
    const SpeakerPosition& s = layout.speakers[idx];
    double sx = static_cast<double>(s.x_m);
    double sy = static_cast<double>(s.y_m);
    double sz = static_cast<double>(s.z_m);
    if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz)) {
        return false;
    }
    if (sx == 0.0 && sy == 0.0 && sz == 0.0) {
        if (std::isfinite(s.distance_m) && s.distance_m > 0.0) {
            // Sin dirección no hay geometría usable: inválido.
            return false;
        }
        sx = (idx == 0) ? -1.30 : 1.30;
        sy = 3.00;
        sz = 0.0;
    }
    const double r = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (!(r > 0.0) || !std::isfinite(r)) return false;
    x = sx;
    y = sy;
    z = sz;
    return true;
}

}  // namespace

bool HolographicReachability::analyze(const PortalLayout& layout,
                                      const float* freqsHz,
                                      uint32_t numFreqs,
                                      float targetAzimuthDeg,
                                      ReachabilityResult& out) noexcept {
    out = ReachabilityResult{};
    const bool is2_0 =
        (layout.kind == PortalLayoutKind::kStereo2_0 ||
         (layout.kind == PortalLayoutKind::kAuto && layout.speakerCount == 2 &&
          layout.inputChannels == 2 && layout.outputChannels == 2)) &&
        layout.speakerCount == 2 && layout.inputChannels == 2 &&
        layout.outputChannels == 2;
    if (!is2_0 || freqsHz == nullptr || numFreqs == 0 ||
        !std::isfinite(targetAzimuthDeg)) {
        return false;
    }
    double az = static_cast<double>(targetAzimuthDeg);
    if (az > 180.0) az = 180.0;
    if (az < -180.0) az = -180.0;
    const double azRad = az * kPi / 180.0;
    // Fuente puntual deseada a 3 m: x = 3·sin(az), y = 3·cos(az).
    const double tx = kTargetDistanceM * std::sin(azRad);
    const double ty = kTargetDistanceM * std::cos(azRad);
    const double tz = 0.0;

    double spk[2][3] = {};
    for (uint32_t n = 0; n < 2; ++n) {
        if (!speakerPos(layout, n, spk[n][0], spk[n][1], spk[n][2])) {
            return false;
        }
    }
    // Puntos de control: oídos (±0.085, 0, 0).
    const double earX[2] = {-kEarHalfSpacingM, kEarHalfSpacingM};

    double chiSum = 0.0;
    double chiMin = 1.0;
    double rankSum = 0.0;
    double condSum = 0.0;
    uint32_t binsUsed = 0;

    for (uint32_t k = 0; k < numFreqs; ++k) {
        const double f = static_cast<double>(freqsHz[k]);
        if (!std::isfinite(f) || f <= 0.0) return false;

        // H[m][n] y d[m].
        Cplx h[2][2];
        Cplx d[2];
        for (uint32_t m = 0; m < 2; ++m) {
            for (uint32_t n = 0; n < 2; ++n) {
                const double r = dist3(earX[m], 0.0, 0.0, spk[n][0],
                                       spk[n][1], spk[n][2]);
                h[m][n] = freeField(f, r);
            }
            const double rd = dist3(earX[m], 0.0, 0.0, tx, ty, tz);
            d[m] = freeField(f, rd);
        }

        // SVD 2×2 vía autovalores de H^H·H (hermítica 2×2):
        //   A = |h00|²+|h10|², D = |h01|²+|h11|²,
        //   B = conj(h00)·h01 + conj(h10)·h11.
        const double a = cabs2(h[0][0]) + cabs2(h[1][0]);
        const double dd = cabs2(h[0][1]) + cabs2(h[1][1]);
        const Cplx b = cadd(cmul(cconj(h[0][0]), h[0][1]),
                            cmul(cconj(h[1][0]), h[1][1]));
        const double halfTrace = 0.5 * (a + dd);
        const double disc = std::sqrt(0.25 * (a - dd) * (a - dd) + cabs2(b));
        double lamMax = halfTrace + disc;
        double lamMin = halfTrace - disc;
        if (lamMin < 0.0) lamMin = 0.0;  // redondeo numérico
        if (lamMax < 0.0) lamMax = 0.0;
        const double sigMax = std::sqrt(lamMax);
        const double sigMin = std::sqrt(lamMin);
        if (!(sigMax > 1e-12)) {
            // H degenerada (rango 0): sin campo controlable.
            return false;
        }

        // Rango efectivo: σ retenido si σ_max/σ ≤ 1e3.
        uint32_t rank = 0;
        double condRetained = 1.0;
        double sigMinRetained = sigMax;
        if (sigMin > 0.0 && sigMax / sigMin <= kConditionLimit) {
            rank = 2;
            sigMinRetained = sigMin;
        } else {
            rank = 1;
        }
        condRetained = sigMax / sigMinRetained;

        // Vectores singulares derechos v_i (autovectores de H^H·H) y
        // vectores izquierdos u_i = H·v_i / σ_i. χ = Σ_ret |u_i^H d|² /
        // (||d||² + ε). Autovector para autovalor λ: (B, λ-A) normalizado
        // (o (λ-D, conj(B)) si |B| es diminuto: ejes canónicos).
        const double lam[2] = {lamMax, lamMin};
        const double sig[2] = {sigMax, sigMin};
        double dNorm2 = cabs2(d[0]) + cabs2(d[1]);
        double proj2 = 0.0;
        for (uint32_t i = 0; i < 2; ++i) {
            const bool retained =
                (sig[i] > 0.0 && sigMax / sig[i] <= kConditionLimit);
            if (!retained) continue;
            // Autovector v de H^H·H para λ_i.
            Cplx v[2];
            if (cabs(b) > 1e-300) {
                v[0] = b;
                v[1] = {lam[i] - a, 0.0};
            } else {
                // B ≈ 0: H^H·H diagonal; λ_max ↔ eje del mayor (A, D).
                const bool firstIsMax = (a >= dd);
                if ((i == 0) == firstIsMax) {
                    v[0] = {1.0, 0.0};
                    v[1] = {0.0, 0.0};
                } else {
                    v[0] = {0.0, 0.0};
                    v[1] = {1.0, 0.0};
                }
            }
            const double vn = std::sqrt(cabs2(v[0]) + cabs2(v[1]));
            if (!(vn > 0.0) || !std::isfinite(vn)) continue;
            v[0] = cscale(v[0], 1.0 / vn);
            v[1] = cscale(v[1], 1.0 / vn);
            // u = H·v / σ.
            Cplx u[2];
            for (uint32_t m = 0; m < 2; ++m) {
                u[m] = cscale(cadd(cmul(h[m][0], v[0]), cmul(h[m][1], v[1])),
                              1.0 / sig[i]);
            }
            const Cplx w = cadd(cmul(cconj(u[0]), d[0]),
                                cmul(cconj(u[1]), d[1]));
            proj2 += cabs2(w);
        }
        double chi = proj2 / (dNorm2 + kChiEpsilon);
        if (!std::isfinite(chi)) chi = 0.0;
        if (chi < 0.0) chi = 0.0;
        if (chi > 1.0) chi = 1.0;
        chiSum += chi;
        if (chi < chiMin) chiMin = chi;
        rankSum += static_cast<double>(rank);
        condSum += condRetained;
        ++binsUsed;
    }

    if (binsUsed == 0) return false;
    const double n = static_cast<double>(binsUsed);
    out.chiMean = static_cast<float>(chiSum / n);
    out.chiMin = static_cast<float>(chiMin);
    out.effectiveRank = static_cast<float>(rankSum / n);
    out.conditionNumber = static_cast<float>(condSum / n);
    // Deuda coherente con el campo float publicado (no con el double
    // interno): con χ redondeado a 1.0f la deuda es exactamente 0.0f.
    out.holographicDebt = 1.0f - out.chiMean;
    out.valid = true;
    return true;
}

}  // namespace portal
