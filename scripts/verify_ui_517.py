#!/usr/bin/env python3
"""
verify_ui_517.py — Verificación estática de la UI IVANNA 517 (AGL-CORE).

Reglas que verifica (cada una es una aserción; el script sale 0 solo si
TODAS pasan; si algo falla, se arregla el código o el script, nunca el
resultado a mano):

  A1  0 `fontSize =` fuera del tema: en el paquete magistral517 solo
      Theme517.kt puede declarar tamaños de texto.
  A2  0 `TextMuted` fuera del tema: el gris viejo (0xFF57708F) está
      prohibido en la 517 (su contraste falla 4.5:1, ver A3).
  A3  Contraste WCAG >= 4.5:1 en todos los pares texto/fondo del tema 517.
      Además comprueba que el TextMuted viejo SÍ falla (la prohibición
      tiene fundamento medido, no es gusto).
  A4  Sin pantallas huérfanas: cada ruta de IvannaRoute está montada en el
      NavHost de MainActivity o es destino de navegación de la 517, y cada
      destino al que navega la 517 existe como ruta montada.
  A5  Sin duplicados de spec: cada spec de FusedControlSpecs se define una
      sola vez; el registro 517 no repite ids dentro de una pestaña; los
      únicos ids compartidos entre CONTROLES y FUSIÓN son los del conjunto
      documentado sharedBetweenTabs (mismo estado, dos vistas).
  A6  Sin "Conéctate" / "Anclate" en ningún texto de la 517.
  A7  Sin Slider de Material3 directo en la 517: solo el wrapper SAFMUS
      (alias SafmusSlider) o IvannaSlider517.
  A8  Sintaxis Kotlin coherente en los archivos 517: llaves/paréntesis/
      corchetes balanceados (ignorando strings y comentarios).
  A9  Motion 517 con los valores M3E documentados (muelles expresivos
      0.6/800 y 0.8/380; efectos amortiguados 1.0).
  A10 (informe, no aserción) Deuda legacy: cuántos `fontSize =` y
      `TextMuted` quedan en el resto de ui/ (código viejo, fuera del
      alcance de este frente; se reporta, no se esconde).

Uso: python3 scripts/verify_ui_517.py   (desde la raíz del repo)
"""
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UI = ROOT / "app/src/main/java/com/ivanna/omega/ui"
P517 = UI / "magistral517"
MAIN = ROOT / "app/src/main/java/com/ivanna/omega/MainActivity.kt"
THEME_OLD = UI / "theme/IvannaTheme.kt"
SPECS = UI / "FusedControlSpecs.kt"
REGISTRY = P517 / "ControlRegistry517.kt"
ROUTES = UI / "IvannaRoute.kt"

failures = []
passes = []


def check(name, ok, detail=""):
    (passes if ok else failures).append(name)
    print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f" — {detail}" if detail else ""))


def read(p):
    return Path(p).read_text(encoding="utf-8")


def clean_lines(src):
    """Devuelve las líneas del fuente con strings y comentarios en blanco,
    conservando el número de línea (para que A1/A2/A6/A7 no cazen menciones
    en comentarios o en literales)."""
    lines = src.splitlines()
    out = []
    in_block = False
    for line in lines:
        buf = []
        i, n = 0, len(line)
        while i < n:
            if in_block:
                j = line.find("*/", i)
                if j == -1:
                    i = n
                else:
                    in_block = False
                    i = j + 2
                continue
            if line.startswith("//", i):
                break
            if line.startswith("/*", i):
                in_block = True
                i += 2
                continue
            if line[i] == '"':
                if line.startswith('"""', i):
                    j = line.find('"""', i + 3)
                    i = n if j == -1 else j + 3
                else:
                    i += 1
                    while i < n and line[i] != '"':
                        i += 2 if line[i] == "\\" else 1
                    i += 1
                buf.append('""')
                continue
            buf.append(line[i])
            i += 1
        out.append("".join(buf))
    return out


def strip_strings_comments(src):
    """Quita strings y comentarios para el balanceo de A8 (aproximación)."""
    out = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j == -1 else j
        elif src.startswith("/*", i):
            j = src.find("*/", i)
            i = n if j == -1 else j + 2
        elif c == '"':
            # string normal o triple-quoted
            if src.startswith('"""', i):
                j = src.find('"""', i + 3)
                i = n if j == -1 else j + 3
            else:
                i += 1
                while i < n and src[i] != '"':
                    i += 2 if src[i] == "\\" else 1
                i += 1
        elif c == "'":
            i += 1
            while i < n and src[i] != "'":
                i += 2 if src[i] == "\\" else 1
            i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


# ── A1: 0 fontSize fuera del tema ──────────────────────────────────────────
files517 = sorted(P517.glob("*.kt"))
bad_fontsize = []
for f in files517:
    if f.name == "Theme517.kt":
        continue
    for ln, line in enumerate(clean_lines(read(f)), 1):
        if "fontSize" in line:
            bad_fontsize.append(f"{f.name}:{ln}")
check("A1 fontSize solo en Theme517.kt", not bad_fontsize,
      f"{len(files517)} archivos 517; violaciones: {bad_fontsize or 'ninguna'}")

# ── A2: 0 TextMuted (viejo) en la 517 ──────────────────────────────────────
bad_muted = []
for f in files517:
    for ln, line in enumerate(clean_lines(read(f)), 1):
        if re.search(r"\bTextMuted\b(?!517)", line):
            bad_muted.append(f"{f.name}:{ln}")
check("A2 sin TextMuted viejo en la 517", not bad_muted,
      f"violaciones: {bad_muted or 'ninguna'}")

# ── A3: contraste >= 4.5:1 ────────────────────────────────────────────────
def parse_color_vals(src):
    vals = {}
    for m in re.finditer(r"val\s+(\w+)\s*=\s*Color\(0xFF([0-9A-Fa-f]{6})\)", src):
        vals[m.group(1)] = m.group(2)
    return vals


colors = parse_color_vals(read(THEME_OLD))
colors.update(parse_color_vals(read(P517 / "Theme517.kt")))
# Colores definidos con otra forma en Theme517.kt
for m in re.finditer(r"val\s+(TextMuted517|TextFaint517|SurfaceInset517)\s*=\s*Color\(0xFF([0-9A-Fa-f]{6})\)",
                     read(P517 / "Theme517.kt")):
    colors[m.group(1)] = m.group(2)

TEXTS = ["TextPrimary", "TextSecondary", "TextMuted517", "TextFaint517",
         "AuroraCyan", "MagistralGold", "MagistralGoldHi", "NeonMagenta",
         "CoralWarn", "PhosphorGreen", "AmberSignal"]
BGS = {"MagistralVoid": "020208", "ObsidianSoft": "0A101C",
       "ObsidianRaised": "101B2C", "MagistralPanel": "0A0F1F",
       "MagistralPanel2": "0D1428", "SurfaceInset517": colors.get("SurfaceInset517", "070C14")}


def luminance(hexv):
    def ch(i):
        c = int(hexv[i:i + 2], 16) / 255
        return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4
    r, g, b = ch(0), ch(2), ch(4)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def contrast(a, b):
    la, lb = luminance(a), luminance(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)


worst = []
missing = [t for t in TEXTS if t not in colors]
for t in TEXTS:
    if t not in colors:
        continue
    for bg_name, bg in BGS.items():
        r = contrast(colors[t], bg)
        worst.append((r, t, bg_name))
        if r < 4.5:
            check(f"A3 contraste {t} sobre {bg_name}", False, f"{r:.2f}:1 < 4.5:1")
worst.sort()
check("A3 contraste >= 4.5:1 (todos los pares texto/fondo 517)",
      not missing and all(r >= 4.5 for r, _, _ in worst),
      f"peor par: {worst[0][1]} sobre {worst[0][2]} = {worst[0][0]:.2f}:1; "
      f"colores sin resolver: {missing or 'ninguno'}")

# El TextMuted viejo DEBE fallar: si no fallara, la prohibición no tendría base.
old_muted = colors.get("TextMuted", "57708F")
old_worst = min(contrast(old_muted, bg) for bg in BGS.values())
check("A3b TextMuted viejo falla 4.5:1 (base medida de la prohibición)",
      old_worst < 4.5, f"peor contraste del gris viejo: {old_worst:.2f}:1")

# ── A4: sin pantallas huérfanas ────────────────────────────────────────────
route_consts = dict(re.findall(
    r"const val (\w+)\s*=\s*\"([^\"]+)\"", read(ROUTES)))
main_src = read(MAIN)
mounted = set(re.findall(r'composable\("([^"]+)"', main_src))
for name, val in route_consts.items():
    if re.search(rf"composable\(IvannaRoute\.{name}\b", main_src):
        mounted.add(val)
# Destinos a los que navega la 517 (onOpenOuter / outerNav.navigate / tabs).
nav517_src = "".join(read(f) for f in files517)
targets = set(re.findall(r'onOpenOuter\(IvannaRoute\.(\w+)', nav517_src))
targets |= set(re.findall(r'outerNav\.navigate\(IvannaRoute\.(\w+)', nav517_src))
targets |= set(re.findall(r'onOpenOuter\("([^"]+)"', nav517_src))
targets |= set(re.findall(r'outerNav\.navigate\("([^"]+)"', nav517_src))
target_routes = set()
for t in targets:
    target_routes.add(route_consts.get(t, t))
# Rutas legacy documentadas en IvannaRoute.kt (const sin pantalla, a
# propósito): no son huérfanas, son historia documentada.
LEGACY_ROUTES = {"tidal"}
unmounted = {v for v in route_consts.values() if v not in mounted} - LEGACY_ROUTES
check("A4a cada ruta IvannaRoute está montada en MainActivity",
      not unmounted, f"sin montar: {sorted(unmounted) or 'ninguna'}")
unknown_targets = {t for t in target_routes if t not in mounted}
check("A4b cada destino de la 517 existe como ruta montada",
      not unknown_targets, f"destinos desconocidos: {sorted(unknown_targets) or 'ninguno'}")
tab_routes = re.findall(r'NavTab517\("([^"]+)"', nav517_src)
tab_destinations = len(re.findall(r"composable\(TABS517\[\d+\]\.route\)", nav517_src))
check("A4c 5 tabs 517, rutas únicas y con composable",
      len(tab_routes) == 5 and len(set(tab_routes)) == 5 and tab_destinations == 5,
      f"tabs: {tab_routes}; destinos: {tab_destinations}")

# ── A5: sin duplicados de spec ─────────────────────────────────────────────
spec_defs = re.findall(r"val\s+(\w+)\s*=\s*SpecInfo\(", read(SPECS))
dup_defs = {s for s in spec_defs if spec_defs.count(s) > 1}
check("A5a cada spec se define una sola vez en FusedControlSpecs",
      not dup_defs, f"{len(spec_defs)} specs; duplicadas: {sorted(dup_defs) or 'ninguna'}")

reg_src = read(REGISTRY)


# Extracción robusta: todos los listOf("...") dentro de cada lista de secciones.
def ids_in_list(list_name):
    """Todos los ids de spec de una lista de secciones del registro: solo
    los bloques listOf("id", "id", ...) con tokens alfanuméricos (los ids
    de sección como "salida-volumen" llevan guion y no entran)."""
    start = reg_src.find(list_name)
    if start == -1:
        return []
    # La lista termina donde empieza la siguiente declaración de nivel superior.
    nxt = reg_src.find("\n    val ", start + len(list_name))
    nxt2 = reg_src.find("\n    /**", start + len(list_name))
    end = min(x for x in (nxt, nxt2, len(reg_src)) if x != -1)
    ids = []
    for m in re.finditer(
            r'listOf\(\s*((?:"[a-zA-Z0-9]+",?\s*)+)\)', reg_src[start:end]):
        ids += re.findall(r'"([a-zA-Z0-9]+)"', m.group(1))
    return ids


ctrl_ids = ids_in_list("controlesSections")
fus_ids = ids_in_list("fusionSections")
check("A5b sin ids repetidos dentro de CONTROLES",
      len(ctrl_ids) == len(set(ctrl_ids)),
      f"{len(ctrl_ids)} ids, {len(set(ctrl_ids))} únicos")
check("A5c sin ids repetidos dentro de FUSIÓN",
      len(fus_ids) == len(set(fus_ids)),
      f"{len(fus_ids)} ids, {len(set(fus_ids))} únicos")
missing_specs = [i for i in set(ctrl_ids + fus_ids) if i not in spec_defs]
check("A5d cada id del registro existe en FusedControlSpecs",
      not missing_specs, f"inexistentes: {missing_specs or 'ninguno'}")
shared_doc = set(re.findall(r'"([a-zA-Z0-9]+)"',
                            re.search(r"sharedBetweenTabs.*?= setOf\((.*?)\)",
                                      reg_src, re.S).group(1)))
intersection = set(ctrl_ids) & set(fus_ids)
check("A5e compartidos CONTROLES∩FUSIÓN == sharedBetweenTabs documentado",
      intersection == shared_doc,
      f"intersección: {sorted(intersection)}; documentados: {sorted(shared_doc)}")

# ── A6: sin "Conéctate" / "Anclate" ────────────────────────────────────────
bad_words = []
for f in files517 + [UI / "IvannaNavigation.kt"]:
    for ln, line in enumerate(clean_lines(read(f)), 1):
        if re.search(r"Con[eé]ctate|Anclate|Ancl[áa]te", line, re.I):
            bad_words.append(f"{f.name}:{ln}")
check("A6 sin Conéctate/Anclate en la 517", not bad_words,
      f"hallazgos: {bad_words or 'ninguno'}")

# ── A7: solo wrapper SAFMUS para sliders ───────────────────────────────────
bad_slider = []
safmus_uses = 0
for f in files517:
    for ln, line in enumerate(clean_lines(read(f)), 1):
        if "androidx.compose.material3.Slider" in line and "import" in line:
            bad_slider.append(f"{f.name}:{ln} import M3 Slider")
        if re.search(r"(?<![A-Za-z])Slider\(", line):
            bad_slider.append(f"{f.name}:{ln} Slider directo")
        safmus_uses += len(re.findall(r"SafmusSlider\(", line))
check("A7 sliders solo vía wrapper SAFMUS",
      not bad_slider and safmus_uses >= 1,
      f"usos SafmusSlider: {safmus_uses}; directos: {bad_slider or 'ninguno'}")

# ── A8: balanceo de sintaxis Kotlin ────────────────────────────────────────
unbalanced = []
for f in files517:
    clean = strip_strings_comments(read(f))
    stack = []
    pairs = {"{": "}", "(": ")", "[": "]"}
    ok = True
    for ch in clean:
        if ch in pairs:
            stack.append(pairs[ch])
        elif ch in "})]":
            if not stack or stack.pop() != ch:
                ok = False
                break
    if not ok or stack:
        unbalanced.append(f.name)
check("A8 llaves/paréntesis/corchetes balanceados en archivos 517",
      not unbalanced, f"desbalanceados: {unbalanced or 'ninguno'}")

# ── A9: motion M3E documentada ─────────────────────────────────────────────
motion_src = read(P517 / "Motion517.kt")
check("A9a muelle expresivo rápido 0.6/800 presente",
      "0.6f" in motion_src and "800f" in motion_src)
check("A9b muelle expresivo por defecto 0.8/380 presente",
      "0.8f" in motion_src and "380f" in motion_src)
check("A9c efectos amortiguados damping 1.0 presente",
      "dampingRatio = 1.0f" in motion_src)
check("A9d sin tween como spec espacial principal",
      "tween" in motion_src and motion_src.count("spring(") >= 6,
      f"specs spring: {motion_src.count('spring(')}")

# ── A10: deuda legacy (informe) ────────────────────────────────────────────
legacy_fontsize = 0
legacy_muted = 0
for f in UI.rglob("*.kt"):
    if "magistral517" in f.parts:
        continue
    src = read(f)
    legacy_fontsize += len(re.findall(r"fontSize\s*=", src))
    legacy_muted += len(re.findall(r"\bTextMuted\b(?!517)", src))
print(f"[INFO] A10 deuda legacy fuera de la 517: {legacy_fontsize} fontSize=, "
      f"{legacy_muted} TextMuted (código viejo; no es alcance de este frente)")

print()
print(f"RESULTADO: {len(passes)} PASS, {len(failures)} FAIL")
if failures:
    print("FALLOS: " + ", ".join(failures))
    sys.exit(1)
print("TODO EN VERDE — UI 517 verificada.")
