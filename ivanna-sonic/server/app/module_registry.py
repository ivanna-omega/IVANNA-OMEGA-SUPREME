from __future__ import annotations

MODULES = [
    {
        "id": "SONIC-EAR", "status": "implemented",
        "capability": "Validación WAV/FLAC, formato, canales, duración, hash y lectura PCM por bloques.",
        "output": "source metadata / integrity",
    },
    {
        "id": "SPECTRAL-X", "status": "implemented",
        "capability": "FFT por bloques, energía relativa por banda, centroid y bandwidth.",
        "output": "spectral metrics; no genera EQ",
    },
    {
        "id": "RHYTHM-MIND", "status": "not_implemented",
        "capability": "Tempo, beat grid, compás y cambios rítmicos.",
        "output": None,
    },
    {
        "id": "INSTRUMENT-ID", "status": "not_implemented",
        "capability": "Identificación probabilística de fuentes e instrumentos mediante modelo validado.",
        "output": None,
    },
    {
        "id": "HARMONIC-CORE", "status": "not_implemented",
        "capability": "Tonalidad, acordes, armónicos y análisis musical con intervalos de confianza.",
        "output": None,
    },
    {
        "id": "SOURCE-ISOLATOR", "status": "not_implemented",
        "capability": "Separación de stems mediante modelo neuronal aprobado.",
        "output": None,
    },
    {
        "id": "RESTORE-X", "status": "not_implemented",
        "capability": "Restauración, declipping y reducción de ruido en un render separado.",
        "output": None,
    },
    {
        "id": "SPATIAL-OMEGA", "status": "measurement_only",
        "capability": "Mide correlación y energía Side/Mid; no crea binauralización offline.",
        "output": "stereo metrics",
    },
    {
        "id": "MASTER-CORE", "status": "measurement_only",
        "capability": "Informe de peak, RMS, crest y loudness EBU si FFmpeg lo mide.",
        "output": "mastering diagnostics; no limita ni normaliza el original",
    },
    {
        "id": "DYNAMIC-GOD", "status": "measurement_only",
        "capability": "Distribución RMS por bloques; no aplica compresión ni limitación.",
        "output": "dynamic diagnostics",
    },
    {
        "id": "NEURAL-ACOUSTICS", "status": "not_implemented",
        "capability": "Embeddings/modelos acústicos. Requiere pesos versionados, licencia, evaluación y hardware.",
        "output": None,
    },
    {
        "id": "SONIC-RESEARCH", "status": "implemented_registry_only",
        "capability": "Registra hipótesis, parámetros y pistas para experimentos reproducibles; no entrena/promueve.",
        "output": "experiment registry",
    },
]


def module_manifest():
    # Devolver copia para que un caller no altere el registro global.
    return [dict(module) for module in MODULES]
