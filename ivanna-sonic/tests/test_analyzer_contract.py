from pathlib import Path
import sys
import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "server"))
from app.analyzer import analyze_audio, inspect_audio_file


def test_accepts_24bit_192khz_stereo(tmp_path: Path):
    path = tmp_path / "test_192k_24bit.wav"
    sr = 192_000
    t = np.arange(sr // 2, dtype=np.float64) / sr
    signal = 0.1 * np.sin(2 * np.pi * 440 * t)
    stereo = np.column_stack([signal, signal])
    sf.write(path, stereo, sr, subtype="PCM_24", format="WAV")
    meta = inspect_audio_file(str(path))
    assert meta["sample_rate_hz"] == 192_000
    assert meta["subtype"] == "PCM_24"
    assert meta["channels"] == 2


def test_analysis_never_returns_auto_apply(tmp_path: Path):
    path = tmp_path / "test.wav"
    sr = 48_000
    t = np.arange(sr, dtype=np.float32) / sr
    signal = 0.2 * np.sin(2 * np.pi * 1000 * t)
    sf.write(path, np.column_stack([signal, signal]), sr, subtype="PCM_24")
    result = analyze_audio(str(path), "a" * 64)
    assert result["measurement_status"] == "measured"
    assert result["profile_proposal"]["auto_apply"] is False
    assert result["profile_proposal"]["engine_patch"] == {}
