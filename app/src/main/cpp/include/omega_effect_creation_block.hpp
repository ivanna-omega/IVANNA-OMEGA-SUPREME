// omega_effect_creation_block.hpp — F1 (v2.5.512): passthrough del bloque
// de creación del FusionEngine en omega_process().
//
// Problema verificado (bb1095c1, omega_effect.cpp): el FusionEngine se crea
// LAZY dentro de omega_process() en el primer bloque (new (std::nothrow),
// un solo intento). Tras crear el motor, EL MISMO bloque seguía y se
// procesaba (fc->processStereo): el bloque pagaba construcción + procesado,
// llegaba tarde a AudioFlinger -> xrun -> tronido al enganchar. Los casos
// de espera (sin tasa medida y sin 200 ms) y de fallo de creación YA
// devolvían passthrough; solo el bloque de creación exitosa procesaba.
//
// Contrato F1 (decisión pura, testeable en host — omega_effect.cpp está
// BLOQUEADO para host, REPORT 0021: IvannaFusionCore no enlaza en host):
//   - bloque de espera (aún sin crear)      -> passthrough
//   - bloque de creación exitosa            -> passthrough PURO (sin DSP)
//   - creación fallida / engine null        -> passthrough seguro
//   - siguiente bloque (engine ya existía)  -> procesa con DSP
//
// Referencia PCM del passthrough — DECISIÓN R1, OPCIÓN B (coordinador
// 512): PCM post-ASRC. El puente ASRC corre a la entrada de
// omega_process() in-place sobre inBuf para PCM16 estéreo (para FLOAT, el
// camino normal del mixer, no toca el audio). Al llegar al punto de
// creación, el buffer YA es el PCM post-ASRC; el passthrough copia
// inBuf->outBuf en ese punto: el bloque sale exactamente como entró a la
// etapa DSP, con la corrección de reloj preservada, sin DSP. La opción A
// (bypassear también el ASRC) exigiría capturar el PCM pre-ASRC (buffer +
// copia extra) y rompería el seguimiento continuo de reloj por un bloque,
// sin beneficio audible.
//
// El gate vive en omega_process() justo después del chequeo de fc null y
// antes de cualquier adopción de snapshot / DSP; el procesado empieza en
// el siguiente bloque, cuya entrada al DSP ya está suavizada por la rampa
// existente de masterBypassEnv + el fade de frescura del snapshot (sin
// rampas nuevas). La regla anti-bootloop queda intacta: construcción lazy,
// nothrow, un solo intento, NUNCA en omega_create_effect ni en dlopen.
#pragma once

#include <cstdint>

namespace ivanna {

// Disposición de un bloque de omega_process() respecto a la creación lazy
// del FusionEngine. hadEngine: el engine ya existía antes de este bloque.
// createdThisBlock: el engine se creó con éxito EN ESTE bloque.
// engineNull: no hay engine tras el intento de creación (fallo o espera).
// creationAttempted: ya se intentó crear (fusionCoreInitAttempted) —
// distingue la espera (aún no intentado) del fallo (intentado y null).
enum class CreationBlockDisposition : uint8_t {
    kProcess = 0,             // engine ya existía: procesar con DSP
    kPassthroughWait,         // aún sin crear (espera de tasa / 200 ms)
    kPassthroughCreated,      // creado EN ESTE bloque: passthrough puro (F1)
    kPassthroughCreateFailed, // creación falló / engine null: passthrough seguro
};

inline CreationBlockDisposition creationBlockDisposition(
    bool hadEngine, bool createdThisBlock, bool engineNull,
    bool creationAttempted) noexcept {
    if (engineNull) {
        return creationAttempted ? CreationBlockDisposition::kPassthroughCreateFailed
                                 : CreationBlockDisposition::kPassthroughWait;
    }
    if (createdThisBlock) return CreationBlockDisposition::kPassthroughCreated;
    if (!hadEngine) return CreationBlockDisposition::kPassthroughWait;
    return CreationBlockDisposition::kProcess;
}

// ¿Este bloque sale en passthrough (sin DSP)? Solo el bloque con el engine
// ya listo de antes procesa; cualquier otro estado es passthrough.
inline bool shouldPassthroughCreationBlock(CreationBlockDisposition d) noexcept {
    return d != CreationBlockDisposition::kProcess;
}

}  // namespace ivanna
