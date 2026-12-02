# 518 — ASRC: activación magistral (vía 5)

> **Orden de Esse (2026-12-01 05:23 CST):** modificaciones magistrales al ASRC
> para que de una vez se ACTIVE. Rama: `feature/518-asrc` sobre `feature/518`
> (base 9183ece; `feature/518` aún no existe en remoto al cerrar esta vía —
> rebasear cuando el coordinador la publique; el tip es el mismo).
> **cap-009** (bloqueada desde 2026-11-20 hasta prueba en vivo con voz real)
> se cierra con el protocolo del §5.

## 1. Diagnóstico — por qué el ASRC no estaba activo

Verificado en vivo por SSH (solo lectura) el 2026-12-01 05:24–05:33 CST,
con música sonando (salida `AUDIO_DEVICE_OUT_USB_HEADSET`, 1 track activo
en `AudioOut_15`, app 2.5.517, `ivanna_asrcd` PID 2410, `ivanna_daemon`
PID 4670, HAL `android.hardware.audio.service_64` PID 1526).

| # | Hallazgo | Evidencia |
|---|----------|-----------|
| D1 | **La medición SÍ cierra.** El efecto publica frames, el daemon converge. | `asrc_frames.shm`: magic `ASRC`, 398 584 updates, 690 M frames, `ts_ns` fresco (<1 s). `asrc_ratio.shm`: ratio `0.9999859757`, ppm `+14.02`, publicado cada 20 ms. |
| D2 | **El actuador está DESCONECTADO: esa es la causa.** El resampler (`bridge::process()`, solo int16) solo corre si `inFmt == PCM_16_BIT`, y el efecto recibe **FLOAT siempre** (`kOmegaDefaultFormat = PCM_FLOAT`). El ratio convergido nunca toca el PCM: la deriva se mide, no se corrige. | `omega_effect.cpp:1519` (puerta int16) + comentario FIX 2.5.475 ("process() jamás se invoca"). `reportFrames()` era lo único que corría. |
| D3 | **La ruta HAL está muerta POR DISEÑO (no es el problema).** El `.rc` no se distribuye desde 2026-11-14 (3 bricks de historia); `libivanna_asrc_write_stage.so` viaja inerte en el zip (nada la mapea); el `LD_PRELOAD=/vendor/lib64/libaudio_probe.so` del HAL es un **fósil del init_boot** (el archivo no existe); `AT_SECURE=1` en el HAL (auxv `0x17=1`); la regla `noatsecure` se eliminó deliberadamente. `pal_asrc_stage.txt` no existe ni se escribe. **No revivir esta vía.** | `magisk_module/overlay.d.disabled/README.md`; `/proc/1526/environ` + `/proc/1526/maps` (sin `libaudio_probe.so` ni `libivanna_asrc*`); `find` sin `ivanna_audio.rc` en todo el sistema. |
| D4 | **Kill switches AUSENTES.** Ni `pal_asr.off` (daemon) ni `pal_asrc.off` (puente) ni `asrc.disable` existen en `/data/adb/ivanna_omega/`. Nada los está apagando: el apagado es estructural (D2), no un switch. | `find /data /sdcard -name "*asrc*"` + `ls` del estado. |
| D5 | **El log no distinguía la causa.** `asrcd: sin telemetria de frames` no decía si era archivo ausente, bloque inválido o bloque viejo (sin música). El servo no tenía criterio de "enganche" publicado. | `asrcd.log` (1,5 MB de la misma línea, sin motivo). |
| D6 | **Latente: el lector quedaba ciego para siempre** si el archivo no existía en su primer `open()` (el daemon arranca antes de que el efecto cree `frames.shm`; el puente antes de que el daemon cree `ratio.shm`). Encontrado por el smoke host (el daemon veía `AUSENTES` 40 s con el archivo ya creado). | Smoke host 518 (ver §4). |

La vía viva es **efecto + asrcd** (puente en `omega_process`, servo
Theil-Sen, IPC por SHM), no el HAL. La 518 cierra el lazo ahí.

## 2. Modificaciones implementadas

### 2.1 El actuador en el camino float (el fix central)

- **`magisk_module/engine/effect/ivanna_asrc_bridge.{h,cpp}` — `processF32()` nuevo.**
  Espejo exacto de `process()` en float: mismo Core polifásico de bloque
  fijo (sale = entra), mismo fail-closed (kill switch / ratio inválido /
  bloque viejo / CRC malo / NaN → ratio 1.0 → memcpy bit-exacto), mismo
  conteo de frames (una publicación por bloque), init lazy `nothrow` de un
  solo intento, sin allocs tras el warm-up (el Core F32 no aloca en el
  camino de audio; `psi` apagado por defecto). In-place seguro: el Core
  empuja la entrada al FIFO antes de emitir. Telemetría del puente ampliada
  (append-only): `float_blocks`, `underflow_frames`, `kill_switch`.
- **`app/src/main/cpp/omega_effect.cpp` — rama float en `omega_process()`.**
  Si `inFmt == PCM_FLOAT` estéreo → `processF32()`; si `PCM_16_BIT` estéreo
  → `process()` (intacto). **Trampa documentada en el código:** `process()`
  y `processF32()` YA publican los frames en todos sus caminos, así que
  `reportFrames()` solo corre si NINGUNO corrió (flag `asrcHandled`). Sin el
  flag, el conteo sería doble y el servo mediría 2× la tasa real (ratio al
  riel ±500 ppm). Antes era seguro solo porque el camino int16 estaba muerto.
- **La ruta A NO se toca.** Su ASRC (`VariableAsrc` + `AsrcClockController`)
  está en BYPASS 0033 por decisión de Esse (2026-11-16); su reactivación
  exige decisión explícita + ABX (`asrc_revival.hpp`). Esta vía activa el
  ASRC del daemon (Ruta B / efecto), no el de Ruta A.

### 2.2 Telemetría viva del ASRC (sin tocar el snapshot)

- **Nuevo `magisk_module/engine/asrc/ivanna_asrc_telemetry.h`** — canal
  propio `asrc_telemetry.shm` (magic `ASRT`, versión 1, 104 B, seqlock de
  doble `pwrite` + CRC FNV-1a, mismo patrón que `Block`). Escritor único:
  `ivanna_asrcd` cada 20 ms. Lectores: app (JNI), scripts de salud, tests.
  Campos: `ppm`, `ratio`, `bridge_ratio` (ratio APLICADO por el puente —
  la prueba de que el actuador corre), `frames`, `frames_age_ms`,
  `servo_samples`, `servo_updates`, `frames_state` (0 ok / 1 ausente /
  2 inválido / 3 viejo), `lock_state`, `bridge_underflow` (debe ser 0),
  `bridge_fallbacks`, flags de kill (daemon / puente) y de enganche.
  **NO toca `omega_control_snapshot`:** la ABI v18 está colisionada
  (512-audit = HMAC 840 B sin `fused_*`; 517 = 12 `fused_*` 856 B sin HMAC)
  y la 518 la reconcilia a v19 en `feature/518` (coordinador, FASE F0.1).
  Cuando v19 exista, estos campos se pueden espejar ahí; este archivo sigue
  siendo la fuente viva sin depender de v19.
- **`magisk_module/engine/asrcd/ivanna_asrcd.cpp`** — publica la telemetría
  cada ciclo (best-effort: si no abre, el servo sigue); flag `--telemetry`;
  detector de enganche (`AsrcLockDetector`: 12+ estimaciones y las últimas
  6 en banda de 10 ppm); log clasificado (`frames AUSENTES / INVALIDOS /
  VIEJOS (edad X ms)` + transiciones `servo ENGANCHADO / PERDIDO`).
  En kill switch publica ratio 1.0 + telemetría con flag de kill y sale.
- **`magisk_module/engine/asrc/ivanna_asrc_ipc.{h,cpp}`** — `Reader::diagnose()`
  (clasifica `kOk / kNoFile / kBadMagic / kSeqlockUnstable`) y **reapertura
  perezosa** (D6): si `fd_ < 0`, cada lectura reintenta el `open` (acotado
  a 1 intento/500 ms). Sin archivo sigue siendo fallback 1.0; con archivo,
  se recupera solo. `Writer::write()` acepta `reserved` (opcional, 0 por
  defecto): el puente publica ahí su salud (`underflow` abajo, `fallbacks`
  arriba) para que el daemon la releve.
- **`app/src/main/cpp/jni/ivanna_jni_stub.cpp` + `app/src/main/cpp/CMakeLists.txt`
  + `app/src/main/java/com/ivanna/omega/audio/AudioEngine.kt`** —
  `nativeGetDaemonAsrcTelemetryJni()` (13 floats, mismo patrón que
  `nativeGetAsrcStateJni`) + `DaemonAsrcTelemetry` + `getDaemonAsrcTelemetryStatic()`.
  Lectura JNI directa; `valid=false` = "no disponible", nunca simulado.
  La pantalla que lo muestra la cablea el coordinador de telemetría (G-47);
  el relevo por el daemon (responder) queda como seguimiento suyo si la
  lectura directa resultara bloqueada en vivo.
- **`magisk_module/service.sh`** — pre-crea `asrc_telemetry.shm` 0644
  (mismo patrón que `asrc_frames.shm`) y arranca el daemon con
  `--telemetry "$STATE/asrc_telemetry.shm"`.

### 2.3 Rollback por cambio (vía de vuelta documentada)

| Cambio | Vuelta (sin reinstalar nada) |
|---|---|
| `processF32()` en el efecto | Crear `/data/adb/ivanna_omega/asrc.disable` → motor OFF en el próximo bloque (passthrough bit-exacto). Borrarlo → vuelve. |
| Puente completo (int16 + float) | Crear `/data/adb/ivanna_omega/pal_asrc.off` → puente en passthrough bit-exacto en cada bloque. |
| Daemon + servo | Crear `/data/adb/ivanna_omega/pal_asr.off` → el daemon publica 1.0 y sale; el puente cae a 1.0 por timeout del bloque. (service.sh no lo rearranca mientras el archivo exista.) |
| Todo el módulo | Desinstalar el módulo Magisk / restaurar el zip anterior (v2.5.517). El teléfono sigue audible en todos los casos: el fail-closed es memcpy. |

## 3. Telemetría viva — cómo leerla

En el teléfono (solo lectura, por SSH):

```sh
ssh_phone.sh "su -c 'od -A d -t x1 /data/adb/ivanna_omega/asrc_telemetry.shm'"
# Layout (104 B, little-endian): magic ASRT | ver 1 | flags | seq | crc |
# ppm f64 | ratio f64 | bridge_ratio f64 | frames i64 | frames_age_ms i64 |
# ts_ns i64 | servo_samples u32 | servo_updates u32 | frames_state u32 |
# lock_state u32 | bridge_underflow u32 | bridge_fallbacks u32 |
# updates u32 | reserved u32 | seq_copy u32 | pad u32
```

Lectura interpretada (en la app: `AudioEngine.getDaemonAsrcTelemetryStatic()`):

| Campo | Sano en vivo (música por USB → Genezi) |
|---|---|
| `valid` | `true` |
| `locked` | `true` (con `servoSamples == 48`) |
| `driftPpm` | estable ±2 ppm entre dos lecturas separadas 10 s (en el G85: ≈ +14 ppm) |
| `ratio` | `≈ 1 - driftPpm·1e-6` (≈ 0.999986) |
| `bridgeAppliedRatio` | **igual al ratio ±2 ppm** — si es 1.0 con `locked=true`, el actuador no corre |
| `framesState` | `0` (ok); `framesAgeMs` < 1000 |
| `bridgeUnderflow` | `0` |
| `bridgeFallbacks` | estable (no crece) |
| `killDaemon` / `killBridge` | `false` |

## 4. Tests (host, g++/clang++ — Gradle local bloqueado, verificación Kotlin/Android solo por CI)

| Suite | Resultado local |
|---|---|
| `test_ivanna_asrc.cpp` (suite 25/25, sin tocar) | **25 pasan, 0 fallan** |
| `test_route_b_asrc_bridge.cpp` (+5 casos F32: kill bit-exacto, ratio +100 ppm, ratio 1.0 bit-exacto, soak 20 bloques con conteo exacto y underflow 0, fallback rancio/sin-daemon) | **66 pasan, 0 fallan** |
| `test_asrc_telemetry_518.cpp` (nuevo: roundtrip, tamper CRC, magic, enganche, diagnose, reapertura perezosa, servo +14 ppm integrado) | **46 pasan, 0 fallan** |

CI: `.github/workflows/build-asrcd.yml` ahora compila y corre además el
puente y la telemetría 518 en host (la suite 25/25 sigue como puerta).
`magisk_module/engine/CMakeLists.txt` registra el test nuevo en CTest.

**Smoke end-to-end del binario real del daemon** (driver en `/tmp` que
simula el efecto a +14 ppm, 40 s): servo `ENGANCHADO`, `ppm=+13.94`
(objetivo +14, error <0,1 ppm), `ratio=0.999986058`,
`bridge_ratio=0.999986135`, `locked=1`, `servo_samples=48`,
`frames_state=0`, `bridge_underflow=0`, `bridge_fallbacks=0`. El smoke
también cazó D6 (reapertura perezosa) y un falso -500 ppm del primer
driver (avanzaba frames por iteración fija en vez de por tiempo real).

**No verificado en host:** `omega_effect.cpp` no compila en host
(`test_fase5_quality_gate.cpp:50` lo documenta) y el build APK va por la
CI principal (bloqueada por facturación — fuera de esta vía). La edición
es mínima, con los mismos identificadores y patrones del código vecino;
la CI la compilará al abrir el PR.

## 5. Protocolo de prueba en vivo con voz real — cap-009

La ejecuta Esse. Nada de esto escribe en el teléfono salvo los kill
switches indicados (que son archivos, reversibles, y se borran al final).
**Antes de empezar:** música/voz sonando por el Genezi (USB), app 518
instalada, `ivanna_asrcd` vivo. Regla de Esse: todo se observa con música
sonando; si un medidor marca 0 con música, es defecto real.

### Paso 0 — Estado base (2 min, solo lectura)

```sh
ssh_phone.sh "su -c 'ls -l /data/adb/ivanna_omega/asrc_telemetry.shm /data/adb/ivanna_omega/asrc_ratio.shm; tail -5 /data/adb/ivanna_omega/asrcd.log; ps -A | grep ivanna_asrcd'"
```

- **Pasa si:** `asrcd` vivo, `asrc_telemetry.shm` existe (104 B),
  el log muestra `servo ENGANCHADO` (no `AUSENTES`/`INVALIDOS` en bucle).

### Paso 1 — Voz real con ASRC apagado (referencia, 3 min)

1. `ssh_phone.sh "su -c 'touch /data/adb/ivanna_omega/asrc.disable'"`
2. Reproducir **voz real** por la ruta de música → Genezi: una nota de voz
   de WhatsApp, un memo de voz o un podcast (voz hablada, no música, no
   tono de prueba). Volumen de escucha normal, posición a 3 m.
3. Escuchar 3 min enteros y anotar: ¿micro-cortes, clics, titubeo del
   pitch, sensación de "arrastre"? (La deriva sin corregir se oye como
   inestabilidad periódica, no como cambio de tono: +14 ppm son 0,02 cents.)
4. `ssh_phone.sh "su -c 'rm /data/adb/ivanna_omega/asrc.disable'"` (vuelve
   el motor).

- **Esperado:** telemetría con `bridgeAppliedRatio == 1.0` durante el paso
  (motor OFF) y voz con la inestabilidad de referencia (si la hay).

### Paso 2 — Voz real con ASRC activo (la prueba, 5 min)

1. Sin tocar nada más, misma voz real, mismo volumen, misma posición.
2. A los ~30 s y a los ~5 min, leer la telemetría (app o SSH, §3).
3. Escuchar 5 min enteros y anotar lo mismo que en el paso 1.

**Criterios de PASA (todos):**

| # | Criterio | Cómo se verifica |
|---|---|---|
| P1 | Servo enganchado y estable | `locked=true`, `servoSamples==48`, `driftPpm` estable ±2 ppm entre las dos lecturas |
| P2 | El actuador corre | `bridgeAppliedRatio` == `ratio` ±2 ppm (NO 1.0) |
| P3 | Sin daño | `bridgeUnderflow == 0`, `bridgeFallbacks` no crece, `framesState == 0` |
| P4 | Voz estable | Sin micro-cortes, clics ni titubeo de pitch en los 5 min; la voz suena natural y continua |
| P5 | Reversibilidad | Al poner `asrc.disable`, `bridgeAppliedRatio` vuelve a 1.0 en segundos y la voz sigue sonando (nunca silencio) |

**FALLA si:** P2 falla (ratio convergido pero no aplicado → el actuador
sigue desconectado), P3 falla (underflow > 0 o fallbacks creciendo),
P4 falla (clics/cortes nuevos con el ASRC activo), o el audio se corta /
silencia en cualquier momento.

### Paso 3 — A/B de confirmación (2 min, opcional pero recomendado)

Repetir el paso 1 (motor OFF 1 min) y el paso 2 (motor ON 1 min) con el
mismo fragmento de voz. Si la inestabilidad del paso 1 reaparece con OFF
y desaparece con ON, la corrección es real y no sugestión.

### Si algo suena mal — rollback inmediato (sin reiniciar nada)

```sh
# 1. Apagar solo el motor (el audio sigue, bit-exacto):
ssh_phone.sh "su -c 'touch /data/adb/ivanna_omega/asrc.disable'"
# 2. Si persiste: apagar el puente completo:
ssh_phone.sh "su -c 'touch /data/adb/ivanna_omega/pal_asrc.off'"
# 3. Si persiste: apagar el daemon (publica 1.0 y sale):
ssh_phone.sh "su -c 'touch /data/adb/ivanna_omega/pal_asr.off'"
# Para volver: borrar los tres archivos (el daemon rearranca en el próximo
# arranque; el puente y el motor vuelven en el próximo bloque de audio).
# PROHIBIDO reiniciar audioserver o el teléfono para esto.
```

### Cierre de cap-009

Con P1–P5 en verde, la cap-009 se cierra: el ASRC está activo en vivo
con voz real. Reportar: `driftPpm` medido, `bridgeAppliedRatio`, minutos
escuchados y el veredicto de voz de Esse. Si P2 o P4 fallan, NO se cierra:
se reporta el dato (telemetría + log) y se vuelve a esta vía.

## 6. Pendientes / fuera de alcance (no son defectos de esta vía)

- **Rebase sobre `feature/518`** cuando el coordinador la publique
  (el tip es el mismo 9183ece; debe ser limpio). **PR + aprobación de Esse
  + CI en verde** antes de fusionar (main protegida; la fusión la hace Esse).
- **Pantalla de telemetría ASRC en la app** (G-47, coordinador): el JNI y
  el getter Kotlin están listos; falta la UI que los muestre.
- **Relevo por el daemon** (responder) si la lectura JNI directa resultara
  bloqueada en vivo: el daemon ya lee el archivo, el relevo es trivial.
- **Build APK / verificación Kotlin en CI**: la CI CORRIÓ en los pushes
  de esta vía (el bloqueo por facturación del 23-nov ya no aplica a estos
  runs; ver §7). Queda pendiente el veredicto final de la CI principal
  sobre el tip 7b5b11b (en curso al cerrar este doc).
- **El fósil `LD_PRELOAD` del init_boot** queda como está: inofensivo
  (apunta a un archivo inexistente) y quitarlo exige reflashear init_boot.
  No tocar.
- **`.rc` / `libivanna_asrc_write_stage.so` / `pal_asrc_stage.txt`**: muertos
  por diseño (D3). No se reviven. El lector de `write_stage_asrc_telemetry.hpp`
  queda intacto por compatibilidad; la fuente viva es `asrc_telemetry.shm`.

## 7. Historial CI del push (2026-12-01, rama `feature/518-asrc`)

- **Push 1 — `11d43de` (feat principal)**: `build-ivanna-asrcd` SUCCESS
  (25/25 + puente 66/66 + telemetría 46/46 en la nube; binario aarch64
  `ivanna_asrcd` publicado como artefacto). `Magisk module runtime
  guards` SUCCESS. **Fase 5 y CI principal en FAILURE por un defecto
  MÍO**: `ivanna_jni_stub.cpp` incluía `ivanna_asrc_telemetry.h` por `-I`
  del target `ivanna_omega`, pero `test_master_bypass` (host) compila el
  stub real con include dirs `.. ../include host_stubs` y no lo
  encontraba.
- **Push 2 — `560ff00` (fix del include)**: include cambiado a ruta
  relativa `../../../../../magisk_module/engine/asrc/ivanna_asrc_telemetry.h`
  (convención del repo, cf. `test_route_b_asrc_neutral_response.cpp`) y
  retirada la entrada `-I` que ya no hacía falta. Verificado en host
  (`g++ -fsyntax-only` del stub, exit 0). **Fase 5 SUCCESS** en este tip.
- **Push 3 — `7b5b11b` (wrapper diferido)**: `check_kotlin_wrapper_wiring`
  marcaba `getDaemonAsrcTelemetryStatic` como [FAIL] (wrapper público
  sin llamador; su llamador es la pantalla G-47). Registrado como
  DIFERIDO en `tools/evolution/knowledge/deferred_kotlin_wrappers.json`
  (patrón 0009); el checker pasa a exit 0 ([PASS]).
- **Puerta de Perfección (tip 560ff00): 6 FALLOS** — desglose verificado:
  (1) `ctest_conteo_distinto_umbral`: CTest 1943/1943 != umbral 1848/1848
  — los +95 tests son MÍOS (todos en verde); el umbral es versionado y
  **cambiarlo requiere a Esse** (`scripts/perfection_gate.py:82-93` +
  `test_umbrales_versionados`); **NO se tocó**. Pendiente su decisión:
  subir el umbral a 1943/1943. (2) `check_jni_wiring` exit=1, 25
  hallazgos — **PREEXISTENTE en la base**: verificado en worktree de
  9183ece (exit 1, 2 hallazgos, los mismos
  `nativeSetExperienceTarget/Status` de `IvannaNativeLib.kt`, que esta
  vía no toca); mis símbolos JNI no aportan ningún hallazgo (490/490
  balanceados). (3) `check_kotlin_wrapper_wiring` — mío, corregido en
  7b5b11b. (4–6) Tres tests Python de la puerta que afirman que la
  puerta está en verde — consecuenciales, no independientes. Mientras
  el umbral CTest no lo suba Esse y el `check_jni_wiring` preexistente
  no se resuelva, la Puerta seguirá en rojo por esos dos ítems; ninguno
  es un defecto del ASRC ni del audio.
