# Demostración SONIC — el perfil correctivo de 2112 (2.5.523)

**Orden de Esse (2026-12-04 04:45):** «El Sonic debe funcionar, no quiero
que solo sea lectura, quiero que en verdad aporte.» Esta demostración es la
prueba: la medición SONIC guía una corrección real, aplicada por la
FusedChain real (motor 522), medida antes/después con el propio analizador
SONIC.

## Método (reproducible)

- Tema: Rush — 2112 (FLAC 24-bit/96 kHz, el mismo máster del render).
- Rebanada: 300–362 s (60 s, sección Temples/Discovery, banda completa),
  remuestreada a 48 kHz/24-bit con soxr (precisión 28, dither triangular).
- Driver: `render_2112 excerpt` (FusedChain real, kernel Volterra
  `moto_g85_pz1d.ivk1` cargado, 7/7 operadores, GENEZI, pre-roll 1 s de
  silencio — el primer segundo está intacto, lag ≈ 0).
- Medición: analizador SONIC (`ivanna-sonic/server/app/analyzer.py`),
  bandas relativas dB + corrLR + LUFS. Los JSON están en este directorio
  (`2112-excerpt-orig/v1/corrective.sonic.json`).
- **Una sola sección (60 s), no el tema completo.** La re-afinación y el
  re-render completos son trabajo paralelo («Déjala magistral»); esto es
  la demostración de que la vía SONIC → corrección funciona.

## Los dos perfiles (driver, CLI: low mid high presence thr exciter splitT splitH volterra orbe)

| | v1 (perfil validado) | Correctivo SONIC |
|---|---|---|
| EQ low / mid / high / presence | −0.61 / −0.83 / +0.25 / +1.19 | **−2.00 / −2.00 / −0.42 / +2.00** |
| Volterra correction | 0.55 | **0.25** |
| ORBE amount | 1.0 | **0.7** |
| threshold / exciter / split | −14.0 / 0.3 / (0.0, 1.0) | igual |

Derivación del correctivo (desde la medición, no a ojo):
- EQ = v1 − (defecto medido render−original por banda, mapeado por rango),
  clamp ±2 dB por slot. El defecto global era: low +2.89, mid +2.03,
  high(2–4k) +0.67, presence(4–8k) −4.63 dB.
- Volterra 0.55 → 0.25: la ablación del re-render 522 midió Volterra como
  el mayor aporte al tilt de aire (~−3.8 dB); bajarlo a la mitad recupera
  parte sin apagar la corrección del transductor.
- ORBE 1.0 → 0.7: la ablación midió ~−1.6 dB de aire por ORBE.

## Resultados (dB relativos; Δ = render − original)

| Métrica | Original | v1 | Correctivo | Δ v1 | Δ corr | Recuperado |
|---|---|---|---|---|---|---|
| aire 8–20 kHz | −15.47 | −25.68 | **−21.66** | −10.21 | **−6.19** | **+4.02 dB** |
| high 4–8 kHz | −12.95 | −18.02 | **−14.17** | −5.07 | **−1.23** | **+3.84 dB** |
| uppermid 1–2 kHz | −8.94 | −11.96 | **−10.40** | −3.02 | **−1.46** | **+1.56 dB** |
| low 60–120 Hz | −6.83 | −4.60 | **−5.60** | +2.23 | **+1.23** | **+1.00 dB** |
| sub 20–60 Hz | −14.60 | −11.62 | **−12.56** | +2.98 | **+2.04** | **+0.94 dB** |
| presence 2–4 kHz | −11.22 | −10.35 | **−8.69** | +0.87 | **+2.53** | −1.66 dB (sobretiro) |
| lowmid 120–500 Hz | −4.85 | −7.26 | **−7.96** | −2.41 | **−3.11** | −0.70 dB (empeora) |
| mid 500–1 kHz | −8.28 | −6.53 | **−6.24** | +1.75 | **+2.04** | −0.29 dB (empeora) |
| corrLR | 0.6394 | 0.8484 | **0.8242** | +0.209 | **+0.185** | +0.024 (casi nada) |
| side/mid | −6.56 | −10.85 | **−10.14** | −4.29 | **−3.58** | +0.71 dB |
| LUFS | −15.1 | −22.2 | **−22.0** | −7.1 | **−6.9** | +0.2 dB |
| RMS / pico | −18.31 / −2.82 | −24.86 / −7.69 | −25.26 / −8.28 | — | — | — |

## Veredicto (verdad primero)

**SONIC SÍ aporta — medido.** El correctivo recupera **+4.02 dB de aire**,
+3.84 dB en high, +1.56 dB en uppermid y ~+1 dB en graves. La vía
SONIC → medición → corrección → motor funciona y se mide.

**Pero NO pasa los criterios de aceptación** (aire ±1 dB, corrLR ±0.05):
- Aire: −6.19 dB (criterio ±1 dB). Faltan ~5 dB que los knobs
  disponibles no pueden dar.
- corrLR: +0.185 (criterio ±0.05). Bajar ORBE 1.0 → 0.7 apenas lo mueve
  (+0.024): **el colapso de la imagen NO es ORBE**; vive en otro operador
  (campo/HOLOS o el guardián), y no se aísla con estos knobs.

**Límites medidos de la corrección por perfil:**
- Los 4 slots EQ (±2 dB c/u) no alcanzan: la corrección pedía
  low −3.50, mid −2.86, presence +5.82 — los tres se toparon con el clamp.
- El EQ es romo: el presence +2.00 arregla high pero sobretira
  presence 2–4 kHz (+2.53) y los cortes de low/mid sangran a lowmid
  (−3.11, peor que v1).
- El tilt es estructural y acumulativo (ablación 522: Volterra ~−3.8,
  ORBE ~−1.6, HOLOS ~−1, SALA ~−1.7, NEURO ~−3.3 dB de aire); ni con
  Volterra en 0 se llega a ±1 dB (off-volterra: −5.77 dB). La corrección
  completa exige trabajo de motor, no de perfil.

## Nota de alcance

El perfil correctivo **no se entrega como `.ivanna.json` cargable**: su
EQ neto es −2.42 dB y el parser lo rechaza por Matched-LUFS (neto ≤ ±0.5 dB,
`IvannaOmegaFileParser.MAX_NET_GAIN_DB`). Es un experimento a nivel de
driver, no un perfil shippable. La vía de aplicación de la app
(`SonicProfileApplier`) solo admite perfiles derivados por el servidor
(EQ neto 0 por construcción, guarda fail-closed) y no se usó para este
correctivo.
