#!/usr/bin/env python3
"""Seleccion curada v2 de RIRs reales para IVANNA (AGL-CORE: script + aserciones).

Criterio (orden de Esse 2026-12-03 11:42 CST, frente RIR reales):
  - Salas reales pequenas/medianas, RT60 MEDIDO (T20) en [0.2, 0.8] s.
  - Medidas por ESS/sweep logaritmico VERIFICADO (METHOD_ESS por fuente).
    BUT: ESS verificado (pagina oficial BUT + paper Szoke et al. 2019).
    MIT: EXCLUIDO por evidencia — Traer & McDermott, PNAS 2016: las IR
    se midieron con una senal de RUIDO larga de bajo volumen, NO con
    sweep (PNAS 113(48) E7856, «Measuring Reverberation»). OpenSLR28,
    AIR (salvo 3 phone logsweep, micro de telefono, no sala pura) y
    OpenAIR: metodo no verificable en disco. Con el criterio estricto
    la unica fuente que pasa entera es BUT ReverbDB (950 candidatos).
  - Licencias limpias: CC-BY 4.0 / Apache 2.0 / MIT.
  - EXCLUIDAS: catedrales, iglesias, cuevas, gargantas, espacios gigantes
    y exteriores (por nombre de sala/espacio + RT60 fuera de ventana).
  - Prioridad a salas parecidas a la de Esse (4.0 x 7.0 m, ~73 m3):
    las BUT traen dimensiones publicadas (env_meta.txt); donde hay
    dimensiones, la similitud de volumen/dims es el primer desempate.
  - Cobertura: BUT cubre RT60 [0.365, 0.800] — la banda 0.20-0.35 queda
    vacia con el criterio estricto (el BUT mas seco mide 0.365 s).
    3 bandas (0.35-0.50 / 0.50-0.65 / 0.65-0.80 s), 4 salas por banda.
    Maximo 2 salas por sala BUT dentro de cada banda (diversidad).
  - Default: la seleccionada con RT60 mas cercano a 0.34 s (RT60 de
    diseno de la sala de Esse), prefiriendo dimensiones conocidas.

Tilt ERB vs MuseLink (medicion en vivo 2026-11-30): senal de
consistencia como ULTIMO desempate entre finalistas, nunca puerta dura
(mismo criterio que select_real_rirs.py v1).

Entrada: <repo>/../rir-vitamins/index.json (validado; --vitamins lo cambia).
Salida: tools/rir/real_rirs_v2_select.json + real_rirs_v2_select_list.json
(en <repo>/tools/rir/) + resumen por consola.
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

_ap = argparse.ArgumentParser(description="Seleccion determinista de RIRs reales (BUT ReverbDB).")
_ap.add_argument("--vitamins", default=None,
                 help="directorio con index.json de las vitaminas (def: <repo>/../rir-vitamins)")
_ARGS = _ap.parse_args()
# Este script vive en <repo>/tools/rir/; el repo es el padre de tools/rir/.
WT = Path(__file__).resolve().parents[2]
ROOT = Path(_ARGS.vitamins) if _ARGS.vitamins else WT.parent / "rir-vitamins"
sys.path.insert(0, str(ROOT))
import validate_rirs as V  # noqa: E402

RT60_MIN, RT60_MAX = 0.20, 0.80
DUR_MIN = 0.30
MAX_CH = 2
BANDS = [(0.35, 0.50), (0.50, 0.65), (0.65, 0.80)]
PER_BAND = 4
DESIGN_RT60 = 0.34
ESSE_VOL_M3 = 73.0
ESSE_W, ESSE_D = 4.0, 7.0

# Metodo de medicion por fuente. True = ESS/sweep logaritmico VERIFICADO.
# BUT: pagina oficial BUT («We measured RIRs (using exponential sine
# sweep method)») + Szoke et al. 2019. MIT: FALSO por evidencia — PNAS
# 2016: senal de ruido larga de bajo volumen, no sweep. AIR: solo 3
# archivos phone con logsweep declarado y son micro de telefono (no sala
# pura); el resto sin evidencia en disco. OpenSLR28/OpenAIR: sin evidencia.
METHOD_ESS = {
    "but-reverbdb": True,
    "mit-ir-survey": False,
    "openslr28": False,
    "air-aachen": False,
    "openair": False,
}

CLEAN_LICENSES = {"CC-BY 4.0", "Apache 2.0", "MIT", "CC BY 4.0 (por archivo)"}

# Patrones de exclusion por nombre de sala/espacio (catedral, iglesia,
# cueva, garganta, exterior). Se amplia con la tabla del surveyor.
EXCLUDE_RE = re.compile(
    r"cathedral|church|iglesia|cave|cueva|gorge|garganta|gill|"
    r"outdoor|exterior|bar\b|street|car\b|tunnel|mine|quarry",
    re.IGNORECASE,
)

MUSELINK_ERB = {45: -2.0, 100: -1.5, 240: -0.5, 550: 0.0, 1400: 0.0, 3400: 0.5, 8000: 1.5}
BANDS_ERB = sorted(MUSELINK_ERB)


def band_tilt(x, fs):
    n = len(x)
    win = np.hanning(n)
    spec = np.abs(np.fft.rfft(x * win)) ** 2
    freqs = np.fft.rfftfreq(n, 1.0 / fs)
    out = {}
    for f0 in BANDS_ERB:
        lo, hi = f0 / np.sqrt(2), f0 * np.sqrt(2)
        m = (freqs >= lo) & (freqs < hi)
        out[f0] = float(np.sum(spec[m])) if np.any(m) else 0.0
    ref = out[550] if out[550] > 0 else 1e-30
    return {f: 10.0 * np.log10(max(out[f], 1e-30) / ref) for f in BANDS_ERB}


def tilt_rms(tilt):
    return float(np.sqrt(np.mean([(tilt[f] - MUSELINK_ERB[f]) ** 2 for f in BANDS_ERB])))


def esse_distance(rec, dims):
    """Distancia a la sala de Esse; inf si no hay dimensiones.
    Los lados horizontales se comparan como conjunto (menor/mayor): la
    orientacion ancho/profundidad es arbitraria en el dataset."""
    d = dims.get(rec["file"])
    if d is None:
        return float("inf")
    vol = d["w"] * d["h"] * d["d"]
    small, large = min(d["w"], d["d"]), max(d["w"], d["d"])
    return abs(vol - ESSE_VOL_M3) / 10.0 + abs(small - ESSE_W) + abs(large - ESSE_D)


def main():
    idx = json.loads((ROOT / "index.json").read_text())
    dims_path = Path(__file__).parent / "real_rirs_v2_dims.json"
    dims = {}
    if dims_path.exists():
        dims = json.loads(dims_path.read_text())
    # --- Filtros duros ---
    assert len(idx) == 3968, f"indice inesperado: {len(idx)} filas (se esperaban 3968)"
    cands = []
    excluded = {"rt60": 0, "dur": 0, "ch": 0, "license": 0, "method": 0, "name": 0, "invalid": 0}
    for r in idx:
        if not r["valid"] or r["rt60_t20_s"] is None:
            excluded["invalid"] += 1
            continue
        if not (RT60_MIN <= r["rt60_t20_s"] <= RT60_MAX):
            excluded["rt60"] += 1
            continue
        if r["duration_s"] < DUR_MIN:
            excluded["dur"] += 1
            continue
        if r["channels"] > MAX_CH:
            excluded["ch"] += 1
            continue
        if r["license"] not in CLEAN_LICENSES:
            excluded["license"] += 1
            continue
        if METHOD_ESS.get(r["source"]) is not True:
            excluded["method"] += 1
            continue
        if EXCLUDE_RE.search(r["room"] or "") or EXCLUDE_RE.search(r["file"]):
            excluded["name"] += 1
            continue
        cands.append(r)
    print(f"candidatas tras filtros duros: {len(cands)} (excluidas: {excluded})")
    assert cands, "sin candidatas"
    # Con el criterio estricto ESS-verificado la unica fuente que pasa
    # entera es BUT (documentado en SELECTION-SURVEY.md §3 y en el
    # docstring: MIT mide con ruido, no con sweep — PNAS 2016).
    assert len({r["source"] for r in cands}) >= 1, "cero fuentes en candidatas"
    # --- Tilt solo para finalistas: top 3 por sala segun cercania al centro
    # de banda (la esse_dist es por sala: ordenar todo el pool por ella
    # agruparia una sola sala; por eso se agrupa por sala ANTES del tilt).
    # Antes: deduplicar por setup fisico (sala, MicID, SpkID, posicion):
    # BUT guarda varias versiones (.v01...) de la misma toma; dos versiones
    # de un mismo setup son casi identicas y no merecen dos huecos.
    def setup_key(r):
        # Setup fisico = (sala, mic, altavoz, posicion). La fecha de la
        # sesion (SpkID01_20171223_S vs _20171225_T) y la version (.v00/
        # .v01) son re-mediciones del MISMO setup: no distinguen.
        parts = Path(r["file"]).parts
        mic = next((p for p in parts if p.startswith("MicID")), "")
        spk_full = next((p for p in parts if p.startswith("SpkID")), "")
        spk = spk_full.split("_")[0] if spk_full else ""
        pos = parts[parts.index("RIR") - 1] if "RIR" in parts else ""
        return (r["room"], mic, spk, pos)

    selected = []
    for lo, hi in BANDS:
        pool = [r for r in cands if lo <= r["rt60_t20_s"] < hi or
                (hi == RT60_MAX and r["rt60_t20_s"] == hi)]
        assert pool, f"sin candidatas en banda {lo}-{hi} s"
        center = (lo + hi) / 2
        by_setup = {}
        for r in pool:
            k = setup_key(r)
            if k not in by_setup or abs(r["rt60_t20_s"] - center) < abs(by_setup[k]["rt60_t20_s"] - center):
                by_setup[k] = r
        pool = list(by_setup.values())
        by_room = {}
        for r in pool:
            by_room.setdefault(r["room"], []).append(r)
        finalists = []
        for room, rs in by_room.items():
            rs.sort(key=lambda r: abs(r["rt60_t20_s"] - center))
            finalists.extend(rs[:3])
        assert finalists, f"sin finalistas en banda {lo}-{hi} s"
        scored = []
        for r in finalists:
            wav_path = ROOT / r["file"]
            x, sr, _bits, _fmt = V.parse_wav(wav_path)
            mono = x[:, 0] if x.ndim == 2 else x
            rms = tilt_rms(band_tilt(mono, sr))
            rec = dict(r)
            rec["tilt_rms_db"] = round(rms, 3)
            rec["esse_dist"] = round(esse_distance(r, dims), 3) if esse_distance(r, dims) != float("inf") else None
            scored.append(rec)
        scored.sort(key=lambda r: (r["esse_dist"] if r["esse_dist"] is not None else 99.0,
                                   r["tilt_rms_db"],
                                   abs(r["rt60_t20_s"] - center)))
        # Maximo 2 salas por sala BUT dentro de la banda (diversidad de
        # salas; con una sola fuente verificada, la diversidad es por sala).
        picked, per_room = [], {}
        for rec in scored:
            if per_room.get(rec["room"], 0) >= 2:
                continue
            picked.append(rec)
            per_room[rec["room"]] = per_room.get(rec["room"], 0) + 1
            if len(picked) == PER_BAND:
                break
        assert len(picked) == PER_BAND, f"banda {lo}-{hi}: solo {len(picked)} salas"
        selected.extend(picked)
    # --- Aserciones globales ---
    assert len(selected) == PER_BAND * len(BANDS), f"seleccion: {len(selected)}"
    assert len({r["file"] for r in selected}) == len(selected), "archivos duplicados"
    srcs = {r["source"] for r in selected}
    assert len(srcs) >= 1, f"cero fuentes en la seleccion"
    assert srcs == {"but-reverbdb"}, f"fuentes inesperadas: {srcs} (criterio estricto: solo BUT)"
    # Default: la mas cercana al RT60 de diseno 0.34 s (es lo que el
    # runtime elige con findNearestByRT60(0.34)); desempate por similitud
    # con la sala de Esse.
    default = min(selected, key=lambda r: (abs(r["rt60_t20_s"] - DESIGN_RT60),
                                           r["esse_dist"] if r["esse_dist"] is not None else 99.0))
    assert default is not None
    # --- IDs estables (misma regla que select_real_rirs.py v1) ---
    sys.path.insert(0, str(ROOT))
    import importlib.util
    spec = importlib.util.spec_from_file_location("selv1", ROOT / "select_real_rirs.py")
    # No importar el modulo v1 (ejecutaria main); reimplementar make_id aqui
    # es riesgoso: se copia la logica minima para BUT/AIR/MIT/OpenAIR/OpenSLR.
    air_man = {}
    man_path = ROOT / "air-aachen/wav/air_manifest.json"
    if man_path.exists():
        for rec in json.loads(man_path.read_text()):
            air_man[rec["id"]] = rec

    def make_id(rec):
        src = rec["source"]
        stem = Path(rec["file"]).stem
        room = (rec["room"] or "room").lower().replace("vut_fit_", "").replace(
            "hotel_skalskydvur_", "hotel-").replace("_", "-")
        if src == "but-reverbdb":
            parts = Path(rec["file"]).parts
            spk = next((p for p in parts if p.startswith("SpkID")), "")
            spk = spk.split("_")[0].lower().replace("spkid", "spk")
            mic = next((p for p in parts if p.startswith("MicID")), "")
            mic = mic.lower().replace("micid", "mic")
            pos = parts[parts.index("RIR") - 1] if "RIR" in parts else ""
            ver = stem.rsplit(".v", 1)[-1] if ".v" in stem else "00"
            suffix = f"-v{ver}" if ver != "00" else ""
            return f"but-{room}-{spk}-{mic}-pos{pos}{suffix}"
        if src == "air-aachen":
            man = air_man.get(stem, {})
            d = man.get("distance_m")
            ds = f"{d:g}m" if d is not None else stem
            head = "-head" if man.get("head") else ""
            return f"air-{room}-{ds}{head}"
        if src == "mit-ir-survey":
            return f"mit-{room}"
        if src == "openair":
            rest = stem.lower()
            for tok in (rec["room"].lower(), "1st-baptist-nashville"):
                rest = rest.replace(tok, "")
            rest = rest.strip("_-").replace("_", "-")
            return f"openair-{room}" + (f"-{rest}" if rest else "")
        return f"{src}-{room}"

    flat = []
    for rec in selected:
        flat.append({
            "id": make_id(rec),
            "file": rec["file"],
            "source": rec["source"],
            "room": rec["room"],
            "license": rec["license"],
            "rt60_t20_s": rec["rt60_t20_s"],
            "tilt_rms_db": rec["tilt_rms_db"],
            "esse_dist": rec["esse_dist"],
            "default": rec["file"] == default["file"],
        })
    assert len({f["id"] for f in flat}) == len(flat), \
        f"IDs duplicados: {[f['id'] for f in flat]}"
    out = WT / "tools/rir/real_rirs_v2_select.json"
    out_list = WT / "tools/rir/real_rirs_v2_select_list.json"
    sel_doc = {
        "generated_by": "select_rir_v2.py (AGL-CORE)",
        "criterion": "RT60 medido [0.2, 0.8] s; ESS/sweep; licencias limpias; "
                     "sin catedrales/cuevas/gargantas/gigantes; prioridad sala Esse 4x7 m",
        "bands": [list(b) for b in BANDS],
        "per_band": PER_BAND,
        "default_rt60_target_s": DESIGN_RT60,
        "excluded": excluded,
        "candidates_after_hard_filters": len(cands),
        "rooms": flat,
        "default_id": next(f["id"] for f in flat if f["default"]),
    }
    out.write_text(json.dumps(sel_doc, indent=2, ensure_ascii=False))
    out_list.write_text(json.dumps(flat, indent=2, ensure_ascii=False))
    print(f"Seleccion: {len(flat)} salas, fuentes: {sorted(srcs)}")
    for f in flat:
        mark = " [DEFAULT]" if f["default"] else ""
        print(f"  {f['id']:55s} RT60={f['rt60_t20_s']:.3f}s tilt={f['tilt_rms_db']:.2f}dB "
              f"esse_dist={f['esse_dist']} {f['source']}{mark}")
    print(f"Escrito: {out} y {out_list}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
