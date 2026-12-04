# SONIC PROFILE INTELLIGENCE — v1 (2.5.523)

Medición y aplicación de perfiles IVANNA desde análisis de audio real.
Base: motor 522 (ABI v20, snapshot 912 B, HPSS real, 25 sliders al motor).

## Qué hace (y qué NO hace)

- **Mide**: WAV/FLAC hasta 192 kHz / 24-bit, por bloques, sin tocar el
  original. Bandas de energía, RMS/pico/cresta, LUFS (solo si FFmpeg lo
  mide de verdad), correlación estéreo, side/mid, centroid, ancho de banda,
  distribución RMS por bloques. El informe distingue medición, estimación,
  no disponible y no soportado.
- **Deriva un perfil IVANNA medido**: a partir de las bandas medidas
  (regla validada en 2112: EQ = −0.35 × desviación de la banda respecto a
  la media, clamp ±2 dB, neto 0; threshold = RMS + 6). Solo se deriva de
  datos MEDIDOS. Si un dato es estimado o no está disponible, NO se deriva
  perfil (fail-closed) y el motivo queda registrado.
- **Aplica al motor**: el perfil derivado llega al motor por la vía real
  de perfiles (`IvannaOmegaFile` → `IvannaOmegaApplier.apply`, la misma
  que usa la app para un .ivanna.json cargado por el usuario), con
  aprobación humana explícita. El servidor NUNCA aplica nada por sí solo
  (`auto_apply` es siempre `false` en la propuesta); la guarda
  `apply_eligible` solo es `true` cuando todo lo usado fue medido.
  `SonicProfileApplier` valida la guarda (medido, sha256 de provenance,
  solo EQ 4 bandas + threshold, neto ±0.5 dB) y fusiona el parche con los
  controles vigentes — lo no medido (ORBE/HOLOS/Φ/Volterra/exciter/split)
  se hereda, nunca se inventa.
- **NO hace**: no inventa EQ correctiva sin medición; no aplica un
  estimado como si fuera medido; no toca el callback de audio ni la
  cadena DSP; no borra ni modifica el original; no entrena ni promueve
  modelos.

## Estado real de los 12 módulos (registro)

`GET /v1/modules` devuelve el estado verdadero. 3 implementados
(SONIC-EAR, SPECTRAL-X, SONIC-RESEARCH solo-registro), 3 solo-medición
(SPATIAL-OMEGA, MASTER-CORE, DYNAMIC-GOD), 6 no implementados
(RHYTHM-MIND, INSTRUMENT-ID, HARMONIC-CORE, SOURCE-ISOLATOR, RESTORE-X,
NEURAL-ACOUSTICS). Los no implementados son puntos de extensión, no
funciones activas. Ver `server/app/module_registry.py`.

## Servidor (cero gasto, sin despliegue incluido)

FastAPI + worker PostgreSQL + MinIO, con `docker-compose.yml`.
El repo trae el CÓDIGO y la composición; NO despliega nada.
Para levantar en local (secrets propios, nunca commitear `.env`):

```sh
cp .env.example .env   # cambiar TODOS los secretos
docker compose up -d --build
curl http://127.0.0.1:8788/health
```

La API escucha en 127.0.0.1:8788 por defecto. Para acceso remoto, un
reverse proxy HTTPS delante y firewall; no exponer MinIO, PostgreSQL ni
el puerto de control a Internet.

## Cliente Android

`app/src/main/java/com/ivanna/omega/sonic/`:
`SonicApiClient` (subida por streaming chunked), `SonicAnalysisCoordinator`
(espera del trabajo), `SonicAnalysisResult` (lectura del informe) y
`SonicProfileApplier` (vía de aplicación al motor con guarda medida).
URL base en `BuildConfig.SONIC_BASE_URL` (propiedad Gradle `sonicBaseUrl`,
vacía = no configurado). El token NUNCA va en el APK ni en BuildConfig.

## Demostración (2112)

Ver `COMPARACION-2112.md`: SONIC validó el perfil 2112 (EQ re-derivada
difiere ≤0.01 dB). La vía de aplicación se demuestra con el perfil
correctivo derivado de la medición del render: antes/después en
`demo/2112-corrective-demo.md` (aire −10.21 → −6.19 dB, high −5.07 →
−1.23 dB; los criterios aire ±1 dB y corrLR ±0.05 NO se alcanzan — el
tilt es estructural y los 4 slots EQ no lo cubren; ver el documento).

**Mapeo de bandas (crítico):** los nombres de SONIC están cruzados con
los del perfil. Se mapea por RANGO, no por nombre: slot low ←
low_60_120, mid ← mid_500_1k, **high ← presence_2k_4k (2–4 kHz)**,
**presence ← high_4k_8k (4–8 kHz)**. Mapear por nombre cruzaría
high/presence y rompería el perfil.

## Tests

```sh
python -m pytest ivanna-sonic/tests -v
```

8 tests: contrato del analizador (24-bit/192 kHz, nunca auto_apply),
registro de 12 módulos, y guarda de aplicación (perfil derivado de
2112, banda/RMS faltante o no-finita, estado no medido, guarda
end-to-end). La compilación Kotlin/Android se verifica por CI
(Gradle local bloqueado en la VM de desarrollo).
