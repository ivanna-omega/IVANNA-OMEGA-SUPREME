from __future__ import annotations

import json
import math
import re
import shutil
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
import soundfile as sf

MAX_SAMPLE_RATE = 192_000
MAX_CHANNELS = 2
BLOCK_FRAMES = 65_536
FFT_SIZE = 32_768
FFT_HOP = 16_384

# Bandas de análisis. Son descriptores de energía; no equivalen a filtros EQ.
BANDS = {
    "sub_20_60": (20.0, 60.0),
    "low_60_120": (60.0, 120.0),
    "lowmid_120_500": (120.0, 500.0),
    "mid_500_1k": (500.0, 1000.0),
    "uppermid_1k_2k": (1000.0, 2000.0),
    "presence_2k_4k": (2000.0, 4000.0),
    "high_4k_8k": (4000.0, 8000.0),
    "air_8k_20k": (8000.0, 20000.0),
    "ultrasonic_20k_nyquist": (20000.0, 96_000.0),
}


# Derivación de perfil IVANNA (orden de Esse 2026-12-04 04:45, sustituye
# measurement-only). Regla validada en 2112:
#   - Slots POR RANGO DE FRECUENCIA (los nombres de banda de SONIC están
#     cruzados con los del perfil: el perfil sigue el fingerprint, donde
#     high = 2-4 kHz y presence = 4-8 kHz; SONIC los nombra al revés):
#     low = low_60_120 (60-120 Hz), mid = mid_500_1k (500 Hz-1 kHz),
#     high = presence_2k_4k (2-4 kHz), presence = high_4k_8k (4-8 kHz).
#     Con los valores medidos de 2112 esto reproduce el perfil validado
#     (low -0.61, mid -0.83, high +0.25, presence +1.19); mapear por nombre
#     de banda de SONIC cruzaría high/presence y rompería el perfil.
#   - media = media aritmética de las 4 bandas.
#   - EQ por banda = -0.35 * (banda - media), clamp a ±2 dB.
#     El neto es 0 por construcción: las desviaciones respecto a la media
#     suman 0 (verificado en 2112: suma EQ = -3.3e-16 dB); el clamp solo
#     rompería el neto si alguna banda lo activara, lo que no ocurre aquí.
#   - threshold del compresor = rms_dbfs + 6 dB.
# El perfil derivado es PARCIAL: solo 4 EQ + threshold. ORBE/HOLOS/Volterra/
# exciter NO se derivan (SONIC no los mide); los aporta el perfil base.
# El servidor NUNCA aplica nada: auto_apply sigue False y engine_patch {}.
DERIVE_BAND_SLOTS = {
    "low": "low_60_120",
    "mid": "mid_500_1k",
    "high": "presence_2k_4k",
    "presence": "high_4k_8k",
}
DERIVE_EQ_GAIN = 0.35
DERIVE_EQ_CLAMP_DB = 2.0
DERIVE_THRESHOLD_OFFSET_DB = 6.0

# Confianza de la propuesta derivada (orden de Esse 2026-12-04, vía real SONIC).
# Es el soporte estadístico de la medición: la energía por banda es un
# promedio sobre los frames FFT de todo el archivo. Un archivo corto
# (< 30 s) no representa la mezcla (puede ser intro/outro/silencio) y su
# perfil derivado no es fiable. confidence = min(1, duration_s / 30).
# La puerta del cliente (SonicProfileApplier) rechaza confidence < 0.85
# (≙ < 25.5 s de audio). Un derivado que pasa la guarda estricta
# (medido, bandas finitas) con duración ≥ 30 s tiene confidence 1.0.
# Si no hay duración válida, confidence 0.0 (fail-closed).
CONFIDENCE_FULL_DURATION_S = 30.0
MIN_SONIC_CONFIDENCE = 0.85


def _is_finite_number(value: Any) -> bool:
    return (
        isinstance(value, (int, float))
        and not isinstance(value, bool)
        and math.isfinite(float(value))
    )


def derive_confidence(analysis: Any) -> float:
    """Confianza (0.0-1.0) de la propuesta derivada.

    Soporte estadístico de la medición: min(1, duration_s / 30).
    Un archivo sin duración válida o con duración 0 tiene confianza 0.0.
    """
    if not isinstance(analysis, dict):
        return 0.0
    source = analysis.get("source")
    if not isinstance(source, dict):
        return 0.0
    duration = source.get("duration_seconds")
    if not _is_finite_number(duration) or float(duration) <= 0.0:
        return 0.0
    return round(min(1.0, float(duration) / CONFIDENCE_FULL_DURATION_S), 4)


def derive_guard_reason(analysis: Any) -> str | None:
    """Motivo por el que NO se puede derivar, o None si es elegible.

    Fail-closed: solo se deriva con measurement_status == "measured" y las
    4 bandas + rms_dbfs presentes y finitos. Un dato estimado jamás se
    deriva como si fuera medido.
    """
    if not isinstance(analysis, dict):
        return "analysis no es un dict"
    status = analysis.get("measurement_status")
    if status != "measured":
        return f"measurement_status={status!r}; se requiere 'measured'"
    metrics = analysis.get("metrics")
    if not isinstance(metrics, dict):
        return "metrics ausente"
    bands = metrics.get("band_energy_relative_db")
    if not isinstance(bands, dict):
        return "band_energy_relative_db ausente"
    for slot, key in DERIVE_BAND_SLOTS.items():
        value = bands.get(key)
        if value is None:
            return f"banda {key} ausente"
        if not _is_finite_number(value):
            return f"banda {key} no finita: {value!r}"
    rms = metrics.get("rms_dbfs")
    if rms is None:
        return "rms_dbfs ausente"
    if not _is_finite_number(rms):
        return f"rms_dbfs no finito: {rms!r}"
    return None


def derive_ivanna_profile(analysis: dict) -> dict | None:
    """Deriva el perfil IVANNA parcial desde un análisis medido.

    Devuelve None si la guarda fail-closed no pasa (ver derive_guard_reason).
    """
    if derive_guard_reason(analysis) is not None:
        return None
    metrics = analysis["metrics"]
    bands = metrics["band_energy_relative_db"]
    raw = {slot: float(bands[key]) for slot, key in DERIVE_BAND_SLOTS.items()}
    mean = sum(raw.values()) / len(raw)
    eq_db = {
        slot: round(
            max(-DERIVE_EQ_CLAMP_DB,
                min(DERIVE_EQ_CLAMP_DB, -DERIVE_EQ_GAIN * (value - mean))),
            4,
        )
        for slot, value in raw.items()
    }
    threshold = round(float(metrics["rms_dbfs"]) + DERIVE_THRESHOLD_OFFSET_DB, 4)
    return {
        "schema": "ivanna.sonic.derived_profile.v1",
        "partial": True,
        "eq_db": eq_db,
        "compressor_threshold_dbfs": threshold,
        "provenance": {
            "sha256": analysis.get("sha256"),
            "measurement_status": analysis.get("measurement_status"),
            "bands_db": raw,
            "rms_dbfs": float(metrics["rms_dbfs"]),
            "derivation": (
                "eq_db = -0.35 * (banda - media_4_bandas), clamp ±2 dB; "
                "compressor_threshold_dbfs = rms_dbfs + 6"
            ),
            "excluded": ["orbe", "holos", "volterra", "exciter"],
        },
    }


def _db(value: float, floor: float = 1e-15) -> float:
    return float(10.0 * math.log10(max(float(value), floor)))


def _dbfs_amplitude(value: float) -> float:
    return float(20.0 * math.log10(max(float(value), 1e-12)))


def _measure_ebur128(path: str) -> dict[str, Any]:
    """Devuelve LUFS/true-peak solo si FFmpeg realmente los midió."""
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        return {"status": "unavailable_ffmpeg_missing", "integrated_lufs": None,
                "true_peak_dbtp": None}

    cmd = [
        ffmpeg, "-hide_banner", "-nostats", "-i", path,
        "-filter_complex", "ebur128=peak=true", "-f", "null", "-"
    ]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=6 * 60 * 60)
    except subprocess.TimeoutExpired:
        return {"status": "timeout", "integrated_lufs": None, "true_peak_dbtp": None}
    except Exception as exc:
        return {"status": "error", "error": str(exc)[:300],
                "integrated_lufs": None, "true_peak_dbtp": None}

    output = (proc.stderr or "") + "\n" + (proc.stdout or "")
    # En el resumen de ebur128 FFmpeg imprime líneas I: ... LUFS y True peak: ... dBFS.
    lufs_matches = re.findall(r"\bI:\s*(-?\d+(?:\.\d+)?)\s*LUFS", output)
    tp_matches = re.findall(r"(?:True peak:\s*)?Peak:\s*(-?\d+(?:\.\d+)?)\s*dBFS", output, re.I)
    if proc.returncode != 0 and not lufs_matches:
        return {"status": "ffmpeg_error", "error": output[-1000:],
                "integrated_lufs": None, "true_peak_dbtp": None}
    return {
        "status": "measured" if lufs_matches else "summary_not_found",
        "integrated_lufs": float(lufs_matches[-1]) if lufs_matches else None,
        "true_peak_dbtp": float(tp_matches[-1]) if tp_matches else None,
    }


def inspect_audio_file(path: str) -> dict[str, Any]:
    """Valida metadatos del contenedor antes de reservar recursos de análisis."""
    info = sf.info(path)
    if info.samplerate < 8_000 or info.samplerate > MAX_SAMPLE_RATE:
        raise ValueError(f"sample_rate fuera de rango admitido: {info.samplerate}")
    if info.channels < 1 or info.channels > MAX_CHANNELS:
        raise ValueError(f"canales no admitidos: {info.channels}; máximo {MAX_CHANNELS}")
    if info.frames <= 0:
        raise ValueError("archivo sin frames de audio")
    if info.format not in {"WAV", "FLAC"}:
        raise ValueError(f"contenedor no admitido: {info.format}")
    return {
        "container": info.format,
        "subtype": info.subtype,
        "sample_rate_hz": int(info.samplerate),
        "channels": int(info.channels),
        "frames": int(info.frames),
        "duration_seconds": float(info.duration),
        "high_resolution_source": bool(info.samplerate >= 88_200 and info.subtype in {"PCM_24", "PCM_32"}),
        "source_unchanged": True,
    }


def analyze_audio(path: str, expected_sha256: str | None = None) -> dict[str, Any]:
    """Análisis por bloques; no crea una copia PCM completa en RAM."""
    meta = inspect_audio_file(path)
    sr = meta["sample_rate_hz"]
    channels = meta["channels"]

    sum_sq = 0.0
    sample_count = 0
    peak = 0.0
    block_rms_db: list[float] = []
    band_power = {name: 0.0 for name in BANDS}
    spectral_weight = 0.0
    spectral_sum_f = 0.0
    spectral_sum_f2 = 0.0
    stereo_lr = stereo_ll = stereo_rr = 0.0
    mid_power = side_power = 0.0
    fft_frames = 0

    window = np.hanning(FFT_SIZE).astype(np.float64)
    window_energy = float(np.sum(window * window))
    freqs = np.fft.rfftfreq(FFT_SIZE, d=1.0 / sr)
    band_masks = {
        name: (freqs >= lo) & (freqs < min(hi, sr / 2.0 + 1e-9))
        for name, (lo, hi) in BANDS.items()
    }

    with sf.SoundFile(path, mode="r") as audio:
        while True:
            block = audio.read(BLOCK_FRAMES, dtype="float32", always_2d=True)
            if block.size == 0:
                break
            block64 = block.astype(np.float64, copy=False)
            peak = max(peak, float(np.max(np.abs(block64))))
            sum_sq += float(np.sum(block64 * block64))
            sample_count += int(block64.size)
            block_rms = float(np.sqrt(np.mean(block64 * block64)))
            block_rms_db.append(_dbfs_amplitude(block_rms))

            if channels == 2:
                left = block64[:, 0]
                right = block64[:, 1]
                stereo_lr += float(np.sum(left * right))
                stereo_ll += float(np.sum(left * left))
                stereo_rr += float(np.sum(right * right))
                mid = (left + right) * 0.5
                side = (left - right) * 0.5
                mid_power += float(np.sum(mid * mid))
                side_power += float(np.sum(side * side))
                mono = mid
            else:
                mono = block64[:, 0]
                stereo_lr += float(np.sum(mono * mono))
                stereo_ll += float(np.sum(mono * mono))
                stereo_rr += float(np.sum(mono * mono))
                mid_power += float(np.sum(mono * mono))

            if len(mono) < FFT_SIZE:
                padded = np.zeros(FFT_SIZE, dtype=np.float64)
                padded[:len(mono)] = mono
                frames = [padded]
            else:
                frames = [mono[i:i + FFT_SIZE]
                          for i in range(0, len(mono) - FFT_SIZE + 1, FFT_HOP)]

            for frame in frames:
                spec = np.fft.rfft(frame * window)
                power = (np.abs(spec) ** 2) / max(window_energy * FFT_SIZE, 1.0)
                total = float(np.sum(power))
                if total <= 1e-20:
                    continue
                spectral_weight += total
                spectral_sum_f += float(np.sum(freqs * power))
                # Segundo momento; la varianza se obtiene al final.
                spectral_sum_f2 += float(np.sum((freqs * freqs) * power))
                for name, mask in band_masks.items():
                    if np.any(mask):
                        band_power[name] += float(np.sum(power[mask]))
                fft_frames += 1

    if sample_count == 0:
        raise ValueError("no se pudieron leer muestras")

    rms = math.sqrt(sum_sq / sample_count)
    crest = _dbfs_amplitude(peak) - _dbfs_amplitude(rms)
    if block_rms_db:
        p10, p50, p95 = np.percentile(np.asarray(block_rms_db), [10, 50, 95])
        block_spread = float(p95 - p10)
    else:
        p10 = p50 = p95 = -120.0
        block_spread = 0.0

    if spectral_weight > 0:
        centroid = spectral_sum_f / spectral_weight
        variance = max(0.0, spectral_sum_f2 / spectral_weight - centroid * centroid)
        bandwidth = math.sqrt(variance)
    else:
        centroid = bandwidth = 0.0

    band_total = sum(band_power.values())
    bands_relative = {}
    for name, value in band_power.items():
        # dB relativos al total espectral integrado; no son lecturas de EQ.
        bands_relative[name] = _db(value / band_total) if band_total > 0 else None

    if channels == 2 and stereo_ll > 0 and stereo_rr > 0:
        correlation = stereo_lr / math.sqrt(stereo_ll * stereo_rr)
        correlation = float(np.clip(correlation, -1.0, 1.0))
    else:
        correlation = None
    side_mid_db = _db(side_power / mid_power) if mid_power > 1e-20 else None

    ebur = _measure_ebur128(path)
    result = {
        "schema": "ivanna.sonic.analysis.v1",
        "measurement_status": "measured",
        "source": meta,
        "sha256": expected_sha256,
        "metrics": {
            "sample_peak_dbfs": _dbfs_amplitude(peak),
            "rms_dbfs": _dbfs_amplitude(rms),
            "crest_factor_db": crest,
            "block_rms_p10_dbfs": float(p10),
            "block_rms_median_dbfs": float(p50),
            "block_rms_p95_dbfs": float(p95),
            "block_rms_spread_p95_p10_db": block_spread,
            "spectral_centroid_hz": float(centroid),
            "spectral_bandwidth_hz": float(bandwidth),
            "band_energy_relative_db": bands_relative,
            "stereo_correlation": correlation,
            "side_to_mid_energy_db": side_mid_db,
            "fft_frames": int(fft_frames),
            "integrated_loudness": ebur,
        },
        "analysis_notes": [
            "El archivo original no se modifica.",
            "Los niveles por banda son proporciones espectrales, no una curva de corrección EQ.",
            "block_rms_spread_p95_p10_db no es EBU Loudness Range (LRA).",
            "La relación tonal/transitoria HPSS no se infiere con RMS ni con el espectro global.",
            "La separación HPSS del DSP IVANNA es una etapa de reproducción distinta del análisis offline.",
        ],
        "profile_proposal": {
            "status": "measurement_only",
            "auto_apply": False,
            "requires_target_curve": True,
            "requires_output_calibration": True,
            "engine_patch": {},
            "reason": (
                "No existe una curva objetivo validada para esta mezcla y salida. "
                "No se fabrican boosts/cuts a partir del espectro propio de la canción."
            ),
        },
    }
    # Derivación del perfil medido (orden 2026-12-04 04:45): el servidor
    # deriva la propuesta pero NUNCA la aplica; la app la aplica tras
    # aprobación humana. Fail-closed: si la guarda no pasa, derived es None.
    derived = derive_ivanna_profile(result)
    guard = derive_guard_reason(result)
    result["profile_proposal"]["derived_profile"] = derived
    result["profile_proposal"]["apply_eligible"] = derived is not None
    result["profile_proposal"]["apply_guard"] = guard or ""
    # Confianza (orden de Esse 2026-12-04, vía real SONIC): 0.0 si no hay
    # derivado; si lo hay, el soporte estadístico de la medición. La
    # puerta del cliente rechaza confidence < 0.85 (fail-closed).
    result["profile_proposal"]["confidence"] = (
        derive_confidence(result) if derived is not None else 0.0
    )
    return result
