/*
 * ============================================================================
 * IVANNA Singularity V3.0 — Motor de Audio Holográfico de Bajo Nivel
 * ============================================================================
 * Autoría Exclusiva y Propiedad Absoluta:
 * Luis Uriel Pimentel Pérez (alias Gore TNS)
 *
 * Todos los modelos matemáticos, arquitecturas de sistema e implementaciones
 * de código contenidos en este archivo son propiedad intelectual exclusiva
 * del autor citado. Queda estrictamente prohibida la reproducción, distribución,
 * modificación o uso comercial no autorizado.
 *
 * Este software NO se distribuye bajo licencia CC0 ni dominio público.
 * Todos los derechos reservados. © 2026 Luis Uriel Pimentel Pérez.
 * ============================================================================
 */

#include "../include/volterra_h2_symmetric.hpp"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <malloc.h>
#include <algorithm>
#include <vector>
#include <thread>   // replaceKernelPackage: espera de quiescencia (hilo de CONTROL)
#include <chrono>   // (mismo patrón que IvannaTinyMLKernel / SelfHealingEngine)

// Inclusión obligatoria de las intrínsecas vectoriales por hardware de ARM
#if defined(__arm64__) || defined(__aarch64__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace ivanna {
namespace dsp {

// ── Producto punto H1 sobre la línea de retardo circular (v2.5.369) ────────
// y = sum_{k=0}^{K-1} h1[k] * x[n-k], con x[n-k] = delay[(write_idx-k+K)%K].
// La línea es circular: el historial se parte en dos segmentos contiguos
// (sin módulo por tap):
//   Segmento A: k = 0..write_idx      -> delay[write_idx .. 0] (descendente)
//   Segmento B: k = write_idx+1..K-1  -> delay[K-1 .. write_idx+1] (desc.)
// En ARM se vectoriza con NEON (bloques de 4, reducción horizontal); en
// host x86 cae al escalar sin módulos. Misma matemática en ambos paths
// (la prueba de paridad optimizado-vs-escalar lo verifica).
#if defined(__arm64__) || defined(__aarch64__) || defined(__ARM_NEON)
namespace {
inline float32x4_t reverse4Neon(float32x4_t v) noexcept {
    // v = {a,b,c,d} -> {d,c,b,a}: vrev64 invierte cada mitad de 64 bits
    // ({b,a,d,c}); vext rota 2 carriles ({d,c,b,a}).
    const float32x4_t r = vrev64q_f32(v);
    return vextq_f32(r, r, 2);
}
}  // namespace

inline float dotH1Neon(const float* h1, const float* delay, uint32_t K,
                       uint32_t write_idx) noexcept {
    const uint32_t w = write_idx;
    float32x4_t acc = vdupq_n_f32(0.0f);
    // Segmento A: k = 0..w. Bloque de 4 taps en k0: h1[k0..k0+3] directo;
    // delay[(w-k0) .. (w-k0-3)] descendente -> carga ascendente y revierte.
    uint32_t k = 0;
    for (; k + 3 <= w; k += 4) {
        const uint32_t base = w - k;  // delay[base] = x[n-k]
        float32x4_t v_x = vld1q_f32(&delay[base - 3]);
        v_x = reverse4Neon(v_x);
        const float32x4_t v_h = vld1q_f32(&h1[k]);
        acc = vmlaq_f32(acc, v_h, v_x);
    }
    float y = vaddvq_f32(acc);
    for (; k <= w; ++k) y += h1[k] * delay[w - k];
    // Segmento B: k = w+1..K-1. delay[(w-k+K) .. (w-k-3+K)] descendente.
    uint32_t k2 = w + 1;
    float32x4_t acc2 = vdupq_n_f32(0.0f);
    for (; k2 + 3 < K; k2 += 4) {
        const uint32_t base = w - k2 + K;  // delay[base] = x[n-k2]
        float32x4_t v_x = vld1q_f32(&delay[base - 3]);
        v_x = reverse4Neon(v_x);
        const float32x4_t v_h = vld1q_f32(&h1[k2]);
        acc2 = vmlaq_f32(acc2, v_h, v_x);
    }
    y += vaddvq_f32(acc2);
    for (; k2 < K; ++k2) y += h1[k2] * delay[w - k2 + K];
    return y;
}
#endif  // NEON

inline float dotH1Scalar(const float* h1, const float* delay, uint32_t K,
                         uint32_t write_idx) noexcept {
    // Dos segmentos contiguos, sin módulo por tap (v2.5.369).
    float y = 0.0f;
    const uint32_t w = write_idx;
    uint32_t d = w;
    for (uint32_t k = 0; k <= w; ++k) y += h1[k] * delay[d--];
    d = K - 1;
    for (uint32_t k = w + 1; k < K; ++k) y += h1[k] * delay[d--];
    return y;
}

inline float dotProductH1(const float* h1, const float* delay, uint32_t K,
                          uint32_t write_idx) noexcept {
#if defined(__arm64__) || defined(__aarch64__) || defined(__ARM_NEON)
    return dotH1Neon(h1, delay, K, write_idx);
#else
    return dotH1Scalar(h1, delay, K, write_idx);
#endif
}

// Núcleo H1 escalar en double (F2/486): misma matemática que
// dotH1Scalar, en 64-bit. El camino NEON float (dotH1Neon) queda
// retenido como referencia; el hot path actual es este.
inline double dotH1ScalarD(const double* h1, const double* delay, uint32_t K,
                           uint32_t write_idx) noexcept {
    double y = 0.0;
    uint32_t d = write_idx;
    uint32_t k = 0;
    for (; k <= write_idx; ++k) y += h1[k] * delay[d--];
    d = K - 1;
    for (; k < K; ++k) y += h1[k] * delay[d--];
    return y;
}

inline double dotProductH1D(const double* h1, const double* delay, uint32_t K,
                            uint32_t write_idx) noexcept {
    return dotH1ScalarD(h1, delay, K, write_idx);
}

// ── Re-muestreo de kernel Volterra a otra tasa (v2.5.526 Fase 2) ──────────
// El kernel .ivk1 está calibrado a 48 kHz (K=64, 1.33 ms). A otra tasa la
// longitud escala (256 @192k) para conservar el lapso temporal, y los
// coeficientes se interpolan (H1 lineal, H2 bilineal sobre el triángulo)
// CON factor 1/R (H1) y 1/R² (H2), R = K_nuevo/K_viejo:
//   - La interpolación sola multiplica Σ|h1| por R y Σ|h2| por R² (cada
//     tap se reparte en R posiciones); sin el factor, el kernel saldría
//     R× (H1) / R²× (H2) más fuerte a 192k.
//   - Con el factor, Σ|h1|, Σ|h2| y el peor caso de salida se conservan:
//     el kernel re-muestreado tiene la MISMA ganancia discreta que el
//     calibrado, y los límites del validador (l1, presupuesto H2) siguen
//     siendo significativos (el .ivk1 lleva h1 normalizada por L1).
// Alineación de extremos: el primer y último tap se conservan exactos
// (x = j·(srcK-1)/(dstK-1)). La bilineal H2 usa la simetría del kernel
// (at() intercambia fila/columna si hace falta): ningún vecino sale del
// triángulo aunque x e y caigan en el mismo intervalo entero.
template <typename T>
void resampleKernelH1(const T* src, uint32_t srcK, T* dst, uint32_t dstK) noexcept {
    if (!src || !dst || srcK == 0 || dstK == 0) return;
    const double scale = static_cast<double>(srcK) / static_cast<double>(dstK);  // 1/R
    if (srcK == 1 || dstK == 1) {
        const double v = static_cast<double>(src[0]) * scale;
        for (uint32_t j = 0; j < dstK; ++j) dst[j] = static_cast<T>(v);
        return;
    }
    for (uint32_t j = 0; j < dstK; ++j) {
        const double x = static_cast<double>(j) * static_cast<double>(srcK - 1) /
                         static_cast<double>(dstK - 1);
        const uint32_t i0 = static_cast<uint32_t>(x);
        const uint32_t i1 = std::min(i0 + 1u, srcK - 1u);
        const double f = x - static_cast<double>(i0);
        dst[j] = static_cast<T>((static_cast<double>(src[i0]) * (1.0 - f) +
                                 static_cast<double>(src[i1]) * f) * scale);
    }
}

template <typename T>
void resampleKernelH2(const T* src, uint32_t srcK, T* dst, uint32_t dstK) noexcept {
    if (!src || !dst || srcK == 0 || dstK == 0) return;
    const double scale = static_cast<double>(srcK) / static_cast<double>(dstK);  // 1/R
    const double scale2 = scale * scale;  // 1/R²
    if (srcK == 1 || dstK == 1) {
        dst[0] = static_cast<T>(static_cast<double>(src[0]) * scale2);
        return;
    }
    auto at = [&](uint32_t k, uint32_t l) -> double {
        if (k > l) std::swap(k, l);  // H2 simétrico: at(l,k) == at(k,l)
        return static_cast<double>(src[ivk1::h2Index(k, l, srcK)]);
    };
    for (uint32_t k = 0; k < dstK; ++k) {
        for (uint32_t l = k; l < dstK; ++l) {
            const double x = static_cast<double>(k) * static_cast<double>(srcK - 1) /
                             static_cast<double>(dstK - 1);
            const double y = static_cast<double>(l) * static_cast<double>(srcK - 1) /
                             static_cast<double>(dstK - 1);
            const uint32_t x0 = static_cast<uint32_t>(x);
            const uint32_t y0 = static_cast<uint32_t>(y);
            const uint32_t x1 = std::min(x0 + 1u, srcK - 1u);
            const uint32_t y1 = std::min(y0 + 1u, srcK - 1u);
            const double fx = x - static_cast<double>(x0);
            const double fy = y - static_cast<double>(y0);
            const double v = (at(x0, y0) * (1.0 - fx) + at(x1, y0) * fx) * (1.0 - fy) +
                             (at(x0, y1) * (1.0 - fx) + at(x1, y1) * fx) * fy;
            dst[ivk1::h2Index(k, l, dstK)] = static_cast<T>(v * scale2);
        }
    }
}

// Lee fs/K del header .ivk1 sin validar (para decidir la política de
// aceptación antes de validar). Devuelve false si el buffer es demasiado
// corto para el header (la validación completa dirá Truncated).
bool peekPackageRateAndLength(const uint8_t* package, size_t package_size,
                              uint32_t* fsHz, uint32_t* kernelLen) noexcept {
    if (!package || package_size < 12 || !fsHz || !kernelLen) return false;
    *kernelLen = ivk1::rdU16(package + ivk1::kOffKernelLen);
    *fsHz = ivk1::rdU32(package + ivk1::kOffSampleRate);
    return true;
}

VolterraH2Symmetric::VolterraH2Symmetric(uint32_t kernel_length, uint32_t channels)
    : m_kernel_length(kernel_length), m_channels(channels) {

    const size_t align = 64;
    if (m_kernel_length == 0) m_kernel_length = 64;
    if (m_kernel_length > 16384) m_kernel_length = 16384;
    if (m_channels == 0) m_channels = 2;
    if (m_channels > 16) m_channels = 16;

    m_transition_env.configure(48000.0f, 8.0f, 18.0f, 35.0f);
    m_transition_env.setImmediate(0.0f);

    m_h1 = static_cast<double*>(memalign(align, static_cast<size_t>(m_kernel_length) * sizeof(double)));
    // H2 es cuadrático O(K²): no reservar cientos de MB para el kernel cero
    // que acompaña al estado sin calibrar. Se materializa solo al cargar H2 real.
    m_h2 = nullptr;
    m_delay_lines = static_cast<double**>(calloc(m_channels, sizeof(double*)));
    m_delay_indices = static_cast<uint32_t*>(calloc(m_channels, sizeof(uint32_t)));
    if (!m_h1 || !m_delay_lines || !m_delay_indices) {
        releaseStorage(); m_channels = 0; return;
    }
    memset(m_h1, 0, static_cast<size_t>(m_kernel_length) * sizeof(double));
    m_h1[0] = 1.0;
    for (uint32_t ch = 0; ch < m_channels; ++ch) {
        m_delay_lines[ch] = static_cast<double*>(memalign(
            align, static_cast<size_t>(m_kernel_length) * sizeof(double)));
        if (!m_delay_lines[ch]) {
            releaseStorage(); m_channels = 0; return;
        }
        memset(m_delay_lines[ch], 0, static_cast<size_t>(m_kernel_length) * sizeof(double));
    }
    m_h1_identity = true;
    m_h2_active = false;
    m_effective_kernel.store(false, std::memory_order_release);
    m_kernels_ready.store(true, std::memory_order_release);
}

uint32_t VolterraH2Symmetric::kernelLengthForSampleRate(double sampleRateHz) noexcept {
    const double fs = (std::isfinite(sampleRateHz) && sampleRateHz > 0.0)
                          ? sampleRateHz
                          : kCalibrationSampleRateHz;
    uint32_t scale = 1;
    while (kCalibrationSampleRateHz * static_cast<double>(scale) < fs && scale < 16)
        scale *= 2;
    uint32_t k = kCalibrationKernelLength * scale;
    if (k > 1024u) k = 1024u;  // tope = max_kernel_length de la política .ivk1
    return k;
}

void VolterraH2Symmetric::setSampleRate(double sampleRateHz) noexcept {
    const double fs = (std::isfinite(sampleRateHz) && sampleRateHz > 8000.0)
                          ? sampleRateHz
                          : kCalibrationSampleRateHz;
    m_sample_rate_hz = fs;
    // El envelope SIEMPRE se re-configura con la fs real: con el 48k
    // fijo del ctor, a 192k los 8/18/35 ms corrían en 1/4 del tiempo
    // (el fundido de 18 ms duraba 4.5 ms reales).
    m_transition_env.configure(static_cast<float>(fs), 8.0f, 18.0f, 35.0f);
    const uint32_t newK = kernelLengthForSampleRate(fs);
    if (newK == m_kernel_length) return;
    // Sin procesos en vuelo y motor libre: reconstruir es seguro. Con
    // audio fluyendo o un cambio de kernel en curso, NO tocar el
    // almacenamiento (el envelope ya quedó bien; la K vieja sigue
    // sonando con su lapso corto hasta el próximo prepare en silencio).
    if (m_active_processes.load(std::memory_order_seq_cst) != 0u) return;
    if (!m_kernels_ready.load(std::memory_order_seq_cst)) return;
    const uint32_t oldK = m_kernel_length;
    const size_t align = 64;
    // 1. Reservar lo nuevo ANTES de tocar lo viejo (fail-closed: si algo
    //    falla, lo viejo sigue intacto y el motor sigue sonando).
    double* newH1 = static_cast<double*>(
        memalign(align, static_cast<size_t>(newK) * sizeof(double)));
    double** newDelay = static_cast<double**>(calloc(m_channels, sizeof(double*)));
    uint32_t* newIdx = static_cast<uint32_t*>(calloc(m_channels, sizeof(uint32_t)));
    double* newH2 = nullptr;
    if (m_h2_active && m_h2) {
        const size_t tri = (static_cast<size_t>(newK) * (newK + 1u)) / 2u;
        newH2 = static_cast<double*>(memalign(align, tri * sizeof(double)));
    }
    bool ok = (newH1 != nullptr) && (newDelay != nullptr) && (newIdx != nullptr);
    if (ok) {
        for (uint32_t ch = 0; ch < m_channels; ++ch) {
            newDelay[ch] = static_cast<double*>(
                memalign(align, static_cast<size_t>(newK) * sizeof(double)));
            if (!newDelay[ch]) { ok = false; break; }
            memset(newDelay[ch], 0, static_cast<size_t>(newK) * sizeof(double));
        }
    }
    if (ok && m_h2_active && m_h2 && !newH2) ok = false;
    if (!ok) {
        if (newDelay) {
            for (uint32_t ch = 0; ch < m_channels; ++ch) free(newDelay[ch]);
        }
        free(newDelay);
        free(newIdx);
        free(newH1);
        free(newH2);
        return;
    }
    // 2. Re-muestrear el kernel vivo (o identidad si no hay kernel).
    //    Las delay lines nuevas nacen a cero: el historial viejo (hasta
    //    64 muestras @48k) no se traslada — en prepare() la historia es
    //    rancia de todos modos tras el cambio de tasa.
    if (m_h1_identity || !m_h1) {
        memset(newH1, 0, static_cast<size_t>(newK) * sizeof(double));
        newH1[0] = 1.0;
    } else {
        resampleKernelH1(m_h1, oldK, newH1, newK);
    }
    if (newH2 && m_h2) resampleKernelH2(m_h2, oldK, newH2, newK);
    // 3. Intercambiar y liberar lo viejo (sin procesos en vuelo: seguro).
    free(m_h1);
    free(m_h2);
    free(m_h2_sparse);
    if (m_delay_lines) {
        for (uint32_t ch = 0; ch < m_channels; ++ch) free(m_delay_lines[ch]);
    }
    free(m_delay_lines);
    free(m_delay_indices);
    m_h1 = newH1;
    m_h2 = newH2;
    m_h2_sparse = nullptr;
    m_h2_sparse_count = 0;
    m_delay_lines = newDelay;
    m_delay_indices = newIdx;
    m_kernel_length = newK;
    rebuildH2SparseList();
    // m_h1_identity / m_h2_active / m_effective_kernel / device_id no
    // cambian: el kernel re-muestreado es el mismo kernel en otro lapso.
}

bool VolterraH2Symmetric::rebuildH2SparseList() noexcept {
    free(m_h2_sparse);
    m_h2_sparse = nullptr;
    m_h2_sparse_count = 0;
    if (!m_h2_active || !m_h2) return true;
    const size_t K = m_kernel_length;
    uint32_t nz = 0;
    for (size_t k = 0; k < K; ++k) {
        for (size_t l = k; l < K; ++l) {
            if (m_h2[ivk1::h2Index(k, l, K)] != 0.0) ++nz;
        }
    }
    if (nz == 0) return true;
    m_h2_sparse = static_cast<H2SparseEntry*>(
        memalign(64, static_cast<size_t>(nz) * sizeof(H2SparseEntry)));
    if (!m_h2_sparse) return false;  // sin lista, el hot path omite H2 (degradado, seguro)
    uint32_t w = 0;
    for (size_t k = 0; k < K; ++k) {
        for (size_t l = k; l < K; ++l) {
            const double v = m_h2[ivk1::h2Index(k, l, K)];
            if (v != 0.0) {
                m_h2_sparse[w].k = static_cast<uint16_t>(k);
                m_h2_sparse[w].l = static_cast<uint16_t>(l);
                m_h2_sparse[w].v = v;
                ++w;
            }
        }
    }
    m_h2_sparse_count = w;
    return true;
}

void VolterraH2Symmetric::releaseStorage() noexcept {
    if (m_delay_lines) for (uint32_t ch = 0; ch < m_channels; ++ch) free(m_delay_lines[ch]);
    free(m_delay_lines); free(m_delay_indices); free(m_h1); free(m_h2);
    free(m_h2_sparse);
    m_delay_lines = nullptr; m_delay_indices = nullptr; m_h1 = nullptr; m_h2 = nullptr;
    m_h2_sparse = nullptr; m_h2_sparse_count = 0;
}

VolterraH2Symmetric::~VolterraH2Symmetric() { releaseStorage(); }

void VolterraH2Symmetric::updateKernels(
    const float* h1_kernel,
    const float* h2_kernel,
    uint32_t length
) noexcept {
    // Semántica legacy intacta: rechazo silencioso. Ver updateKernelsChecked().
    (void)updateKernelsChecked(h1_kernel, h2_kernel, length);
}

VolterraLoadStatus VolterraH2Symmetric::updateKernelsChecked(
    const float* h1_kernel,
    const float* h2_kernel,
    uint32_t length
) noexcept {
    if (!h1_kernel || !h2_kernel) return VolterraLoadStatus::NullArgument;
    const VolterraLoadStatus st = applyKernels(h1_kernel, h2_kernel, length);
    // Los kernels crudos no tienen procedencia de paquete: la identidad
    // del kernel activo deja de ser un device medido.
    if (st == VolterraLoadStatus::Ok) m_active_kernel_device_id[0] = '\0';
    return st;
}

VolterraLoadStatus VolterraH2Symmetric::applyKernels(
    const float* h1_kernel,
    const float* h2_kernel,
    uint32_t length,
    bool requireSilent
) noexcept {
    using S = VolterraLoadStatus;
    if (!h1_kernel || !m_h1 || m_channels == 0) return S::EngineUnavailable;
    if (length != m_kernel_length) return S::KernelLengthMismatch;
    if (isEnabled()) return S::EngineBusy;
    const size_t h1_size = static_cast<size_t>(length);
    const size_t h2_size = (h1_size * (h1_size + 1u)) / 2u;
    bool h1_identity = h1_kernel[0] == 1.0f;
    bool h2_active = false;
    for (size_t i = 0; i < h1_size; ++i) {
        if (!std::isfinite(h1_kernel[i])) return S::NonFinite;
        if (i != 0 && h1_kernel[i] != 0.0f) h1_identity = false;
    }
    if (h2_kernel) {
        for (size_t i = 0; i < h2_size; ++i) {
            if (!std::isfinite(h2_kernel[i])) return S::NonFinite;
            if (h2_kernel[i] != 0.0f) h2_active = true;
        }
    }
    if (!m_kernels_ready.exchange(false, std::memory_order_seq_cst)) return S::EngineBusy;
    if (m_active_processes.load(std::memory_order_seq_cst) != 0u ||
        (requireSilent && !m_dsp_silent.load(std::memory_order_acquire))) {
        m_kernels_ready.store(true, std::memory_order_seq_cst);
        return S::EngineBusy;
    }
    if (h2_active && !m_h2) {
        m_h2 = static_cast<double*>(memalign(64, h2_size * sizeof(double)));
        if (!m_h2) {
            m_kernels_ready.store(true, std::memory_order_seq_cst);
            return S::AllocFailed;
        }
    }
    // Kernels en float (formato .ivk1 / API) -> almacenamiento double
    // (F2/486): el cast float->double es exacto, sin pérdida.
    for (size_t i = 0; i < h1_size; ++i) m_h1[i] = static_cast<double>(h1_kernel[i]);
    if (h2_active) {
        for (size_t i = 0; i < h2_size; ++i) m_h2[i] = static_cast<double>(h2_kernel[i]);
    } else if (m_h2) {
        free(m_h2);
        m_h2 = nullptr;
    }
    // Lista dispersa H2 (v2.5.369): solo los coeficientes no nulos del
    // triangular superior. Se reconstruye en cada carga; el hot path
    // itera únicamente esta lista. Coste de construcción O(K^2) en el
    // hilo de CONTROL (nunca en audio); el hot path queda en O(N_nz).
    // rebuildH2SparseList() comparte la lógica con setSampleRate.
    m_h1_identity = h1_identity;
    m_h2_active = h2_active;
    if (!rebuildH2SparseList()) {
        m_kernels_ready.store(true, std::memory_order_seq_cst);
        return S::AllocFailed;
    }
    m_effective_kernel.store(!h1_identity || h2_active, std::memory_order_release);
    m_kernels_ready.store(true, std::memory_order_seq_cst);
    return S::Ok;
}

// Copia el device_id (16 bytes, relleno NUL) de un paquete IVK1 ya
// validado al registro del kernel activo. Hilo de CONTROL.
static void recordKernelDeviceId(char (&dst)[17], const uint8_t* package) noexcept {
    std::memcpy(dst, package + ivk1::kOffDeviceId, ivk1::kDeviceIdSize);
    dst[ivk1::kDeviceIdSize] = '\0';
}

VolterraLoadStatus VolterraH2Symmetric::applyPackageView(
    const VolterraPackageView& view, bool requireSilent) noexcept {
    using S = VolterraLoadStatus;
    const size_t K = view.kernel_length;
    const size_t h2n = view.h2_bytes ? (K * (K + 1u)) / 2u : 0u;
    const bool h1Aligned = (reinterpret_cast<uintptr_t>(view.h1_bytes) % alignof(float)) == 0u;
    const bool h2Aligned = !view.h2_bytes ||
        (reinterpret_cast<uintptr_t>(view.h2_bytes) % alignof(float)) == 0u;
    float* tmp1 = nullptr;
    float* tmp2 = nullptr;
    const float* p1 = reinterpret_cast<const float*>(view.h1_bytes);
    const float* p2 = reinterpret_cast<const float*>(view.h2_bytes);
    S st = S::Ok;
    if (!h1Aligned) {  // hilo de control: copia alineada (sin UB por acceso no alineado)
        tmp1 = static_cast<float*>(malloc(K * sizeof(float)));
        if (!tmp1) st = S::AllocFailed; else { memcpy(tmp1, view.h1_bytes, K * sizeof(float)); p1 = tmp1; }
    }
    if (st == S::Ok && !h2Aligned) {
        tmp2 = static_cast<float*>(malloc(h2n * sizeof(float)));
        if (!tmp2) st = S::AllocFailed; else { memcpy(tmp2, view.h2_bytes, h2n * sizeof(float)); p2 = tmp2; }
    }
    if (st == S::Ok) {
        if (view.sample_rate_hz == static_cast<uint32_t>(kCalibrationSampleRateHz) &&
            view.kernel_length == kCalibrationKernelLength &&
            view.kernel_length != m_kernel_length) {
            // Paquete de calibración 48k/64 con motor a otra tasa:
            // re-muestrear a la K del motor (ver resampleKernelH1/H2).
            // La validación ya corrió sobre el kernel NATIVO (los
            // límites l1/presupuesto H2 son del calibrado, no del
            // re-muestreado).
            std::vector<float> rH1(m_kernel_length);
            std::vector<float> rH2;
            if (view.h2_bytes) {
                rH2.assign((static_cast<size_t>(m_kernel_length) *
                            (m_kernel_length + 1u)) / 2u, 0.0f);
            }
            resampleKernelH1(p1, static_cast<uint32_t>(K), rH1.data(), m_kernel_length);
            if (view.h2_bytes) {
                resampleKernelH2(p2, static_cast<uint32_t>(K), rH2.data(), m_kernel_length);
            }
            st = applyKernels(rH1.data(), view.h2_bytes ? rH2.data() : nullptr,
                              m_kernel_length, requireSilent);
        } else {
            st = applyKernels(p1, p2, static_cast<uint32_t>(K), requireSilent);
        }
    }
    free(tmp1);
    free(tmp2);
    return st;
}

VolterraLoadStatus VolterraH2Symmetric::loadKernelPackage(
    const uint8_t* package,
    size_t package_size,
    const VolterraLoadPolicy& policy
) noexcept {
    using S = VolterraLoadStatus;
    VolterraLoadPolicy pol = policy;
    // Paquete de calibración 48k/64 con motor a otra tasa: validar en
    // NATIVO (fs=48k, K=64) y re-muestrear al aplicar (ver
    // applyPackageView). Cualquier otro paquete se valida contra la K
    // del motor (contrato vigente).
    uint32_t pkgFs = 0, pkgK = 0;
    if (peekPackageRateAndLength(package, package_size, &pkgFs, &pkgK) &&
        pkgFs == static_cast<uint32_t>(kCalibrationSampleRateHz) &&
        pkgK == kCalibrationKernelLength && pkgK != m_kernel_length) {
        pol.expected_sample_rate_hz = static_cast<uint32_t>(kCalibrationSampleRateHz);
        pol.expected_kernel_length = kCalibrationKernelLength;
    } else {
        pol.expected_kernel_length = m_kernel_length;
    }
    VolterraPackageView view{};
    S st = volterraValidatePackage(package, package_size, pol, &view);
    if (st == S::Ok) {
        st = applyPackageView(view, /*requireSilent=*/true);
        if (st == S::Ok) recordKernelDeviceId(m_active_kernel_device_id, package);
    }
    if (st != S::Ok) setEnabled(false);  // bypass inmediato; kernels previos intactos
    return st;
}

VolterraLoadStatus VolterraH2Symmetric::replaceKernelPackage(
    const uint8_t* package,
    size_t package_size,
    const VolterraLoadPolicy& policy
) noexcept {
    using S = VolterraLoadStatus;
    // 1. La puerta PRIMERO: un paquete inválido no toca el motor en
    //    absoluto (ni siquiera lo deshabilita: el kernel anterior sigue
    //    sonando con su envelope intacto). Paquete de calibración 48k/64
    //    con motor a otra tasa: validar en NATIVO y re-muestrear al
    //    aplicar (igual que loadKernelPackage).
    VolterraLoadPolicy pol = policy;
    uint32_t pkgFs = 0, pkgK = 0;
    if (peekPackageRateAndLength(package, package_size, &pkgFs, &pkgK) &&
        pkgFs == static_cast<uint32_t>(kCalibrationSampleRateHz) &&
        pkgK == kCalibrationKernelLength && pkgK != m_kernel_length) {
        pol.expected_sample_rate_hz = static_cast<uint32_t>(kCalibrationSampleRateHz);
        pol.expected_kernel_length = kCalibrationKernelLength;
    } else {
        pol.expected_kernel_length = m_kernel_length;
    }
    VolterraPackageView view{};
    S st = volterraValidatePackage(package, package_size, pol, &view);
    if (st != S::Ok) return st;

    // 2. Deshabilitar: el envelope fundea a silencio (~18 ms, release
    //    estándar) si hay bloques fluyendo. El llamador restaura
    //    setEnabled() según la preferencia del usuario.
    setEnabled(false);

    // 3. Esperar quiescencia (hilo de CONTROL; duerme 1 ms por sondeo).
    //    Caso (a) hay audio: el envelope fundea y m_dsp_silent se vuelve
    //    true en ~7 bloques. Caso (b) no hay audio (música en pausa): la
    //    ganancia publicada queda CONGELADA y m_dsp_silent nunca se
    //    actualiza; pero sin bloques no se produce salida, así que el
    //    hueco de la pausa enmascara la transición. Se detecta por
    //    ganancia sin cambio durante kIdleGraceMs con cero procesos
    //    activos (a 48 kHz los bloques llegan cada ~2.7 ms; 50 ms son
    //    ~18 bloques de ausencia, imposible con audio fluyendo).
    constexpr int kTimeoutMs = 300;    // >> 18 ms de release: sobra si hay audio
    constexpr int kIdleGraceMs = 50;
    float lastGain = m_published_gain.load(std::memory_order_acquire);
    int idleMs = 0;
    bool idle = false;
    bool silent = false;
    for (int waited = 0; waited < kTimeoutMs; ++waited) {
        if (m_dsp_silent.load(std::memory_order_acquire) &&
            m_active_processes.load(std::memory_order_seq_cst) == 0u) {
            silent = true;
            break;
        }
        const float g = m_published_gain.load(std::memory_order_acquire);
        if (g == lastGain) {
            if (++idleMs >= kIdleGraceMs &&
                m_active_processes.load(std::memory_order_seq_cst) == 0u) {
                idle = true;
                break;
            }
        } else {
            lastGain = g;
            idleMs = 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!silent && !idle) {
        // Nunca llegó a silencio y el audio sigue fluyendo: no se toca
        // nada. El motor queda en bypass con el kernel anterior intacto;
        // el llamador debe restaurar setEnabled(true) si Volterra estaba
        // encendido y había kernel efectivo.
        return S::EngineBusy;
    }

    // 4. Aplicar. En el caso sin-audio no se exige m_dsp_silent (obsoleto
    //    sin bloques); m_active_processes==0 y el intercambio de
    //    m_kernels_ready se exigen siempre (ver applyKernels).
    st = applyPackageView(view, /*requireSilent=*/!idle);
    if (st == S::Ok) recordKernelDeviceId(m_active_kernel_device_id, package);
    else setEnabled(false);  // bypass; kernels previos intactos
    return st;
}

void VolterraH2Symmetric::preserveInterleavedTail(
    const float* input,
    uint32_t num_frames,
    uint32_t num_channels
) noexcept {
    if (!input || num_frames == 0 || !m_delay_lines || !m_delay_indices) return;
    const uint32_t K = m_kernel_length;
    if (K == 0) {
        m_dsp_silent.store(m_transition_env.isSilent(), std::memory_order_release);
        m_published_gain.store(m_transition_env.currentGain, std::memory_order_release);
        return;
    }
    const uint32_t chCount = std::min(num_channels, m_channels);
    const uint32_t tailFrames = std::min(num_frames, K);
    const uint32_t startFrame = num_frames - tailFrames;
    for (uint32_t n = startFrame; n < num_frames; ++n) {
        for (uint32_t ch = 0; ch < chCount; ++ch) {
            double* delay = m_delay_lines[ch];
            if (!delay) continue;
            uint32_t& d_idx = m_delay_indices[ch];
            double x = static_cast<double>(input[n * num_channels + ch]);
            if (!std::isfinite(x) || std::abs(x) < 1e-30) x = 0.0;
            delay[d_idx] = x;
            d_idx = (d_idx + 1) % K;
        }
    }
    m_continuity_mgr.preserveState();
}

// Overload double (F2/486): misma cola, entrada double.
void VolterraH2Symmetric::preserveInterleavedTail(
    const double* input,
    uint32_t num_frames,
    uint32_t num_channels
) noexcept {
    if (!input || num_frames == 0 || !m_delay_lines || !m_delay_indices) return;
    const uint32_t K = m_kernel_length;
    if (K == 0) {
        m_dsp_silent.store(m_transition_env.isSilent(), std::memory_order_release);
        m_published_gain.store(m_transition_env.currentGain, std::memory_order_release);
        return;
    }
    const uint32_t chCount = std::min(num_channels, m_channels);
    const uint32_t tailFrames = std::min(num_frames, K);
    const uint32_t startFrame = num_frames - tailFrames;
    for (uint32_t n = startFrame; n < num_frames; ++n) {
        for (uint32_t ch = 0; ch < chCount; ++ch) {
            double* delay = m_delay_lines[ch];
            if (!delay) continue;
            uint32_t& d_idx = m_delay_indices[ch];
            double x = input[n * num_channels + ch];
            if (!std::isfinite(x) || std::abs(x) < 1e-30) x = 0.0;
            delay[d_idx] = x;
            d_idx = (d_idx + 1) % K;
        }
    }
    m_continuity_mgr.preserveState();
}

// Envoltorio float (F2/486): convierte por scratch y delega en el
// núcleo double. Mantiene la firma que usan JNI Ruta A, manifold
// coclear, HolosVolterraKernel y los tests.
void VolterraH2Symmetric::processInterleaved(
    const float* input,
    float* output,
    uint32_t num_frames,
    uint32_t num_channels
) noexcept {
    if (!input || !output || num_frames == 0 || num_channels == 0) return;
    const std::size_t total = static_cast<std::size_t>(num_frames) * num_channels;
    if (wrapIn_.size() < total) { wrapIn_.resize(total); wrapOut_.resize(total); }
    for (std::size_t i = 0; i < total; ++i)
        wrapIn_[i] = std::isfinite(input[i]) ? static_cast<double>(input[i]) : 0.0;
    processInterleaved(wrapIn_.data(), wrapOut_.data(), num_frames, num_channels);
    for (std::size_t i = 0; i < total; ++i)
        output[i] = std::isfinite(wrapOut_[i]) ? static_cast<float>(wrapOut_[i]) : 0.0f;
}

// NÚCLEO double (F2/486): misma matemática que la versión float
// histórica (H1 por segmentos contiguos, H2 disperso con salto por
// umbral, saturador racional C1, mezcla por envelope), en 64-bit.
void VolterraH2Symmetric::processInterleaved(
    const double* input,
    double* output,
    uint32_t num_frames,
    uint32_t num_channels
) noexcept {
    if (!input || !output) return;
    m_active_processes.fetch_add(1u, std::memory_order_seq_cst);
    struct ActiveProcessGuard {
        std::atomic<uint32_t>& count;
        ~ActiveProcessGuard() { count.fetch_sub(1u, std::memory_order_seq_cst); }
    } activeGuard{m_active_processes};

    if (!m_kernels_ready.load(std::memory_order_seq_cst)) {
        if (output != input) {
            memcpy(output, input, static_cast<size_t>(num_frames) * num_channels * sizeof(double));
        }
        return;
    }
    if (!m_effective_kernel.load(std::memory_order_acquire)) {
        // Mantener caliente el historial circular aun con H1 identidad/H2 cero.
        preserveInterleavedTail(input, num_frames, num_channels);
        if (output != input) {
            memcpy(output, input, static_cast<size_t>(num_frames) * num_channels * sizeof(double));
        }
        return;
    }

    const bool wantEnabled = m_enabled.load(std::memory_order_acquire);
    const bool thermal     = m_thermal_bypass.load(std::memory_order_relaxed);
    const float targetGain = (wantEnabled && !thermal) ? 1.0f : 0.0f;
    const auto profile     = thermal
        ? ivanna::supreme::TransitionProfile::Thermal
        : ivanna::supreme::TransitionProfile::Standard;
    const bool wasSilent   = m_transition_env.isSilent();

    if (!m_transition_env.beginBlock(targetGain, profile)) {
        m_dsp_silent.store(true, std::memory_order_release);
        m_published_gain.store(0.0f, std::memory_order_release);
        preserveInterleavedTail(input, num_frames, num_channels);
        m_continuity_mgr.suspend();
        if (output != input) {
            memcpy(output, input, num_frames * num_channels * sizeof(double));
        }
        return;
    }
    if (wasSilent) {
        m_continuity_mgr.resume();
    }

    if (num_channels == 0) {
        m_dsp_silent.store(m_transition_env.isSilent(), std::memory_order_release);
        m_published_gain.store(m_transition_env.currentGain, std::memory_order_release);
        return;
    }
    const uint32_t input_channels = num_channels;
    const uint32_t process_channels = std::min(num_channels, m_channels);

    // CAPTURA LOCAL SEGURA: Blindaje contra Race Conditions que provocan el desbordamiento de búfer (SIGSEGV)
    const uint32_t K = m_kernel_length;
    if (K == 0) return;

    // 1. ESCUDO DE HARDWARE: Forzar modo Flush-to-Zero (FTZ) en la arquitectura ARM de Android
#if defined(__arm64__) || defined(__aarch64__)
    #if defined(__aarch64__)
    uint64_t fpcr;
    asm volatile("mrs %0, fpcr" : "=r"(fpcr));
    fpcr |= (1 << 24);
    asm volatile("msr fpcr, %0" :: "r"(fpcr));
#elif defined(__arm__)
    uint32_t fpscr;
    asm volatile("vmrs %0, fpscr" : "=r"(fpscr));
    fpscr |= (1u << 24);
    asm volatile("vmsr fpscr, %0" :: "r"(fpscr));
#endif
#endif

    for (uint32_t n = 0; n < num_frames; ++n) {
        const double env = static_cast<double>(m_transition_env.nextSample());
        for (uint32_t ch = 0; ch < input_channels; ++ch) {
            const uint32_t idx = n * input_channels + ch;
            if (ch >= process_channels) { output[idx] = input[idx]; continue; }
            const double dry = input[idx];
            double x = dry;

            // Compuerta de ruido rápida contra el fango digital residual en el flujo
            if (std::abs(x) < 1e-30) x = 0.0;

            if (!m_delay_lines[ch]) {
                output[idx] = x;
                continue;
            }

            double* delay = m_delay_lines[ch];
            uint32_t& d_idx = m_delay_indices[ch];

            const uint32_t write_idx = d_idx;
            delay[write_idx] = x;
            d_idx = (write_idx + 1) % K;

            // --- PROCESAMIENTO DEL NÚCLEO LINEAL H1 (v2.5.369) ---
            double y_linear = x;
            if (!m_h1_identity) {
                y_linear = dotProductH1D(m_h1, delay, K, write_idx);
            }

            // --- PROCESAMIENTO DEL NÚCLEO CUADRÁTICO H2 DISPERSO (v2.5.369) ---
            double y_quad = 0.0;
            if (m_h2_active && m_h2_sparse) {
                for (uint32_t s = 0; s < m_h2_sparse_count; ++s) {
                    const uint32_t k = m_h2_sparse[s].k;
                    const uint32_t l = m_h2_sparse[s].l;
                    const double v = m_h2_sparse[s].v;
                    const double x_k = delay[(write_idx + K - k) % K];
                    if (std::abs(x_k) < 1e-6) continue;
                    const double x_l = delay[(write_idx + K - l) % K];
                    if (x_l == 0.0) continue;
                    const double mult = (k == l) ? 1.0 : 2.0;
                    y_quad += mult * v * x_k * x_l;
                }
            }

            double y = y_linear + y_quad;
            if (!std::isfinite(y)) y = dry;

            // Saturador racional C1 (sin recorte duro ni filtro peine parásito)
            const double ay = std::abs(y);
            if (ay > 0.90) {
                constexpr double kKnee = 0.90;
                constexpr double kCeil = 0.995;
                constexpr double kRange = kCeil - kKnee;
                const double over = (ay - kKnee) / kRange;
                const double mag = kKnee + kRange * (over / (1.0 + over));
                y = (y < 0.0) ? -mag : mag;
            }

            // mixSample(dry, y, env) = dry + env*(y-dry), en double.
            output[idx] = dry + env * (y - dry);
        }
    }

    const bool dspSilent = m_transition_env.isSilent();
    m_dsp_silent.store(dspSilent, std::memory_order_release);
    m_published_gain.store(m_transition_env.currentGain, std::memory_order_release);
    m_continuity_mgr.preserveState();
    if (dspSilent) {
        m_continuity_mgr.suspend();
    }
}

} // namespace dsp
} // namespace ivanna
