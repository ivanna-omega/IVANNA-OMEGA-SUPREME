# AUDITORÍA FÍSICA NUEVA — VÍA 1, 518 (2.0+)

**Rama:** `feature/518-fisica-nueva` sobre `feature/517-magistral` @ `9183ece`
(pendiente rebase sobre `feature/518` cuando exista; no existe en remoto a 2026-12-01).
**Clon:** `~/workspace/ivanna-518-fisica` (completo, 3,645 archivos; `core.hooksPath=/dev/null`, sin hooks).
**Alcance:** SOLO 2.0+ (estéreo/multicanal, bocinas en sala). Cadena de referencia:
Genezi 2.0 + sub, sala 4.0×7.0 m, escucha a 3 m. **Audífonos NO se auditan ni se tocan**
(orden de Esse 2026-12-01 05:22 CST). **El arnés NO lee el snapshot** (ABI v18
colisionada: 512-audit HMAC 840B vs 517 `fused_*` 856B; la v19 la reconcilia el
coordinador de telemetría en `feature/518`).

**Estado: AUDITORÍA MEDIDA COMPLETA.** Arnés host sobre la FusedChain real
(`tests/test_518_fisica_nueva_20.cpp` + `test_518_fisica_nueva_20b.cpp`, 14 tests,
todos en verde). Logs: `MEDICIONES-518-20-host.txt`, `MEDICIONES-518-20b-host.txt`,
`MEDICIONES-518-20b7-host.txt`. Método validado: NEUTRAL mide THD+N −153 dB @1 kHz,
−151.6 dB @100 Hz, −220 dB @8 kHz, ganancia 0.00 dB en las 27 bandas, IMD SMPTE
−176 dB, latencia de puerta 0.0 ms — el piso es el de la doble precisión, no del arnés.
Criterio magistral usado: THD+N ≤ −70 dB (el del guardián HOLOS), IMD SMPTE ≤ −60 dB.

## 1. Cadena viva (lo que Esse escucha en la 517)

Núcleo compartido Ruta A/B: `FusedChain` (`useFusedChain_ = true`, `g_useFusedChainRouteA{true}`).
Orden (`fused/fused_chain.cpp:1375+`): 0. Brain (NEURO·Ω) → 1. Spatial (ORBE·Ω) →
2. Field (HOLOS·Ω + OmniField + Phi) → 3. ListenerRoom (SALA VIVA, RIR wet 0.22) →
4. Transducer (VOLTERRA·Ω, identidad sin kernel) → 5. Tonal (ARMONÍA) → 6. Dynamics
(PULSO) → APEX 2 (re-suma de transitorio) → 8. Conservation (amount 0, OFF) → TΩ/D10
LTI (matriz Kirkeby XTC) → árbitro D10 (solo observa; `energyCorrectionEnabled=false`)
→ techo duro ±0.9885531 (−0.1 dBFS) dos veces. Doble precisión extremo a extremo.
`apexEnabled_{true}`, `volumetricEnabled_{true}`, `experienceCompilerEnabled_{true}`.
`g_neuEnabledA{false}` — el compilador NEU·Ω (camino serial alternativo) está OFF;
el camino serial ORBE→HOLOS es el vivo.

### Defaults vivos (`fused/fused_controls.hpp`, preset ATREVIDA 502)
| Operador | Default | Nota |
|---|---|---|
| ORBE amount / distanceM / width | 1.0 / 1.0 m / 1.0 | doc ORBE decía distancia 0.35 m; el control trae 1.0 m |
| ORBE hrtfWet / headTracking / xtcEnabled / upmixEnabled / auxEnabled | 1.0 / true / false / false / false | XTC OFF por defecto |
| HOLOS amount / phiAmount / harmonics / diffuse / omniAmount / roomRt60 | 1.0 / 0.5 / 0.002 / 0.85 / 1.0 / 0.34 s | harmonics clampado al máximo validado 0.002 |
| SALA VIVA roomWet / rt60Sec / roomSizeM | 0.22 / 0.34 s / **5.0 m** | doc SALA VIVA: 7.0 m — el default modela una sala 29% más corta |
| VOLTERRA correction | 1.0 | identidad: sin kernel GENEZY01 la puerta Volterra está cerrada |
| ARMONÍA curve / trimDb / loudnessComp / amount | 1 Harman 2018 / 0 / true / 1.0 | trim P8 +14.652 dB (GENEZI) solo vía `applyCompiledExperience` |
| PULSO punch / width / safety / compThreshold / compRatio / exciter | 0 / 1.0 / 1.0 / −12 dB / 1.0 / 0 | safety limiter ON por defecto |
| NEURO mode / adaptation | 0 AUTO / 1.0 | ON |
| Conservation amount | 0.0 | OFF |

Montos vivos re-emputados por la app en Ruta B (AGENTS.md): ORBE 0.528 / HOLOS 0.364
(no son constantes del repo: los calcula el DecisionAgent). **Medido: GENEZI_LIVE
(0.528/0.364) es IDÉNTICO a GENEZI_ATR (1.0/1.0) en todas las métricas (THD+N,
ganancia por banda a 0.01 dB, ILD, LUFS)** — bajar ORBE/HOLOS no arregla nada:
los degradadores dominantes (NEURO, FIELD, trim) no dependen de esos amounts en
este rango (OmniField corre a 1.0 propio en ambos; el cerebro es independiente).

## 2. La "Puerta Genezi": incompleta en GENEZI (verificado en código)

`omega_output_is_speakers_like(mode)` = SPEAKERS || GENEZI, pero los gates NO tratan
igual los dos modos:

| Gate | SPEAKERS | GENEZI | Consecuencia |
|---|---|---|---|
| `effectiveOrbeAmount()` | 0 | **amount del usuario** | ORBE renderiza en GENEZI |
| `effectiveHrtfWet()` | 0 | 0 | HRTF off en ambos |
| `selectBinauralStage()` | None | **Orbe** (si amount>0) | render binaural de campo cercano sobre bocinas |
| `FusedField::isSpeakers()` | true | false | en GENEZI: `hp.amount` y `hp.diffuse = 0.85` plenos (HOLOS + BRIR difusa artificial) |
| XTC | solo si `xtcEnabled` (default false) | solo si `xtcEnabled` (default false) | **XTC OFF por defecto con binaural ON** |
| AuxField | solo si `auxEnabled` (false) | solo si `auxEnabled` (false) | off |
| TΩ (`tOmegaActive()`) | ON si no neutro | ON si no neutro | matriz Kirkeby corre en ambos |

En GENEZI la cadena aplica **render binaural de campo cercano (ORBE: ILD por banda +
ITD + proximidad ≤+6 dB, sin HRTF) + HOLOS pleno con cola difusa BRIR 0.85** a una
alimentación de bocinas que luego sufre la diafonía de la sala (κ≈0.3). La física de
Ψ (Ec. 7) y Ω (§5) dice que en estéreo el ILD radiable limpio tiene techo
D_max(0.3) ≈ 10.5 dB y que la pre-compensación correcta es dipolar/XTC, no binaural.

Otros detalles verificados:
- `roomSizeM` escala la geometría de referencia 3.83×7.00×2.83 m por `roomSizeM/7.0`
  (`fused_listener_room.cpp:161`): default 5.0 → sala modelada 2.74×5.0×2.02 m, no la
  de Esse (4.0×7.0). **Medido: roomSizeM 7.0 vs 5.0 no cambia NADA a 1 kHz**
  (ganancia −10.50 dB y fase idénticas) — el default de sala no es factor a 1 kHz.
  El notch modal es fail-closed (prominencia 0 → OFF).
- `pushEffectiveControls` arbitra bien: widener M/S del guardián suprimido con render
  binaural o en SPEAKERS (Fallo 3b); presupuesto tonal único (ARMONÍA posee Harman,
  Φ a mitad de wet, SALA VIVA sin Harman — Fallo 3c).
- Puerta HRTF: con ORBE a 0 y headTracking ON, la etapa HRTF SIGUE renderizando
  (excepción de pitch) — "ORBE a 0" no silencia lo espacial si el tracking está ON.

## 3. RESULTADOS MEDIDOS (host, FusedChain real, 48 kHz)

### 3.1 Distorsión — THD+N (criterio ≤ −70 dB)
| Config | @100 Hz | @1 kHz | @8 kHz |
|---|---|---|---|
| NEUTRAL | −151.58 | −153.04 | −220.50 |
| **GENEZI_ATR** | **−38.18** | **−48.03** | **−48.31** |
| GENEZI_ATR_T (+14.652) | −38.69 | **−27.93** | −48.38 |
| GENEZI_LIVE | −38.19 | −48.04 | −48.55 |
| SPEAKERS_ATR | −38.19 | −48.05 | −48.20 |
| ABL_NO_BRAIN | −39.82 | −58.43 | −65.81 |
| ABL_NO_FIELD | −46.01 | −55.77 | −54.12 |
| ABL_NO_OMNI | — | −55.07 | — |
| ABL_NO_TONAL | — | −50.41 | — |
| ABL_NO_TOMEGA | — | −44.30 | — |
| ABL_NO_SPATIAL | — | −48.04 | — |
| ABL_NO_SAFETY / ABL_NO_APEX | — | −48.03 / −48.01 | — |
| NO_BRAIN+NO_FIELD+NO_TONAL+NO_ROOM | — | **−89.66** | — |
| SOLO_BRAIN | — | −58.24 | — |
| SOLO_FIELD | — | −59.35 | — |
| SOLO_TONAL | — | −91.96 | — |
| SOLO_ROOM | — | **−30.67** (¡clipping!) | — |

Anatomía del residuo @1 kHz (dB rel. a fundamental): GENEZI_ATR tiene **H3 −49.55
y H5 −56.73** (armónicos IMPARES dominantes), H2 −84.72, bandas laterales ±375 Hz
−87/−94 dB. Sin cerebro: H3 cae a −73.56 (el cerebro aporta ~24 dB de H3).
Sin campo: H2 cae a −121.49 (el campo aporta ~37 dB de H2, pares). Sin cerebro
ni campo: H3 −33.76 / H5 −35.78 — eso es el clipping de la SALA (ver §3.4).

### 3.2 IMD SMPTE 60 Hz + 7 kHz (criterio ≤ −60 dB)
| Config | IMD |
|---|---|
| NEUTRAL | −176.38 |
| **GENEZI_ATR** | **−11.35** |
| GENEZI_ATR_T | −11.32 |
| NO_BRAIN | −13.12 |
| **NO_FIELD** | **−48.10** |

El campo aporta ~37 dB de IMD: los graves modulan los agudos a −11 dB (pumping/
respiración de agudos con el bajo). Ganancias SMPTE: 60 Hz −11.57 dB, 7 kHz −19.03 dB.

### 3.3 Respuesta en frecuencia — ganancia por banda, multitono 1/3 octava (dB)
GENEZI_ATR (40 Hz→16 kHz): −9.62 −9.53 −9.44 −9.43 −9.77 −10.80 −13.69 −17.95
−21.45 −28.39 −25.62 −16.28 −10.43 −6.58 −7.49 −11.44 −10.70 −5.11 −8.13 −0.53
−5.66 −0.15 −8.36 −18.20 −28.45 −20.53 −26.97. **Media −12.99, rango 28.3 dB
(mín −28.45 @10 kHz, máx −0.15 @6.3 kHz).** Con trim +14.652: media −2.31,
**rango 28.7 dB (−18.17 @10 kHz … +10.57 @6.3 kHz)** — el trim plano NO puede
compensar una montaña rusa de 28 dB; deja +10.6 dB a 6.3 kHz y −18.2 dB a 10 kHz.
Tonos individuales confirman la forma: 100 Hz −12.74 dB, 1 kHz −10.50 dB,
8 kHz −19.87 dB.

Descomposición por operador SOLO (media / mín / máx):
| Solo | Media | Mín | Máx | Lectura |
|---|---|---|---|---|
| BRAIN | −11.40 | −16.56 | −5.62 | pérdida ancha + rolloff HF (800 Hz −5.6 → 8 kHz −16.5) |
| FIELD | −7.43 | −19.99 | +5.68 | muescas profundas @315 Hz (−20) y @10 kHz (−19); pico +5.7 @5 kHz |
| ROOM | −2.26 | −10.37 | +4.26 | +4.3 @800 Hz, −10.4 @10 kHz |
| TONAL | −2.46 | −8.36 | +4.19 | +4.2 @3.15 kHz, −8.4 @16 kHz |
| SPATIAL / TRANSD / DYN | −3.22 | −8.05 | +2.78 | idénticos entre sí: es el piso común (TΩ+APEX, ver abajo) |
| (piso común TΩ) | — | — | — | ABL_NO_TOMEGA mejora la media +4.37 dB; TΩ solo ≈ −3.2 dB con rolloff HF −8 dB |

SPATIAL, TRANSD y DYN solos son idénticos a 0.01 dB: ninguno de los tres cambia
la señal en este test; su forma común es TΩ (APEX no afecta al multitono
estacionario: ABL_NO_APEX ≡ GENEZI_ATR a 0.01 dB).

### 3.4 El trim P8 +14.652 dB — CLIPPING MASIVO (barrido @1 kHz, −3 dBFS)
| Trim | THD+N | Ganancia | Pico | Muestras en techo |
|---|---|---|---|---|
| 0 dB | −48.03 | −10.50 dB | 0.9358 | 0 / 144000 (0%) |
| +6 dB | −48.03 | −4.50 dB | 0.9886 | 229 (0.16%) |
| +10 dB | −48.03 | −0.50 dB | 0.9886 | 3104 (2.16%) |
| +12 dB | −48.03 | +1.50 dB | 0.9886 | 6270 (4.35%) |
| **+14.652 dB** | **−27.93** | **+3.47 dB** | 0.9886 | **42740 (29.68%)** |

El trim es 100% efectivo en ganancia hasta +12 dB (sin absorción de PULSO en este
test), pero **cualquier trim ≥ +6 dB ya recorta un tono a −3 dBFS**, y el trim P8
(+14.652) deja el 29.7% de las muestras planchadas en el techo, con H3 a −30.15 dB
y H5 a −33.48 dB (firma de clipping duro). En música-like a −3 dBFS: LUFS +5.33 dB
(debería ser 0.0), 50 muestras en techo; a 0 dBFS: 149 muestras (0.103%).
La ganancia neta con trim es +3.47 dB, no 0.0 dB: la calibración P8 (LOO a 1 kHz)
no cierra en tono (ni en música: +5.33 LUFS).

**La SALA sola también recorta** (SOLO_ROOM: THD+N −30.67, ganancia +3.36 dB,
35,896 muestras en techo, 24.9%): RIR wet 0.22 demasiado caliente a 1 kHz
(+3.36 dB con TΩ; ~+1.3 dB propia). En la cadena completa no se ve porque el
pad de −13 dB del cerebro la enmascara — **el cerebro es accidentalmente la red
de seguridad de ganancia de la cadena**: sin él (NO_BRAIN+NO_FIELD) la cadena
recorta al 24.9% aunque el trim sea 0. El trim aplicado DESPUÉS de la sala
re-amplifica y vuelve a recortar.

### 3.5 Imagen estéreo — ILD @1 kHz (κ=0.3, D_max ≈ 10.46 dB)
| Config | ILD_in | ILD_out | ILD_percibido | Error percibido |
|---|---|---|---|---|
| NEUTRAL | 6.00 | 6.00 | 3.14 | −2.86 |
| **GENEZI_ATR** | **6.00** | **1.35** | **0.73** | **−5.27** |
| GENEZI_ATR | 12.00 | 1.23 | 0.66 | −11.34 |
| **NO_FIELD** | 6.00 | **7.76** | **3.99** | −2.01 |
| NO_OMNI | 6.00 | 3.02 | 1.71 | −4.29 |
| NO_DIFFUSE | 6.00 | 1.35 | 0.73 | −5.27 |
| NO_BRAIN | 6.00 | 1.39 | 0.75 | −5.25 |
| NO_SPATIAL | 6.00 | 1.48 | 0.80 | −5.20 |
| NO_FIELD+NO_BRAIN | 6.00 | 7.85 | 4.03 | −1.97 |
| XTC_ON | 6.00 | 1.21 | 0.65 | −5.35 |
| NO_DIFFUSE+XTC_ON | 6.00 | 1.22 | 0.65 | −5.35 |

**El campo colapsa el ILD: 6 dB → 1.35 dB a la salida (0.73 dB percibido);
12 dB → 1.23 dB (0.66 dB percibido). La imagen estéreo se va al centro.**
Sin campo, la cadena EXPANDE el ILD (7.76 dB: ORBE pre-compensa la diafonía
de la sala; percibido 3.99 dB, mejor que el bypass 3.14 dB). OmniField es
~la mitad del colapso (sin él: 3.02 dB). **El parámetro `diffuse` NO es la
causa (0.85→0 no cambia nada).** XTC no lo restaura (el ILD se destruye
después de XTC, en el campo). Integridad mono: con L==R a la entrada,
|L−R| máx a la salida es 9.72e-03 (~1%): el campo descorrelaciona el mono;
sin campo cae a 3.77e-04.

### 3.6 Música-like (12 senos + AM 0.5 Hz, pico −3 dBFS)
| Config | LUFS in→out | Crest | Pico | Techo |
|---|---|---|---|---|
| NEUTRAL | −11.36 → −11.36 | 11.57 → 11.57 | 0.7071 | 0 |
| GENEZI_ATR | −11.36 → −16.71 (−5.35) | 11.57 → 10.35 | 0.5918 | 0 |
| GENEZI_ATR_T | −11.36 → −6.03 (**+5.33**) | 11.57 → 10.30 | 0.9886 | 50 |
| GENEZI_LIVE | −11.36 → −17.17 (−5.81) | 11.57 → 10.08 | 0.5991 | 0 |
| ABL_NO_BRAIN | −11.36 → −10.74 (+0.62) | 11.57 → 10.18 | 0.6308 | 0 |
| ABL_NO_TOMEGA | −11.36 → −12.88 (−1.52) | 11.57 → 11.05 | 0.7351 | 0 |

Sin cerebro la cadena es casi neutra en nivel en música (+0.62 LUFS). El crest
cae ~1.2–1.5 dB en todas las configuraciones enganchadas (aplanamiento dinámico).

### 3.7 CPU y latencia (host VM débil, 1.5 CPU compartidas — cifras relativas)
- ms/hop (128 muestras, presupuesto 2.67 ms): NEUTRAL 0.801, **GENEZI_ATR 9.232**
  (3.46× RT), GENEZI_LIVE 7.079, SPEAKERS_ATR 2.917 (1.09× RT).
- xRT en tono (proceso por bloques): GENEZI_ATR 0.94–1.15 (el host va justo o
  por debajo de RT; la VM está cargada por otro trabajo — no es medida de
  dispositivo). El dato de dispositivo sigue siendo el sondeo 2026-11-12:
  DSP total 9.6–10.9 ms vs presupuesto 6.67 ms, xruns subiendo.
- Latencia de puerta AM: NEUTRAL 0.0 ms, **GENEZI_ATR 30.0 ms**, NO_BRAIN 30.0 ms
  (STFT 1024 muestras ≈ 21.3 ms + operadores; el cerebro no añade latencia).
  El impulso solo ve el feedthrough seco (2 muestras).
- Rizado AM 375 Hz: 0.08–0.09 dB (GENEZI_ATR), 0.00 dB en neutro — **NEUTRO**
  (el v3/D10 lo eliminó; el ratio viejo 1.2647 ya no existe).

### 3.8 Números ya medidos en el repo (citados, coherentes con lo medido aquí)
- P8, tabla GENEZI all-1.0, tono 1 kHz −3 dBFS, trim 0 (`experience_compiler.cpp`):
  ALL7 −11.754 dB; LOO: ORBE +0.020, HOLOS +0.045, SALA −0.043, VOLTERRA +0.000,
  ARMONÍA +0.859, PULSO −0.008, **NEURO −11.162 dB**; trim que cierra 0.0 dB +14.652 dB.
  Mi medición: ALL7 a 1 kHz −10.50 dB (vs −11.754 documentado; 1.25 dB de diferencia
  por señal/método), NEURO solo −12.03 dB (SOLO_BRAIN) — coherente.
- Guardián de armónicos HOLOS (`HolosOperator.hpp`): harmonics=0.298 → THD+N
  −41.1/−43.6 dB; máximo validado 0.002 (a amount 1.0 pasa con solo 1.5 dB de
  margen @100 Hz). La guarda clampa al leer. **Mi medición: la cadena completa
  a 100 Hz está en −38 dB aunque el término K esté guardado — el problema ya no
  es el K, es el campo entero (IMD −11 dB) + el cerebro.**
- Sondeo en vivo Moto G85 v2.5.428, 2026-11-12 23:43 CST: DSP total 9.6–10.9 ms
  vs 6.67 ms; HOLOS p99 13–25 ms; xruns 962 y subiendo. "Tidal original suena bien:
  el problema es el procesado de IVANNA". Causa estructural: 10 FFTs de 512 por hop
  en serie, 2 OLA, latencia espectral 1024 muestras.

## 4. TABLA DE VEREDICTOS

| # | Bloque | Veredicto | Mecanismo (medido) | Números |
|---|---|---|---|---|
| 1 | **Trim P8 +14.652 dB** | **DEGRADA (grave)** | Recorte duro en el techo: el trim compensa una pérdida RMS (LOO 1 kHz) pero los picos ya van altos (sala+TΩ +3.4 dB); 29.7% de muestras planchadas | THD+N −27.93 dB @1 kHz; 42,740/144,000 en techo; H3 −30.15; LUFS +5.33 |
| 2 | **NEURO·Ω (cerebro)** | **DEGRADA** | Pad de ~−13 dB (solo −12.03 dB @1 kHz; −11.4 dB media por banda) + generador de armónicos impares (H3) | THD+N −48.03 con él, −58.43 sin él; H3 −49.55 → −73.56 sin él; solo: −58.24 dB |
| 3 | **FIELD (HOLOS·Ω + OmniField + Phi)** | **DEGRADA (grave)** | IMD masiva (graves modulan agudos), colapso de ILD, armónicos pares, muescas espectrales @315 Hz y @10 kHz | IMD −11.35 dB (→−48.10 sin campo); ILD 6→1.35 dB; H2 −84.72 (→−121 sin campo); solo: media −7.43 dB, mín −19.99 |
| 4 | **OmniField (dentro del campo)** | **DEGRADA** | ~La mitad del colapso de ILD + ~7 dB de THD+N + descorrelación de mono | Sin él: THD+N −55.07 (vs −48.03); ILD 1.35→3.02 dB; monoMax 9.7e-03→4.0e-04 |
| 5 | **SALA VIVA (RIR wet 0.22)** | **DEGRADA (enmascarada)** | RIR demasiado caliente (+3.36 dB con TΩ @1 kHz): recorta sola al 24.9% cuando el pad del cerebro no la enmascara | SOLO_ROOM: THD+N −30.67, 35,896 en techo; NO_BRAIN+NO_FIELD: −30.67 |
| 6 | **TΩ (matriz Kirkeby)** | **ELEVA (distorsión) / DEGRADA (tono)** | Mejora THD+N ~4 dB y aporta +2.1 dB @1 kHz, pero impone rolloff HF −8 dB y forma espectral propia | Sin TΩ: THD+N −44.30 (vs −48.03), media −8.62 (vs −12.99); solo: media −3.22 |
| 7 | **ORBE en GENEZI** | **NEUTRO→ELEVA** | A 1 kHz no aporta distorsión (ABL_NO_SPATIAL ≡ ATR); expande el ILD y pre-compensa la sala (7.76 dB out, 3.99 percibido) | THD+N −48.04 sin él; ILD 7.76 sin campo |
| 8 | **ARMONÍA (Harman + EvoEQ + trim 0)** | **NEUTRO** | Limpia sola (−91.96 dB); aporta +2.08 dB @1 kHz y su propia forma (+4.2 @3.15 kHz, −8.4 @16 kHz) | SOLO_TONAL −91.96 dB; ABL_NO_TONAL −50.41 |
| 9 | **PULSO / safety / APEX** | **NEUTRO** | Sin cambio medible en tono estacionario ni multitono (safety no engancha a −3 dBFS; APEX ≡ ATR) | ABL_NO_SAFETY −48.03; ABL_NO_APEX −48.01 |
| 10 | **VOLTERRA transductor** | **NEUTRO** | Identidad sin kernel; no degrada ni corrige | SOLO_TRANSD ≡ piso común |
| 11 | **Rizado AM 375 Hz** | **NEUTRO** | 0.08–0.09 dB (el v3/D10 lo eliminó) | — |
| 12 | **CPU / xruns** | **SOSPECHOSO** | 9.23 ms/hop en host débil (3.46× RT); SPEAKERS 2.92 ms/hop; en vivo 9.6–10.9 ms vs 6.67 ms (2026-11-12) | Falta confirmación en el G85 con la 517 |
| 13 | **Latencia 30 ms** | **NEUTRO (música)** | Camino procesado 30 ms (STFT); no degrada el sonido en escucha de música; sí importa para lazo cerrado | — |
| 14 | **Conservation (árbitro)** | **NEUTRO** | OFF por defecto | — |
| 15 | **XTC** | **NEUTRO (inútil hoy)** | No restaura el ILD porque el campo lo destruye después; añade −0.8 dB de pérdida | XTC_ON: ILD 1.21, THD+N −46.99 |

**Resumen en una línea:** la física nueva degrada porque (a) el trim P8 recorta el 30%
de las muestras, (b) el cerebro pierde ~13 dB y genera H3, (c) el campo genera IMD
de −11 dB y colapsa la imagen estéreo, (d) la sala recorta sola cuando se la
desenmascara, y (e) cada operador impone su propia forma espectral (28 dB de
montaña rusa que ningún trim plano puede compensar). Bajar ORBE/HOLOS no arregla
nada: los degradadores no dependen de esos amounts.

## 5. Bloques no vivos (fuera de la auditoría de degradación)
Σ (preservación holofónica): SOLO DISEÑO. Ω (operador universal): SOLO DISEÑO
(sus teoremas D_max/pre-compensación son el criterio de §3.5). NEU·Ω compilador
más allá de Fase 6: cableado, `g_neuEnabledA=false`. Bucle neural / 5D / EEG:
no implementado. OT pinna / BEM HRTF / MOC / anti-adaptación / sala diferenciable:
no implementado.

## 6. Correcciones (fase siguiente, cada una con su A/B)
1. **Trim:** capar el trim por medición de pico (no por LOO RMS) y/o recalcular la
   tabla P8 con el criterio de no-clipping; el trim +14.652 actual queda prohibido
   hasta que la cadena no recorte con él. Alternativa raíz: quitar la pérdida del
   cerebro en origen y que el trim tienda a 0.
2. **NEURO:** encontrar en `fused_brain.cpp`/Φ por qué pierde ~13 dB y genera H3;
   si es ganancia de normalización, corregir el staging; si es intrínseco, modo
   sombra hasta tenerlo medido.
3. **FIELD:** encontrar en `HolosOperator`/`OmniField` la operación que colapsa el
   ILD (no es `diffuse`) y la que genera IMD −11 dB; aislar por sub-bloque
   (Holos core vs OmniField vs Phi vs Gamma).
4. **SALA:** normalizar la ganancia de la RIR (wet 0.22 no debe dar +3.36 dB @1 kHz).
5. **TΩ:** revisar la matriz Kirkeby (rolloff HF −8 dB) — candidata a re-calibración.
6. **CPU:** si las correcciones no bajan los 9.23 ms/hop, evaluar el camino NEU·Ω
   (Fase 6, medido ≤ −60 dB vs serial).
Regla de oro: lo no verificable, fuera o en sombra; nada que degrade.
