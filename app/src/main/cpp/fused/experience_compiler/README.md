# P8 — Compilador de Experiencia (Frente E, 2026-11-24)

P8 del plan `PLAN_P7_P10.md` §3. Módulo C++ standalone, sin cablear en
la app, sin tocar audio: solo compila intenciones a parámetros.

## Qué se construyó (P8.1 + P8.2 + P8.3)

- `experience_compiler.hpp/.cpp` — `ExperienceVector` E = [I, D, S, T,
  M, F, A] en [0,1] + incertidumbre; `ReachableRegion`; compilador
  intención → amounts por operador + trim maestro.
- `experience_compiler_test.cpp` — tests host, incluido el gate P8.3:
  50 intenciones compilan sin violar 0.0 dB ni salir de [0,1].

## Qué es nominal y qué está medido (honesto, 2026-11-24)

- **Mapa E → operadores: NOMINAL** (diagonal I→ORBE, D→HOLOS,
  S→SALA_VIVA, T→VOLTERRA, M→ARMONÍA, F→PULSO, A→NEURO). Punto de
  partida por razonamiento, no calibración.
- **Coeficientes de ganancia por operador: NOMINALES** (ORBE +0.10,
  HOLOS −0.05, SALA_VIVA +0.08, VOLTERRA +0.12, ARMONÍA +0.06,
  PULSO −0.04, NEURO +0.02 dB por unidad de amount). El trim maestro
  los compensa exactamente: ganancia neta 0.0 dB **dentro de este modelo
  nominal**. La ganancia real de cada operador se mide en P2/P3.
- **Región alcanzable: NADA MEDIDO.** Los 7 componentes quedan
  `measured=false`; un objetivo en [0,1] se clasifica `Unknown` (no se
  puede probar alcanzabilidad ni negarla) y uno fuera de [0,1] es
  `Unreachable` con su punto más cercano. Cuando P3 dé los límites
  físicos y P4 los de control, los rangos se rellenan sin cambiar la
  interfaz.

## P8.4 — Reglas de adaptación (IMPLEMENTADO 2026-11-30, rama exec/eyi-p84-sessiongate-ivanna)

- `experience_adapter.hpp/.cpp` — `ExperienceAdapter` (funciones puras +
  estado mínimo `AdapterState`): re-compilar solo si distancia en E >
  0.20 (estricto), |Δamount| ≤ 0.20 por operador, Δ mínimo 0.01,
  incertidumbre media > 0.80 → modo seguro, máximo 1 re-aplicación por
  pista (lo demás se difiere a la próxima pista), trim recomputado sobre
  lo efectivamente aplicado (neta 0.0 dB dura), fuera de la región se
  declara inalcanzable y se aplica el punto más cercano. Sin entrada de
  movimiento ni de nivel en la v1 (regla provisional §7: no se
  re-compila en vivo por movimiento).
- `experience_adapter_test.cpp` — suite T1–T16: **57 checks, 0 fallos**
  (clang++-18 + ccache, standalone + registrada en `tests/CMakeLists.txt`).
- **Llamador REAL (2026-11-30, rama feature/p8-caller-nominal):** la
  cadena ES el llamador (`FusedChain::setExperienceTarget()` /
  `noteExperienceSessionChange()` + `experienceTrackToken()`): guarda el
  `AdapterState` y el objetivo E vigente y los cruza con los dos eventos
  de producción — intención E nueva (JNI `nativeSetExperienceTarget`,
  hoy sin llamador Kotlin; la UI/P8.5 la alimentará tras la prueba
  ciega) y cambio de sesión/pista confirmado por el daemon (el watchdog
  de `IvannaGlobalEffectManager` notifica por JNI
  `nativeNoteExperienceSessionChange` en cada sesión fresca y viva de
  GET_STATUS, ≤3 s). El JNI espeja los amounts ORBE/HOLOS aplicados a
  los atomics de Ruta A (si no, `syncFusedControlsRouteA()` los
  reescribiría en el siguiente bloque). Sin objetivo declarado el
  llamador no aplica nada (fail-closed). Test `test_p8_caller.cpp`:
  primera aplicación inmediata, diferido mid-track, aplicación en
  cambio de sesión con rate-limit 0.20, 1 por pista, modo seguro,
  flag OFF, neta 0.0 dB.
- **Tabla nominal por MODO (2026-12-01, rama fix/p8-tabla-genezi):** la
  tabla nominal NO es única: HEADPHONES (trim +19.482 dB en all-1.0)
  y GENEZI (trim +14.652 dB) se midieron por separado (LOO + barrido
  de trim en host, tono 1 kHz −3 dBFS). La de HEADPHONES NO cierra en
  GENEZI (neto medido +2.060 dB con su trim): el marginal NEURO es el
  mismo en los dos modos (−11.162 dB), pero ORBE pasa de −6.281 a
  +0.020 (HRTF wet efectivo 0 en GENEZI) y la interacción de +2.398 a
  −1.465. `compile()` / `nominalGainDbPerUnit()` sin tabla siguen
  siendo la default HEADPHONES (sin cambio de conducta para los
  llamadores actuales); `compileForTable()` /
  `nominalGainDbPerUnit(op, table)` y `FusedChain::compileExperience`
  / `applyCompiledExperience` usan la tabla del modo vigente de la
  cadena. El trim en GENEZI queda DESBLOQUEADO (el bloqueo interino
  trim 0 del prototipo Fusión se retira). Test `test_fusion_button`:
  check 2 (LOO + neto con trim compilado GENEZI ±0.10 dB) y check 2a
  (trim aplicado en GENEZI).
- **HUECO-1 (diseño §6 paso 9 vs §4.5/T8):** la referencia de distancia
  es el punto EFECTIVAMENTE aplicado, no `candidato.nearestPoint` — con
  nearestPoint, T8 daría 2 re-aplicaciones en vez de 1. Documentado en
  el header del adaptador con la prueba aritmética.
- **HUECO-2 (diseño §8 T16):** sala→voces NO converge en 3 pistas: tras
  la 2ª el residuo es 0.10 < 0.20 y la 3ª es kKeep (SALA VIVA se queda
  en 0.40, no llega a 0.30). Cerrar la convergencia exige una enmienda
  de diseño (regla de "convergencia pendiente"), no implementada.
- **Pendiente (no es código, es escucha y UI):** la intención E solo
  llega por JNI (`nativeSetExperienceTarget`); ningún llamador Kotlin
  la alimenta todavía — eso es P8.5 (intenciones predefinidas en prueba
  ciega) y exige ABX + decisión de Esse. La re-aplicación en cambio de
  pista y el umbral 0.20 como escalón también exigen su escucha. El
  gate P8.4 completo (moverse 2 m con conservación real) sigue
  bloqueado en fuente de posición + P8.2 medido + ABX.
- **P8.2 (camino listo, sin medir):** la región alcanzable sigue sin
  medirse. Lo que la sesión de 9 posiciones debe entregar es, por
  componente E, `[min, max]` medido + flag `measured=true` en
  `ReachableRegion`; `compile()` ya clava a esos rangos y el adaptador
  ya los respeta (test T13). La sesión requiere a Esse; no se hizo aquí.

## Bloqueado

- **En P3 (gemelo ~0.46, sin calibrar):** los límites físicos de la
  región alcanzable (P8.2 real).
- **En P4 (pesos sin calibrar):** el controlador que ejecuta las
  cantidades que el compilador propone.
- **En P6 (nominal):** la predicción perceptual que afina la región.
- **En Esse (escucha):** P8.4 reglas de adaptación (moverse 2 m sin
  percibir bombeo) y P8.5 intenciones predefinidas en prueba ciega.

## Cómo correr los tests

```sh
cmake -S app/src/main/cpp/fused/experience_compiler -B /tmp/p8_build \
      -DCMAKE_CXX_COMPILER=g++-14
cmake --build /tmp/p8_build
ctest --test-dir /tmp/p8_build --output-on-failure
```

Regla de Oro: ganancia neta 0.0 dB como restricción dura del compilador
(trim maestro; test verifica |neta| ≤ 1e-9 dB en las 50 intenciones).

## Cableado (2026-11-24, rama corona-cableado)

- **En la app, de verdad:** `experience_compiler.cpp` se compila en
  `libivanna_omega.so` y `libomega_effect.so` (`app/src/main/cpp/
  CMakeLists.txt`) y su test está registrado en la suite principal
  (`tests/CMakeLists.txt`, `test_experience_compiler`).
- **Enganche:** `FusedChain::compileExperience()` (puro, funciona con
  el flag en OFF o en ON) y `FusedChain::applyCompiledExperience()`,
  tras el flag `experienceCompilerEnabled` **default OFF** (mismo
  patrón que la clasificación adaptativa NEURO). Con OFF, aplicar es
  no-op y la cadena es bit-idéntica a antes (TEST
  `P8FlagOffProcessBitIdentical`); con ON aplica los 6 amounts con
  escalar en `FusedControls` + trim maestro recomputado sobre lo
  aplicado, ganancia neta nominal 0.0 dB (TEST
  `P8FlagOnAppliesWithZeroNetNominal`).
- **ARMONÍA NO aplicada:** `FusedControls` no tiene escalar de amount
  tonal; inventar uno falsearía la semántica. Pendiente de decisión
  de Esse (definir el escalar tonal o aceptar ARMONÍA fija en P8).
  Encender el flag cambia el sonido: exige ABX + decisión explícita.
