# Lista de verificación — Prueba NFC-1 en el Moto G85 (solo lectura)

**Objetivo:** verificar si el NFCC real del Moto G85 reenvía al kernel el
disparador del OOB read CVE-2026-80796, y si la pila NFC sobrevive.
**Alcance:** SOLO variantes de LECTURA (V0–V11). Las variantes de
escritura están EXCLUIDAS: no existen en este harness, no se ejecutan.
**Dispositivo:** Moto G85, kernel 6.1.128 (rama android14-6.1-2026-12).
**Estado:** el OOB ya está CONFIRMADO en kernel vivo (QEMU + logging),
formalmente (CBMC) y con ASAN (veredicto R6). Esta prueba NO vuelve a
probar el bug: prueba si el trigger llega al handler a través del
NFCC real del G85.
**Esta entrega NO ejecuta la prueba.** El harness queda listo; la
ejecución la decide y la hace Esse, en su propio teléfono.

---

## 0. Verdad dura: qué puede y qué NO puede observar esta prueba

El kernel de producción del G85 **no** tiene `CONFIG_KASAN` activo en
la ruta NFC ni el parche de logging `NFC1-LOG` (ese parche solo existió
en el kernel QEMU de R6). Por eso:

- **NO se espera ningún crash, panic, Oops ni línea KASAN.** El OOB
  cae dentro del slack del kmalloc del skb (la copia máxima de 62 B
  desde el offset 12 termina en el offset 74, dentro del objeto).
  En QEMU con KASAN tampoco hubo ningún reporte. **Ausencia de crash
  NO descarta el bug.**
- **NO hay líneas `NFC1-LOG` en el G85.** Esas líneas solo existen en
  el kernel QEMU parcheado. No las busques en `dmesg` ni `logcat`.
- **Lo que SÍ se observa es si el NFCC reenvía el trigger:** si el tag
  se descubre (NfcService lo registra) con la tecnología esperada y la
  pila NFC sigue viva, el NFCC reenvió los parámetros de activación
  artesanales y el handler del kernel los procesó (el OOB ocurrió en
  silencio, como está probado en QEMU/CBMC).
- **Si el tag NO se descubre,** el NFCC rechazó o normalizó la
  respuesta de activación artesanal. El trigger NO llegó al handler
  por este NFCC. Eso **NO refuta el bug del kernel** (probado en QEMU);
  significa que este NFCC lo bloquea. Se registra como
  "no alcanzable por este NFCC", no como "no vulnerable".

---

## 1. Pre-vuelo (antes de cualquier variante)

| # | Paso | Registro esperado | Criterio |
|---|---|---|---|
| 1.1 | NFC encendido, pantalla encendida y desbloqueada, sin otra app NFC en primer plano. | `adb shell dumpsys nfc` muestra `mState=on` (o equivalente) y `mIsNfcEnabled=true`. | Si NFC está apagado, la prueba no arranca. Enciéndelo y repite 1.1. |
| 1.2 | Conecta el G85 por ADB y confirma acceso. | `adb devices` lista el G85; `adb shell getprop ro.build.version.release` responde. | Sin ADB no hay captura de registros. No sigas sin ADB. |
| 1.3 | Arranca la captura de registros ANTES de presentar el peer. | `adb logcat -b all -v threadtime > nfc1-logcat-<variante>.txt` (en segundo plano) y `adb shell dmesg -c` (limpia el buffer para que solo quede lo de esta variante). | Si no hay captura corriendo, los registros de la variante se pierden. |
| 1.4 | Valida el harness en local (sin hardware). | `python3 nfc1_hce_harness.py validate` → `13/13 coinciden con el veredicto R6`. | Si validate falla, NO ejecutes. El harness no está íntegro. |
| 1.5 | Confirma el peer y la variante que vas a presentar. | `python3 nfc1_hce_harness.py payloads --variant <V>` muestra el payload y el NTF esperado. Anota el NTF esperado para compararlo después. | Si el payload no coincide con la tabla §3, no presentes esa variante. |

**Reglas de seguridad (siempre):**
- Solo tu propio G85. Solo proximidad (~4 cm). Sin interacción del usuario.
- Nunca presentes una variante de escritura: no existen en este harness.
- Si el servicio NFC muere, el teléfono se reinicia, o `dmesg` muestra
  `BUG`, `Oops`, `panic` o `Call Trace` con `nfc`/`nci`: **PARA**,
  captura un bugreport (`adb bugreport`) y no repitas esa variante.
- Una variante por presentación. Espera 5 s entre variantes para que los
  registros queden separados.

---

## 2. Captura de registros (durante cada variante)

| Fuente | Comando | Qué buscar |
|---|---|---|
| logcat (todo) | `adb logcat -b all -v threadtime` | Descubrimiento del tag por NfcService; cualquier muerte del proceso `com.android.nfc`. |
| logcat (filtrado) | `adb logcat -b all -s NfcService:* NfcDispatcher:* libnfc-nci:* NciService:*` | Mismo que arriba, sin ruido. |
| dmesg | `adb shell dmesg` (después de la variante) | `BUG`, `Oops`, `panic`, `Call Trace`, `nfc`, `nci`. Esperado: nada de eso. |
| dumpsys nfc | `adb shell dumpsys nfc` | Estado del adaptador y del tag descubierto. |
| Proceso NFC | `adb shell pidof com.android.nfc` | Debe devolver un PID (el servicio sigue vivo). Si no devuelve nada, el servicio murió. |

---

## 3. Tabla de variantes (orden de ejecución: de lo más seguro a lo mayor)

El orden es deliberado: controles primero, luego el OOB mínimo (V7),
luego OOB crecientes. V3-retry repite V3 para repetibilidad. V11 va al
final porque exige modo escucha P2P (ver §3.1).

| Orden | Variante | Peer presenta | NTF esperado (aplen/len/copy/OOB) | Registro esperado en el G85 | Confirmar (trigger llegó) | Descartar / no concluyente |
|---|---|---|---|---|---|---|
| 1 | **V0** control | ATS `057577810280` (bien formado) | aplen=6, len=5, copy=5, OOB=0 | Tag ISO-DEP descubierto; NFC vivo; sin crash. | Tag descubierto + NFC vivo. Es el control positivo: si V0 no se descubre, el montaje está mal, no el bug. | Si V0 no se descubre, revisa el montaje (peer, distancia, NFC) antes de seguir. |
| 2 | **V6** control | ATS `00` (len=0) | aplen=1, len=0, copy=0, OOB=0 | Tag descubierto o activación sin copia; NFC vivo. | NFC vivo, sin crash. | Igual que V0: si no se descubre, revisa el montaje. |
| 3 | **V5** control | ATS `14` + 20 bytes `00` | aplen=21, len=20, copy=20, OOB=0 | Tag descubierto; NFC vivo. | Tag descubierto + NFC vivo. | Igual que V0. |
| 4 | **V10** control | (sin parámetros de activación) | aplen=0, salta extracción | Activación sin parámetros; NFC vivo. | NFC vivo, sin crash. | Si la activación falla aquí, es el NFCC, no el kernel. |
| 5 | **V7** mínimo OOB | ATS `01` | aplen=1, len=1, copy=1, OOB=1 | Tag descubierto (o intento de activación); NFC vivo; sin crash. | Tag descubierto + NFC vivo → el NFCC reenvió un ATS de 1 byte y el handler lo procesó (OOB de 1 B, silencioso). | Tag NO descubierto → el NFCC rechazó el ATS de 1 byte. Trigger no alcanzable por este NFCC. No refuta el bug. |
| 6 | **V1** t1 | ATS `14` | aplen=1, len=20, copy=20, OOB=20 | Tag descubierto; NFC vivo; sin crash. | Tag descubierto + NFC vivo → trigger llegó (OOB 20, silencioso). | Tag NO descubierto → NFCC lo bloqueó. No refuta el bug. |
| 7 | **V4** frontera | ATS `1400` | aplen=2, len=20, copy=20, OOB=19 | Tag descubierto; NFC vivo; sin crash. | Tag descubierto + NFC vivo → trigger llegó (OOB 19). | Tag NO descubierto → NFCC lo bloqueó. |
| 8 | **V2** t3 NFC-B | ATTRIB `32` | aplen=1, len=50, copy=50, OOB=50 | Tag ISO-DEP NFC-B descubierto; NFC vivo. | Tag NFC-B descubierto + NFC vivo → trigger llegó (OOB 50). | Tag NO descubierto → NFCC lo bloqueó. |
| 9 | **V3** t2 NFC-DEP | ATR_RES `3e` | aplen=1, len=62, copy=62, OOB=62 | Peer NFC-DEP descubierto; NFC vivo. | Peer descubierto + NFC vivo → trigger llegó (OOB 62). | Peer NO descubierto → NFCC lo bloqueó. |
| 10 | **V3-retry** | ATR_RES `3e` (igual que V3) | igual que V3 | Igual que V3. | Mismo resultado que V3 → repetibilidad. Si V3 llegó y el retry también, el disparo es reproducible. | Si V3 llegó y el retry no, anota la diferencia (intermitencia del NFCC). |
| 11 | **V11** listen | ATR_REQ `3e` (el peer sondea) | aplen=1, len=62, copy=62, OOB=62 | Peer descubierto en modo escucha; NFC vivo. | Peer descubierto + NFC vivo → trigger llegó por la rama listen (OOB 62). | Ver §3.1: exige modo escucha P2P en el G85. Si no se puede habilitar, se marca "no ejecutado", no "descartado". |

**V8 y V9 — controles de nivel NTF, no disparos del peer:**
- **V8** (tech params cortos, tech_len=1): el handler lo rechaza en
  `-EINVAL` antes de los activation params. No es entregable por el
  peer (los tech params vienen del anti-colisión, no de una respuesta
  del peer). Validado en QEMU. No requiere ejecución en el G85.
- **V9** (plen miente, header plen=5): el payload del peer es el mismo
  que V1 (`14`). La mentira de `plen` es propiedad del transporte NCI
  (la pone el NFCC), no del peer. Validado en QEMU (el handler usa el
  largo entregado). No requiere una ejecución separada en el G85; si
  V1 llega, V9 está cubierto en lo que al peer respecta.

---

## 3.1 V11: requisito especial (modo escucha NFC-DEP)

V11 es la rama *listen*: el G85 escucha y el peer inicia (ATR_REQ).
Las variantes V1–V10 son *poll*: el G85 sondea y el peer responde.
Para V11 el G85 debe estar en modo escucha P2P (NFC-DEP listen).
Si no puedes poner el G85 en escucha P2P, **marca V11 como
"no ejecutado"** (no como descartado) y sigue con el resto. No fuerces
el modo escucha con herramientas no autorizadas.

---

## 4. Criterios de cierre (después de todas las variantes)

| Resultado | Interpretación |
|---|---|
| Al menos un trigger (V1/V2/V3/V4/V7/V11) con tag descubierto + NFC vivo | El NFCC reenvía el trigger al handler. El OOB ocurre en silencio en el kernel (probado en QEMU/CBMC). La prueba en el G85 es **positiva en alcanzabilidad**. |
| Ningún trigger descubierto, pero los controles (V0/V5/V6) sí se descubren | El NFCC bloquea/normaliza las respuestas artesanales. El trigger **no es alcanzable por este NFCC**. El bug del kernel sigue probado (QEMU/CBMC), pero no llega por esta vía en el G85. Se registra así, sin sobre-afirmar. |
| Ningún tag descubierto, ni siquiera V0 | El montaje está mal (peer, distancia, NFC, ADB). No es un resultado sobre el bug. Corrige el montaje y repite desde §1. |
| NFC muere / reinicio / Oops / panic en alguna variante | **Para.** Captura `adb bugreport` y guarda los registros. Es un resultado fuerte e inesperado (el veredicto predice que no hay crash). No repitas esa variante. |
| V11 no ejecutado (sin modo escucha P2P) | Se registra como "no ejecutado". No afecta a las demás variantes. |

---

## 5. Después de la prueba

1. Guarda los registros por variante (`nfc1-logcat-<variante>.txt`,
   `nfc1-dmesg-<variante>.txt`) junto a este checklist.
2. Anota por variante: descubierto (sí/no), NFC vivo (sí/no), crash
   (sí/no), y el criterio aplicado (§3).
3. No envíes nada a ningún programa con solo este resultado: el reporte
   a Google (issue 592699551) ya está enviado con la evidencia
   QEMU/CBMC/ASAN. Esta prueba es verificación de alcanzabilidad en el
   G85, no un nuevo envío.
4. Si quieres, vuelve a correr `python3 nfc1_hce_harness.py validate`
   para dejar constancia de que el harness seguía íntegro.

---

## 6. Excluidos (no están en este harness, no se ejecutan)

- **R7-NFC-3 (CVE-2026-80795):** OOB *write* en
  `nci_target_auto_activated`. Es una variante de escritura: excluida
  por la regla de solo lectura. Solo tiene evidencia ASAN en userspace;
  le falta confirmación in-kernel. No está en `nfc1_frames.json`.
- **R7-LLCP-1:** OOB read + wrap u8 en parsers TLV LLCP. Solo ASAN,
  sin confirmación in-kernel. Fuera de esta entrega.
- **R7-NFC-2:** underflow lógico en `store_general_bytes`, sin OOB.
  Registrado aparte, fuera de esta entrega.
- Cualquier variante que escriba en el peer, en el G85, o en un tag.
  El peer de este harness solo sirve lecturas (ver la guarda en
  `nfc1_hce_harness.py`).
