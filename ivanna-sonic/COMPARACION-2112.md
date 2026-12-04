# Comparación SONIC vs fingerprint medido — 2112 (Rush)

Fecha: 2026-12-04. Fuente: `~/workspace/qobuz_2112/rush-2112-24bit-96khz.flac`
(445,217,561 B, FLAC 24-bit/96 kHz, 1239.95 s). Análisis SONIC:
`~/workspace/your_files/2112-sonic-analysis.json` (112.4 s, FFT 32768, 5449 frames).
Fingerprint previo: `~/workspace/qobuz_2112/fingerprint_2112.json`.
Perfil vigente: `~/workspace/your_files/2112.ivanna.json` (sin cambios por este análisis).

## Diferencia de método (importa para interpretar los deltas)

- Fingerprint: 8 excertos de 15 s repartidos, STFT 2048, LUFS por loudnorm.
- SONIC: pista COMPLETA por bloques de 65536 frames, FFT 32768 / hop 16384,
  LUFS por ffmpeg ebur128. Bandas con bordes distintos en aire/ultra (ver abajo).

## Niveles — coinciden

| Métrica | SONIC | Fingerprint | Delta |
|---|---|---|---|
| RMS | -19.998 dBFS | -20.0 dBFS | +0.002 dB |
| Pico muestra | -1.392 dBFS | -1.4 dBFS | +0.008 dB |
| Cresta | 18.606 dB | 18.6 dB | +0.006 dB |
| LUFS integrado | -15.9 | -15.88 | -0.02 LU |
| True peak | -1.4 dBTP (ebur128) | no medido | — |
| Correlación estéreo | 0.6556 | 0.656 | -0.0004 |
| Ancho side/mid | -6.81 dB energía | 0.452 amplitud (= -6.90 dB) | +0.09 dB |

## Bandas de energía (dB relativos) — coinciden salvo sub y aire

| Banda | SONIC | Fingerprint | Delta | Nota |
|---|---|---|---|---|
| sub 20–60 | -15.93 | -15.34 | -0.59 | Resolución FFT: fingerprint STFT 2048 @96k = 46.9 Hz/bin (~1 bin en la banda); SONIC 32768 = 2.93 Hz/bin. El valor SONIC es el fiable. |
| low 60–120 | -8.50 | -8.47 | -0.03 | |
| lowmid 120–500 | -3.95 | -3.99 | +0.04 | |
| mid 500–1k | -7.82 | -7.86 | +0.04 | |
| highmid 1k–2k | -9.32 | -9.29 | -0.03 | |
| high 2k–4k | -10.94 | -10.95 | +0.01 | |
| presence 4k–8k | -13.63 | -13.62 | -0.01 | |
| air | -16.27 (8k–20k) | -16.64 (8k–16k) | +0.37 | Bordes distintos: SONIC incluye 16–20k. |
| ultra | -32.00 (20k–48k) | -25.92 (16k–24k) | — | Rangos distintos; -32 dB confirma que no hay contenido arriba de 20 kHz. |

## Solo SONIC (sin equivalente en el fingerprint)

- Centroid espectral 1146.65 Hz; ancho de banda 2138.01 Hz.
- RMS por bloque: p10 -33.49, mediana -19.78, p95 -16.61 dBFS; spread p95-p10 16.89 dB.
  NO es LRA (el LRA medido antes fue 15.00; métricas distintas).
- fft_frames 5449. sha256 ee717b837b8e5791b72d726eb7fd642d745fc4dffff1077fb8896f4c7c54b5c9.

## Solo fingerprint (SONIC no lo mide)

- HPSS transitorio 0.324 / tonal 0.676. El analizador SONIC lo dice explícito:
  la relación tonal/transitoria no se infiere con RMS ni espectro global.

## Efecto sobre el perfil vigente

Re-derivando la EQ con las bandas SONIC (misma fórmula -0.35 x desviación,
media -10.2213 dB): low -0.60 (perfil -0.61), mid -0.84 (-0.83),
high +0.25 (+0.25), presence +1.19 (+1.19). Diferencia máxima 0.01 dB.
El perfil 2112.ivanna.json queda VALIDADO por una segunda medición
independiente; no necesita cambios. No se generó perfil nuevo: el paquete es
measurement-only por diseño (engine_patch={}, auto_apply=false).

## Integridad del original

FLAC sin tocar: sha256 ee717b837b8e5791b72d726eb7fd642d745fc4dffff1077fb8896f4c7c54b5c9
idéntico antes y después del análisis; tamaño y mtime sin cambios.
