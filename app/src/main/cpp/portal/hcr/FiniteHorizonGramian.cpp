// FiniteHorizonGramian.cpp — PHA-6 V2, PASO 1. Ver header para el contrato.
// Implementación off-RT, doble precisión, sin dependencias externas.
// Álgebra interna sobre std::vector<double> row-major.

#include "FiniteHorizonGramian.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace portal::hcr {
namespace {

// ── Límites sanos (n ≤ 2·kHcrMaxModes; m, p acotados) ────────────────────────
constexpr uint32_t kMaxN = 64;
constexpr uint32_t kMaxM = 64;
constexpr uint32_t kMaxSteps = 1000000;
constexpr double kTheta13 = 4.25;  // Higham 2005, Padé-13

bool allFinite(const double* p, size_t n) noexcept {
    if (p == nullptr) return false;
    for (size_t i = 0; i < n; ++i)
        if (!std::isfinite(p[i])) return false;
    return true;
}

// ── Álgebra densa row-major ──────────────────────────────────────────────────
using Mat = std::vector<double>;

Mat matZero(uint32_t r, uint32_t c) { return Mat(static_cast<size_t>(r) * c, 0.0); }

Mat matEye(uint32_t n) {
    Mat m = matZero(n, n);
    for (uint32_t i = 0; i < n; ++i) m[static_cast<size_t>(i) * n + i] = 1.0;
    return m;
}

Mat matMul(const Mat& a, uint32_t ar, uint32_t ac, const Mat& b, uint32_t bc) {
    Mat c = matZero(ar, bc);
    for (uint32_t i = 0; i < ar; ++i) {
        for (uint32_t k = 0; k < ac; ++k) {
            const double aik = a[static_cast<size_t>(i) * ac + k];
            if (aik == 0.0) continue;
            for (uint32_t j = 0; j < bc; ++j) {
                c[static_cast<size_t>(i) * bc + j] +=
                    aik * b[static_cast<size_t>(k) * bc + j];
            }
        }
    }
    return c;
}

Mat matTranspose(const Mat& a, uint32_t r, uint32_t c) {
    Mat t = matZero(c, r);
    for (uint32_t i = 0; i < r; ++i)
        for (uint32_t j = 0; j < c; ++j)
            t[static_cast<size_t>(j) * r + i] = a[static_cast<size_t>(i) * c + j];
    return t;
}

void matAddScaled(Mat& dst, const Mat& src, double s) noexcept {
    for (size_t i = 0; i < dst.size(); ++i) dst[i] += s * src[i];
}

double matNorm1(const Mat& a, uint32_t r, uint32_t c) noexcept {
    double best = 0.0;
    for (uint32_t j = 0; j < c; ++j) {
        double s = 0.0;
        for (uint32_t i = 0; i < r; ++i) s += std::abs(a[static_cast<size_t>(i) * c + j]);
        if (s > best) best = s;
    }
    return best;
}

// Resuelve A·X = B (A n×n, B n×nrhs) por LU con pivoteo parcial.
// Devuelve false si A es singular (pivote ~0).
bool solveLinear(const Mat& aIn, uint32_t n, const Mat& bIn, uint32_t nrhs,
                 Mat& xOut) {
    Mat a = aIn;
    Mat b = bIn;
    std::vector<uint32_t> piv(n);
    for (uint32_t i = 0; i < n; ++i) piv[i] = i;
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t p = k;
        double best = std::abs(a[static_cast<size_t>(k) * n + k]);
        for (uint32_t i = k + 1; i < n; ++i) {
            const double v = std::abs(a[static_cast<size_t>(i) * n + k]);
            if (v > best) {
                best = v;
                p = i;
            }
        }
        if (!(best > 0.0) || !std::isfinite(best)) return false;
        if (p != k) {
            for (uint32_t j = 0; j < n; ++j)
                std::swap(a[static_cast<size_t>(k) * n + j],
                          a[static_cast<size_t>(p) * n + j]);
            for (uint32_t j = 0; j < nrhs; ++j)
                std::swap(b[static_cast<size_t>(k) * nrhs + j],
                          b[static_cast<size_t>(p) * nrhs + j]);
            std::swap(piv[k], piv[p]);
        }
        const double d = a[static_cast<size_t>(k) * n + k];
        for (uint32_t i = k + 1; i < n; ++i) {
            const double f = a[static_cast<size_t>(i) * n + k] / d;
            if (f == 0.0) continue;
            a[static_cast<size_t>(i) * n + k] = f;
            for (uint32_t j = k + 1; j < n; ++j)
                a[static_cast<size_t>(i) * n + j] -= f * a[static_cast<size_t>(k) * n + j];
            for (uint32_t j = 0; j < nrhs; ++j)
                b[static_cast<size_t>(i) * nrhs + j] -= f * b[static_cast<size_t>(k) * nrhs + j];
        }
    }
    xOut = matZero(n, nrhs);
    for (int i = static_cast<int>(n) - 1; i >= 0; --i) {
        const uint32_t ii = static_cast<uint32_t>(i);
        for (uint32_t j = 0; j < nrhs; ++j) {
            double s = b[static_cast<size_t>(ii) * nrhs + j];
            for (uint32_t k = ii + 1; k < n; ++k)
                s -= a[static_cast<size_t>(ii) * n + k] * xOut[static_cast<size_t>(k) * nrhs + j];
            xOut[static_cast<size_t>(ii) * nrhs + j] =
                s / a[static_cast<size_t>(ii) * n + ii];
        }
    }
    return true;
}

// expm por scaling-and-squaring, Padé-13 (Higham 2005; mismo método que
// scipy.linalg.expm). A n×n row-major.
bool matrixExp(const Mat& aIn, uint32_t n, Mat& out) {
    if (n == 0) return false;
    const double norm = matNorm1(aIn, n, n);
    if (!std::isfinite(norm)) return false;
    if (norm == 0.0) {
        out = matEye(n);
        return true;
    }
    uint32_t s = 0;
    if (norm > kTheta13) {
        s = static_cast<uint32_t>(std::ceil(std::log2(norm / kTheta13)));
    }
    const double scale = std::ldexp(1.0, -static_cast<int>(s));  // 2^-s
    Mat a = aIn;
    for (double& v : a) v *= scale;
    // Coeficientes Padé-13 b0..b13.
    static constexpr double kB[14] = {
        64764752532480000.0, 32382376266240000.0, 7771770303897600.0,
        1187353796556800.0, 129060195264000.0, 10559470521600.0,
        670442572800.0, 33522128640.0, 1323241920.0, 40840800.0,
        960960.0, 16380.0, 182.0, 1.0};
    const Mat eye = matEye(n);
    const Mat a2 = matMul(a, n, n, a, n);
    const Mat a4 = matMul(a2, n, n, a2, n);
    const Mat a6 = matMul(a2, n, n, a4, n);
    // U = A·(A6·(b13·A6 + b11·A4 + b9·A2) + b7·A6 + b5·A4 + b3·A2 + b1·I)
    Mat t = a6;
    for (size_t i = 0; i < t.size(); ++i) t[i] *= kB[13];
    matAddScaled(t, a4, kB[11]);
    matAddScaled(t, a2, kB[9]);
    t = matMul(a6, n, n, t, n);
    matAddScaled(t, a6, kB[7]);
    matAddScaled(t, a4, kB[5]);
    matAddScaled(t, a2, kB[3]);
    matAddScaled(t, eye, kB[1]);
    const Mat u = matMul(a, n, n, t, n);
    // V = A6·(b12·A6 + b10·A4 + b8·A2) + b6·A6 + b4·A4 + b2·A2 + b0·I
    Mat v = a6;
    for (size_t i = 0; i < v.size(); ++i) v[i] *= kB[12];
    matAddScaled(v, a4, kB[10]);
    matAddScaled(v, a2, kB[8]);
    v = matMul(a6, n, n, v, n);
    matAddScaled(v, a6, kB[6]);
    matAddScaled(v, a4, kB[4]);
    matAddScaled(v, a2, kB[2]);
    matAddScaled(v, eye, kB[0]);
    // R = (V − U)⁻¹·(V + U)
    Mat vMinusU = v;
    matAddScaled(vMinusU, u, -1.0);
    Mat vPlusU = v;
    matAddScaled(vPlusU, u, 1.0);
    Mat r;
    if (!solveLinear(vMinusU, n, vPlusU, n, r)) return false;
    for (uint32_t i = 0; i < s; ++i) r = matMul(r, n, n, r, n);
    if (!allFinite(r.data(), r.size())) return false;
    out = r;
    return true;
}

// Pasos enteros K = horizon/dt (false si no es múltiplo dentro de 1e-6).
bool horizonSteps(double horizonS, double dtS, uint32_t& stepsOut) noexcept {
    if (!std::isfinite(horizonS) || !std::isfinite(dtS)) return false;
    if (!(horizonS > 0.0) || !(dtS > 0.0) || dtS > horizonS) return false;
    const double kReal = horizonS / dtS;
    if (!(kReal >= 1.0) || kReal > static_cast<double>(kMaxSteps)) return false;
    const uint32_t k = static_cast<uint32_t>(std::llround(kReal));
    if (k < 1 || k > kMaxSteps) return false;
    const double eff = static_cast<double>(k) * dtS;
    if (std::abs(eff - horizonS) > 1e-6 * horizonS + 1e-12) return false;
    stepsOut = k;
    return true;
}

void symmetrize(Mat& w, uint32_t n) noexcept {
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t j = i + 1; j < n; ++j) {
            const double v = 0.5 * (w[static_cast<size_t>(i) * n + j] +
                                    w[static_cast<size_t>(j) * n + i]);
            w[static_cast<size_t>(i) * n + j] = v;
            w[static_cast<size_t>(j) * n + i] = v;
        }
}

// Autovalores + autovectores (columnas) de W simétrica, Jacobi cíclico.
// lambdaOut descendente; vecOut n×n row-major (columna j = autovector j).
bool jacobiEigen(const Mat& wIn, uint32_t n, Mat& lambdaOut, Mat& vecOut) {
    Mat a = wIn;
    vecOut = matEye(n);
    const double scale = [&] {
        double m = 0.0;
        for (double v : a) m = std::max(m, std::abs(v));
        return m;
    }();
    if (!(scale > 0.0)) {  // W == 0: autovalores 0, vectores identidad
        lambdaOut.assign(n, 0.0);
        return true;
    }
    const double tol = 1e-15 * scale;
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.0;
        for (uint32_t p = 0; p < n; ++p)
            for (uint32_t q = p + 1; q < n; ++q)
                off += a[static_cast<size_t>(p) * n + q] * a[static_cast<size_t>(p) * n + q];
        off = std::sqrt(off);
        if (off <= tol) break;
        for (uint32_t p = 0; p < n; ++p) {
            for (uint32_t q = p + 1; q < n; ++q) {
                const double apq = a[static_cast<size_t>(p) * n + q];
                if (std::abs(apq) <= 1e-300) continue;
                const double app = a[static_cast<size_t>(p) * n + p];
                const double aqq = a[static_cast<size_t>(q) * n + q];
                const double theta = 0.5 * std::atan2(2.0 * apq, aqq - app);
                const double c = std::cos(theta);
                const double s = std::sin(theta);
                for (uint32_t k = 0; k < n; ++k) {
                    const double akp = a[static_cast<size_t>(k) * n + p];
                    const double akq = a[static_cast<size_t>(k) * n + q];
                    a[static_cast<size_t>(k) * n + p] = c * akp - s * akq;
                    a[static_cast<size_t>(k) * n + q] = s * akp + c * akq;
                }
                for (uint32_t k = 0; k < n; ++k) {
                    const double apk = a[static_cast<size_t>(p) * n + k];
                    const double aqk = a[static_cast<size_t>(q) * n + k];
                    a[static_cast<size_t>(p) * n + k] = c * apk - s * aqk;
                    a[static_cast<size_t>(q) * n + k] = s * apk + c * aqk;
                }
                for (uint32_t k = 0; k < n; ++k) {
                    const double vkp = vecOut[static_cast<size_t>(k) * n + p];
                    const double vkq = vecOut[static_cast<size_t>(k) * n + q];
                    vecOut[static_cast<size_t>(k) * n + p] = c * vkp - s * vkq;
                    vecOut[static_cast<size_t>(k) * n + q] = s * vkp + c * vkq;
                }
            }
        }
    }
    lambdaOut.resize(n);
    for (uint32_t i = 0; i < n; ++i) lambdaOut[i] = a[static_cast<size_t>(i) * n + i];
    // Orden descendente (reordena columnas de vectores igual).
    std::vector<uint32_t> idx(n);
    for (uint32_t i = 0; i < n; ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](uint32_t x, uint32_t y) {
        return lambdaOut[x] > lambdaOut[y];
    });
    Mat lamSorted(n);
    Mat vecSorted = matZero(n, n);
    for (uint32_t j = 0; j < n; ++j) {
        lamSorted[j] = lambdaOut[idx[j]];
        for (uint32_t i = 0; i < n; ++i)
            vecSorted[static_cast<size_t>(i) * n + j] =
                vecOut[static_cast<size_t>(i) * n + idx[j]];
    }
    lambdaOut = lamSorted;
    vecOut = vecSorted;
    return true;
}

// Pseudoinversa truncada + autovalores, reutilizable por varias APIs.
bool truncatedPinvImpl(const Mat& w, uint32_t n, double relTol, Mat& wInv,
                       Mat& lambdaOut) {
    if (!std::isfinite(relTol) || relTol < 0.0) return false;
    Mat vec;
    if (!jacobiEigen(w, n, lambdaOut, vec)) return false;
    const double lamMax = lambdaOut.empty() ? 0.0 : lambdaOut[0];
    const double thresh = (lamMax > 0.0) ? relTol * lamMax : 0.0;
    wInv = matZero(n, n);
    for (uint32_t j = 0; j < n; ++j) {
        const double lam = lambdaOut[j];
        if (!(lam > thresh)) continue;  // truncado (incluye λ ≤ 0)
        const double inv = 1.0 / lam;
        for (uint32_t r = 0; r < n; ++r)
            for (uint32_t c = 0; c < n; ++c)
                wInv[static_cast<size_t>(r) * n + c] +=
                    inv * vec[static_cast<size_t>(r) * n + j] *
                    vec[static_cast<size_t>(c) * n + j];
    }
    symmetrize(wInv, n);
    return true;
}

}  // namespace

bool zohDiscretize(const double* a, const double* b, uint32_t n, uint32_t m,
                   double dtS, double* adOut, double* bdOut) noexcept {
    if (a == nullptr || b == nullptr || adOut == nullptr || bdOut == nullptr)
        return false;
    if (n == 0 || n > kMaxN || m == 0 || m > kMaxM) return false;
    if (!std::isfinite(dtS) || !(dtS > 0.0)) return false;
    if (!allFinite(a, static_cast<size_t>(n) * n)) return false;
    if (!allFinite(b, static_cast<size_t>(n) * m)) return false;
    const uint32_t na = n + m;
    Mat aug = matZero(na, na);
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t j = 0; j < n; ++j)
            aug[static_cast<size_t>(i) * na + j] = a[static_cast<size_t>(i) * n + j] * dtS;
        for (uint32_t j = 0; j < m; ++j)
            aug[static_cast<size_t>(i) * na + (n + j)] = b[static_cast<size_t>(i) * m + j] * dtS;
    }
    Mat e;
    if (!matrixExp(aug, na, e)) return false;
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t j = 0; j < n; ++j)
            adOut[static_cast<size_t>(i) * n + j] = e[static_cast<size_t>(i) * na + j];
        for (uint32_t j = 0; j < m; ++j)
            bdOut[static_cast<size_t>(i) * m + j] = e[static_cast<size_t>(i) * na + (n + j)];
    }
    return allFinite(adOut, static_cast<size_t>(n) * n) &&
           allFinite(bdOut, static_cast<size_t>(n) * m);
}

bool computeControllabilityGramian(const double* a, const double* b,
                                   uint32_t n, uint32_t m, double horizonS,
                                   double dtS, double* wcOut) noexcept {
    if (a == nullptr || b == nullptr || wcOut == nullptr) return false;
    if (n == 0 || n > kMaxN || m == 0 || m > kMaxM) return false;
    uint32_t steps = 0;
    if (!horizonSteps(horizonS, dtS, steps)) return false;
    Mat ad = matZero(n, n);
    Mat bd = matZero(n, m);
    if (!zohDiscretize(a, b, n, m, dtS, ad.data(), bd.data())) return false;
    Mat w = matZero(n, n);
    Mat aj = matEye(n);
    for (uint32_t k = 0; k < steps; ++k) {
        const Mat x = matMul(aj, n, n, bd, m);       // n×m
        const Mat xt = matTranspose(x, n, m);        // m×n
        matAddScaled(w, matMul(x, n, m, xt, n), 1.0);
        aj = matMul(ad, n, n, aj, n);
    }
    symmetrize(w, n);
    if (!allFinite(w.data(), w.size())) return false;
    for (size_t i = 0; i < w.size(); ++i) wcOut[i] = w[i];
    return true;
}

bool computeObservabilityGramian(const double* a, const double* c,
                                 uint32_t n, uint32_t p, double horizonS,
                                 double dtS, double* woOut) noexcept {
    if (a == nullptr || c == nullptr || woOut == nullptr) return false;
    if (n == 0 || n > kMaxN || p == 0 || p > kMaxM) return false;
    uint32_t steps = 0;
    if (!horizonSteps(horizonS, dtS, steps)) return false;
    if (!allFinite(a, static_cast<size_t>(n) * n)) return false;
    if (!allFinite(c, static_cast<size_t>(p) * n)) return false;
    // Q = Cᵀ·C (n×n).
    const Mat ct = matTranspose(Mat(c, c + static_cast<size_t>(p) * n), p, n);
    const Mat q = matMul(ct, n, p, Mat(c, c + static_cast<size_t>(p) * n), n);
    // M = [[-Aᵀ, Q], [0, A]] (2n×2n); E = expm(M·dt).
    const uint32_t n2 = 2 * n;
    Mat mm = matZero(n2, n2);
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t j = 0; j < n; ++j) {
            mm[static_cast<size_t>(i) * n2 + j] =
                -a[static_cast<size_t>(j) * n + i] * dtS;  // -Aᵀ
            mm[static_cast<size_t>(i) * n2 + (n + j)] = q[static_cast<size_t>(i) * n + j] * dtS;
            mm[static_cast<size_t>(n + i) * n2 + (n + j)] =
                a[static_cast<size_t>(i) * n + j] * dtS;  // A
        }
    }
    Mat e;
    if (!matrixExp(mm, n2, e)) return false;
    // Ad = E[n:2n, n:2n]; X = E[0:n, n:2n]; Wd = Adᵀ·X.
    Mat ad = matZero(n, n);
    Mat xblk = matZero(n, n);
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t j = 0; j < n; ++j) {
            ad[static_cast<size_t>(i) * n + j] = e[static_cast<size_t>(n + i) * n2 + (n + j)];
            xblk[static_cast<size_t>(i) * n + j] = e[static_cast<size_t>(i) * n2 + (n + j)];
        }
    const Mat adT = matTranspose(ad, n, n);
    Mat wd = matMul(adT, n, n, xblk, n);
    symmetrize(wd, n);
    Mat w = matZero(n, n);
    Mat aj = matEye(n);
    for (uint32_t k = 0; k < steps; ++k) {
        const Mat ajT = matTranspose(aj, n, n);
        matAddScaled(w, matMul(matMul(ajT, n, n, wd, n), n, n, aj, n), 1.0);
        aj = matMul(ad, n, n, aj, n);
    }
    symmetrize(w, n);
    if (!allFinite(w.data(), w.size())) return false;
    for (size_t i = 0; i < w.size(); ++i) woOut[i] = w[i];
    return true;
}

bool gramianEigenvalues(const double* w, uint32_t n,
                        double* lambdaOut) noexcept {
    if (w == nullptr || lambdaOut == nullptr) return false;
    if (n == 0 || n > kMaxN) return false;
    if (!allFinite(w, static_cast<size_t>(n) * n)) return false;
    Mat wm(w, w + static_cast<size_t>(n) * n);
    symmetrize(wm, n);
    Mat lam, vec;
    if (!jacobiEigen(wm, n, lam, vec)) return false;
    for (uint32_t i = 0; i < n; ++i) lambdaOut[i] = lam[i];
    return true;
}

bool gramianSingularValues(const double* w, uint32_t n, double* sOut) noexcept {
    if (w == nullptr || sOut == nullptr) return false;
    if (n == 0 || n > kMaxN) return false;
    std::vector<double> lam(n);
    if (!gramianEigenvalues(w, n, lam.data())) return false;
    for (uint32_t i = 0; i < n; ++i) sOut[i] = lam[i] > 0.0 ? lam[i] : 0.0;
    return true;
}

double gramianConditionRatio(const double* w, uint32_t n) noexcept {
    if (w == nullptr || n == 0 || n > kMaxN) return 0.0;
    std::vector<double> s(n);
    if (!gramianSingularValues(w, n, s.data())) return 0.0;
    if (!(s[0] > 0.0)) return 0.0;
    return s[n - 1] / s[0];
}

uint32_t gramianRank(const double* w, uint32_t n, double relTol) noexcept {
    if (w == nullptr || n == 0 || n > kMaxN) return 0;
    if (!std::isfinite(relTol) || relTol < 0.0) return 0;
    std::vector<double> s(n);
    if (!gramianSingularValues(w, n, s.data())) return 0;
    if (!(s[0] > 0.0)) return 0;
    const double thresh = relTol * s[0];
    uint32_t r = 0;
    for (uint32_t i = 0; i < n; ++i)
        if (s[i] > thresh) ++r;
    return r;
}

bool truncatedPseudoinverse(const double* w, uint32_t n, double relTol,
                            double* wInvOut) noexcept {
    if (w == nullptr || wInvOut == nullptr) return false;
    if (n == 0 || n > kMaxN) return false;
    if (!allFinite(w, static_cast<size_t>(n) * n)) return false;
    Mat wm(w, w + static_cast<size_t>(n) * n);
    symmetrize(wm, n);
    Mat wInv, lam;
    if (!truncatedPinvImpl(wm, n, relTol, wInv, lam)) return false;
    if (!allFinite(wInv.data(), wInv.size())) return false;
    for (size_t i = 0; i < wInv.size(); ++i) wInvOut[i] = wInv[i];
    return true;
}

bool unreachableResidual(const double* w, const double* xTarget, uint32_t n,
                         double relTol, double* xPerpOut,
                         double* eMinOut) noexcept {
    if (w == nullptr || xTarget == nullptr) return false;
    if (n == 0 || n > kMaxN) return false;
    if (!allFinite(w, static_cast<size_t>(n) * n)) return false;
    if (!allFinite(xTarget, n)) return false;
    Mat wm(w, w + static_cast<size_t>(n) * n);
    symmetrize(wm, n);
    Mat wInv, lam;
    if (!truncatedPinvImpl(wm, n, relTol, wInv, lam)) return false;
    // y = W†·x_d; x_perp = x_d − W·y; Emin = x_dᵀ·y.
    std::vector<double> y(n, 0.0);
    for (uint32_t i = 0; i < n; ++i) {
        double s = 0.0;
        for (uint32_t j = 0; j < n; ++j)
            s += wInv[static_cast<size_t>(i) * n + j] * xTarget[j];
        y[i] = s;
    }
    double eMin = 0.0;
    for (uint32_t i = 0; i < n; ++i) eMin += xTarget[i] * y[i];
    if (eMinOut != nullptr) *eMinOut = eMin;
    if (xPerpOut != nullptr) {
        for (uint32_t i = 0; i < n; ++i) {
            double s = 0.0;
            for (uint32_t j = 0; j < n; ++j)
                s += wm[static_cast<size_t>(i) * n + j] * y[j];
            xPerpOut[i] = xTarget[i] - s;
        }
        if (!allFinite(xPerpOut, n)) return false;
    }
    return std::isfinite(eMin);
}

bool evaluateAperture(const double* wc, const double* wo,
                      const double* xTarget, uint32_t n, double energyBudget,
                      double confidence, double lambdaNoise, double relTol,
                      HcrAperture* out) noexcept {
    if (wc == nullptr || wo == nullptr || xTarget == nullptr || out == nullptr)
        return false;
    if (n == 0 || n > kMaxN) return false;
    if (!std::isfinite(energyBudget) || !(energyBudget > 0.0)) return false;
    if (!std::isfinite(confidence) || confidence < 0.0 || confidence > 1.0)
        return false;
    if (!std::isfinite(lambdaNoise) || lambdaNoise < 0.0) return false;
    if (!allFinite(wc, static_cast<size_t>(n) * n)) return false;
    if (!allFinite(wo, static_cast<size_t>(n) * n)) return false;
    if (!allFinite(xTarget, n)) return false;

    HcrAperture r{};
    r.rank = gramianRank(wc, n, relTol);
    std::vector<double> xPerp(n);
    double eMin = 0.0;
    if (!unreachableResidual(wc, xTarget, n, relTol, xPerp.data(), &eMin))
        return false;
    double xd2 = 0.0, xp2 = 0.0;
    for (uint32_t i = 0; i < n; ++i) {
        xd2 += xTarget[i] * xTarget[i];
        xp2 += xPerp[i] * xPerp[i];
    }
    r.eMin = eMin;
    r.xPerpNorm = std::sqrt(xp2);
    r.xTargetNorm = std::sqrt(xd2);
    const double eps = 1e-300;
    r.unreachableFraction = xp2 / (xd2 + eps);
    const double reachFactor = std::max(0.0, 1.0 - xp2 / (xd2 + eps));
    r.chiC = std::exp(-eMin / (energyBudget + eps)) * reachFactor;
    if (!std::isfinite(r.chiC)) r.chiC = 0.0;
    if (r.chiC < 0.0) r.chiC = 0.0;
    if (r.chiC > 1.0) r.chiC = 1.0;
    // χ_o: media de λ_i(Wo)/(λ_i(Wo)+λ_noise), λ_i ≥ 0.
    std::vector<double> lamO(n);
    if (!gramianEigenvalues(wo, n, lamO.data())) return false;
    double chiO = 0.0;
    for (uint32_t i = 0; i < n; ++i) {
        const double lam = lamO[i] > 0.0 ? lamO[i] : 0.0;
        chiO += lam / (lam + lambdaNoise);
    }
    r.chiO = chiO / static_cast<double>(n);
    double xi = r.chiC * r.chiO * confidence;
    if (!std::isfinite(xi)) xi = 0.0;
    r.xi = std::min(1.0, std::max(0.0, xi));
    r.valid = true;
    *out = r;
    return true;
}

}  // namespace portal::hcr
