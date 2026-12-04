"""Guarda de aplicación SONIC: derivación del perfil medido + fail-closed.

Los valores de referencia son los medidos reales de 2112
(~/workspace/your_files/2112-sonic-analysis.json):
  low_60_120 = -8.4983, mid_500_1k = -7.8218,
  high_4k_8k = -13.6257, presence_2k_4k = -10.9393, rms_dbfs = -19.9978.
Media de las 4 = -10.2213; EQ = -0.35 * (banda - media), con el mapeo POR
RANGO (slot high del perfil = 2-4 kHz = presence_2k_4k; slot presence =
4-8 kHz = high_4k_8k; ver analyzer.py):
  low -0.6030, mid -0.8398, high +0.2513, presence +1.1915;
  threshold = rms + 6 = -13.9978. Es el perfil 2112 validado
  (-0.61, -0.83, +0.25, +1.19).
"""
import copy
import json
from pathlib import Path
import sys

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "server"))
from app.analyzer import analyze_audio, derive_guard_reason, derive_ivanna_profile

ANALYSIS_2112 = Path.home() / "workspace" / "your_files" / "2112-sonic-analysis.json"


def _load_2112():
    with open(ANALYSIS_2112, encoding="utf-8") as fh:
        return json.load(fh)


def test_derive_2112_real_values():
    analysis = _load_2112()
    assert analysis["measurement_status"] == "measured"
    profile = derive_ivanna_profile(analysis)
    assert profile is not None
    assert derive_guard_reason(analysis) is None
    eq = profile["eq_db"]
    assert abs(eq["low"] - (-0.6030)) < 0.02
    assert abs(eq["mid"] - (-0.8398)) < 0.02
    assert abs(eq["high"] - 0.2513) < 0.02
    assert abs(eq["presence"] - 1.1915) < 0.02
    assert abs(profile["compressor_threshold_dbfs"] - (-13.9978)) < 0.02
    # Neto cero: las desviaciones respecto a la media suman 0.
    assert abs(sum(eq.values())) < 1e-6
    # Ninguna banda tocó el clamp de ±2 dB.
    assert all(abs(v) < 2.0 for v in eq.values())
    # Parcial: solo 4 EQ + threshold; ORBE/HOLOS/Volterra/exciter quedan
    # fuera del derivado (constan como excluidos, no como parámetros).
    assert profile["partial"] is True
    assert set(eq) == {"low", "mid", "high", "presence"}
    assert set(profile) == {
        "schema", "partial", "eq_db", "compressor_threshold_dbfs", "provenance",
    }
    assert profile["provenance"]["excluded"] == ["orbe", "holos", "volterra", "exciter"]
    # Provenance: sha256, estado y valores usados.
    prov = profile["provenance"]
    assert prov["sha256"] == analysis["sha256"]
    assert prov["measurement_status"] == "measured"
    assert abs(prov["rms_dbfs"] - (-19.9978)) < 0.02
    assert abs(prov["bands_db"]["low"] - (-8.4983)) < 0.02


def test_missing_band_or_rms_blocks_derivation():
    analysis = _load_2112()
    missing_band = copy.deepcopy(analysis)
    del missing_band["metrics"]["band_energy_relative_db"]["high_4k_8k"]
    assert derive_ivanna_profile(missing_band) is None
    assert derive_guard_reason(missing_band) != ""

    missing_rms = copy.deepcopy(analysis)
    missing_rms["metrics"]["rms_dbfs"] = None
    assert derive_ivanna_profile(missing_rms) is None
    assert derive_guard_reason(missing_rms) != ""

    nan_band = copy.deepcopy(analysis)
    nan_band["metrics"]["band_energy_relative_db"]["mid_500_1k"] = float("nan")
    assert derive_ivanna_profile(nan_band) is None
    assert derive_guard_reason(nan_band) != ""

    inf_rms = copy.deepcopy(analysis)
    inf_rms["metrics"]["rms_dbfs"] = float("inf")
    assert derive_ivanna_profile(inf_rms) is None
    assert derive_guard_reason(inf_rms) != ""


def test_non_measured_status_blocks_derivation():
    analysis = _load_2112()
    for status in ("estimated", "unavailable_ffmpeg_missing", "error", None):
        variant = copy.deepcopy(analysis)
        variant["measurement_status"] = status
        assert derive_ivanna_profile(variant) is None
        assert derive_guard_reason(variant) != ""


def test_analyze_audio_proposal_guard_fields(tmp_path: Path):
    path = tmp_path / "test.wav"
    sr = 48_000
    t = np.arange(sr, dtype=np.float32) / sr
    signal = 0.2 * np.sin(2 * np.pi * 1000 * t)
    sf.write(path, np.column_stack([signal, signal]), sr, subtype="PCM_24")
    result = analyze_audio(str(path), "b" * 64)
    proposal = result["profile_proposal"]
    # El servidor nunca aplica por sí solo.
    assert proposal["auto_apply"] is False
    assert proposal["engine_patch"] == {}
    # Con medición completa, la derivación es elegible.
    assert proposal["apply_eligible"] is True
    assert proposal["apply_guard"] == ""
    derived = proposal["derived_profile"]
    assert derived is not None
    assert set(derived["eq_db"]) == {"low", "mid", "high", "presence"}
    # Seno de 1 kHz: bandas extremas, el clamp ±2 dB se activa y el neto
    # ya no es 0 por diseño; se verifica la fórmula con clamp directamente.
    bands = result["metrics"]["band_energy_relative_db"]
    slots = {
        "low": bands["low_60_120"], "mid": bands["mid_500_1k"],
        "high": bands["presence_2k_4k"], "presence": bands["high_4k_8k"],
    }
    mean = sum(slots.values()) / 4
    for slot, value in slots.items():
        expected = max(-2.0, min(2.0, -0.35 * (value - mean)))
        assert abs(derived["eq_db"][slot] - expected) < 1e-3
    assert all(abs(v) <= 2.0 for v in derived["eq_db"].values())
    assert abs(
        derived["compressor_threshold_dbfs"]
        - (result["metrics"]["rms_dbfs"] + 6)
    ) < 1e-3


# ── Confianza (orden de Esse 2026-12-04, vía real SONIC) ───────────────────
# confidence = min(1, duration_s / 30); la puerta del cliente rechaza < 0.85.
from app.analyzer import derive_confidence


def _analysis_with_duration(duration_s):
    return {
        "measurement_status": "measured",
        "source": {"duration_seconds": duration_s},
        "metrics": {},
    }


def test_confidence_full_track_is_one():
    analysis = _load_2112()  # 1239.95 s
    assert derive_confidence(analysis) == 1.0


def test_confidence_scales_with_duration():
    assert derive_confidence(_analysis_with_duration(30.0)) == 1.0
    assert derive_confidence(_analysis_with_duration(60.0)) == 1.0
    assert abs(derive_confidence(_analysis_with_duration(15.0)) - 0.5) < 1e-6
    # derive_confidence redondea a 4 decimales.
    assert abs(derive_confidence(_analysis_with_duration(10.0)) - 0.3333) < 1e-6
    # Umbral del cliente: 0.85 ≙ 25.5 s.
    assert abs(derive_confidence(_analysis_with_duration(25.5)) - 0.85) < 1e-6
    assert derive_confidence(_analysis_with_duration(25.0)) < 0.85
    assert derive_confidence(_analysis_with_duration(26.0)) >= 0.85


def test_confidence_zero_without_duration():
    assert derive_confidence({}) == 0.0
    assert derive_confidence({"source": {}}) == 0.0
    assert derive_confidence(_analysis_with_duration(0.0)) == 0.0
    assert derive_confidence(_analysis_with_duration(-5.0)) == 0.0
    assert derive_confidence({"source": {"duration_seconds": float("nan")}}) == 0.0
    assert derive_confidence(None) == 0.0


def test_proposal_carries_confidence(tmp_path):
    # Un seno de 1 s: derivado (medido, bandas finitas) pero confidence baja.
    sr = 48000
    path = tmp_path / "sine_1s.wav"
    t = np.arange(sr, dtype=np.float32) / sr
    signal = 0.2 * np.sin(2 * np.pi * 1000 * t)
    sf.write(path, np.column_stack([signal, signal]), sr, subtype="PCM_24")
    result = analyze_audio(str(path), "c" * 64)
    proposal = result["profile_proposal"]
    assert proposal["derived_profile"] is not None
    assert abs(proposal["confidence"] - (1.0 / 30.0)) < 1e-3
    assert proposal["confidence"] < 0.85  # el cliente lo rechazaría.
