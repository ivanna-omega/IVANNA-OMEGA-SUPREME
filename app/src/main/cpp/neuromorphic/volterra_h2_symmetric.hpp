/*
 * ============================================================================
 * IVANNA Singularity V3.0 — Motor de Audio Holográfico de Bajo Nivel
 * ============================================================================
 * Autoría Exclusiva y Propiedad Absoluta:
 *   Luis Uriel Pimentel Pérez (alias Gore TNS)
 *
 * Todos los modelos matemáticos, arquitecturas de sistema y implementaciones
 * de código contenidos en este archivo son propiedad intelectual exclusiva
 * del autor citado. Queda estrictamente prohibida la reproducción, distribución,
 * modificación o uso comercial no autorizado.
 *
 * Este software NO se distribuye bajo licencia CC0 ni dominio público.
 * Todos los derechos reservados. © 2026 Luis Uriel Pimentel Pérez.
 * ============================================================================
 */

#ifndef IVANNA_VOLTERRA_H2_SYMMETRIC_HPP
#define IVANNA_VOLTERRA_H2_SYMMETRIC_HPP

#include <cstdint>
#include <cstddef>
#include <atomic>
#include <vector>
#include "../supreme/SupremeTransitionEnvelope.hpp"
#include "volterra_kernel_package.hpp"

namespace ivanna {
namespace dsp {

// F2/486 (labor grande, double interno): el NÚCLEO de señal de este
// motor es double 64-bit. Los kernels vienen del paquete .ivk1 en
// float (formato de archivo, exactos al castear a double) y se guardan
// en double; las delay lines y la lista dispersa H2 son double. La
// sobrecarga float existe solo para los llamadores legacy (JNI Ruta A,
// manifold coclear, HolosVolterraKernel, tests): convierte por un
// scratch miembro y delega en el núcleo double. El camino NEON float
// (dotH1Neon) queda retenido en el .cpp como referencia; el hot path
// actual es el escalar double (H1 64 taps + H2 disperso ~16 MACs por
// muestra en el PZ1D: coste trivial incluso sin vectorizar).
// ============================================================================

class VolterraH2Symmetric {
public:
    /**
     * Constructor.
     * @param kernel_length Longitud del kernel de memoria (taps)
     * @param channels Número de canales (1 o 2)
     */
    VolterraH2Symmetric(uint32_t kernel_length, uint32_t channels);
    ~VolterraH2Symmetric();

    /**
     * Procesa un buffer interleaved aplicando corrección Volterra H2.
     * 
     * @param input Buffer de entrada interleaved (float)
     * @param output Buffer de salida interleaved (float)
     * @param num_frames Número de frames (muestras por canal)
     * @param num_channels Número de canales
     */
    void processInterleaved(
        const float* input,
        float* output,
        uint32_t num_frames,
        uint32_t num_channels
    ) noexcept;

    // Núcleo double (F2/486): misma matemática en 64-bit. Es el camino
    // que usa FusedTransducer; la sobrecarga float delega en él.
    void processInterleaved(
        const double* input,
        double* output,
        uint32_t num_frames,
        uint32_t num_channels
    ) noexcept;

    /**
     * Actualiza los kernels de corrección basándose en caracterización
     * del transductor (medición de impedancia, respuesta en frecuencia).
     * 
     * @param h1_kernel Kernel lineal (FIR de compensación)
     * @param h2_kernel Kernel cuadrático simétrico (matriz triangular superior)
     * @param length Longitud de los kernels
     */
    void updateKernels(
        const float* h1_kernel,
        const float* h2_kernel,
        uint32_t length
    ) noexcept;

    /**
     * Igual que updateKernels() (misma validación y mismos efectos) pero
     * informa POR QUÉ rechaza: updateKernels() descarta en silencio.
     *
     * Contrato para el consumidor (hilo de CONTROL, nunca el de audio):
     *   1. setEnabled(false)            -> el envelope fundea a silencio
     *   2. esperar isSilent() == true   -> sin callbacks mezclando wet
     *   3. updateKernelsChecked(...) / loadKernelPackage(...) == Ok
     *   4. setEnabled(true)             -> sólo si el estado resultante se desea
     * Con el motor habilitado devuelve EngineBusy sin tocar nada.
     * Nota RT: puede llamar memalign/free (H2 se materializa/libera) por lo que
     * NUNCA debe invocarse desde el callback de audio.
     */
    VolterraLoadStatus updateKernelsChecked(
        const float* h1_kernel,
        const float* h2_kernel,
        uint32_t length
    ) noexcept;

    /**
     * Valida un paquete IVK1 (neuromorphic/volterra_kernel_package.hpp) contra
     * `policy` (expected_kernel_length se fuerza al K de este motor) y, sólo si
     * es Ok, lo aplica con la misma ruta que updateKernelsChecked().
     * Ante CUALQUIER error deja el motor en bypass inmediato (setEnabled(false))
     * y no toca los kernels ya aplicados. En éxito NO habilita el motor.
     * Un paquete sin H2 (flag H2_PRESENT apagado) aplica H2 = 0.
     * Es la vía de PRIMERA carga (arranque, motor aún silencioso). Para
     * cambiar de kernel con audio sonando usar replaceKernelPackage().
     */
    VolterraLoadStatus loadKernelPackage(
        const uint8_t* package,
        size_t package_size,
        const VolterraLoadPolicy& policy
    ) noexcept;

    /**
     * REEMPLAZO de kernel en runtime (selector PZ1D / Genezi, v2.5.369).
     * Misma validación y misma aplicación que loadKernelPackage(), pero
     * con protocolo de cambio seguro con audio sonando:
     *   1. La puerta valida el paquete NUEVO primero: si lo rechaza, el
     *      motor NO se toca en absoluto (el kernel anterior sigue sonando).
     *   2. setEnabled(false): el envelope fundea a silencio en ~18 ms
     *      (release estándar) si hay bloques fluyendo.
     *   3. Espera quiescencia con tope (~300 ms): silencio real del DSP,
     *      o —si no hay audio fluyendo (música en pausa)— ganancia
     *      publicada congelada 50 ms con cero procesos activos. Sin
     *      bloques no se produce salida, así que el hueco de la pausa
     *      enmascara la transición y el cambio es inaudible.
     *   4. Aplica el paquete nuevo (revalida no-habilitado, sin procesos
     *      activos; en el caso sin-audio no exige m_dsp_silent, que queda
     *      obsoleto sin bloques). En éxito registra el device_id del
     *      paquete como kernel activo. En éxito NO habilita el motor: el
     *      llamador restaura setEnabled() según la preferencia del usuario.
     * Ante CUALQUIER error el motor queda en bypass (setEnabled(false)) y
     * los kernels previos quedan intactos; el llamador debe restaurar
     * setEnabled(true) si Volterra estaba encendido y había kernel
     * efectivo, para que siga sonando el anterior.
     * Hilo de CONTROL, nunca el de audio (puede dormir y llamar
     * memalign/free).
     */
    VolterraLoadStatus replaceKernelPackage(
        const uint8_t* package,
        size_t package_size,
        const VolterraLoadPolicy& policy
    ) noexcept;

    /**
     * Device id del kernel ACTIVO ("MOTO_G85_PZ1D", "MOTO_G85_GENEZY", o
     * "" si no hay kernel de paquete aplicado). Se registra al aplicar un
     * paquete IVK1 con éxito; los kernels crudos (updateKernelsChecked)
     * no tienen procedencia y lo dejan en "". Solo lo lee/escribe el hilo
     * de CONTROL (el hilo de audio nunca lo toca).
     */
    const char* activeKernelDeviceId() const noexcept {
        return m_active_kernel_device_id;
    }

    uint32_t kernelLength() const noexcept { return m_kernel_length; }

    // ── TASA MASTER (v2.5.526 Fase 2, 192 kHz) ──────────────────────────
    // Tasa de calibración del kernel .ivk1 (48 kHz, K=64 taps = 1.33 ms).
    static constexpr double kCalibrationSampleRateHz = 48000.0;
    static constexpr uint32_t kCalibrationKernelLength = 64;
    // Longitud de kernel para una tasa: escala con fs para conservar el
    // lapso temporal del kernel (64 @48k, 128 @96k, 256 @192k, 512 @384k;
    // la escala es potencia de 2, con tope 1024 = max_kernel_length de
    // la política .ivk1). A 48k devuelve 64 exacto (sin cambio).
    static uint32_t kernelLengthForSampleRate(double sampleRateHz) noexcept;
    // Tasa vigente del motor. La fija prepare() (FusedTransducer) ANTES
    // de cargar el kernel: re-configura el envelope de transición con la
    // fs real (antes quedaba fijo a 48 kHz del ctor y a 192k corría 4×
    // rápido) y, si la K derivada cambia, reconstruye el almacenamiento
    // a la nueva K RE-MUESTREANDO el kernel vivo (H1 lineal + H2
    // bilineal, con 1/R y 1/R² para conservar la ganancia discreta) en
    // vez de perderlo. SOLO en prepare()/hilo de CONTROL, nunca desde
    // process(): reasigna delay lines (memalign/free). Si hay un
    // process() en vuelo (m_active_processes != 0) NO reconstruye (deja
    // la K vieja; el envelope sí se actualiza) — fail-safe.
    void setSampleRate(double sampleRateHz) noexcept;
    double sampleRateHz() const noexcept { return m_sample_rate_hz; }

    /**
     * Activa/desactiva la corrección H2 (para bypass A/B testing)
     */
    void setEnabled(bool enabled) noexcept {
        // Solo publica la intención; el envelope pertenece al hilo DSP.
        m_enabled.store(enabled, std::memory_order_release);
    }

    void setThermalBypass(bool thermalBypass) noexcept {
        m_thermal_bypass.store(thermalBypass, std::memory_order_relaxed);
    }

    bool isEnabled() const noexcept {
        return m_enabled.load(std::memory_order_acquire);
    }

    bool hasEffectiveKernel() const noexcept {
        return m_effective_kernel.load(std::memory_order_acquire);
    }

    bool isSilent() const noexcept {
        return m_dsp_silent.load(std::memory_order_acquire);
    }

    float currentTransitionGain() const noexcept {
        return m_published_gain.load(std::memory_order_acquire);
    }

    const ivanna::supreme::SupremeStateContinuityManager& continuityManager() const noexcept {
        return m_continuity_mgr;
    }

    void preserveInterleavedTail(
        const float* input,
        uint32_t num_frames,
        uint32_t num_channels
    ) noexcept;

    // Overload double (F2/486): mismo mantenimiento de la cola, en
    // las delay lines double.
    void preserveInterleavedTail(
        const double* input,
        uint32_t num_frames,
        uint32_t num_channels
    ) noexcept;

private:
    uint32_t m_kernel_length;
    uint32_t m_channels;
    // Tasa vigente (la fija setSampleRate; el ctor nace a 48 kHz).
    double m_sample_rate_hz = 48000.0;

    // Kernel lineal h1 (FIR de compensación) — double (F2/486).
    double* m_h1 = nullptr;

    // Kernel cuadrático h2 simétrico (almacenado como triangular superior)
    // Tamaño: kernel_length * (kernel_length + 1) / 2 — double (F2/486).
    double* m_h2 = nullptr;

    // Lista DISPERSA de coeficientes H2 no nulos (triangular superior).
    // Se construye en applyKernels() y el hot path SOLO itera estos
    // (v2.5.369, optimización PZ1D): un kernel con N coeficientes no nulos
    // cuesta N MACs H2 por muestra, no K(K+1)/2. Para el PZ1D (solo
    // diagonal, 16 no nulos) son 16 MACs en vez de 2080. Un kernel denso
    // lista todos sus coeficientes (correcto, pero sin vectorizar el
    // bucle interno: el caso denso no es el objetivo de este motor).
    struct H2SparseEntry {
        uint16_t k;   // lag 1 (fila triangular, k <= l)
        uint16_t l;   // lag 2
        double v;     // h2[k,l] (valor del triangular superior) — double (F2/486)
    };
    H2SparseEntry* m_h2_sparse = nullptr;
    uint32_t m_h2_sparse_count = 0;

    // Delay lines por canal (circular) — double (F2/486).
    double** m_delay_lines = nullptr;
    uint32_t* m_delay_indices = nullptr;

    // Scratch del envoltorio float -> double (F2/486): crece bajo
    // demanda hasta el bloque máximo y se reutiliza; nunca se asigna
    // dentro del núcleo double.
    std::vector<double> wrapIn_{};
    std::vector<double> wrapOut_{};

    // Coeficientes mutables solo con ready=false y cero callbacks activos.
    std::atomic<bool> m_enabled{true};
    std::atomic<bool> m_thermal_bypass{false};
    std::atomic<bool> m_kernels_ready{false};
    std::atomic<bool> m_effective_kernel{false};
    std::atomic<uint32_t> m_active_processes{0};
    // Publica telemetría DSP sin leer el envelope mutable desde hilos de control.
    std::atomic<bool> m_dsp_silent{true};
    std::atomic<float> m_published_gain{0.0f};
    // Device id del paquete IVK1 aplicado con éxito (16 bytes + NUL).
    // "" = sin kernel de paquete (o kernels crudos sin procedencia).
    // Solo hilo de CONTROL (ver activeKernelDeviceId()).
    char m_active_kernel_device_id[17]{};

    bool m_h1_identity = true;
    bool m_h2_active = false;
    void releaseStorage() noexcept;
    // Reconstruye la lista dispersa H2 desde m_h2/m_h2_sparse_count
    // (misma lógica que applyKernels; la usa también setSampleRate tras
    // re-muestrear el kernel vivo). Hilo de CONTROL, sin procesos activos.
    // Devuelve false solo si hay coeficientes no nulos y la asignación
    // falla (entonces el llamador reporta AllocFailed).
    bool rebuildH2SparseList() noexcept;
    // h2_kernel == nullptr equivale a H2 = 0 (sólo ruta de paquete).
    // requireSilent=true exige m_dsp_silent (vía normal); =false lo omite
    // (solo replaceKernelPackage cuando probó que no hay bloques fluyendo:
    // sin salida no hay transición que proteger; m_active_processes==0 y
    // el intercambio de m_kernels_ready se siguen exigiendo siempre).
    VolterraLoadStatus applyKernels(const float* h1_kernel, const float* h2_kernel,
                                    uint32_t length, bool requireSilent = true) noexcept;
    // Aplica una vista YA VALIDADA (alineación de h1/h2 + applyKernels).
    // Compartido por loadKernelPackage y replaceKernelPackage.
    VolterraLoadStatus applyPackageView(const VolterraPackageView& view,
                                       bool requireSilent) noexcept;
    ivanna::supreme::SupremeTransitionEnvelope m_transition_env{};
    ivanna::supreme::SupremeStateContinuityManager m_continuity_mgr{};

    // Previene copia
    VolterraH2Symmetric(const VolterraH2Symmetric&) = delete;
    VolterraH2Symmetric& operator=(const VolterraH2Symmetric&) = delete;
};

} // namespace dsp
} // namespace ivanna

#endif // IVANNA_VOLTERRA_H2_SYMMETRIC_HPP
