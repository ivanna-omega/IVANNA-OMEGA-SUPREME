# FORMATO .ivanna — Tabla de cobertura campo por campo (v2.5.522)

Flujo FORMATO.ivanna, release v2.5.522. Base: main@521 (`675ed52`).
Fuente: `IvannaOmegaFile.kt` (esquema v1.0) + auditoría 521 §§3.12 y 7 (ítems 11, 12).

Leyenda: ✅ camino real al motor y verificado · ⚠️ camino parcial con causa ·
❌ sin camino (pendiente, con causa exacta). "Ruta A" = JNI → FusedChain
(app). "Ruta B" = SET_PERCEPTUAL_STATE → daemon → snapshot ABI v20 →
efecto en audioserver. Los defaults de la 521 se conservan: un perfil sin
los campos nuevos (o con los defaults) suena idéntico a la 521.

## engine — controles que suenan

| Campo del archivo | Ruta A (JNI → FusedChain) | Ruta B (snapshot ABI v20) | Estado |
|---|---|---|---|
| `orbe_amount` | `spatial.amount` → `nativeSetFusedControls` | `orbeAmount` → `orbe_amount` | ✅ (preexistente) |
| `orbe_distance_m` | `spatial.distanceM` | `orbeDistanceM` → `orbe_distance_m` | ✅ (preexistente) |
| `holos_amount` | `field.amount` | `holosAmount` → `holos_amount` | ✅ (preexistente) |
| `phi_amount` | `field.phiAmount` | `hyperAmount` → `hyper_amount` | ✅ (preexistente) |
| `volterra_enabled` | `transducer.correction` = 1.0 / 0.0 | `volterraEnabled` → `volterra_enabled` | ✅ (preexistente) |
| `volterra_mix` | `transducer.correction` = mix si enabled, 0.0 si no | viaja como on/off (`volterraEnabled`); el monto NO tiene slot propio en el snapshot | ⚠️ monto solo en Ruta A; en Ruta B es on/off (el snapshot solo lleva el flag). Preexistente; el diseño del snapshot no tiene campo de monto Volterra |
| `eq_bands_db.low_60_120` | `tonal.lowDb` | `holosEqLow` → `holos_eq_low` | ✅ (preexistente) |
| `eq_bands_db.mid_500_1k` | `tonal.midDb` | `holosEqMid` → `holos_eq_mid` | ✅ (preexistente) |
| `eq_bands_db.high_2k_4k` | `tonal.highDb` | `holosEqHigh` → `holos_eq_high` | ✅ (preexistente) |
| `eq_bands_db.presence_4k_8k` | `tonal.presenceDb` | `holosEqPresence` → `holos_eq_presence` | ✅ (preexistente) |
| `eq_bands_db` (sub, lowmid, highmid, air, ultra, + resto) | — | — | ❌ sin slot en FusedControls/DSPState: quedan en la huella para uso futuro (límite declarado del formato, no regresión) |
| `compressor.threshold_db` | `dynamics.compThresholdDb` | `compressor` (legacy) — SOLO en MANUAL; en AUTO el cerebro es el único escritor de esa key (F3b/512) | ⚠️ Ruta A siempre; Ruta B solo en MANUAL (diseño F3b, preexistente) |
| `compressor.ratio` | `dynamics.compRatio` | sin slot propio en el snapshot (el legacy `comp_amount` es otro control); la ratio viaja solo por Ruta A | ⚠️ Ruta A siempre; Ruta B sin slot (preexistente; el daemon no tiene campo de ratio fusionada) |
| `compressor.attack_ms` | `dynamics.compAttackMs` → slot JNI 63 → `FusedDynamics`/`MultibandCompressor::setAttack` | `compAttackMs` → `fused_comp_attack_ms` (ABI v20) → `omega_apply_snapshot` | ✅ NUEVO en 522 (antes fijo 5 ms) |
| `compressor.release_ms` | `dynamics.compReleaseMs` → slot JNI 64 → `setRelease` | `compReleaseMs` → `fused_comp_release_ms` (ABI v20) | ✅ NUEVO en 522 (antes fijo 100 ms) |
| `exciter_amount` | `dynamics.exciter` | `harmonicGain` — SOLO en MANUAL; en AUTO el cerebro es el único escritor (F3b/512) | ⚠️ Ruta A siempre; Ruta B solo en MANUAL (diseño F3b, preexistente) |
| `trim_db` | `tonal.trimDb` | `trimDb` → `fused_trim_db` (ABI v18) | ✅ (preexistente) |
| `net_gain_db` | no se aplica como ganancia (validación Matched-LUFS ≤ 0.5 dB) | — | ✅ por diseño (Regla de Oro: ganancia neta 0.0 dB) |
| `structural_split.transient_amount` | `split.transientAmount` → slot JNI 65 → HPSS `fused_split` | `splitTransientAmount` → `fused_split_transient_amount` (ABI v20) | ✅ NUEVO en 522 (antes muerto) |
| `structural_split.tonal_amount` | `split.tonalAmount` → slot JNI 66 → HPSS | `splitTonalAmount` → `fused_split_tonal_amount` (ABI v20) | ✅ NUEVO en 522 (antes muerto) |
| `structural_split.transient_energy_ratio` | huella medida, no control | — | ✅ por diseño (no se aplica) |
| `structural_split.tonal_energy_ratio` | huella medida, no control | — | ✅ por diseño (no se aplica) |

## fingerprint / derivation — informativos por diseño

`fingerprint` (loudness/spectrum/transient_tonal/stereo) y `derivation`
son huella y justificación: se parsean y se guardan, NO se aplican al DSP.
✅ por diseño, no es un defecto.

## Lo que este pase construyó (resumen técnico)

- **HPSS** (`app/src/main/cpp/fused/fused_split.{hpp,cpp}`): STFT N=512 /
  hop=128 (rejilla TΩ), Hann periódica, mediana temporal 9 frames causales
  + mediana frecuencial 17 bins, máscaras de Wiener que suman 1 (T+H =
  entrada), OLA 1/1.5. Latencia activa 384 muestras (~8 ms @ 48 kHz);
  bypass (0.0, 1.0) bit-exacto, latencia 0. Fundido wet ~20 ms contra seco
  sin retrasar. Sin malloc/locks/I-O en `process()`. Insertado en
  `FusedChain::process()` antes de APEX 1 y de NEURO·Ω (etapa de
  acondicionamiento, no 8º operador; los 7 canónicos no se reordenan).
- **Attack/release**: `DynamicsControls.compAttackMs/compReleaseMs`
  (defaults 5.0/100.0 ms = sonido 521), `FusedDynamics::applyControls`
  los empuja DESPUÉS de threshold/ratio (`Compressor::setParams` los
  pisaría si fuera antes), `MultibandCompressor::setAttack/setRelease`
  reenvían a las 3 bandas (sin cambios en ese header).
- **ABI v20**: +4 floats al final del snapshot antes de crc32
  (`fused_comp_attack_ms`, `fused_comp_release_ms`,
  `fused_split_transient_amount`, `fused_split_tonal_amount`); sizeof
  888 → 904, crc32 852 → 868, hmac 872..903, `OMEGA_CTRL_VERSION` 19 → 20.
  Defaults: 5.0 / 100.0 / 0.0 / 1.0. Daemon: `PendingPerceptual` +4 campos
  (NaN = ausente) + merge + `applyPendingPerceptual` con clamps; parse de
  las 4 claves camelCase en `SET_PERCEPTUAL_STATE`. Efecto: aplicación en
  `omega_apply_snapshot` vía `setFusedControls` (mismo patrón que los 12
  `fused_*` de v18).
- **Ruta A JNI**: +4 params al final de `nativeSetFusedControls` y
  `nativeSetFusedControlsRamped` (62 → 66 params; `rampHops` sigue al
  final en la rampada). Sin atomics `g_*` nuevos: el sync por bloque parte
  de los controles actuales y los preserva; `allOperatorsOff` ahora exige
  también `split.isNeutral()` (si no, un perfil solo-split sería
  neutralizado a bypass cada bloque — mismo fix en Ruta A y Ruta B).
- **Kotlin**: `DynamicsControls` +2, `SplitControls` nuevo,
  `FusedControls.split`, `FusedRampPolicy` probe +4, ambos `external fun`
  +4, ambas ramas de `routeANativeSink`, `buildFusedPerceptualFields` +4
  claves (no son campos del cerebro: viajan en AUTO y en MANUAL),
  `IvannaOmegaFile.toFusedControls` mapea split + attack/release,
  `ProfileApplier.translate` los traduce, `ProfileManager.applyToDsp` los
  aplica, `ParameterStore` los persiste (`fused_dyn_comp_attack_ms`,
  `fused_dyn_comp_release_ms`, `fused_split_transient_amount`,
  `fused_split_tonal_amount`). Default de esquema
  `IvannaOmegaStructuralSplit.transient_amount` 0.55 → 0.0 (fail-closed:
  un archivo sin sección split no debe encender el HPSS).
- **Tests nuevos**: `test_fused_split.cpp` (8 TESTs),
  `test_fused_dynamics.cpp` (+2 TESTs attack/release),
  `test_fused_chain.cpp` (+3 TESTs integración). Test ABI actualizado a
  v20 (97 checks) y pin de `test_route_b_output_mode.cpp` a v20.
  Tests JVM (2026-12-04, verificación por CI — Gradle local bloqueado):
  `FusedControlsBridgeTest` +1 (`attack-release y split viajan a Ruta B
  en AUTO y en MANUAL`, con defaults 5/100 y bypass (0,1));
  `FusedControlsRampedTest` +1 (`un cambio solo de attack o de split
  pide el centro de la ventana`, 24 hops); `FusedControlsPersistenceTest`
  ejercita las 4 claves nuevas en el round-trip (import
  `SplitControls` añadido; mismo fix en `ParameterStore.kt`, que
  importaba los controles uno a uno y le faltaba `SplitControls`);
  `IvannaOmegaFileTest` +4 aserciones de mapeo (10/120, split 0.55/1.0
  del fixture); `ProfileApplierTest` +4 aserciones de traducción
  (10/120, split 0.55/1.0 del JSON V11).
- **Pines ABI v19→v20 (2026-12-04, tras el primer ctest completo)**:
  el bump 888→904 rompió 6 entradas que pineaban la v19 y no estaban
  en la lista inicial: `test_upmixing_control_plane` (888/19),
  `test_user_flags_channel` (2 tests: RoomCorrection + FotoHolo),
  `test_supreme_five_axes`, `test_session_discovery` (versión, sizeof,
  crc32 852→868, hmac 856→872 + offsets de los 4 campos nuevos) y
  `test_master_acoustic_orchestrator` (presupuesto ABI <= 888 → 904).
  Todos actualizados con el mismo precedente v18→v19 y en verde
  (4+32+13+44+6 tests). Sin pines 888/19 restantes en `tests/` (los
  ficheros huérfanos v16/v17 no se compilan y quedan como estaban).
- **Medición del total (2026-12-04)**: `ctest -N` en el build
  clang++-18 completo = **2137** (no 2015). Desglose: 2002 (gate, 520)
  + 121 tests Portal/HCR que la 521 ya traía sobre la 520 (commit
  `04fde88`, 17 portal + 104 HCR; lo dice el propio CMakeLists) + 1
  sin atribuir en el diff 520→521 + 13 de este pase (8 split + 2
  dynamics + 3 cadena). La Puerta corre con `-LE QUARANTINED`, así
  que su vista es **2136** (menos `test_perf_auditor`, 1 en cuarentena
  preexistente); el gate queda en 2136/2136 con este desglose en el
  comentario de historia.
- **Ctest completo, 2ª corrida (2026-12-04, tras los fixes de pines)**:
  **2135/2137 en verde**. Los 2 fallos son flaky de temporización,
  en verde en aislamiento y sin relación con este pase:
  `NeuFase3Tail.TailCostLowerThanFftPair` (mediana ON−OFF −17.04 µs
  bajo carga paralela; piso −5 µs; 3/3 PASS en aislamiento; el propio
  test documenta −1.31 µs en la CI 473) y `test_route_a_asrc` (coste
  ASRC+Ψ 513.6 µs vs presupuesto 500 µs en VM compartida; 2/3 PASS
  en aislamiento: 326.7 / 332.0 µs). No se ponen en cuarentena: la
  salida de cuarentena exige confirmación de Esse (C11/510).
  Logs en `build-522-host-logs/` (el build dir de 448 MB se borró
  tras la verificación; se reconstruye con cmake 3.30.3 de
  `~/workspace/cmake-3.30.3-linux-x86_64/bin/cmake`).
- **Verificación de sintaxis host (clang++-18, 2026-12-04)**:
  `IvannaFusionCore.cpp` EXIT 0, 0 errores; `omega_effect.cpp` EXIT 0,
  0 errores (con los include paths del target `omega_effect`, incluido
  `magisk_module/engine/effect`); `ivanna_omega_jni.cpp` parsea limpio
  en la región editada (3930–4300, 0 errores): los 20 errores restantes
  son huecos PREEXISTENTES del stub host (`jni.h` sin `jdoubleArray` /
  `jlongArray` / `GetDoubleArrayElements` / `GetByteArrayElements`,
  líneas 1562–7218), no del código nuevo. Firmas JNI verificadas
  por script: Kotlin 66/67 params = C++ 66/67, mismo orden, sink pasa
  los 4 args en ambas ramas.

## Pendiente (no arreglado, con causa exacta)

1. **EQ: 6 bandas sin slot** (`sub`, `lowmid`, `highmid`, `air`, `ultra`,
   + resto de `eq_bands_db`): no existe campo en `FusedControls` ni en
   `DSPState` para ellas. Añadirlas exige diseñar 6 slots nuevos (JNI +
   snapshot + motor tonal) — fuera del alcance de este pase (ítems 11-12).
   Quedan en la huella, como declara el propio formato.
2. **Ratio del compresor sin slot en Ruta B**: el snapshot no tiene campo
   de ratio fusionada (`comp_amount` legacy es otro control). La ratio
   viaja por Ruta A (JNI) siempre; en Ruta B el compresor usa la ratio que
   el efecto ya tenga. Añadirlo exigiría otro campo ABI (v21).
3. **Volterra mix como monto solo en Ruta A**: el snapshot solo lleva el
   flag `volterra_enabled`. El monto viaja por JNI a Ruta A; en Ruta B es
   on/off. Mismo motivo que (2): falta campo ABI.
4. **`DSPState` legacy sin slot attack/release/split**: el `toDspState`
   no los lleva (el compresor legacy usa gamma, 31/176 ms fijos). El camino
   vivo es el fusionado (`FusedControls`), que sí los lleva y suena; el
   `DSPState` es espejo legacy. No se toca el legacy por regla durable.
5. **Threshold/exciter en Ruta B solo en MANUAL** (F3b/512): en AUTO el
   cerebro es el único escritor de las keys `compressor`/`harmonicGain`.
   Diseño vigente, no defecto; documentado aquí para no redescubrirlo.
6. **trans_eq/tonal_eq, trans_dyn/tonal_dyn, solo_trans/solo_tonal** del
   diseño STRUCTURAL_SPLIT §4: fuera de este pase (el formato v1.0 solo
   promete `transient_amount`/`tonal_amount`). El HPSS deja las corrientes
   separadas disponibles (`separate()`), así que son trabajo futuro sin
   re-arquitectura.
7. **Verificación en vivo pendiente**: los tests host verifican DSP,
   snapshot y daemon (merge+apply). La compilación Android (Gradle/NDK:
   `omega_effect.cpp`, `IvannaFusionCore.cpp`, `ivanna_omega_jni.cpp`) y
   la escucha en el teléfono van por la CI y por Esse — Gradle local no
   funciona en esta VM (conexión cliente→daemon bloqueada) y
   `omega_effect.cpp` está bloqueado para host (REPORT 0021).
