#pragma once
// Evidencia MEDIDA por procesador (HRTF / RIR / SAF) publicada por omega_effect.
// A diferencia del beacon (que solo dice "un bloque paso"), aqui cada procesador
// reporta contadores y energias medidas en SU propio camino de audio, y los
// coeficientes SAF efectivamente horneados. Un lector externo (scripts/read_processor_evidence.py)
// puede comparar dos lecturas y decidir si cada procesador esta aplicando de verdad.
// Seqlock: seq impar = escritura en curso. publish() es RT-safe (solo stores).
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ivanna {

// 0043 (2026-11-17): la evidencia vive en /data/adb/ivanna_omega/, NO
// en /data/local/tmp (mismo defecto que beacon y bus: el kernel ve el
// archivo como `unlabeled` pese a chcon ivanna_data_file). Hereda
// ivanna_data_file del directorio padre, etiquetado por service.sh.
inline constexpr const char* OMEGA_EFFECT_EVIDENCE_PATH = "/data/adb/ivanna_omega/omega_effect_evidence";
inline constexpr uint32_t OMEGA_EFFECT_EVIDENCE_MAGIC = 0x4F454556u;  // "OEEV"
inline constexpr uint32_t OMEGA_EFFECT_EVIDENCE_VERSION = 3u;
// Tamaño del respaldo mmap (única fuente: lo usan EvidencePublisher::open
// y el precreate del daemon; 0043). El struct cabe dentro (static_assert).
inline constexpr std::size_t OMEGA_EFFECT_EVIDENCE_SIZE = 256;

// D10 (v2.5.522): códigos de volterraKernelDevice (EffectEvidence).
// El id textual vive en el .ivk1; aquí va el código (presupuesto 256 B).
inline constexpr uint32_t kVolterraKernelDeviceNone = 0;
inline constexpr uint32_t kVolterraKernelDeviceMotoG85Pz1d = 1;
inline constexpr uint32_t kVolterraKernelDeviceMotoG85Genezy = 2;
inline constexpr uint32_t kVolterraKernelDeviceOther = 3;

struct alignas(8) EffectEvidence {
    uint32_t magic;
    uint32_t version;
    uint64_t seq;               // seqlock
    uint64_t hrtfCpuBlocks, hrtfDspBlocks, hrtfSafRefreshes, hrtfPoseApplies;
    uint64_t rirLoads, rirRelinks, rirActiveBlocks;
    double   hrtfInEnergy, hrtfOutEnergy;
    double   rirInEnergy, rirOutEnergy;
    float    hrtfAzimuthDeg, hrtfSafBiasDeg, hrtfCurvature, rirWet;
    float    rirBakedEarly, rirBakedDecorrel, rirBakedRt60Delta, rirWetScale;
    uint32_t sampleRate;
    uint32_t hrtfDatasetLoaded; // 1 = HRIR medidas (IHR1/SOFA), 0 = sintesis analitica
    // Route-B acknowledgement is written by omega_effect after consuming the snapshot.
    uint64_t controlGeneration;
    uint32_t hrtfEnabled;
    uint32_t adaptiveEnabled;
    uint64_t adaptiveApplyBlocks; // increments only when Route-B AdaptiveEngineV2 processes a real chunk
    // IVANNA (v2.5.380): evidencia de la fusión en Ruta B (contadores del
    // operador m_omni de IvannaFusionCore). Añadidos AL FINAL, sin tocar el
    // orden ni los offsets de los campos anteriores, y la versión sigue 3:
    // lectores v3 (daemon, script viejo) los ignoran; el script actualizado
    // los lee. NO reordenar ni insertar campos antes de estos.
    uint64_t omniProcessCalls, omniBlocksRendered, omniFramesRendered;
    float    omniAppliedAmount, omniConvergenceR, omniSceneAzimuthDeg, omniDiffuseness;
    uint32_t omniFault;  // 1 = fault latcheado (bypass), 0 = ok
    // D10 (v2.5.522): telemetría del kernel VOLTERRA·Ω del transductor
    // fusionado (Ruta B). 1 = un .ivk1 medido está cargado y es el
    // kernel efectivo (0 = identidad: sin kernel o sin kernel efectivo).
    // device: código del dispositivo del kernel activo (el id es cadena
    // en el .ivk1, pero el presupuesto es 256 B — ver static_assert — y
    // la cadena de 16 B no cabe junto al q SAF: se codifica. 0 = ninguno,
    // 1 = MOTO_G85_PZ1D, 2 = MOTO_G85_GENEZY, 3 = otro id (desconocido;
    // el id exacto queda en el log del efecto al cargar). Añadidos AL
    // FINAL, sin tocar el orden ni los offsets anteriores, y la versión
    // sigue 3 (mismo precedente que los campos omni de la v2.5.380).
    // Total: 212 + 4 + 4 + 28 + 4 = 252 ≤ 256 (4 B libres).
    uint32_t volterraKernelLoaded;  // 1 = kernel efectivo cargado, 0 = no
    uint32_t volterraKernelDevice;  // código (ver kVolterraKernelDevice*)
    // SAF (v2.5.522): read-back del vector latente q[7] APLICADO por el
    // HRTF (no el deseado del snapshot) + validez. 0 = nunca llegó un q
    // válido. Añadidos AL FINAL (misma regla que los campos omni/volterra).
    float    safQ[7];           // vector latente aplicado por el HRTF
    uint32_t safQValid;        // 1 = un q válido llegó y se aplicó
};
static_assert(sizeof(EffectEvidence) <= OMEGA_EFFECT_EVIDENCE_SIZE, "EffectEvidence excede OMEGA_EFFECT_EVIDENCE_SIZE");

class EvidencePublisher {
public:
    // NO-RT.
    bool open(const char* path = OMEGA_EFFECT_EVIDENCE_PATH) noexcept {
        if (map_) return true;
        const int fd = ::open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
        if (fd < 0) return false;
        if (::ftruncate(fd, static_cast<off_t>(OMEGA_EFFECT_EVIDENCE_SIZE)) < 0) { ::close(fd); return false; }
        void* a = ::mmap(nullptr, OMEGA_EFFECT_EVIDENCE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        ::close(fd);
        if (a == MAP_FAILED) return false;
        map_ = static_cast<EffectEvidence*>(a);
        map_->magic = OMEGA_EFFECT_EVIDENCE_MAGIC;
        map_->version = OMEGA_EFFECT_EVIDENCE_VERSION;
        return true;
    }
    bool isOpen() const noexcept { return map_ != nullptr; }
    // RT-safe: sin syscalls ni asignacion.
    void publish(const EffectEvidence& e) noexcept {
        if (!map_) return;
        auto* seq = reinterpret_cast<std::atomic<uint64_t>*>(&map_->seq);
        const uint64_t s = seq->load(std::memory_order_relaxed);
        seq->store(s + 1, std::memory_order_release);
        EffectEvidence tmp = e;
        tmp.magic = OMEGA_EFFECT_EVIDENCE_MAGIC;
        tmp.version = OMEGA_EFFECT_EVIDENCE_VERSION;
        tmp.seq = s + 1;
        const uint64_t keep = tmp.seq;
        *map_ = tmp;
        map_->seq = keep;
        seq->store(s + 2, std::memory_order_release);
    }
private:
    EffectEvidence* map_ = nullptr;
};

// Lector (daemon root / herramientas). Seqlock: reintenta si el escritor esta a medias.
inline bool readEffectEvidence(EffectEvidence& out, const char* path = OMEGA_EFFECT_EVIDENCE_PATH) noexcept {
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    if (::fstat(fd, &st) < 0 || static_cast<size_t>(st.st_size) < sizeof(EffectEvidence)) { ::close(fd); return false; }
    void* a = ::mmap(nullptr, sizeof(EffectEvidence), PROT_READ, MAP_SHARED, fd, 0);
    ::close(fd);
    if (a == MAP_FAILED) return false;
    const auto* m = static_cast<const EffectEvidence*>(a);
    bool ok = false;
    for (int i = 0; i < 20 && !ok; ++i) {
        const uint64_t s1 = reinterpret_cast<const std::atomic<uint64_t>*>(&m->seq)->load(std::memory_order_acquire);
        if (s1 & 1u) continue;
        out = *m;
        const uint64_t s2 = reinterpret_cast<const std::atomic<uint64_t>*>(&m->seq)->load(std::memory_order_acquire);
        ok = (s1 == s2) && out.magic == OMEGA_EFFECT_EVIDENCE_MAGIC && out.version == OMEGA_EFFECT_EVIDENCE_VERSION;
    }
    ::munmap(a, sizeof(EffectEvidence));
    return ok;
}

inline EvidencePublisher& effectEvidence() noexcept {
    static EvidencePublisher p;
    return p;
}

}  // namespace ivanna
