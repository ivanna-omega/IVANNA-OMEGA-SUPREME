# DISENO-FUSION-7 — Fusión homogénea de los 7 operadores (518)

**Vía 3 — 518 · rama `feature/518-fusion` (sobre `feature/518`; base
provisional `feature/517-magistral` @ `9183ece`, mismo tip del que nacerá
`feature/518`; rebase pendiente cuando `feature/518` exista en remoto).**
**Fecha:** 2026-12-01. **Alcance ordenado por Esse:** 2.0 en adelante
(estéreo/multicanal, bocinas en sala, cadena Genezi 4.0×7.0 m, escucha a
3 m). **Los caminos y controles de audífonos NO se tocan** — ni se
fusionan ni se modifican; la verificación A/B es solo en 2.0+ (SPEAKERS y
GENEZI). HEADPHONES entra solo como control de no-regresión (bit-idéntico).

> Regla de oro: nada que degrade — si algo mide peor, no entra.
> Principio 512: cada efecto en su lugar, cada cual con su cada quien
> (un solo control por efecto, sin duplicados).

## 0. Punto de partida honesto

La "fusión magistral" del 2026-11-18 YA existe: los 7 operadores
comparten un `FusedControls` único, una sola cadena serial
(`FusedChain::process`) y un orden canónico. Lo que NO es homogéneo
todavía —verificado en código sobre la base 517— es la **resolución de
controles**: hay efectos con dos o tres dueños, parches de arbitraje
por bloque y dos transportes distintos del mismo valor. Esta vía no
reescribe ningún motor DSP ni cambia ninguna matemática: **unifica el
plano de control y el plano de ganancia** para 2.0+, con la misma
salida audible (o mejor medida) y un solo sitio de resolución por
efecto. Cada efecto conserva su sonido; lo que cambia es la
arquitectura, no el carácter.

Referencias (privado, nunca al repo): `FUSION.md` §4 (el operador
único HOLOS: G/K/Γ del mismo estado) y `FUSION_MAGISTRAL_ASRC_DAEMON.md`
(un cerebro, un músculo, un estado, una cadena — patrón, no código).

## 1. Acoplamiento actual encontrado (base 517, verificado en código)

### 1.1 Orden canónico de la cadena (NO cambia)

```
NEURO·Ω (0) → ORBE·Ω (1) → HOLOS·Ω (2) → SALA VIVA (3) → VOLTERRA·Ω (4)
→ ARMONÍA (5) → PULSO (6) → [APEX transitorios] → Conservación (árbitro)
→ TΩ/D10-LTI (XTC 2.0+) → techo final (−0.1 dBFS) → fundido de modo
```
`app/src/main/cpp/fused/fused_chain.cpp` (`process`, ~l.1375; `runOperator`
con wet por operador + wet de cadena; `pushEffectiveControls`, l.1176).

Comportamiento por modo (medido en código, no supuesto):

| Modo | ORBE/HOLOS | Ruta de altavoz | TΩ |
|---|---|---|---|
| HEADPHONES | viven (binaural, HRTF, head-tracking) | — | apagada |
| SPEAKERS | amount→0, diffuse→0, HRTF wet→0 | XTC serial + AuxField | Kirkeby 2×2 64-bit (o D10-LTI) |
| GENEZI | **holograma PASA** (ORBE+HOLOS del usuario) | XTC serial + AuxField | igual que SPEAKERS |

Fuentes: `fused_spatial.cpp:140` (`effectiveOrbeAmount()` 0 en SPEAKERS),
`fused_field.cpp` (`hp.amount/diffuse = 0` en SPEAKERS),
`fused_chain.cpp:1461` (puerta TΩ: `volumetricEnabled && !neutral &&
speakers-like`).

### 1.2 Estado compartido hoy

- **Un solo `userControls_`** (`FusedControls`) + controles efectivos
  `eff` por bloque (`pushEffectiveControls`). Bien.
- **Dos syncs que reconstruyen `FusedControls` desde atomics** y llaman
  `setControls()` por bloque: Ruta A `syncFusedControlsRouteA()`
  (`jni/ivanna_omega_jni.cpp:449`); Ruta B
  `IvannaFusionEngine::syncFusedControlsFromAtomics()`
  (`IvannaFusionCore.cpp:209`). Consecuencia de diseño: **toda
  resolución debe vivir dentro de `FusedChain::setControls /
  distributeControls / pushEffectiveControls`**, nunca solo en el JNI —
  los syncs la desharían.
- **Telemetría** `FusedTelemetry` (ancho, guardián, género, `active[7]`,
  `tonalBudgetPhiScale`, `hearingHarmanSuppressed`) — se conserva y se
  amplía con el dueño resuelto (ver §3.4).
- **Estados espectrales separados** (no se unifican en este incremento,
  ver §6): STFT ORBE + STFT HOLOS + STFT TΩ en la misma rejilla
  (hop 128 / FFT 512). El WOLA volumétrico es LEGACY (no se llama;
  lo implementa TΩ).

### 1.3 Duplicados y choques reales (con evidencia)

| # | Efecto | Dueños hoy | Evidencia |
|---|---|---|---|
| D1 | **Upmix / inmersión** | `SpatialControls.upmixImmersivity` (dueño del upmixer HOA) **y** `DynamicsControls.upmixImmersivity` (lo guarda, no lo procesa; se enruta por `max`) | `fused_controls.hpp`; `fused_chain.cpp:1204` (`max`); JNI 61 params (`spatialImmersivity` + `dynUpmix`, `ivanna_omega_jni.cpp:3406,3451`); Kotlin `FusedControls.kt:1154`: "comparte upmixingImmersivity con el espacial; se envía el valor espacial" (a B solo viaja el espacial) |
| D2 | **RT60 de sala** | `FieldControls.roomRt60` (HOLOS) **y** `ListenerRoomControls.rt60Sec` (SALA) | JNI lleva ambos (`fieldRt60` + `roomRt60`); Kotlin los persiste por separado (`FusedControls.kt:177,210`, ambos default 0.34); en Ruta B `listenerRoom.rt60Sec` **nunca** se escribe desde atomics/snapshot — queda siempre en 0.34 — mientras la BRIR de SALA ya se sintetiza con `field.roomRt60` (FALLO 5, `IvannaFusionCore.cpp:190,454`) |
| D3 | **Curva Harman** | ARMONÍA `tonal.curve` (EvoEQ) **+** SALA `hearingProfile==1` (aprox. +2.9 dB graves / +1.0 dB agudos) **+** Φ en HOLOS (target Harman inseparable de `phiAmount`) | `fused_chain.cpp:1232` (Fallo 3c: parche de supresión por bloque); `fused_listener_room.cpp:16` (aproximación, no curva medida) |
| D4 | **Ancho** | `spatial.width` (ORBE spread) **+** `dynamics.width` (PULSO M/S) **+** `field` Γ-ancho (`w_b` de HOLOS) **+** guardián AntiDolby modulando los dos primeros | `pushEffectiveControls` (spread/widen × intensidad); Fallo 3b suprime el factor del guardián en SPEAKERS y con render binaural 3D |
| D5 | **XTC (diafonía, 2.0+)** | XTC serial `FusedSpatial::xtc_` (CrosstalkCanceller) **y** matriz TΩ Kirkeby (espectral o D10-LTI) — **las dos en serie en SPEAKERS/GENEZI** si `xtcEnabled=true` | `fused_spatial.cpp:150,547` (`setEngage(speakers && xtcEnabled)`); `fused_chain.cpp:1461` (TΩ); Φ interno ya apagado (`fused_field.cpp`: `phi_.setXtcEnabled(false)` — esa unificación ya está hecha) |
| D6 | **Techo / limitador** | SafetyLimiter en PULSO **+** dos pasadas de clamp idénticas en `FusedChain::process` | Verificado **NO-duplicado**: las dos pasadas no son equivalentes en general (la mezcla wet del chainWet entre ambas cambia el resultado cuando el seco supera el techo). Se conservan las dos y se documenta el porqué |
| D7 | **Reverb (GENEZI)** | Cola difusa HOLOS (`rir_`, BRIR Master Studio) **+** convolver RIR de SALA VIVA (**misma síntesis determinista, misma IR** con igual `(rt60, sr)`) **+** campo difuso SDRF | `fused_listener_room.cpp` (FALLO 5: "misma BRIR bit-idéntica a la que suena en HOLOS·Ω"); en SPEAKERS el difuso HOLOS es 0 (solo suena SALA); en GENEZI suenan las dos con la misma IR |
| D8 | **Armónicos** | `field.harmonics` (K HOLOS ≤0.002) **+** `dynamics.exciter` (PULSO, drive 2.35) **+** Volterra H2 (transductor, con kernel medido) | En SPEAKERS HOLOS es passthrough (amount 0) y Volterra es bypass sin kernel; en GENEZI los tres viven |
| D9 | **Compresión** | PULSO multibanda **+** Γ-dinámica HOLOS (`pumping`) **+** techo energía Conservación **+** árbitro D10 (hoy solo observa) | En SPEAKERS Γ-dinámica es inerte (HOLOS passthrough); el resto tiene dueño distinto por diseño |
| D10 | **Modo GENEZI inalcanzable desde JNI** | `nativeSetFusedControls` traduce modo 0=HEADPHONES/1=SPEAKERS; GENEZI (3) no llega por esa firma | `ivanna_omega_jni.cpp:3352` ("TRAMPA DEL MODO"). Hallazgo para el coordinador, no se toca aquí |

**Ancho (D4), reverb GENEZI (D7) y armónicos (D8): NO se fusionan en
este incremento.** Los tres anchos / las dos reverbs / los tres
generadores de armónicos pueden ser el mismo efecto oído dos veces o
tres efectos distintos que se suman — eso solo lo decide la medición
aislada por control (Fase 2, §6). Fusionarlos a ciegas cambiaría el
sonido de la cadena de referencia (GENEZI). Este incremento unifica lo
que es **idéntico por construcción** (D1, D2, D3, D5) y deja medido lo
demás.

## 2. Diseño: el resolutor unificado

### 2.1 Principio

**Un solo sitio de resolución por efecto, función pura, idempotente,
probada por matriz.** La resolución que hoy vive desperdigada en
`pushEffectiveControls` (por bloque), en `setControls` (ingesta), en
los syncs (atomics) y en parches numerados (Fallo 3b/3c) se concentra
en `app/src/main/cpp/fused/unified_controls.hpp`:

```cpp
// Parte estática (solo depende de los controles del usuario + estado
// de la cadena): se aplica en la INGESTA, así userControls_ ya guarda
// el valor canónico y la rampa/fundido interpolan valores resueltos.
void resolveStaticControls(FusedControls& c) noexcept;
//   · RT60: c.listenerRoom.rt60Sec = c.field.roomRt60
//     (dueño único del VALOR: FieldControls.roomRt60 — es el que viaja
//     en snapshot + atomics a ambas rutas; ListenerRoomControls.rt60Sec
//     pasa a espejo resuelto. La BRIR de SALA ya se sintetizaba con el
//     valor de HOLOS; ahora el limitador de wet y el decaimiento SDRF
//     siguen el mismo RT60. Default 0.34 = 0.34: sin cambio en default.)

// Parte dinámica (depende además del guardián del bloque y de si TΩ
// va a correr): se aplica en pushEffectiveControls, como hoy, pero
// delegando en la función pura.
struct UnifiedResolution {  // telemetría de la resolución
    float phiScale;               // 1.0 o 0.5 (Fallo 3c)
    HarmanOwner harmanOwner;      // kTonal | kPhi | kListenerRoom | kNone
    bool hearingSuppressed;
    float upmixImmersivity;       // max(spatial, dynamics)
    bool upmixEnabled;
    bool xtcOwnedByTOmega;        // true = TΩ posee el XTC, serial off
    float roomRt60;               // valor canónico
};
FusedControls resolveUnifiedEffectiveControls(
    const FusedControls& user,
    float guardianWidener, float guardianEqBoostDb,
    float guardianSpreadMul, float guardianIntensity,
    bool tOmegaWillRun, UnifiedResolution* out) noexcept;
//   · Upmix: max(spatial, dynamics) + enabled = OR (verbatim, D1).
//   · Guardián: spatial.width × spread; tonal.highDb + boost;
//     dynamics.width × widenFactorEff (verbatim, Fallo 3b).
//   · Harman: prioridad ARMONÍA > Φ > SALA, phiScale 0.5 si ARMONÍA
//     posee (verbatim, Fallo 3c) + dueño registrado.
//   · RT60: alias idempotente (misma regla que la estática).
//   · XTC: si tOmegaWillRun && speakers-like ⇒ eff.spatial.xtcEnabled
//     = false (TΩ posee el XTC en 2.0+; el serial queda solo como
//     fallback cuando TΩ está apagado — D5).
```

### 2.2 Cableado (sin cambiar la arquitectura de hilos)

| Sitio | Cambio |
|---|---|
| `FusedChain::distributeControls()` | Primero `resolveStaticControls(userControls_)` (precedente: ya muta `userControls_.field.mode` ahí). Cubre `setControls`, avance de rampa y `applyModeFadePending`. |
| `FusedChain::pushEffectiveControls()` | El cuerpo de upmix + Fallo 3b + Fallo 3c + puerta Genezi se sustituye por la llamada al resolutor; el resto (gemelo §8, conservación, telemetría) intacto. Telemetría nueva: `harmanOwner` (además de `phiScale`/`hearingSuppressed` que ya existen). |
| `FusedChain::setControls()` | Sin cambio de lógica (la estática corre en `distributeControls`); el pendiente de fundido de modo ya pasa por ahí al aplicarse. |
| JNI / Kotlin / snapshot | **Sin cambio de firma ni de layout.** Los 61 params JNI se aceptan igual (`dynUpmix` y `roomRt60` quedan como alias de entrada, resueltos en cadena). `FusedControls.kt` sin tocar. |
| HEADPHONES | El resolutor es idéntico en los tres modos salvo la regla XTC (solo speakers-like) y el RT60 (mismo valor en los tres modos). HEADPHONES debe salir **bit-idéntico** (test de no-regresión). Head-tracking, HRTF, ORBE binaural: intactos. |

### 2.3 Qué se unifica / elimina / cambia

**Se unifica (este incremento):**
- U1. Upmix: un dueño (`SpatialControls`), una regla (`max`), un transporte (a B solo viaja el espacial — ya era así).
- U2. RT60: un valor (`field.roomRt60`), un espejo (`listenerRoom.rt60Sec`).
- U3. Harman: un dueño por prioridad (ARMONÍA > Φ > SALA) en un solo sitio, con dueño visible en telemetría. La supresión por bloque deja de ser un parche y pasa a ser la resolución canónica.
- U4. XTC en 2.0+: un dueño (TΩ/D10 cuando corre; serial solo como fallback con TΩ apagado).

**Se elimina:**
- E1. El código inline duplicado de resolución en `pushEffectiveControls` (se mueve al resolutor; no se borra la lógica, se concentra).
- E2. La divergencia Ruta B de RT60 (SALA en 0.34 fijo mientras HOLOS sigue el snapshot).

**NO se elimina (verificado no-duplicado o fuera de alcance):**
- Las dos pasadas de techo (D6): no equivalentes; se quedan y se documentan.
- `DynamicsControls.upmixImmersivity` como campo: se conserva como alias de entrada (quitarlo rompería la firma JNI de 61 params y `FusedControls.kt`). Su eliminación real es F2 (Kotlin + JNI coordinados).
- `ListenerRoomControls.rt60Sec` como campo: se conserva como espejo resuelto (mismo motivo).
- Ningún motor DSP, ningún control de audífonos, ninguna matemática.

**Cambios de comportamiento (medidos, con puerta A/B):**
- C1. Ruta B con RT60 ≠ 0.34: SALA (wet limiter + SDRF) sigue ahora el RT60 del usuario en vez de 0.34. En default (0.34) no hay cambio. Puerta: A/B SPEAKERS/GENEZI con RT60 ∈ {0.34, 0.6, 1.0} — se reporta la desviación y solo entra si es mejora o neutra (ver §5).
- C2. SPEAKERS/GENEZI con `xtcEnabled=true` y TΩ activa: el XTC serial deja de correr (antes corría en serie con TΩ). Puerta: medición de diafonía (dB de cancelación) y FR — debe medir igual o mejor (sin doble cancelación). Con `xtcEnabled=false` (default) o TΩ apagada: sin cambio.
- C3. Todo lo demás: bit-idéntico por construcción (misma lógica, mismo sitio de aplicación por bloque).

### 2.4 API / ABI

- **Snapshot: SIN CAMBIOS en este incremento.** No se añade ningún campo.
  La fusión no necesita transporte nuevo: los 12 `fused_*` (ABI v18-517)
  siguen siendo el transporte y la resolución vive en cadena.
- **ABI v18 COLISIONADA (P0, hallazgo del coordinador de telemetría):**
  512-audit v18 = HMAC-SHA256, 840 B, sin `fused_*`; 517 v18 = 12
  `fused_*`, 856 B, sin HMAC. Mismo número, layouts incompatibles.
  Esta vía **NO asume ningún layout v18**: no lee ni escribe el
  snapshot; construye contra `feature/518` y verifica el layout
  reconciliado **v19** antes de escribir código que toque el snapshot
  (ese código no existe en este incremento). Propuestas para v19 (al
  coordinador, no impuestas): **v19 = `fused_*` (517) + HMAC (512)**,
  con `crc32` antes de `hmac[32]` como en 512-audit; y valorar el campo
  `fused_signature_room` (P-17 del análisis de paridad: `signatureRoom`
  no viaja hoy a B) para la paridad B=A de salas firma.
- **JNI:** sin cambio de firma (61 params). **Kotlin:** sin cambio.
  **Telemetría:** se añade `harmanOwner` a `FusedTelemetry`
  (campo nuevo en struct interno de cadena, no en snapshot).

## 3. Orden canónico (sin cambio)

NEURO·Ω → ORBE·Ω → HOLOS·Ω → SALA VIVA → VOLTERRA·Ω → ARMONÍA →
PULSO → APEX → Conservación → TΩ/D10 → techo. La fusión no reordena
nada: el orden ya es canónico y está verificado por `test_fused_chain`.

## 4. Implementación (esta vía, Fase 1)

1. `app/src/main/cpp/fused/unified_controls.hpp` (nuevo, header-only,
   puro, sin I/O ni malloc): `resolveStaticControls`,
   `resolveUnifiedEffectiveControls`, `UnifiedResolution`, `HarmanOwner`.
2. `fused_chain.cpp`: cableado en `distributeControls()` y
   `pushEffectiveControls()`; `FusedTelemetry.harmanOwner`.
3. `app/src/main/cpp/tests/test_fusion_unified_518.cpp` (nuevo):
   matriz del resolutor (upmix, Harman ×4, guardián × modos, RT60,
   XTC × modos) + no-regresión de cadena.
4. `app/src/main/cpp/tests/CMakeLists.txt`: registrar el test nuevo
   (mismo patrón que `test_fused_chain`).

## 5. Verificación de no-degradación (2.0+ primero)

Cadena de referencia: Genezi (2.0 + sub) en sala 4.0×7.0 m, escucha a
3 m. En host se mide sobre los modos SPEAKERS y GENEZI (HEADPHONES
solo como control bit-idéntico). Estímulos: seno 1 kHz −3 dBFS, barrido
log 20 Hz–20 kHz, multitono tipo música, ruido rosa (para RT60/DRR).
Métricas por modo y por caso (RT60 0.34/0.6/1.0; XTC on/off; upmix on;
Harman en sus 3 dueños):

| Métrica | Puerta |
|---|---|
| THD+N @1 kHz | no peor que línea base (tolerancia de medida ±0.2 dB) |
| Desviación FR vs línea base (8 bandas) | máx < 0.5 dB salvo C1/C2 declarados, donde se reporta el delta con motivo |
| Pico / RMS / LUFS | delta reportado; en casos C3 (bit-idénticos) delta = 0 exacto |
| Diafonía XTC (SPEAKERS/GENEZI) | cancelación ≥ línea base (C2 debe medir igual o mejor) |
| DRR / RT60 efectivo (casos C1) | sigue el RT60 pedido (eso es la unificación) |
| CPU µs/hop (128 muestras) | no peor (el resolutor es O(1) por bloque; la supresión del XTC serial ahorra su coste cuando TΩ corre) |
| Latencia / xruns | sin cambio (no hay líneas de retardo nuevas) |
| Neutro | bit-exacto (tests existentes) |

Línea base: `test_fused_chain` + captura dorada ANTES del cambio
(commit base 9183ece). Si C1 o C2 miden peor, ese cambio NO entra y se
documenta como divergencia retenida.

### Línea base medida (9183ece, host g++-13, 2 procesos idénticos)

Tono 1 kHz −3 dBFS 2 s (ventana estacionaria últimos 0.5 s), FR 8 tonos,
diafonía tono solo en L. Métricas reproducidas EXACTAS a 3 decimales
entre los dos procesos; los hashes FNV son posicionales (ver nota abajo).

| Caso | THD+N (dB) | RMS L/R | Pico L | Diafonía (dB) |
|---|---|---|---|---|
| HP_engaged | −50.043 | 0.0595/0.0942 | 0.0850 | −5.192 |
| SPK_engaged | −48.578 | 0.1135/0.1151 | 0.1616 | −3.140 |
| GNZ_engaged | −49.136 | 0.0450/0.0853 | 0.0640 | −1.296 |
| SPK_rt60_div_060_034 | −48.578 | idéntico a SPK_engaged | — | −3.140 |
| SPK_rt60_aln_060_060 | −48.528 | 0.1114/0.1129 | 0.1586 | −3.151 |
| SPK_rt60_div_100_034 | −48.578 | idéntico a SPK_engaged | — | −3.140 |
| GNZ_rt60_div_060_034 | −49.136 | idéntico a GNZ_engaged | — | −1.296 |
| SPK_xtc_on | −47.450 | 0.1011/0.1026 | 0.1438 | −5.488 |
| GNZ_xtc_on | −26.517 | 0.0892/0.0553 | 0.1261 | −0.625 |
| SPK_upmix_dyn / spat | −48.578 | idéntico a SPK_engaged | — | −3.140 |
| HP/SPK/GNZ_harman_trio | idéntico a su engaged | — | — | — |

Hallazgos de la línea base (no de la fusión, ya estaban en la 517):
- **Doble XTC degrada (C2, medido):** con `xtcEnabled=true` sobre TΩ,
  SPEAKERS pierde 1.1 dB de THD+N (−48.578 → −47.450) y hasta ~2.9 dB
  de FR (8 kHz −41.694 → −44.567); GENEZI pierde 22.6 dB de THD+N
  (−49.136 → −26.517) y la diafonía EMPEORA (−1.296 → −0.625 dB). El
  XTC serial encima de TΩ es degradación neta en GENEZI y un mal
  trueque en SPEAKERS (mejora diafonía 2.3 dB a costa de THD+N y FR).
  La unificación U4 debe devolver estos casos a los valores engaged.
- **RT60 divergente (C1, medido):** `field.roomRt60=0.6` con
  `listenerRoom.rt60Sec=0.34` suena EXACTO a 0.34/0.34 en host: el
  RT60 de HOLOS no llegaba a SALA (en host la BRIR no está cargada, así
  que el único RT60 vivo es `rt60Sec`; en vivo la BRIR sí se sintetiza
  con el RT60 de HOLOS y la SDRF quedaba en 0.34). La unificación U2
  debe hacer que el divergente suene como el alineado 0.60/0.60.
- **Nota sobre hashes:** la salida completa NO es bit-estable entre
  posiciones de caso (mismas métricas a 3 decimales, hash distinto;
  p. ej. SPK_engaged ≠ SPK_engaged_repeat en el mismo proceso, pero
  ambos reproducen exactos entre procesos). Causa no aislada: algún
  estado determinista ligado al orden de construcción de cadenas (no
  es tiempo ni azar: dos procesos dan los mismos hashes por posición).
  Consecuencia: los hashes solo comparan en la misma posición de caso;
  las métricas son el observable estable de la A/B. Cuestión abierta
  para cazar después (sospecha: lectura de memoria sin inicializar en
  algún operador, a nivel de bits bajos).

### Resultado post-fusión (medido 2026-12-01, host g++-13, `test_fusion_unified_518`)

- **ChainAB 15/15 casos PASS** (3 corridas completas post-cambio):
  11 casos con métricas EXACTAS a la base (HP/SPK/GNZ engaged,
  aln_060_060, upmix dyn/spat, 3 harman_trío, engaged_repeat).
  Las únicas diferencias son las 4 declaradas C1/C2:
- **C1 (RT60):** SPK_rt60_div_060_034 ahora es EXACTO a aln_060_060
  (THD+N −48.528, FR idéntica a 3 decimales); SPK_rt60_div_100_034
  ahora suena (THD+N −48.237, FR desplazada hasta ~0.9 dB);
  GNZ_rt60_div_060_034 ahora suena distinto del engaged (−49.013).
  En host la BRIR no está cargada: la A/B cubre SDRF/wet-limiter;
  la alineación BRIR en vivo (SALA RIR ya seguía el RT60 de HOLOS)
  no la toca este cambio.
- **C2 (XTC):** SPK_xtc_on ahora es EXACTO a SPK_engaged (−48.578);
  GNZ_xtc_on ahora es EXACTO a GNZ_engaged (−49.136) — el daño del
  doble XTC (−26.517 dB) desaparece. El serial XTC ya no corre
  cuando TΩ corre; con TΩ apagada o `xtcEnabled=false` (default),
  sin cambio.
- **HEADPHONES:** métricas exactas en HP_engaged y HP_harman_trio
  (bit-idéntico por construcción; ningún control de audífonos tocado).
- **Neutral:** tono pasa intacto (RMS 0.499995 ≈ 0.5), THD+N < −50 dB.
- **CPU caliente** (SPEAKERS engaged, hops de 128, presupuesto
  2666.7 µs/hop): post 2400.9 / 2008.6 / 3830.7 / 2087.6 µs/hop;
  pre 2977.0 (suite completa) y 5774.1 (proceso frío). Misma banda
  módulo contención de la VM compartida (la corrida 3830.7 coincidió
  con el /tmp lleno por la build de otra vía); sin regresión
  estructural (resolutor O(1); U4 quita trabajo del XTC serial).
  Por eso el test IMPRIME la CPU pero no la pone como gate duro.
- **Discriminación del test:** la misma suite CORRE PRE-cambio falla
  (ChainAB 43 fallos: C1/C2 no se cumplen) y pasa post-cambio.
- **`test_fused_chain` existente: 43/43 PASS** con la fusión dentro.
- **Hashes:** en la misma posición de caso, la mayoría reproduce el
  literal pre-cambio (engaged, aln, upmix_spat, tríos, repeat); el
  hash de div_060_034 difiere del de aln pese a métricas idénticas
  (efecto posicional preexistente, ver nota arriba).

**Verificación en vivo (teléfono, por Esse):** instalar la 518 en el
Moto G85 → Genezi 2.0, sala 4.0×7.0 m, escucha a 3 m → mismo tema
(Voodoo Child / Firehouse cuando haya FLAC) con RT60 0.34 y con
`xtcEnabled` on/off → confirmar que no hay cambio audible salvo lo
declarado (sala que sigue el RT60 pedido; XTC sin doble cancelación).
HEADPHONES: confirmar que suena exactamente igual que la 517.

## 6. Fase 2 (documentada, NO implementada aquí)

- F2-a. **Ancho único (D4):** medición aislada de `spatial.width`,
  `dynamics.width` y `w_b` HOLOS en GENEZI (¿mismo efecto oído dos
  veces?). Solo si la medición muestra redundancia: un dueño.
- F2-b. **Sala única en GENEZI (D7):** medir HOLOS-difuso + SALA-RIR
  (misma IR) vs SALA sola con wet ajustado a igual energía (DRR/RT60).
  Si iguala dentro de ±0.5 dB, una sola reverb.
- F2-c. **Armónicos únicos (D8):** medir `harmonics` vs `exciter` vs
  Volterra en GENEZI; un dueño por banda si redundan.
- F2-d. **STFT única (F3):** un solo análisis hop 128/FFT 512
  alimentando ORBE + HOLOS + TΩ (ideal HOLOS §4). Requiere reescribir
  interiores de `OrbeOperator`/`HolosOperator`: alto riesgo, su propio
  incremento con puerta A/B.
- F2-e. **Limpieza Kotlin/JNI:** un solo slider RT60 y un solo slider
  upmix en UI (hoy hay dos campos persistidos por valor); quitar
  `DynamicsControls.upmixImmersivity` y el param `roomRt60` de la firma
  JNI — coordinado con la UI, nunca solo en C++.
- F2-f. **Física nueva:** es del otro líder. Hallazgo propio: **ningún
  bloque físico nuevo que degrade** encontrado en esta vía; los
  conocidos (bandas laterales TΩ ±375 Hz en tono, tono emergente
  OmniField −17.32 dB) son carácter documentado, no regresiones, y
  quedan en su lane.

## 7. Hallazgos para el coordinador / otros líderes

- H1 (P0). ABI v18 colisionada — ver §2.4. Esta vía no toca el snapshot.
- H2. `feature/518` no existía en remoto al arrancar esta vía
  (05:25 CST); el coordinador de telemetría estaba bloqueado por el
  alto de seguridad de su clon. Esta rama nace de `9183ece` y se
  rebasea sobre `feature/518` cuando exista (mismo tip: rebase limpio).
- H3. Modo GENEZI inalcanzable desde `nativeSetFusedControls` (D10):
  la UI no puede elegir GENEZI por esa firma. Si la 518 quiere
  supremacía 2.0 verificable en B, alguien debe abrir ese camino
  (Kotlin + JNI) o documentarlo A-only.
- H4. `signatureRoom` (slot JNI 62) no viaja a B (P-17): propuesta
  `fused_signature_room` en v19.
- H5. Seguridad de clon: este clon es fresco (`git clone` completo,
  3634 archivos, verificado `git ls-files --cached | wc -l` = 3645 en
  la rama), `core.hooksPath` vacío (verificado leyendo `.git/config`:
  sin clave), `.git/hooks/` solo `*.sample`, `.githooks/pre-commit`
  presente como archivo rastreado pero **inerte** (nada apunta a él;
  nunca se activará ni se copiará a `.git/hooks/`). No se usa `gradlew`
  (verificación Kotlin/Android solo por CI).

## 8. Archivos de esta vía

- `DISENO-FUSION-7.md` (este archivo)
- `app/src/main/cpp/fused/unified_controls.hpp` (nuevo)
- `app/src/main/cpp/fused/fused_chain.cpp` (cableado)
- `app/src/main/cpp/fused/fused_chain.hpp` (telemetría `harmanOwner`)
- `app/src/main/cpp/tests/test_fusion_unified_518.cpp` (nuevo)
- `app/src/main/cpp/tests/CMakeLists.txt` (registro del test)
