# RIR reales (BUT ReverbDB) — pipeline de selección y conversión

Orden de Esse 2026-12-03 11:42 CST: quitar las RIRs sintéticas y embebecer
las reales. Ampliación 11:51 CST: todo en la 2.5.521, con push a main.

## El dataset embebido (12 salas)

- Fuente: **BUT ReverbDB** (Brno University of Technology, Szöke et al.
  2019), 12 salas reales medidas por **ESS** (exponential sine sweep),
  **CC-BY 4.0**. Atribución completa en `THIRD_PARTY_NOTICES.md`.
- Archivos: `app/src/main/assets/ivanna_omega/rir/rir_0000.wav`–
  `rir_0011.wav` (mono 16 kHz PCM16, 1.0 s, dual-mono) + `metadata.csv`
  (16 columnas: 13 base + `source`, `license`, `id`). Copia idéntica en
  `magisk_module/system/etc/ivanna_omega/rir/` (la despliega `customize.sh`,
  que exige exactamente 12 WAVs).
- Total: **0.73 MB** (presupuesto 25 MB). Reemplaza el set anterior de 200
  WAVs (18 MB) de origen y licencia sin verificar, cuyo RT60 nominal difería
  ~2.28× del medido.
- RT60 (T20, Schroeder, -5..-25 dB extrapolado a -60 dB): **0.4255–0.7263 s**,
  mediana **0.5805 s**. En este dataset el RT60 nominal (col. 12) **es** el
  medido (col. 13): ambos se calcularon con la misma definición sobre el WAV
  embebido (`tests/test_rir_dataset.cpp` lo verifica).
- Salas: L207 (6.903×4.585×3.144 m, 99.5 m³), L212 (4.630×7.500×3.100 m,
  107.6 m³), Room112 (2.838×4.433×2.637 m, 40.0 m³), Q301 (6.94×10.776×
  2.598 m, 194.3 m³). Default = Room112 spk03 pos16 (RT60 0.425 s, la más
  cercana al RT60 de diseño 0.34 s).

## Por qué solo BUT

Criterio estricto ESS/sweep verificado, aplicado por script sobre las 3,968
RIRs validadas del programa de vitaminas (`~/workspace/ivanna-omega/
rir-vitamins`, fuera del repo):

- **MIT IR Survey (270): EXCLUIDO por evidencia** — Traer & McDermott,
  PNAS 2016, 113(48) E7856: las IR se midieron con una señal de **ruido**
  larga de bajo volumen, NO con sweep.
- **OpenSLR 28 (325), AIR Aachen (214), OpenAIR (834): método no
  verificable en disco** (AIR parcial: solo 3 phone `logsweep` en rango).
- **BUT ReverbDB (2,325): ESS verificado** (página oficial BUT + paper
  Szöke et al. 2019). Candidatos con RT60 medido en [0.2, 0.8] s:
  **950/3,968**.
- Excluidos por tipo: catedrales, iglesias, cuevas, gargantas, exteriores,
  bares, espacios gigantes. La banda 0.20–0.35 s queda vacía (el BUT más
  seco mide 0.365 s).

## Pipeline (reproducible)

```sh
python3 tools/rir/select_rir_v2.py [--vitamins <dir>]   # 12 salas, 3 bandas x 4
python3 tools/rir/convert_rir_v2.py [--vitamins <dir>]  # 12 WAVs + metadata.csv
```

- `select_rir_v2.py`: filtros duros (valid + RT60 T20 ∈ [0.2, 0.8] + duración
  ≥0.3 s + ≤2 ch) → 3 bandas (0.35–0.50 / 0.50–0.65 / 0.65–0.80 s), 4 salas
  por banda, máx. 2 por sala BUT por banda. Desempates: similitud con la
  sala de Esse (4.0×7.0 m, ~73 m³) primero, tilt ERB vs MuseLink al final.
  Dedup por **setup físico** (sala, mic, altavoz, posición): la fecha de
  sesión y la versión (.v00/.v01) son re-mediciones del mismo setup. Los
  IDs incluyen el MicID (`but-l207-spk01-mic01-pos16`) — sin él, dos
  sesiones del mismo altavoz/posición colisionaban en un solo ID.
- `convert_rir_v2.py`: resample_poly a 16 kHz, mono→dual-mono, onset + 5 ms
  pre-onset, máx. 1.0 s, anti-clip a 0.99 solo si el pico supera 1.0, RT60
  nominal = T20 re-medido sobre el embebido. Aserciones B1–B6 en verde
  (formato, duración, sin clipping, RT60 re-medido, ≤25 MB, CSV 16 cols).
- `real_rirs_v2_dims.json`: dimensiones y posiciones fuente/mic por archivo
  (BUT `env_meta.txt` / `spk_meta.txt`); `real_rirs_v2_select*.json`:
  la selección; `real_rirs_v2_convert.json`: el reporte de conversión.
- Verificado: re-ejecutar ambos scripts desde `tools/rir/` reproduce los
  12 WAVs + `metadata.csv` + JSONs **byte a byte** (sha256).

## Runtime (SALA VIVA)

- `FusedListenerRoom::tryLoadDatasetRoom(rt60, sr)` (fused/): carga la sala
  medida más cercana al RT60 pedido (tolerancia 0.15 s; fuera de rango
  manda la BRIR sintetizada). Dataset perezoso, compartido por proceso.
  La IR se resamplea a la SR de sesión y se inyecta por `setRir()`;
  `prepare()` la recarga si cambia la SR (pre-stream). No-op si ese
  (RT60, SR) ya está cargado.
- Call sites (dataset primero, BRIR como fallback): ctor y
  `setHolosParams()` de `IvannaFusionCore`, y los dos pushes de Ruta A en
  `ivanna_omega_jni.cpp` (`nativeSetFusedControls` / `...Ramped`).
- El convolver trunca a `MAX_IR_TOTAL` (16896 muestras = 352 ms @48 kHz):
  la ventana T20 cae dentro, así que el RT60 percibido se conserva.
- `RirDataset::kDefaultTargetRt60S` = **0.5805 s** (mediana del nuevo set;
  cae en empate exacto entre 0.5754/0.5856 s — el test solo exige validez
  + cercanía, no un índice concreto).
- `room_ir_default.hpp` sigue incrustando la cola de la sintética
  `rir_0101.wav`: artefacto sintético restante, fuera de este cambio.
