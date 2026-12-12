// SofaHRTFLoader.cpp — v2.5.472 Fase 2 ítem D: Data.IR se lee DE VERDAD.
//
// Lector HDF5 MÍNIMO (sin dependencias externas) para los SOFA del catálogo
// (netCDF4 / HDF5 1.10, superbloque v2) Y para los SOFA del módulo
// (re-codificados por tools/reencode_sofa.py con h5py/libver earliest,
// superbloque v0). Decodificado empíricamente byte a byte contra h5py y
// validado exacto (np.array_equal) en 5 archivos:
//   MIT_KEMAR_normal_pinna.sofa, MIT_KEMAR_large_pinna.sofa,
//   TU-Berlin_QU_KEMAR_anechoic_radius_0.5m.sofa (2 chunks),
//   subject_003.sofa (CIPIC), demo_FreeFieldHRTF_1_IR.sofa (THK KU100).
// Lee Data.IR + SourcePosition + Data.SamplingRate: superbloque v2 ->
// OHDR raíz -> Link Info -> fractal heap + B-tree v2 (nombres) -> OHDR del
// dataset -> dataspace / datatype / filter pipeline / data layout v3 ->
// chunk B-tree v1 -> inflate (libz, vía dlopen) + unshuffle -> ensamblado
// N-d por offset de chunk. El camino v0 es paralelo: superbloque v0 ->
// OHDR raíz v1 -> continuación cruda (SIN firma OCHK) -> mensaje de
// tabla de símbolos 0x11 -> heap local "HEAP" + B-tree v1 (nombres) ->
// OHDR del dataset v1 -> dataspace v1 (dims en +8) / datatype / filter
// pipeline v1 (con nombre por filtro) / data layout v3 -> chunk B-tree v1.
// El datatype puede vivir en un bloque de continuación OCHK (mensaje
// 0x10): Data.IR/SourcePosition/Data.Delay NO lo llevan inline;
// SamplingRate/C/M/N sí. El offset del heap-ID se mide desde la FIRMA del
// bloque FHDB (incluye su cabecera de 21 bytes).
//
// La descompresión usa libz (sistema, NDK) vía dlopen/dlsym — NO hay cambio
// de CMake ni nueva dependencia de link (el ámbito de este ítem no toca
// CMakeLists): si libz no está, el parseo falla y se cae al fallback PCA
// (fail-closed, sin crash). En host se resuelve "libz.so.1" o "libz.so".
//
// Ampliación 2.5.539 (solo lector, fail-closed): (1) el dispatch raíz/dataset
// es por FIRMA del object header, no por versión del superbloque — los SOFA
// de assets (191 HpIR) traen superbloque v0 con OHDR v2 y antes ni se
// intentaba resolver sus enlaces; (2) layout v3 contiguo y compacto además
// del chunked (h5py sin compresión escribe contiguo; un escalar compacto
// vive inline en el mensaje); (3) Data.SamplingRate escalar (ndims=0, la
// forma de la convención SOFA) además de [1]; (4) chunk de borde mayor que
// el resto del dataset se recorta al colocar (HDF5 lo almacena entero).
// La exclusión deliberada de HpIR (SourcePosition de 1 fila para M IR de
// audífono, sin dirección) NO cambia: sigue cayendo al fallback PCA.
//
// Si el parseo falla por cualquier motivo, load() sigue devolviendo true con
// el HRIR RECONSTRUIDO desde la base maestra SOFA-PCA (comportamiento
// histórico, Status::VALID_NOT_PARSED / UNSUPPORTED): el camino de audio
// nunca se queda sin HRIR por un SOFA que no se puede leer.
#include "SofaHRTFLoader.hpp"
#include "spatial/SofaSafRirMasterKnowledge.hpp"
#include "spatial/HrirPoseSelect.hpp"
#include <fstream>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <dlfcn.h>
#include <android/log.h>

#define LOG_TAG "IvannaSofaHRTF"
// SOFA_OFFLINE_CACHE (2026-09-17): evita recargar HDF5 desde emisores
// repetidos (cambio de escala de habitación por UI, re-entry de la app).
// Guardado del último path válido en el daemon/app — solo una lectura
// de disco adicional se intenta si el anterior no es válido os del
// cambio de proveación (subject/angle).
static std::string g_sofa_lastPath;
static bool   g_sofa_lastOk = false;
// Las dos estáticas de arriba se comparten entre instancias e hilos (carga desde la UI y desde
// el servicio): sin exclusión mutua eran una carrera de datos sobre un std::string. NO-RT.
static std::mutex g_sofa_cacheMutex;

// Contadores P1+P4 (ver SofaHRTFLoader::loadCounters): camino usado por
// load() en todas las instancias. Atómicos: load() corre desde UI y
// servicio en hilos distintos.
static std::atomic<std::size_t> g_sofa_loadsMeasured{0};
static std::atomic<std::size_t> g_sofa_loadsReconstructed{0};
static std::atomic<std::size_t> g_sofa_loadsFailed{0};

Ivanna::SofaHRTFLoader::LoadCounters Ivanna::SofaHRTFLoader::loadCounters() noexcept {
    return LoadCounters{g_sofa_loadsMeasured.load(std::memory_order_relaxed),
                        g_sofa_loadsReconstructed.load(std::memory_order_relaxed),
                        g_sofa_loadsFailed.load(std::memory_order_relaxed)};
}

void Ivanna::SofaHRTFLoader::resetLoadCountersForTest() noexcept {
    g_sofa_loadsMeasured.store(0, std::memory_order_relaxed);
    g_sofa_loadsReconstructed.store(0, std::memory_order_relaxed);
    g_sofa_loadsFailed.store(0, std::memory_order_relaxed);
}
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace Ivanna {
namespace {

// ── Lectores little-endian con chequeo de límites ────────────────────────────
bool rd16(const unsigned char* d, size_t n, size_t off, uint16_t& v) noexcept {
    if (off + 2 > n) return false;
    v = static_cast<uint16_t>(d[off] | (static_cast<uint16_t>(d[off + 1]) << 8));
    return true;
}
bool rd32(const unsigned char* d, size_t n, size_t off, uint32_t& v) noexcept {
    if (off + 4 > n) return false;
    v = static_cast<uint32_t>(d[off]) | (static_cast<uint32_t>(d[off + 1]) << 8) |
        (static_cast<uint32_t>(d[off + 2]) << 16) |
        (static_cast<uint32_t>(d[off + 3]) << 24);
    return true;
}
bool rd64(const unsigned char* d, size_t n, size_t off, uint64_t& v) noexcept {
    if (off + 8 > n) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) v |= (static_cast<uint64_t>(d[off + i]) << (8 * i));
    return true;
}

// Lee un entero de tamaño offsz (4 u 8, el "size of offsets" del
// superbloque HDF5). Los SOFA v0 del módulo usan 8; se admite 4 por
// generalidad (fail-closed si es otro valor).
bool rdOff(const unsigned char* d, size_t n, size_t off, size_t offsz,
           uint64_t& v) noexcept {
    if (offsz == 8) return rd64(d, n, off, v);
    if (offsz == 4) {
        uint32_t w = 0;
        if (!rd32(d, n, off, w)) return false;
        v = w;
        return true;
    }
    return false;
}

// ── libz vía dlopen (sin dependencia de link) ───────────────────────────────
// int uncompress(unsigned char* dest, unsigned long* destLen,
//                const unsigned char* src, unsigned long srcLen); -> 0 = Z_OK.
using UncompressFn = int (*)(unsigned char*, unsigned long*, const unsigned char*,
                             unsigned long);
UncompressFn getUncompress() noexcept {
    static UncompressFn fn = []() -> UncompressFn {
        void* h = dlopen("libz.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!h) h = dlopen("libz.so", RTLD_NOW | RTLD_LOCAL);
        if (!h) return nullptr;
        return reinterpret_cast<UncompressFn>(dlsym(h, "uncompress"));
    }();
    return fn;
}

// Deshace el filtro shuffle (HDF5): el stream es [byte0 de todos los
// elementos][byte1 de todos]...; el elemento i, byte k, vive en k*n+i.
void unshuffle(std::vector<unsigned char>& buf, size_t elemSize) {
    const size_t n = buf.size() / elemSize;
    if (n == 0 || elemSize <= 1) return;
    std::vector<unsigned char> tmp(buf.size());
    for (size_t k = 0; k < elemSize; ++k)
        for (size_t i = 0; i < n; ++i)
            tmp[i * elemSize + k] = buf[k * n + i];
    buf.swap(tmp);
}

// ── Mensajes de object header ───────────────────────────────────────────────
struct Msg {
    uint8_t type = 0;
    size_t bodyOff = 0;  // offset en el archivo
    size_t bodyLen = 0;
};

bool walkMessages(const std::vector<unsigned char>& d, size_t pos, size_t end,
                  size_t cord, std::vector<Msg>& out, int depth) {
    if (depth > 8) return false;  // continuaciones anidadas: corrupt loop guard
    const size_t n = d.size();
    const unsigned char* p = d.data();
    while (pos + 4 + cord <= end) {
        const uint8_t type = p[pos];
        uint16_t size = 0;
        if (!rd16(p, n, pos + 1, size)) return false;
        if (type == 0) {  // NIL: relleno, se salta (NO es fin de mensajes)
            pos += 4 + cord + size;
            continue;
        }
        if (pos + 4 + cord + size > end) break;  // checksum/cola del bloque
        const size_t bodyOff = pos + 4 + cord;
        out.push_back(Msg{type, bodyOff, size});
        if (type == 0x10) {  // continuación de object header -> bloque OCHK
            uint64_t ca = 0, cs = 0;
            if (size < 16 || !rd64(p, n, bodyOff, ca) || !rd64(p, n, bodyOff + 8, cs))
                return false;
            if (ca + 4 > n || cs > n || ca + 4 + (size_t)cs > n) return false;
            if (std::memcmp(p + ca, "OCHK", 4) != 0) return false;
            // En el OCHK los mensajes empiezan tras la firma (4 B), con la
            // misma regla de creation-order del OHDR padre.
            if (!walkMessages(d, (size_t)ca + 4, (size_t)ca + 4 + (size_t)cs, cord, out,
                              depth + 1))
                return false;
        }
        pos += 4 + cord + size;
    }
    return true;
}

bool readOhdrMessages(const std::vector<unsigned char>& d, size_t ohdr,
                      std::vector<Msg>& out) {
    const size_t n = d.size();
    if (ohdr + 8 > n || std::memcmp(d.data() + ohdr, "OHDR", 4) != 0) return false;
    if (d[ohdr + 4] != 2) return false;  // object header v2
    const uint8_t flags = d[ohdr + 5];
    const size_t w = size_t(1) << (flags & 3);
    if (w > 8 || ohdr + 6 + w > n) return false;
    size_t msize = 0;
    for (size_t i = 0; i < w; ++i) msize |= (size_t)d[ohdr + 6 + i] << (8 * i);
    const size_t cord = (flags & 0x04) ? 2 : 0;
    const size_t start = ohdr + 6 + w;
    // msize no puede superar el archivo (evita el wrap de start+msize).
    if (msize > n || start > n || start + msize > n) return false;
    return walkMessages(d, start, start + msize, cord, out, 0);
}

const Msg* findMsg(const std::vector<Msg>& msgs, uint8_t type) noexcept {
    for (const Msg& m : msgs)
        if (m.type == type) return &m;
    return nullptr;
}

// ── Resolución de enlaces del grupo raíz ────────────────────────────────────
struct Link {
    std::string name;
    size_t ohdr = 0;
};

// ── Object header v1 (superbloque HDF5 v0, SOFA del módulo) ────────────────
// Prefijo de 16 B: versión(1) reservado(1) nº mensajes(u16) refcount(u32)
// tamaño(u32) relleno(4). Mensajes de 8 B de cabecera: tipo(u16)
// tamaño(u16) flags(1) reservado(3) + cuerpo. La continuación (tipo
// 0x10) lleva (dirección u64, tamaño u64) y apunta a un flujo CRUDO de
// mensajes (SIN firma OCHK: h5py/netCDF4 no la escriben en v0 —
// verificado byte a byte en MIT_KEMAR_normal_pinna.sofa: el bloque de
// continuación en 800 no trae OCHK y los mensajes de atributo parsean
// limpios). El mensaje de tabla de símbolos es el tipo 0x11 (NO 0x10:
// en estos archivos 0x10 = continuación y 0x11 = tabla de símbolos con
// (B-tree, heap) — verificado contra h5py: B-tree en 136, heap en 680).
bool walkMessagesV1Stream(const std::vector<unsigned char>& d, size_t pos,
                          size_t end, std::vector<Msg>& out, int depth) {
    if (depth > 8) return false;
    const size_t n = d.size();
    const unsigned char* p = d.data();
    while (pos + 8 <= end) {
        uint16_t type = 0, size = 0;
        if (!rd16(p, n, pos, type) || !rd16(p, n, pos + 2, size)) return false;
        if (type == 0) {  // NIL: relleno, se salta
            pos += 8 + size;
            continue;
        }
        if (pos + 8 + size > end) break;  // cola del bloque
        const size_t bodyOff = pos + 8;
        out.push_back(Msg{static_cast<uint8_t>(type), bodyOff, size});
        if (type == 0x10) {  // continuación -> flujo crudo de mensajes
            uint64_t ca = 0, cs = 0;
            if (size < 16 || !rd64(p, n, bodyOff, ca) ||
                !rd64(p, n, bodyOff + 8, cs))
                return false;
            if (ca + (size_t)cs > n || cs > n) return false;
            if (!walkMessagesV1Stream(d, (size_t)ca, (size_t)ca + (size_t)cs,
                                      out, depth + 1))
                return false;
        }
        pos += 8 + size;
    }
    return true;
}

bool readOhdrMessagesV1(const std::vector<unsigned char>& d, size_t ohdr,
                        std::vector<Msg>& out) {
    const size_t n = d.size();
    if (ohdr + 16 > n) return false;
    if (d[ohdr] != 1) return false;  // object header v1
    uint16_t nmsg = 0;
    uint32_t hdrsize = 0;
    if (!rd16(d.data(), n, ohdr + 2, nmsg) ||
        !rd32(d.data(), n, ohdr + 8, hdrsize))
        return false;
    const size_t start = ohdr + 16;
    if (hdrsize > n || start > n || start + hdrsize > n) return false;
    // nmsg es una cota superior (incluye los de continuación); el bucle
    // termina al agotar el bloque. Se parsea el bloque entero y luego se
    // siguen las continuaciones que aparezcan.
    std::vector<Msg> first;
    if (!walkMessagesV1Stream(d, start, start + hdrsize, first, 0))
        return false;
    // walkMessagesV1Stream ya siguió las continuaciones; out = todo.
    out = std::move(first);
    (void)nmsg;
    return true;
}

// ── Resolución de enlaces del grupo raíz (superbloque v0) ──────────────────
// Símbolo 0x11 -> (B-tree v1, heap local). Heap "HEAP" (h5py/netCDF4;
// se acepta "FRHP" por generalidad): firma(4) + 4 B + tamaño del
// segmento(8) + cabeza de lista libre(8) + dirección del segmento(8).
// B-tree v1: "TREE" tipo(1) nivel(1) usados(u16) hermanos(2×offsz) y
// luego (clave, hijo) intercalados: hijo[i] = palabra[2i+1], hijo final
// = palabra[2·usados]. Los slots sin usar pueden traer punteros rancios
// (verificado: 4º hijo 208 en MIT KEMAR): cada hijo se valida por firma
// ("SNOD" en hoja, "TREE" en interno) y el inválido se salta.
bool resolveRootLinksV0(const std::vector<unsigned char>& d, size_t rootAddr,
                        size_t offsz, std::vector<Link>& out) {
    const size_t n = d.size();
    const unsigned char* p = d.data();
    std::vector<Msg> root;
    if (!readOhdrMessagesV1(d, rootAddr, root)) return false;
    const Msg* st = findMsg(root, 0x11);  // Symbol Table
    if (!st || st->bodyLen < 16) return false;
    uint64_t btree = 0, heap = 0;
    if (!rdOff(p, n, st->bodyOff, offsz, btree) ||
        !rdOff(p, n, st->bodyOff + offsz, offsz, heap))
        return false;
    // Heap local: firma + segmento de datos.
    if (heap + 8 + 2 * offsz > n) return false;
    if (std::memcmp(p + heap, "HEAP", 4) != 0 &&
        std::memcmp(p + heap, "FRHP", 4) != 0)
        return false;
    uint64_t heapData = 0, heapSize = 0;
    if (!rdOff(p, n, heap + 8, offsz, heapSize) ||
        !rdOff(p, n, heap + 8 + 2 * offsz, offsz, heapData))
        return false;
    if (heapData + heapSize > n || heapSize == 0) return false;
    // B-tree v1 (recursivo por nivel; los grupos SOFA son planos, nivel 0).
    struct Frame {
        size_t addr;
        int depth;
    };
    std::vector<Frame> stack;
    stack.push_back(Frame{static_cast<size_t>(btree), 0});
    std::vector<size_t> snods;
    while (!stack.empty()) {
        const Frame fr = stack.back();
        stack.pop_back();
        if (fr.depth > 8) return false;
        const size_t addr = fr.addr;
        if (addr + 8 + 2 * offsz > n ||
            std::memcmp(p + addr, "TREE", 4) != 0)
            return false;
        const int level = p[addr + 5];
        uint16_t nused = 0;
        if (!rd16(p, n, addr + 6, nused)) return false;
        if (nused == 0 || nused > 100000) return false;
        const size_t hdr = 8 + 2 * offsz;
        const size_t nwords = 2 * static_cast<size_t>(nused) + 1;
        if (addr + hdr + nwords * offsz > n) return false;
        std::vector<uint64_t> words(nwords, 0);
        for (size_t i = 0; i < nwords; ++i)
            if (!rdOff(p, n, addr + hdr + i * offsz, offsz, words[i]))
                return false;
        // Hijos: palabra[2i+1] (i < usados) + palabra[2·usados].
        for (size_t i = 0; i <= nused; ++i) {
            const size_t child = static_cast<size_t>(
                i < nused ? words[2 * i + 1] : words[2 * nused]);
            if (level == 0) {
                if (child + 8 <= n && std::memcmp(p + child, "SNOD", 4) == 0)
                    snods.push_back(child);
            } else {
                if (child + 8 <= n && std::memcmp(p + child, "TREE", 4) == 0)
                    stack.push_back(Frame{child, fr.depth + 1});
            }
        }
    }
    if (snods.empty()) return false;
    const size_t entrySize = 2 * offsz + 24;
    for (size_t s : snods) {
        uint16_t nent = 0;
        if (!rd16(p, n, s + 6, nent)) return false;
        if (nent == 0 || nent > 100000) return false;
        for (uint16_t i = 0; i < nent; ++i) {
            const size_t ep = s + 8 + static_cast<size_t>(i) * entrySize;
            if (ep + entrySize > n) return false;
            uint64_t nameOff = 0, ohdr = 0;
            if (!rdOff(p, n, ep, offsz, nameOff) ||
                !rdOff(p, n, ep + offsz, offsz, ohdr))
                return false;
            if (nameOff >= heapSize) return false;
            const size_t np = static_cast<size_t>(heapData + nameOff);
            const unsigned char* nul = static_cast<const unsigned char*>(
                std::memchr(p + np, '\0', static_cast<size_t>(heapSize - nameOff)));
            if (!nul) return false;
            const size_t namelen = static_cast<size_t>(nul - (p + np));
            if (namelen == 0 || namelen > 256) return false;
            if (ohdr + 1 > n || p[ohdr] != 1) return false;  // OHDR v1
            out.push_back(Link{std::string(reinterpret_cast<const char*>(p + np),
                                           namelen),
                               static_cast<size_t>(ohdr)});
        }
    }
    return !out.empty();
}

// (resolveRootLinksV0 vive más arriba, junto a readOhdrMessagesV1.)

bool resolveRootLinks(const std::vector<unsigned char>& d, size_t rootAddr,
                      std::vector<Link>& out) {
    const size_t n = d.size();
    const unsigned char* p = d.data();
    std::vector<Msg> root;
    if (!readOhdrMessages(d, rootAddr, root)) return false;
    const Msg* li = findMsg(root, 0x02);  // Link Info
    if (!li || li->bodyLen < 34) return false;
    uint64_t heap = 0, btree = 0;
    if (!rd64(p, n, li->bodyOff + 10, heap) || !rd64(p, n, li->bodyOff + 18, btree))
        return false;
    // B-tree v2 (índice de nombres de enlace)
    if (btree + 38 > n || std::memcmp(p + btree, "BTHD", 4) != 0) return false;
    uint16_t recSize = 0, rootNRec = 0;
    uint64_t rootNode = 0;
    if (!rd16(p, n, (size_t)btree + 10, recSize) ||
        !rd64(p, n, (size_t)btree + 16, rootNode) ||
        !rd16(p, n, (size_t)btree + 24, rootNRec))
        return false;
    if (recSize != 11 || rootNRec == 0 || rootNRec > 100000) return false;
    if (rootNode + 6 > n || std::memcmp(p + rootNode, "BTLF", 4) != 0) return false;
    // Bloques FHDB del fractal heap (el offset del heap-ID se mide desde la
    // FIRMA del bloque, no desde sus datos: incluye la cabecera de 21 B).
    struct Block {
        uint64_t blkOff = 0;
        size_t start = 0;
    };
    std::vector<Block> blocks;
    for (size_t i = 0; i + 21 <= n;) {
        const unsigned char* f =
            static_cast<const unsigned char*>(std::memchr(p + i, 'F', n - i));
        if (!f) break;
        const size_t at = static_cast<size_t>(f - p);
        if (at + 21 > n) break;
        if (std::memcmp(p + at, "FHDB", 4) == 0) {
            uint64_t ha = 0;
            if (rd64(p, n, at + 5, ha) && ha == heap) {
                uint32_t bo = 0;
                if (rd32(p, n, at + 13, bo)) blocks.push_back(Block{bo, at});
            }
        }
        i = at + 1;
    }
    if (blocks.empty()) return false;
    for (uint16_t r = 0; r < rootNRec; ++r) {
        const size_t rp = (size_t)rootNode + 6 + (size_t)r * recSize;
        if (rp + recSize > n) return false;
        // Registro = hash (4 B) + heap ID (7 B): offset = LE16 en heapID[1:3],
        // longitud = heapID[5]. Validado 16/16 en MIT KEMAR.
        uint16_t off = 0;
        if (!rd16(p, n, rp + 5, off)) return false;
        const uint8_t len = p[rp + 9];
        const Block* blk = nullptr;
        for (const Block& b : blocks)
            if (b.blkOff <= off && (!blk || b.blkOff > blk->blkOff)) blk = &b;
        if (!blk) return false;
        const size_t pos = blk->start + (size_t)(off - blk->blkOff);
        if (pos + len > n) return false;
        if (p[pos] != 1) return false;  // link message v1
        const uint8_t flags = p[pos + 1];
        size_t q = pos + 2;
        if (flags & 0x04) q += 8;  // creation order (bit 2, no bit 3)
        if (flags & 0x02) q += 1;  // link type
        uint16_t namelen = 0;
        if (flags & 0x01) {
            if (!rd16(p, n, q, namelen)) return false;
            q += 2;
        } else {
            if (q >= n) return false;
            namelen = p[q];
            q += 1;
        }
        if (q + namelen + 8 > pos + len) return false;
        uint64_t ohdr = 0;
        if (!rd64(p, n, q + namelen, ohdr)) return false;
        if (ohdr + 4 > n || std::memcmp(p + ohdr, "OHDR", 4) != 0) return false;
        out.push_back(Link{std::string(reinterpret_cast<const char*>(p + q), namelen),
                           (size_t)ohdr});
    }
    return !out.empty();
}

// ── Dataset ─────────────────────────────────────────────────────────────────
struct Dataset {
    std::vector<uint64_t> dims;
    int dtypeClass = -1;      // 1 = float
    size_t elemSize = 0;      // 4 o 8
    bool hasDeflate = false;  // filtro 1
    bool hasShuffle = false;  // filtro 2
    std::vector<uint64_t> chunkDims;
    struct Chunk {
        uint64_t csize = 0;  // tamaño comprimido en archivo
        uint64_t addr = 0;
        std::vector<uint64_t> offset;  // posición del chunk en el dataset
    };
    std::vector<Chunk> chunks;
    // Layout v3: 2=chunked (arriba), 1=contiguo (addr+size en archivo),
    // 0=compacto (datos inline tras la cabecera del mensaje).
    enum class Layout { Chunked, Contiguous, Compact };
    Layout layout = Layout::Chunked;
    uint64_t dataAddr = 0;   // contiguo: offset en archivo
    uint64_t dataSize = 0;   // contiguo/compacto: bytes de datos
    size_t compactOff = 0;   // compacto: offset de los datos inline
};

// Núcleo común de readDatasetMeta (v2) y readDatasetMetaV0 (v1): los
// mensajes ya están parseados; solo cambia el origen (OHDR v2 vs v1).
// Las versiones SE DISPATCHAN por mensaje, no por origen:
//  - dataspace v1: dims en +8 (reservado de 4 B); v2/v3: dims en +4.
//  - filtro v1: cabecera de 8 B (ver, nº, reservado 2+4) y por filtro
//    ID(2) nameLen(2) flags(2) nc(2) nombre(nameLen, múltiplo de 8)
//    clientData(nc×4) + relleno(4 si nc impar). v2: cabecera de 2 B y
//    por filtro ID(2) nc(2) flags(2) clientData(nc×4).
//  - layout v3 chunked + B-tree v1 de chunks: idéntico en v0 y v2.
bool readDatasetMetaFromMsgs(const std::vector<unsigned char>& d,
                             const std::vector<Msg>& msgs, Dataset& ds,
                             bool& unsupported) {
    const size_t n = d.size();
    const unsigned char* p = d.data();
    const Msg* dsp = findMsg(msgs, 0x01);  // dataspace
    const Msg* dt = findMsg(msgs, 0x03);   // datatype (puede faltar: ver abajo)
    const Msg* flt = findMsg(msgs, 0x0b);  // filter pipeline
    const Msg* lay = findMsg(msgs, 0x08);  // data layout
    if (!dsp || !lay) return false;
    // Dataspace: ver, ndims, flags, reservado, [reservado 4 B solo en
    // v1], dims (ndims x u64).
    if (dsp->bodyLen < 4) return false;
    const uint8_t ver = p[dsp->bodyOff];
    if (ver != 1 && ver != 2 && ver != 3) return false;
    const int ndims = p[dsp->bodyOff + 1];
    if (ndims < 0 || ndims > 8) return false;  // 0 = escalar (SamplingRate)
    const size_t dimsOff = (ver == 1) ? 8 : 4;
    if (dsp->bodyLen < dimsOff + (size_t)ndims * 8) return false;
    ds.dims.clear();
    uint64_t total = 1;
    for (int i = 0; i < ndims; ++i) {
        uint64_t v = 0;
        if (!rd64(p, n, dsp->bodyOff + dimsOff + (size_t)i * 8, v)) return false;
        if (v == 0 || v > 1000000) return false;
        if (total > (uint64_t(1) << 31) / v) return false;
        total *= v;
        ds.dims.push_back(v);
    }
    // Filtros: v1 con nombre por filtro, v2 compacto (ver arriba).
    if (flt) {
        if (flt->bodyLen < 2) return false;
        const uint8_t fver = p[flt->bodyOff];
        if (fver != 1 && fver != 2) return false;
        const int nf = p[flt->bodyOff + 1];
        if (nf < 0 || nf > 8) return false;
        size_t q = flt->bodyOff + (fver == 1 ? 8 : 2);
        for (int i = 0; i < nf; ++i) {
            if (fver == 1) {
                if (q + 8 > flt->bodyOff + flt->bodyLen) return false;
                uint16_t fid = 0, nlen = 0, nc = 0;
                if (!rd16(p, n, q, fid) || !rd16(p, n, q + 2, nlen) ||
                    !rd16(p, n, q + 6, nc))
                    return false;
                q += 8;
                if (nlen % 8 != 0) return false;  // nombre: múltiplo de 8
                if (q + nlen + (size_t)nc * 4 + (nc % 2 ? 4 : 0) >
                    flt->bodyOff + flt->bodyLen)
                    return false;
                if (fid == 1)
                    ds.hasDeflate = true;
                else if (fid == 2)
                    ds.hasShuffle = true;
                else
                    return false;  // filtro desconocido: fail-closed
                q += nlen + (size_t)nc * 4 + (nc % 2 ? 4 : 0);
            } else {
                if (q + 6 > flt->bodyOff + flt->bodyLen) return false;
                uint16_t fid = 0, nc = 0;
                if (!rd16(p, n, q, fid) || !rd16(p, n, q + 2, nc)) return false;
                q += 6;
                if (q + (size_t)nc * 4 > flt->bodyOff + flt->bodyLen) return false;
                if (fid == 1)
                    ds.hasDeflate = true;
                else if (fid == 2)
                    ds.hasShuffle = true;
                else
                    return false;  // filtro desconocido: fail-closed
                q += (size_t)nc * 4;
            }
        }
    }
    // Layout v3: ver=3, class 0=compacto / 1=contiguo / 2=chunked.
    // Chunked: ndims(1), idx B-tree (8), chunk dims (ndims x u32), tamaño
    // de elemento (u32). Contiguo: dirección(8) + tamaño(8) (offsz/lensz 8,
    // como el resto del lector). Compacto: tamaño(u16) + datos inline.
    // Layout v4 u otra clase: UNSUPPORTED (fail-closed, fallback PCA).
    if (lay->bodyLen < 2) return false;
    const uint8_t layVer = p[lay->bodyOff];
    const uint8_t layClass = p[lay->bodyOff + 1];
    if (layVer != 3 || layClass > 2) {
        unsupported = true;
        return false;
    }
    uint64_t idxAddr = 0;
    if (layClass == 2) {
        if (ndims < 1) return false;  // un escalar no va chunked
        if (lay->bodyLen < 11 + (size_t)ndims * 4 + 4) return false;
        ds.layout = Dataset::Layout::Chunked;
        if (!rd64(p, n, lay->bodyOff + 3, idxAddr)) return false;
        ds.chunkDims.clear();
        for (int i = 0; i < ndims; ++i) {
            uint32_t v = 0;
            if (!rd32(p, n, lay->bodyOff + 11 + (size_t)i * 4, v)) return false;
            if (v == 0 || v > 1000000) return false;
            ds.chunkDims.push_back(v);
        }
        uint32_t elem = 0;
        if (!rd32(p, n, lay->bodyOff + 11 + (size_t)ndims * 4, elem)) return false;
        if (elem != 4 && elem != 8) return false;
        ds.elemSize = elem;
    } else if (layClass == 1) {
        if (lay->bodyLen < 18) return false;
        ds.layout = Dataset::Layout::Contiguous;
        if (!rd64(p, n, lay->bodyOff + 2, ds.dataAddr) ||
            !rd64(p, n, lay->bodyOff + 10, ds.dataSize))
            return false;
        if (ds.dataSize == 0 || ds.dataAddr > n || ds.dataSize > n - ds.dataAddr)
            return false;
    } else {
        if (lay->bodyLen < 4) return false;
        uint16_t csize = 0;
        if (!rd16(p, n, lay->bodyOff + 2, csize)) return false;
        if (csize == 0 || lay->bodyLen < 4 + (size_t)csize) return false;
        ds.layout = Dataset::Layout::Compact;
        ds.dataSize = csize;
        ds.compactOff = lay->bodyOff + 4;
    }
    // Los filtros solo existen en layout chunked; declararlos en contiguo/
    // compacto es estructura inesperada: fail-closed, no se ignora.
    if (ds.layout != Dataset::Layout::Chunked &&
        (ds.hasDeflate || ds.hasShuffle))
        return false;
    // Datatype: class = body[0]>>4, tamaño = u32 en body+4. Si el mensaje no
    // está (Data.IR, SourcePosition, Data.Delay lo llevan en la continuación
    // OCHK; si ni ahí está, se infiere del tamaño de elemento del layout).
    if (dt) {
        if (dt->bodyLen < 8) return false;
        ds.dtypeClass = p[dt->bodyOff] >> 4;
        uint32_t sz = 0;
        if (!rd32(p, n, dt->bodyOff + 4, sz)) return false;
        if (ds.dtypeClass != 1 || (sz != 4 && sz != 8)) {
            unsupported = true;
            return false;
        }
        if (ds.layout == Dataset::Layout::Chunked) {
            if (sz != ds.elemSize) return false;  // datatype y layout no concuerdan
        } else {
            ds.elemSize = sz;
            if (ds.dataSize != total * ds.elemSize) return false;
        }
    } else {
        ds.dtypeClass = 1;
        if (ds.layout != Dataset::Layout::Chunked) {
            // Sin datatype, el tamaño de elemento solo se infiere si la
            // división es exacta y da 4 u 8 (float32/float64): si no, no
            // hay forma honesta de saberlo y se rechaza.
            if (total == 0 || ds.dataSize % total != 0) return false;
            const uint64_t inferred = ds.dataSize / total;
            if (inferred != 4 && inferred != 8) return false;
            ds.elemSize = static_cast<size_t>(inferred);
        }
    }
    if (ds.layout != Dataset::Layout::Chunked) return true;  // sin B-tree
    // Chunk B-tree v1: cabecera 24 B, registros de 24+8*ndims B:
    // [tamaño comprimido(8)][offset del chunk ((ndims+1) x u64)][dirección(8)].
    // Validado en MIT (1 chunk) y TU-Berlin (2 chunks: rec1 offset (0,1,0),
    // dirección = fin del chunk0, tamaño 5237307).
    if (idxAddr + 24 > n || std::memcmp(p + idxAddr, "TREE", 4) != 0) return false;
    uint16_t nused = 0;
    if (!rd16(p, n, (size_t)idxAddr + 6, nused)) return false;
    if (nused == 0 || nused > 1000000) return false;
    const size_t stride = 24 + (size_t)ndims * 8;
    ds.chunks.clear();
    for (uint16_t i = 0; i < nused; ++i) {
        const size_t rp = (size_t)idxAddr + 24 + (size_t)i * stride;
        if (rp + stride > n) return false;
        Dataset::Chunk c;
        if (!rd64(p, n, rp, c.csize)) return false;
        c.offset.clear();
        for (int j = 0; j < ndims; ++j) {
            uint64_t v = 0;
            if (!rd64(p, n, rp + 8 + (size_t)j * 8, v)) return false;
            c.offset.push_back(v);
        }
        if (!rd64(p, n, rp + 8 + (size_t)(ndims + 1) * 8, c.addr)) return false;
        if (c.csize == 0 || c.addr + c.csize > n) return false;
        for (int j = 0; j < ndims; ++j)
            // El chunk de borde puede sobresalir del dataset (HDF5 lo
            // almacena entero); placeChunk recorta. Lo que no vale es un
            // offset fuera del dataset.
            if (c.offset[j] >= ds.dims[j]) return false;
        ds.chunks.push_back(std::move(c));
    }
    return true;
}

// Dispatch por firma del object header del dataset, NO por versión del
// superbloque: hay SOFA con superbloque v0 y OHDR v2 (assets HpIR) y al
// revés no se ha visto, pero la firma manda en ambos casos.
bool readDatasetMeta(const std::vector<unsigned char>& d,
                     const std::vector<Link>& links, const char* name,
                     Dataset& ds, bool& unsupported) {
    size_t ohdr = 0;
    bool found = false;
    for (const Link& l : links)
        if (l.name == name) {
            ohdr = l.ohdr;
            found = true;
            break;
        }
    if (!found) return false;
    std::vector<Msg> msgs;
    const bool ohdrV2 = ohdr + 4 <= d.size() &&
                        std::memcmp(d.data() + ohdr, "OHDR", 4) == 0;
    if (ohdrV2) {
        if (!readOhdrMessages(d, ohdr, msgs)) return false;
    } else {
        if (!readOhdrMessagesV1(d, ohdr, msgs)) return false;
    }
    return readDatasetMetaFromMsgs(d, msgs, ds, unsupported);
}

// Coloca un chunk (elementos en orden C) en su offset del dataset destino.
template <typename T>
bool placeChunk(const T* src, const std::vector<uint64_t>& chunkDims,
                const std::vector<uint64_t>& offset,
                const std::vector<uint64_t>& dims, std::vector<float>& out) {
    const size_t nd = dims.size();
    std::vector<uint64_t> ostr(nd, 1);
    for (size_t i = nd - 1; i-- > 0;) ostr[i] = ostr[i + 1] * dims[i + 1];
    size_t total = 1;
    for (uint64_t v : chunkDims) total *= (size_t)v;
    std::vector<uint64_t> idx(nd, 0);
    for (size_t flat = 0; flat < total; ++flat) {
        size_t oi = 0;
        bool inside = true;  // chunk de borde: la parte fuera se descarta
        for (size_t i = 0; i < nd; ++i) {
            if (offset[i] + idx[i] >= dims[i]) inside = false;
            oi += (size_t)(offset[i] + idx[i]) * (size_t)ostr[i];
        }
        if (inside) {
            if (oi >= out.size()) return false;
            out[oi] = static_cast<float>(src[flat]);
        }
        for (size_t i = nd; i-- > 0;) {
            if (++idx[i] < chunkDims[i]) break;
            idx[i] = 0;
        }
    }
    return true;
}

bool readDatasetData(const std::vector<unsigned char>& d, const Dataset& ds,
                     std::vector<float>& out) {
    const size_t n = d.size();
    uint64_t total = 1;
    for (uint64_t v : ds.dims) total *= v;
    out.assign((size_t)total, 0.0f);
    if (ds.layout != Dataset::Layout::Chunked) {
        // Contiguo/compacto: bloque único en orden C, sin filtros (ya
        // rechazados en la meta). Tamaño exacto validado en la meta.
        const size_t srcOff = ds.layout == Dataset::Layout::Contiguous
                                  ? static_cast<size_t>(ds.dataAddr)
                                  : ds.compactOff;
        if (ds.dataSize != total * ds.elemSize || srcOff + ds.dataSize > n)
            return false;
        std::vector<unsigned char> buf(d.begin() + (ptrdiff_t)srcOff,
                                       d.begin() + (ptrdiff_t)(srcOff + ds.dataSize));
        if (ds.elemSize == 8) {
            const auto* src = reinterpret_cast<const double*>(buf.data());
            for (size_t i = 0; i < out.size(); ++i)
                out[i] = static_cast<float>(src[i]);
        } else if (ds.elemSize == 4) {
            const auto* src = reinterpret_cast<const float*>(buf.data());
            for (size_t i = 0; i < out.size(); ++i) out[i] = src[i];
        } else {
            return false;
        }
        for (float v : out)
            if (!std::isfinite(v)) return false;
        return true;
    }
    uint64_t chunkElems = 1;
    for (uint64_t v : ds.chunkDims) chunkElems *= v;
    const size_t chunkBytes = (size_t)chunkElems * ds.elemSize;
    UncompressFn uncompress = ds.hasDeflate ? getUncompress() : nullptr;
    if (ds.hasDeflate && !uncompress) return false;  // sin libz: fail-closed
    std::vector<unsigned char> buf;
    for (const Dataset::Chunk& c : ds.chunks) {
        buf.assign(d.begin() + (ptrdiff_t)c.addr,
                   d.begin() + (ptrdiff_t)(c.addr + c.csize));
        if (ds.hasDeflate) {
            std::vector<unsigned char> inflated(chunkBytes);
            unsigned long destLen = (unsigned long)chunkBytes;
            const int rc = uncompress(inflated.data(), &destLen, buf.data(),
                                      (unsigned long)buf.size());
            if (rc != 0 || destLen != chunkBytes) return false;
            buf.swap(inflated);
        } else if (buf.size() != chunkBytes) {
            return false;
        }
        if (ds.hasShuffle) unshuffle(buf, ds.elemSize);
        // buf viene de std::vector (operator new: alineado a max_align_t,
        // >= 8 B), así que el reinterpret a float/double está alineado.
        if (ds.elemSize == 8) {
            const auto* src = reinterpret_cast<const double*>(buf.data());
            if (!placeChunk<double>(src, ds.chunkDims, c.offset, ds.dims, out))
                return false;
        } else {
            const auto* src = reinterpret_cast<const float*>(buf.data());
            if (!placeChunk<float>(src, ds.chunkDims, c.offset, ds.dims, out))
                return false;
        }
    }
    for (float v : out)
        if (!std::isfinite(v)) return false;
    return true;
}

} // namespace

bool SofaHRTFLoader::loadCached(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_sofa_cacheMutex);
    // La caché (ruta + ok) es GLOBAL pero m_hrtf es de ESTA instancia: un acierto solo vale si
    // esta instancia ya tiene el HRIR de esa ruta. Antes devolvía true con m_hrtf vacío.
    if (g_sofa_lastOk && path == g_sofa_lastPath &&
        (isMeasured() || isReconstructedFromMasterBasis()) &&
        !m_hrtf.left.empty() && m_hrtf.left.size() == m_hrtf.right.size()) {
        return true; // caché caliente
    }
    const bool ok = load(path);
    g_sofa_lastOk = ok;
    if (ok) g_sofa_lastPath = path; else g_sofa_lastPath.clear();
    return ok;
}

bool SofaHRTFLoader::parseMeasured(const std::vector<unsigned char>& file,
                                   bool& unsupported) {
    unsupported = false;
    const size_t n = file.size();
    const unsigned char* p = file.data();
    // Superbloque HDF5: firma (8 B) + versión en p[8]. v2 = camino
    // existente (object headers v2, heap fractal). v0 = SOFA del módulo
    // (re-codificados por tools/reencode_sofa.py con h5py/libver earliest):
    // object headers v1 + heap local "HEAP" + B-tree v1. v1/v3 fuera de
    // alcance: UNSUPPORTED, no un fallo de parseo.
    if (n < 48 || (p[8] != 2 && p[8] != 0)) {
        unsupported = true;
        return false;
    }
    std::vector<Link> links;
    // Raíz: la dirección sale del superbloque (v0: entrada de tabla de
    // símbolos; v2: campo fijo), pero CÓMO se resuelven los enlaces lo
    // decide la firma del object header raíz. Superbloque v0 + OHDR v2
    // (191 SOFA de assets) antes caía al camino v1 y fallaba en la raíz.
    uint64_t root = 0;
    size_t offsz = 8;
    if (p[8] == 0) {
        offsz = p[13];
        if (offsz != 4 && offsz != 8) {
            unsupported = true;
            return false;
        }
        if (!rdOff(p, n, 24 + 5 * offsz, offsz, root)) return false;
    } else {
        if (!rd64(p, n, 36, root)) return false;
    }
    const bool rootOhdrV2 = root <= n && n - root >= 4 &&
                            std::memcmp(p + root, "OHDR", 4) == 0;
    if (rootOhdrV2) {
        if (!resolveRootLinks(file, (size_t)root, links)) return false;
    } else if (p[8] == 0) {
        if (!resolveRootLinksV0(file, (size_t)root, offsz, links))
            return false;
    } else {
        return false;  // superbloque v2 sin OHDR v2 en la raíz: no es lo esperado
    }

    Dataset ir, sp, sr;
    if (!readDatasetMeta(file, links, "Data.IR", ir, unsupported))
        return false;
    if (ir.dims.size() != 3 || ir.dims[1] != 2) return false;
    if (!readDatasetMeta(file, links, "SourcePosition", sp, unsupported))
        return false;
    // Filas de SourcePosition == filas de Data.IR, sin broadcast: el HpIR
    // (1 fila para M IR de audífono en el origen) queda fuera a propósito,
    // no es HRTF direccional y presentarlo como tal sería falso.
    if (sp.dims.size() != 2 || sp.dims[1] != 3 || sp.dims[0] != ir.dims[0]) return false;
    if (!readDatasetMeta(file, links, "Data.SamplingRate", sr, unsupported))
        return false;
    // SamplingRate: escalar (ndims=0, convención SOFA) o [1] (catálogo).
    if (!(sr.dims.empty() || (sr.dims.size() == 1 && sr.dims[0] == 1)))
        return false;

    std::vector<float> irData, spData, srData;
    if (!readDatasetData(file, ir, irData)) return false;
    if (!readDatasetData(file, sp, spData)) return false;
    if (!readDatasetData(file, sr, srData)) return false;
    const double fs = srData[0];
    if (!std::isfinite(fs) || fs < 1000.0 || fs > 384000.0) return false;

    const size_t nPos = (size_t)ir.dims[0];
    const size_t taps = (size_t)ir.dims[2];
    if (nPos == 0 || taps == 0 || irData.size() != nPos * 2 * taps ||
        spData.size() != nPos * 3)
        return false;
    for (size_t i = 0; i < nPos; ++i) {
        const double r = spData[i * 3 + 2];
        if (!std::isfinite(spData[i * 3]) || !std::isfinite(spData[i * 3 + 1]) ||
            !std::isfinite(r) || r <= 0.0)
            return false;
    }
    // Commit: solo aquí se toca el estado medido (si algo falló arriba, la
    // instancia queda sin dataset medido y load() cae al fallback PCA).
    m_numPos = nPos;
    m_taps = taps;
    m_sampleRateHz = (float)fs;
    m_ir.swap(irData);
    m_srcPos.swap(spData);
    return true;
}

void SofaHRTFLoader::reconstructFromPca(const std::string& path) {
    m_hrtf.sampleRate = 48000.0f;
    constexpr int kLen = ivanna::master::kMasterHrirLen;
    m_hrtf.left.assign(kLen, 0.0f);
    m_hrtf.right.assign(kLen, 0.0f);

    // Subcadena de la ruta con la coincidencia MÁS LARGA: "kemar" precede a "kemar_large" y a
    // "tu_berlin_kemar" en la tabla, y con la primera coincidencia esos sujetos recibían el ancla
    // de KEMAR estándar.
    const float* qSubj = ivanna::master::kMasterSafGoldenQ;
    size_t bestLen = 0;
    for (size_t s = 0; s < ivanna::master::kNumTrainedSubjects; ++s) {
        const char* id = ivanna::master::kTrainedSubjectAnchors[s].id;
        const size_t idLen = std::strlen(id);
        if (idLen > bestLen && path.find(id) != std::string::npos) {
            qSubj = ivanna::master::kTrainedSubjectAnchors[s].q;
            bestLen = idLen;
        }
    }
    // REPARACIÓN PEDESTAL (evol-hrtf 2026-11-26): la base PCA es
    // MONOAURAL — p0 tiene E_R≈0 y cada PC lleva ~99.6% de su energía
    // en L (E_R≈0.004); el par reconstruido tiene ILD crudo +23.31 dB
    // y correlación L/R 0.183 (medido sobre la base viva). El oído
    // derecho usa la MISMA reconstrucción válida que el izquierdo:
    // el frontal medido (MIT KEMAR a 0°) es L≡R por construcción, y
    // las diferencias interaurales las crean la Ley de Curvatura
    // (ITD) y el ILD en el render, no la reconstrucción. Sin esto, la
    // normalización de energía del render amplifica el residuo R 23 dB
    // y el ITD a 0° sale −1083 µs (xcorr, con pabellón) sin arreglo
    // por alineado (ver HrtfManager.cpp, NOTA PEDESTAL DE ITD).
    for (int n = 0; n < kLen; ++n) {
        float l = ivanna::master::kMasterSofaP0[n];
        float r = ivanna::master::kMasterSofaP0[kLen + n];  // LEGACY: mitad R
        for (int k = 0; k < ivanna::master::kMasterSafK; ++k) {
            l += qSubj[k] * ivanna::master::kMasterSofaPcaV[k][n];
            r += qSubj[k] * ivanna::master::kMasterSofaPcaV[k][kLen + n];
        }
        (void)r;  // la mitad R de la base es residuo (ver arriba); no se usa
        m_hrtf.left[n] = l;
        m_hrtf.right[n] = l;
    }
}

bool SofaHRTFLoader::load(const std::string& path) {
    LOGI("SofaHRTFLoader: Validando SOFA en %s", path.c_str());

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        lastStatus_ = Status::FILE_NOT_FOUND;
        ++g_sofa_loadsFailed;
        LOGE("SofaHRTFLoader: Archivo no encontrado o sin permisos: %s", path.c_str());
        return false;
    }

    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    // FIX: umbral mínimo reducido de 1024 → 512.
    // Un SOFA con pocos ángulos medidos puede tener cabecera de ~600 bytes.
    // El umbral anterior rechazaba archivos SOFA válidos pequeños como
    // archivos corruptos — silencioso, el fallback sintético quedaba activo
    // sin que nadie supiera que el archivo era válido pero demasiado pequeño
    // para el umbral.
    if (size < 512) {
        lastStatus_ = Status::CORRUPT;
        ++g_sofa_loadsFailed;
        LOGE("SofaHRTFLoader: Archivo demasiado pequeño (%ld bytes) — "
             "corrompido o placeholder truncado.", (long)size);
        return false;
    }
    // Guarda: un "SOFA" de >1 GiB no es un SOFA del catálogo; no intentar
    // cargarlo entero en memoria (fail-closed, sin OOM).
    if (size > (std::streamsize(1) << 30)) {
        lastStatus_ = Status::CORRUPT;
        ++g_sofa_loadsFailed;
        LOGE("SofaHRTFLoader: Archivo demasiado grande (%ld bytes).", (long)size);
        return false;
    }

    // Firma HDF5 completa (8 bytes): 0x89 H D F 0x0D 0x0A 0x1A 0x0A
    // El check anterior solo comparaba los primeros 4 bytes (0x89 H D F)
    // y dejaba pasar archivos binarios que empezaran con esa secuencia
    // pero no fueran HDF5 reales (ej. algunos formatos de audio propietarios).
    // FIX: comparar los 8 bytes completos de la firma.
    uint8_t magic[8] = {};
    if (!file.read(reinterpret_cast<char*>(magic), 8) || !file.good()) {
        lastStatus_ = Status::CORRUPT;
        ++g_sofa_loadsFailed;
        LOGE("SofaHRTFLoader: Error leyendo cabecera de %s", path.c_str());
        return false;
    }

    const bool isHDF5 = (magic[0] == 0x89u && magic[1] == 'H'  &&
                         magic[2] == 'D'   && magic[3] == 'F'  &&
                         magic[4] == 0x0Du && magic[5] == 0x0Au &&
                         magic[6] == 0x1Au && magic[7] == 0x0Au);

    if (!isHDF5) {
        lastStatus_ = Status::NOT_HDF5;
        ++g_sofa_loadsFailed;
        // Distinguir "no es SOFA" de "archivo corrompido" en el log para que
        // el desarrollador sepa exactamente qué pasó sin inspeccionar el archivo.
        LOGE("SofaHRTFLoader: %s NO es un SOFA AES69 válido — "
             "firma HDF5 incorrecta (esperado 89 48 44 46 0D 0A 1A 0A, "
             "encontrado %02X %02X %02X %02X %02X %02X %02X %02X).",
             path.c_str(),
             magic[0], magic[1], magic[2], magic[3],
             magic[4], magic[5], magic[6], magic[7]);
        return false;
    }

    // Leer el archivo entero (TU-Berlin: 10.5 MB; carga NO-RT, una sola vez).
    std::vector<unsigned char> bytes((size_t)size);
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size) || !file.good()) {
        lastStatus_ = Status::CORRUPT;
        ++g_sofa_loadsFailed;
        LOGE("SofaHRTFLoader: Error leyendo %s", path.c_str());
        return false;
    }

    // Estado medido previo: se limpia antes del intento (si el parseo falla,
    // no queda un dataset viejo presentándose como el de este archivo).
    m_ir.clear();
    m_srcPos.clear();
    m_numPos = 0;
    m_taps = 0;
    m_sampleRateHz = 0.0f;
    m_path = path;

    bool unsupported = false;
    if (parseMeasured(bytes, unsupported)) {
        lastStatus_ = Status::PARSED_MEASURED;
        // hrtf() = par frontal medido (az 0, el 0) a taps/SR nativos.
        HRTFIR front;
        if (hrtfAt(0.0f, 0.0f, front)) {
            m_hrtf = std::move(front);
        } else {
            // No debería pasar (parseMeasured validó >= 1 posición finita):
            // fail-closed al PCA antes que dejar un hrtf() vacío con éxito.
            lastStatus_ = Status::VALID_NOT_PARSED;
            ++g_sofa_loadsReconstructed;
            reconstructFromPca(path);
            return true;
        }
        ++g_sofa_loadsMeasured;
        LOGI("SofaHRTFLoader: MEDIDO %s: %zu posiciones, %zu taps/oído, %.0f Hz "
             "(Data.IR leído de verdad, azimut por posición más cercana).",
             path.c_str(), m_numPos, m_taps, (double)m_sampleRateHz);
        return true;
    }

    // Solo se comprobó la FIRMA HDF5 o el parseo falló: el HRIR de 128 taps
    // por oído se RECONSTRUYE con la variedad PCA entrenada sobre las 255
    // mediciones SOFA + 12 datasets IHR1 (p0 + V * q_subj). Esto NO es una
    // carga de las mediciones del archivo: el sujeto (q_subj) se elige
    // buscando su id en la RUTA.
    lastStatus_ = unsupported ? Status::UNSUPPORTED : Status::VALID_NOT_PARSED;
    ++g_sofa_loadsReconstructed;
    reconstructFromPca(path);
    LOGI("SofaHRTFLoader: firma HDF5 OK (%ld bytes); mediciones del archivo NO leídas "
         "(%s) -> HRIR RECONSTRUIDO desde base maestra SOFA-PCA (%d taps/oído).",
         (long)size, unsupported ? "formato no soportado" : "parseo fallido",
         ivanna::master::kMasterHrirLen);
    return true;
}

bool SofaHRTFLoader::hrtfAt(float azimuthDeg, float elevationDeg, HRTFIR& out) const {
    if (!isMeasured() || m_numPos == 0 || m_taps == 0) return false;
    if (!std::isfinite(azimuthDeg) || !std::isfinite(elevationDeg)) return false;
    const size_t best = ivanna::spatial::nearestHrirIndex(
        m_numPos,
        [this](size_t i) { return m_srcPos[i * 3]; },
        [this](size_t i) { return m_srcPos[i * 3 + 1]; },
        azimuthDeg, elevationDeg);
    out.sampleRate = m_sampleRateHz;
    out.left.assign(m_ir.begin() + (ptrdiff_t)(best * 2 * m_taps),
                    m_ir.begin() + (ptrdiff_t)(best * 2 * m_taps + m_taps));
    out.right.assign(m_ir.begin() + (ptrdiff_t)((best * 2 + 1) * m_taps),
                     m_ir.begin() + (ptrdiff_t)((best * 2 + 2) * m_taps));
    return out.left.size() == m_taps && out.right.size() == m_taps;
}

bool SofaHRTFLoader::sourcePosition(size_t i, float& azimuthDeg, float& elevationDeg,
                                    float& radiusM) const noexcept {
    if (!isMeasured() || i >= m_numPos) return false;
    azimuthDeg = m_srcPos[i * 3];
    elevationDeg = m_srcPos[i * 3 + 1];
    radiusM = m_srcPos[i * 3 + 2];
    return true;
}

} // namespace Ivanna
