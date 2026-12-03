# Harness HCE de solo lectura — NFC-1 / CVE-2026-80796

Peer NFC local, solo lectura, para la prueba autorizada en el Moto G85
(kernel 6.1.128). No ejecuta nada en el teléfono ni envía reportes.
Queda listo para que Esse lo ejecute cuando decida.

## Qué hay aquí

| Archivo | Qué es |
|---|---|
| `nfc1_hce_harness.py` | El harness (peer). Modos: `validate`, `payloads`, `simulate`, `proxmark`, `list`. Contiene la guarda de solo lectura y la lógica del handler 6.1.182. |
| `nfc1_frames.json` | Las 13 variantes (V0–V11) en formato máquina: NTF completo, campos decodificados, payload del peer, veredicto esperado. Generado desde el init de QEMU R6 (no transcrito a mano). |
| `nfc1_checklist.md` | Lista de verificación: pre-vuelo, captura de registros, tabla por variante con criterio de confirmar/descartar, y excluidos. |
| `nfc1_pm3.txt` | Script Proxmark3 generado (`hf 14a sim` / `hf 14b sim`) para las variantes ISO-DEP. Requiere confirmar la opción de ATS artesanal en tu cliente. |
| `test_nfc1_hce.py` | Pruebas del harness (veredictos, regla formal, guarda de lectura, simulación, CLI). |
| `gen_frames.py` | Generador de `nfc1_frames.json` desde el init de QEMU (fuente de verdad). |

## El bug (resumen)

OOB read (CWE-125) en `nci_rf_intf_activated_ntf_packet`
(`net/nfc/nci/ntf.c`, kernel 6.1.182). Los extractores de parámetros de
activación leen un byte de longitud interno y copian
`min(len, DEST_MAX)` sin el límite `data_len` del frame. Regla probada
formalmente (CBMC): con `aplen >= 1`, hay OOB si y solo si `len >= aplen`.
CVE-2026-80796, fix en 6.1.187 (commit `0428fa2c`). Ya enviado a Google
como issue 592699551. Veredicto completo:
`~/workspace/caza-50/reportes/r6-nfc1-via-alterna-VEREDICTO.md`.

## Uso (sin hardware, sin teléfono)

```sh
# 1. Verificar que las 13 variantes coinciden con el veredicto R6
python3 nfc1_hce_harness.py validate
# -> validate: 13/13 coinciden con el veredicto R6 (QEMU+CBMC).

# 2. Ver las variantes
python3 nfc1_hce_harness.py list

# 3. Ver el payload del peer para una variante
python3 nfc1_hce_harness.py payloads --variant V1

# 4. Sesion simulada: el peer solo responde a lecturas y rechaza escrituras
python3 nfc1_hce_harness.py simulate --variant V1
python3 nfc1_hce_harness.py simulate --variant V7 --log sim-v7.txt

# 5. Generar el script Proxmark3
python3 nfc1_hce_harness.py proxmark --out nfc1_pm3.txt

# 6. Pruebas del harness
python3 test_nfc1_hce.py
# -> TODO VERDE.
```

## Cómo se ejecuta la prueba en el G85 (cuando Esse decida)

Ver `nfc1_checklist.md` (§1 pre-vuelo, §3 tabla por variante).
Resumen: NFC encendido, ADB conectado, captura de `logcat` + `dmesg`
corriendo, y se presenta el peer (Proxmark3 u otro peer de bajo nivel)
a ~4 cm, una variante por vez, en el orden de la tabla (controles
primero, luego OOB mínimo y crecientes). El peer solo responde a
lecturas; cualquier escritura se rechaza.

## Límites honestos (léelos antes de ejecutar)

1. **El OOB es silencioso en el kernel de producción.** Sin KASAN y
   sin el parche NFC1-LOG, no hay crash ni log del kernel que lo
   delate. La prueba del G85 mide si el NFCC reenvía el trigger, no
   el OOB en sí (ese ya está probado en QEMU/CBMC/ASAN).
2. **El NFCC puede bloquear el trigger.** Un ATS/ATR de 1 byte es
   artesanal; el NFCC del G85 puede rechazarlo o normalizarlo. Si el
   tag no se descubre, el trigger no llegó al handler por este NFCC.
   Eso no refuta el bug del kernel.
3. **Android HCE y nfcpy NO pueden emitir un ATS artesanal.**
   Android HCE genera el ATS en la pila NFC (la app no lo controla) y
   nfcpy solo emula Type 3 (FeliCa), no ISO-DEP. Por eso el peer se
   emite con una herramienta de bajo nivel (Proxmark3 / libnfc / PN532
   en modo target). El script Proxmark3 generado requiere confirmar
   la opción de ATS artesanal con `hf 14a sim -h` (y `hf 14b sim -h`
   para V2) en tu cliente: la opción varía según la versión.
4. **V11 exige modo escucha P2P** en el G85. Si no se puede habilitar,
   se marca "no ejecutado", no "descartado".
5. **V8 y V9 son controles de nivel NTF,** no disparos del peer, y ya
   están validados en QEMU. No requieren ejecución separada en el G85.

## Solo lectura (la regla que no se rompe)

- El peer solo responde a APDUs de lectura: SELECT (A4), READ BINARY
  (B0), READ RECORD (B2), GET DATA (CB), GET RESPONSE (C0). Todo lo
  demás (UPDATE BINARY D6, WRITE BINARY D0, UPDATE RECORD DC, APPEND
  RECORD E2, ERASE BINARY 0E, PUT DATA DA, ENVELOPE C2, INS
  desconocido) se rechaza con `6A81` y se registra como REFUSED.
- El peer nunca inicia una escritura y nunca confirma una escritura
  como exitosa. El modo `simulate` lo demuestra sin hardware.
- Variantes de escritura (R7-NFC-3, OOB write) están excluidas y no
  aparecen en `nfc1_frames.json`.

## Sin riesgo de brick

El peer es pasivo: solo responde a lo que el G85 le pide. No flashea,
no escribe en el teléfono, no toca particiones ni el bootloader. La
prueba es presentar un peer a ~4 cm con NFC encendido, igual que
acercar cualquier tag. Si algo sale mal, aleja el peer y apaga NFC.
