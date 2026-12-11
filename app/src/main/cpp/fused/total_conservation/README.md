# P7 — Conservación Total (Frente E, 2026-11-24)

P7 del plan `PLAN_P7_P10.md` §2. Módulo C++ standalone, sin cablear en
la app, sin tocar audio: solo estima y certifica.

## Qué se construyó (P7.1 + P7.2)

- `total_conservation.hpp/.cpp` — `estimateDelta()` por etapa (9 etapas:
  fuente, decodificación, DSP, conversión, amplificación, transductor,
  sala, posición, percepción) y `PlaybackCertificate` por reproducción.
- `total_conservation_test.cpp` — tests host (patrón standalone de P6).

## Incremento 2026-12-11 — desglose 9x6 + certificado sellable

- **Matriz 9 etapas × 6 familias** (timbre, tiempo, espacio, dinámica,
  textura, atención): `StageDelta.familyDb[6]` +
  `familyEstimated[6]` por celda. `deltaDb` = suma **solo** de celdas
  estimadas. Celda desconocida = `familyEstimated=false` explícito:
  no suma, no se rellena con un cero inventado (el `familyDb=0.0` de
  una celda desconocida significa "sin dato", lo distingue el flag).
  Los tres ceros actuales son **6 ceros estimados** por etapa; el
  resto es desconocido explícito por celda (conversión / amplificación
  / transductor / sala / posición **pre-P3**; percepción **pre-P10**).
  `estimated=true` solo si las 6 celdas de la etapa están estimadas;
  una celda estimada con valor NaN/inf/negativo se degrada a
  desconocida (fail-closed).
- **Totales por familia**: `PlaybackCertificate.familyTotalsDb[6]`
  (piso: suma de celdas estimadas) y `familyValid[6]` (válida solo si
  las 9 etapas estiman esa familia). Hoy ninguna familia es válida:
  6 de 9 etapas siguen sin estimar. `totalDb` = suma de
  `familyTotalsDb`, y sigue siendo un piso con `totalValid=false`.
- **Sello inyectado por el caller**: `timestampUnixMs` (default 0 =
  sin sellar; negativo se normaliza a 0) y `profileId` corto (máx. 16
  caracteres, saneado a `[A-Za-z0-9._-]`). El módulo sigue puro: no
  lee reloj ni hace I/O. La API anterior de `buildCertificate()` y el
  cableado de `FusedChain` no cambian.
- **`formatCertificate()` pura**: una línea de log estable, sin I/O ni
  salto de línea final; persistirla es decisión del caller. Un valor
  NaN/inf/negativo se imprime `sin-estimar`, nunca `nan`/`inf`.
  Ejemplo (lossless, DSP apagado, sellado):

  ```
  p7_cert v=501 track=7 ts_ms=1700000000000 profile=reference stages=3/9 total_db=0.000 total_valid=0 conf=0.000 fam_db[timbre=0.000,tiempo=0.000,espacio=0.000,dinamica=0.000,textura=0.000,atencion=0.000] fam_valid=000000 stage_est=111000000 xi10=sin-estimar
  ```

- **Corrección fail-closed**: con la conservación P2 activa y los
  operadores en 0, la etapa DSP ya no afirma Δ=0 (antes el flag
  `conservationActive` se ignoraba): queda sin estimar, porque la
  ganancia de P2 altera la señal y esa alteración no está medida por
  familia. Amounts NaN/inf/negativos también dejan el DSP sin estimar.

## Qué está medido y qué está "sin estimar" (honesto, 2026-11-24)

| Etapa | Estado |
|---|---|
| Fuente WAV/FLAC | Δ = 0 estimado (sin pérdida, por definición) |
| Fuente MP3/AAC/Opus/desconocida | sin estimar (pérdida no medida en esta cadena) |
| Decodificación bit-exacta | Δ = 0 estimado |
| Decodificación con resampling | sin estimar (medible en host, pendiente) |
| DSP con amounts en 0 y conservación P2 apagada | Δ = 0 estimado (6 ceros por familia) |
| DSP con amount > 0 o conservación P2 activa | sin estimar (falta la tabla medida del banco adversarial P1) |
| Conversión / Amplificación / Transductor / Sala / Posición | sin estimar (P3: gemelo ~0.46 < 0.80; potencia y sensibilidad del Genezi SIN MEDIR) |
| Percepción estimada | sin estimar (P10 no existe) |

Hoy el certificado de una reproducción lossless con DSP apagado tiene
3/9 etapas estimadas, Δtotal = 0.0 dB como **piso** y `totalValid=false`
con confianza 0; los 6 totales por familia son pisos en 0 con
`familyValid` todo en falso. El certificado no finge saber lo que no
sabe, ahora también celda a celda.

## Bloqueado

- **En P2 (audible NO hecho):** sin P2 audible no hay alteración por
  operador que totalizar; P7.1-DSP queda en "sin estimar" hasta que el
  banco adversarial mida cada operador.
- **En P3 (gemelo ~0.46, sin calibrar):** conversión, amplificación,
  transductor, sala y posición. La calibración con barrido (§6 del plan)
  exige una sesión de Esse (~15 min).
- **En P10:** el término de percepción estimada.
- **En Esse (escucha):** P7.3 trazabilidad audible (identificación de
  procedencia ≥8/10, ~30 min), P7.4 umbrales de intervención (1–2
  sesiones ~30 min), P7.5 certificado en la UI (código, sin teléfono,
  pero posterior a P7.3/P7.4).

## Cómo correr los tests

```sh
cmake -S app/src/main/cpp/fused/total_conservation -B /tmp/p7_build \
      -DCMAKE_CXX_COMPILER=g++-14
cmake --build /tmp/p7_build
ctest --test-dir /tmp/p7_build --output-on-failure
```

Regla de Oro: este módulo no aplica ganancia; ganancia neta 0.0 dB por
construcción (solo estima y certifica).

## Cableado (2026-11-24, rama corona-cableado)

- **En la app, de verdad:** `total_conservation.cpp` se compila en
  `libivanna_omega.so` y `libomega_effect.so` (`app/src/main/cpp/
  CMakeLists.txt`) y su test está registrado en la suite principal
  (`tests/CMakeLists.txt`, `test_total_conservation`).
- **Enganche:** `FusedChain::totalConservationCertificate()` construye
  el `StageInput` desde los controles efectivos vigentes y devuelve el
  `PlaybackCertificate`. Es **solo lectura**: no toca buffers ni
  controles, el camino caliente no lo llama y el sonido por defecto es
  bit-idéntico (lo prueban los TESTs `FusedChainCoronaWiring` en
  `test_fused_chain.cpp`: neutro lossless → 3/9 etapas estimadas,
  Δtotal 0.0 dB, `totalValid=false`).
- La presencia por operador se codifica 0.0/1.0 con `isNeutral()` de
  cada struct de controles (el predicado verdadero de "este operador
  altera la señal"), porque `estimateDelta()` solo distingue amount
  == 0 de amount > 0.
