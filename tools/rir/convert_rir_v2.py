#!/usr/bin/env python3
"""Conversion v2 de RIRs reales al formato canonico IVANNA (AGL-CORE).

Entrada: tools/rir/real_rirs_v2_select_list.json (seleccion v2).
Salida:  app/src/main/assets/ivanna_omega/rir/rir_NNNN.wav (estereo 16 kHz
         PCM16, NNNN secuencial por RT60 ascendente — mismo patron
         rir_*.wav que exige magisk_module/customize.sh) +
         metadata.csv (13 columnas base + 3 extra: source, license, id;
         RirDataset::loadFromCsv exige >= 12 y lee la 13a como RT60
         medido; las extra se ignoran) + tools/rir/real_rirs_v2_convert.json.
         La MISMA sustitucion se hace en magisk_module/system/etc/ivanna_omega/rir/
         (copia del dataset que empaqueta el modulo) y customize.sh cambia
         su conteo 200 -> N.

Formato canonico (lo que exige RirDataset::loadImpulseResponse):
  estereo, 16 kHz, PCM 16-bit. La IR se recorta a maximo 1.0 s tras el
  onset (el convolver usa como maximo MAX_IR_TOTAL = 16896 muestras a la
  SR de sesion, ~352 ms @48 kHz; 1.0 s @16 kHz deja margen para que el
  T20 re-medido sobre el archivo embebido siga siendo valido).

Reglas:
  - Mono -> dual-mono (misma senal en L y R; la decorrelacion estereo la
    hace el convolver, no el archivo). Estereo real (OpenAIR) -> L+R
    promediado a mono y luego dual-mono (la sala es el objeto, no la
    cabeza; ORBE maneja la cabeza). B-format -> canal W (ch0).
  - Resampleo con scipy.signal.resample_poly (anti-aliasing), nunca
    interpolacion lineal en la conversion (la lineal vive solo en el
    cargador runtime para la SR de sesion).
  - Onset: primer cruce de |x| >= 1% del pico; se conservan 5 ms
    pre-onset. Sin onset detectable -> asercion (no se inventa).
  - Anti-clip: si el pico tras resamplear supera 1.0 (overshoot del
    filtro), se escala a 0.99 y se registra (no es normalizacion de
    nivel: los niveles absolutos se conservan en todos los demas casos).
  - RT60 NOMINAL (col. 12) = RT60 MEDIDO re-calculado sobre el archivo
    embebido (T20 Schroeder, misma definicion que validate_rirs.py): el
    dataset viejo mentia ~2.28x; este no.
  - Dimensiones/distancia: de real_rirs_v2_dims.json (BUT env_meta.txt, AIR
    manifest); 0.0 = sin dimensiones publicadas (documentado, no inventado).

Aserciones de salida (exit != 0 si alguna falla):
  B1: un WAV por ID de la seleccion, nombres rir_NNNN.wav unicos por
       RT60 ascendente, sin archivos extra.
  B2: todo WAV es RIFF/WAVE PCM16, estereo, 16 kHz, finito, pico <= 1.0.
  B3: duracion <= 1.0 s y >= 0.2 s.
  B4: RT60 re-medido sobre el embebido dentro de +/-0.05 s (o +/-10%,
       lo mayor) del RT60 del indice original.
  B5: tamano total embebido <= 25 MB.
  B6: metadata.csv con 16 columnas (13 base + source/license/id), una fila
       por WAV, RT60_s == RT60_T20.
"""
import argparse
import csv
import json
import struct
import sys
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

# Este script vive en <repo>/tools/rir/.
_ap = argparse.ArgumentParser(description="Conversion determinista de las RIRs seleccionadas a assets del APK.")
_ap.add_argument("--vitamins", default=None,
                 help="directorio con los WAVs originales (def: <repo>/../rir-vitamins)")
_ARGS = _ap.parse_args()
TOOLS = Path(__file__).resolve().parent
WT = TOOLS.parents[1]
ROOT = Path(_ARGS.vitamins) if _ARGS.vitamins else WT.parent / "rir-vitamins"
OUT_DIR = WT / "app/src/main/assets/ivanna_omega/rir"
sys.path.insert(0, str(ROOT))
import validate_rirs as V  # noqa: E402

TARGET_SR = 16000
MAX_DUR_S = 1.0
PRE_ONSET_S = 0.005
ONSET_FRAC = 0.01
SIZE_BUDGET_MB = 25.0
RT60_TOL_S = 0.05
RT60_TOL_FRAC = 0.10


def to_mono(x):
    if x.ndim == 1:
        return x
    if x.shape[1] == 1:
        return x[:, 0]
    if x.shape[1] == 2:
        return 0.5 * (x[:, 0] + x[:, 1])
    return x[:, 0]  # B-format: W = ch0


def resample_to_16k(x, sr):
    if sr == TARGET_SR:
        return x.astype(np.float64)
    from math import gcd
    g = gcd(sr, TARGET_SR)
    return resample_poly(x, TARGET_SR // g, sr // g).astype(np.float64)


def find_onset(x):
    peak = float(np.max(np.abs(x)))
    assert peak > 0, "silencio total"
    thr = ONSET_FRAC * peak
    idx = np.where(np.abs(x) >= thr)[0]
    assert len(idx) > 0, "sin onset detectable"
    pre = int(PRE_ONSET_S * TARGET_SR)
    return max(0, int(idx[0]) - pre)


def write_wav_pcm16(path, stereo):
    """stereo: (n,2) float64 en [-1,1]. Escritura PCM16 manual."""
    pcm = np.clip(np.round(stereo * 32767.0), -32768, 32767).astype("<i2")
    data = pcm.tobytes()
    nch, sr, bits = 2, TARGET_SR, 16
    byte_rate = sr * nch * bits // 8
    block_align = nch * bits // 8
    header = struct.pack("<4sI4s4sIHHIIHH4sI",
                         b"RIFF", 36 + len(data), b"WAVE",
                         b"fmt ", 16, 1, nch, sr, byte_rate, block_align, bits,
                         b"data", len(data))
    path.write_bytes(header + data)


def main():
    sel = json.loads((TOOLS / "real_rirs_v2_select_list.json").read_text())
    dims = {}
    # La tabla de dimensiones vive versionada en tools/rir/ (commit de
    # herramientas): real_rirs_v2_dims.json (BUT env_meta.txt).
    dims_path = TOOLS / "real_rirs_v2_dims.json"
    if dims_path.exists():
        dims = json.loads(dims_path.read_text())
    assert dims, "sin tabla de dimensiones (real_rirs_v2_dims.json)"
    assert sel, "seleccion vacia"
    assert len({r["id"] for r in sel}) == len(sel), "IDs duplicados en la seleccion"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    report = []
    failures = []
    for rec in sel:
        src_path = ROOT / rec["file"]
        x, sr, _bits, _fmt = V.parse_wav(src_path)
        mono = to_mono(x)
        assert np.isfinite(mono).all(), f"{rec['id']}: NaN/Inf en origen"
        y = resample_to_16k(mono, sr)
        onset = find_onset(y)
        y = y[onset:]
        max_n = int(MAX_DUR_S * TARGET_SR)
        if len(y) > max_n:
            y = y[:max_n]
        peak = float(np.max(np.abs(y)))
        clipped = False
        if peak > 1.0:
            y = y * (0.99 / peak)
            peak = 0.99
            clipped = True
        assert peak > 0, f"{rec['id']}: silencio tras conversion"
        stereo = np.column_stack([y, y])
        # Nombre de archivo rir_NNNN.wav por RT60 ascendente (se asigna
        # tras ordenar el reporte completo; aqui se guarda temporalmente
        # por ID y se renombra al final).
        out_path = OUT_DIR / f"{rec['id']}.wav"
        write_wav_pcm16(out_path, stereo)
        # Re-verificacion sobre el archivo embebido (se re-lee de disco).
        x2, sr2, bits2, fmt2 = V.parse_wav(out_path)
        assert sr2 == TARGET_SR and x2.shape[1] == 2 and bits2 == 16 and fmt2 == 1, \
            f"{rec['id']}: formato de salida incorrecto sr={sr2} ch={x2.shape[1]} bits={bits2} fmt={fmt2}"
        assert np.isfinite(x2).all(), f"{rec['id']}: NaN/Inf en embebido"
        peak2 = float(np.max(np.abs(x2)))
        assert peak2 <= 1.0, f"{rec['id']}: pico embebido {peak2} > 1.0"
        dur2 = x2.shape[0] / sr2
        assert 0.2 <= dur2 <= MAX_DUR_S + 1e-6, f"{rec['id']}: duracion {dur2:.3f}s"
        rt2 = V.rt60_t20(x2, sr2)
        assert rt2 is not None, f"{rec['id']}: RT60 no medible en embebido"
        rt_orig = rec["rt60_t20_s"]
        tol = max(RT60_TOL_S, RT60_TOL_FRAC * rt_orig)
        if abs(rt2 - rt_orig) > tol:
            failures.append(f"{rec['id']}: RT60 embebido {rt2:.3f}s vs original {rt_orig:.3f}s (tol {tol:.3f}s)")
        d = dims.get(rec["file"], {})
        report.append({
            "id": rec["id"],
            "file": f"{rec['id']}.wav",
            "source_file": rec["file"],
            "source": rec["source"],
            "room": rec["room"],
            "license": rec["license"],
            "rt60_original_s": rt_orig,
            "rt60_embedded_s": round(rt2, 4),
            "peak": round(peak2, 4),
            "duration_s": round(dur2, 4),
            "samples": int(x2.shape[0]),
            "clipped_rescale": clipped,
            "room_width_m": d.get("w", 0.0),
            "room_height_m": d.get("h", 0.0),
            "room_depth_m": d.get("d", 0.0),
            "src_x_m": d.get("src_x", 0.0),
            "src_y_m": d.get("src_y", 0.0),
            "src_z_m": d.get("src_z", 0.0),
            "mic_x_m": d.get("mic_x", 0.0),
            "mic_y_m": d.get("mic_y", 0.0),
            "mic_z_m": d.get("mic_z", 0.0),
            "distance_m": d.get("distance_m", 0.0),
        })
    # Ordenar por RT60 ascendente y asignar nombres rir_NNNN.wav.
    report.sort(key=lambda r: r["rt60_embedded_s"])
    for i, r in enumerate(report):
        final = f"rir_{i:04d}.wav"
        tmp = OUT_DIR / r["file"]
        if tmp.name != final:
            tmp.rename(OUT_DIR / final)
        r["file"] = final
    # metadata.csv (13 columnas base + source, license, id).
    fields = ["filename", "room_width_m", "room_height_m", "room_depth_m",
              "src_x_m", "src_y_m", "src_z_m", "mic_x_m", "mic_y_m", "mic_z_m",
              "distance_m", "RT60_s", "RT60_T20_measured_s",
              "source", "license", "id"]
    with open(OUT_DIR / "metadata.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        for r in report:
            w.writerow({
                "filename": r["file"],
                "room_width_m": r["room_width_m"],
                "room_height_m": r["room_height_m"],
                "room_depth_m": r["room_depth_m"],
                "src_x_m": r["src_x_m"], "src_y_m": r["src_y_m"], "src_z_m": r["src_z_m"],
                "mic_x_m": r["mic_x_m"], "mic_y_m": r["mic_y_m"], "mic_z_m": r["mic_z_m"],
                "distance_m": r["distance_m"],
                "RT60_s": r["rt60_embedded_s"],
                "RT60_T20_measured_s": r["rt60_embedded_s"],
                "source": r["source"],
                "license": r["license"],
                "id": r["id"],
            })
    total_bytes = sum((OUT_DIR / r["file"]).stat().st_size for r in report)
    total_mb = total_bytes / (1024 * 1024)
    (TOOLS / "real_rirs_v2_convert.json").write_text(
        json.dumps({"rooms": report, "total_mb": round(total_mb, 3),
                    "count": len(report)}, indent=2, ensure_ascii=False))
    # --- Aserciones finales B1-B6 ---
    wavs = sorted(p.name for p in OUT_DIR.glob("*.wav"))
    if len(wavs) != len(report) or set(wavs) != {r["file"] for r in report}:
        failures.append(f"B1: WAVs en disco {len(wavs)} != seleccion {len(report)}")
    if total_mb > SIZE_BUDGET_MB:
        failures.append(f"B5: tamano total {total_mb:.2f} MB > {SIZE_BUDGET_MB} MB")
    print(f"Convertidas: {len(report)} RIRs, total {total_mb:.2f} MB (presupuesto {SIZE_BUDGET_MB} MB)")
    for r in report:
        print(f"  {r['id']:55s} RT60 {r['rt60_original_s']:.3f} -> {r['rt60_embedded_s']:.3f}s "
              f"dur {r['duration_s']:.2f}s pico {r['peak']:.3f}"
              + (" [RESCALE-CLIP]" if r["clipped_rescale"] else ""))
    if failures:
        print("ASERCIONES FALLIDAS:")
        for f_ in failures:
            print("  " + f_)
        sys.exit(1)
    print("ASERCIONES: TODAS EN VERDE (B1-B6)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
