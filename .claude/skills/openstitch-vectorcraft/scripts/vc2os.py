#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Image -> VectorCraft (tracé vectoriel) -> OpenStitch (.osp, .dst, rendu, mesures).

  vc2os.py teintes IMAGE [--n 14] [--at x,y ...]      propose une palette / lit la couleur de points
  vc2os.py broder  IMAGE --width-mm 120 --palette "#..,#.." --out DOSSIER [options]

Relancer `broder` avec --reuse après une retouche dans VectorCraft : tout fichier .vectorcraft plus
récent que son SVG est réexporté, rien n'est retracé. Dépendances : numpy, Pillow.
"""
import argparse
import json
import math
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

SVG_NS = "http://www.w3.org/2000/svg"
DRAWN = ("path", "circle", "ellipse", "rect", "polygon", "polyline", "line")
# L'import SVG d'OpenStitch refuse les balises préfixées (<ns0:svg>) : garder l'espace par défaut.
ET.register_namespace("", SVG_NS)
ET.register_namespace("xlink", "http://www.w3.org/1999/xlink")

MAX_PX_MM = 12.0  # au-delà, les détails sont plus fins que le fil (0,4 mm)
HOLE = "#ff00ff"   # couleur sentinelle : « rien à tracer ici »
MAX_SIDE = 1500   # au-delà, VectorCraft prévient qu'il ralentit


# --- outils ---------------------------------------------------------------------------------------

def find(env, name, guesses):
    for c in [os.environ.get(env), shutil.which(name), *guesses]:
        if c and Path(c).is_file():
            return str(c)
    sys.exit(f"{name} introuvable : indiquer son chemin dans la variable {env}")


def tools():
    repo = Path(__file__).resolve().parents[4]
    vc = find("VECTORCRAFT_CLI", "vectorcraft-cli", [
        r"C:\Program Files\ArtCraft\VectorCraft\vectorcraft-cli.exe",
        "/Applications/VectorCraft.app/Contents/MacOS/vectorcraft-cli"])
    osc = find("OPENSTITCH_CLI", "openstitch-cli", [
        repo / "build/msvc/apps/cli/Release/openstitch-cli.exe",
        Path.home() / ".local/bin/openstitch-cli"])
    return vc, osc


def run(*args, ok=(0,)):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode not in ok:
        raise RuntimeError(f"code {r.returncode} : {' '.join(map(str, args[:4]))}\n{(r.stdout + r.stderr)[-1500:]}")
    return r.stdout


def as_json(text):
    return json.loads(text[text.index("{"):])


def rgb(h):
    h = h.strip().lstrip("#")
    return [int(h[i:i + 2], 16) for i in (0, 2, 4)]


def lab(c):
    c = np.asarray(c, float) / 255
    c = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    m = np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]])
    x = c @ m.T / [.95047, 1, 1.08883]
    f = np.where(x > .008856, np.cbrt(x), 7.787 * x + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def opaque(path):
    """Transparence posée sur du blanc : sinon elle devient noire et se brode."""
    im = Image.open(path)
    if "A" in im.getbands() or "transparency" in im.info:
        im = im.convert("RGBA")
        base = Image.new("RGBA", im.size, "white")
        base.alpha_composite(im)
        im = base
    return im.convert("RGB")


# --- palette --------------------------------------------------------------------------------------

def propose(path, n):
    """Fusion des teintes les plus proches, pondérée par la racine de l'aire (déterministe)."""
    im = opaque(path)
    im.thumbnail((500, 500), Image.BOX)
    a = np.asarray(im).reshape(-1, 3)
    _, inv, cnt = np.unique((a // 24).astype(int) @ [10000, 100, 1], return_inverse=True, return_counts=True)
    c = np.stack([np.bincount(inv.ravel(), a[:, i]) / cnt for i in range(3)], 1)
    keep = cnt >= max(3, .0006 * len(a))
    c, w = c[keep], cnt[keep].astype(float)
    while len(c) > n:
        L, s = lab(c), np.sqrt(w)
        cost = ((L[:, None] - L[None]) ** 2).sum(-1) * (s[:, None] * s[None]) / (s[:, None] + s[None])
        np.fill_diagonal(cost, np.inf)
        i, j = np.unravel_index(cost.argmin(), cost.shape)
        c[i] = (c[i] * w[i] + c[j] * w[j]) / (w[i] + w[j])
        w[i] += w[j]
        c, w = np.delete(c, j, 0), np.delete(w, j)
    order = np.argsort(-w)
    return [("#%02x%02x%02x" % tuple(int(round(v)) for v in c[k]), round(100 * w[k] / w.sum(), 1)) for k in order]


def cmd_teintes(o):
    im = opaque(o.image)
    print(f"image {im.width} x {im.height} px")
    for p in o.at:
        x, y = (int(v) for v in p.split(","))
        box = np.asarray(im.crop((x - 4, y - 4, x + 5, y + 5))).reshape(-1, 3)
        print(f"{x},{y} -> #%02x%02x%02x" % tuple(int(v) for v in np.median(box, 0)))
    if not o.at:
        for c, share in propose(o.image, o.n):
            print(f"{c}  {share} %")


# --- préparation de l'image -----------------------------------------------------------------------

def prepare(o):
    """Image de travail : résolution utile au fil, puis lissage (médian) qui efface grain et dents."""
    im = opaque(o.image)
    k = min(1.0, MAX_PX_MM * o.width_mm / im.width, MAX_SIDE / max(im.size))
    if k < 1:
        im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    px = im.width / o.width_mm
    if o.smooth_mm > 0:
        size = min(9, max(3, int(o.smooth_mm * px) | 1))
        for _ in range(2):
            im = im.filter(ImageFilter.MedianFilter(size))
    return im, px


def spread(mask, seeds):
    """Pixels de `mask` reliés à `seeds` (propagation par lignes puis colonnes entières)."""
    def rows(m, s):
        pad = np.zeros((len(m), 1), bool)
        m, s = np.hstack([m, pad]), np.hstack([s, pad])
        ids = np.cumsum(~m).reshape(m.shape)
        return (m & (np.bincount(ids[m], s[m], ids.max() + 1) > 0)[ids])[:, :-1]
    seeds, n = seeds & mask, -1
    while seeds.sum() != n:
        n = seeds.sum()
        seeds = rows(mask.T, rows(mask, seeds).T).T
    return seeds


def grow(m, n):
    for _ in range(n):
        g = m.copy()
        g[1:] |= m[:-1]; g[:-1] |= m[1:]; g[:, 1:] |= m[:, :-1]; g[:, :-1] |= m[:, 1:]
        m = g
    return m


def fill(f, empty, barrier=None):
    """Chaque pixel vide prend la couleur d'un voisin déjà rempli (jamais celle de `barrier`)."""
    while empty.any():
        left = empty.copy()
        shut = empty if barrier is None else empty | barrier
        for ax, d in ((0, 1), (0, -1), (1, 1), (1, -1)):
            take = left & ~np.roll(shut, d, ax)
            f[take] = np.roll(f, d, ax)[take]
            left &= ~take
        if left.sum() == empty.sum():
            return
        empty = left


def drop_background(o, a):
    """Remplace le fond par HOLE. Par défaut seul le fond relié au bord part : un blanc du motif reste."""
    if not o.background:
        return a
    m = np.linalg.norm(lab(a) - lab(np.array(rgb(o.background))), axis=-1) < o.background_tol
    if not o.background_everywhere:
        edge = np.zeros(m.shape, bool)
        edge[[0, -1]] = True; edge[:, [0, -1]] = True
        m = spread(m, edge)
    a = a.copy()
    m = grow(m, 2)  # 2 px : emporte le bord anticrénelé
    if o.edge_mm > 0:
        n = max(1, round(o.edge_mm * a.shape[1] / o.width_mm))
        fill(a, grow(m, n) & ~m, m)
    a[m] = rgb(HOLE)
    return a


def split_details(o):
    """Peinture : ne garde que ce qui tranche sur son entourage ; le reste (HOLE) ira au fondu."""
    im, px = prepare(o)
    a = np.asarray(im)
    around = np.asarray(im.filter(ImageFilter.GaussianBlur(o.detail_mm * px)))
    keep = np.linalg.norm(lab(a) - lab(around), axis=-1) > o.detail_tol
    if o.detail_box:
        inside = np.zeros(keep.shape, bool)
        k = im.width / Image.open(o.image).width
        for b in o.detail_box:
            x0, y0, x1, y1 = (int(float(v) * k) for v in b.split(","))
            inside[y0:y1, x0:x1] = True
        keep &= inside
    # Bouche les trous et retire la poussière : un masque haché donnerait des miettes à coudre.
    m = Image.fromarray(np.where(keep, 255, 0).astype(np.uint8))
    size = max(3, int(.5 * px) | 1)
    m = m.filter(ImageFilter.MaxFilter(size)).filter(ImageFilter.MinFilter(size)).filter(ImageFilter.MedianFilter(size))
    f = a.copy()
    f[np.asarray(m) < 128] = rgb(HOLE)
    return Image.fromarray(f), px


def split_lines(o):
    """Dessin au trait : (aplats dont les traits sont rebouchés, traits noirs sur blanc)."""
    keep, o.smooth_mm = o.smooth_mm, 0  # le médian effacerait les traits
    im, px = prepare(o)
    o.smooth_mm = keep
    a = np.asarray(im)
    mask = np.linalg.norm(lab(a) - lab(np.array(rgb(o.line_color))), axis=-1) < o.line_tol
    lines = Image.fromarray(np.where(mask, 0, 255).astype(np.uint8)).convert("RGB")
    # Sous le cœur d'un gros trait, pas d'aplat : le satin y ferait 4 à 8 épaisseurs. Reste .5 mm de recouvrement.
    core = ~grow(~mask, max(1, round(.5 * px)))
    f = drop_background(o, a).copy()
    mask = grow(mask, 2)  # le bord anticrénelé part avec le trait
    fill(f, mask)
    f[core] = rgb(HOLE)
    return Image.fromarray(f), lines, px


# --- VectorCraft ----------------------------------------------------------------------------------

def trace(vc, png, base, steps):
    """Trace et enregistre base.svg (pour OpenStitch) + base.vectorcraft (à retoucher à la main)."""
    cmds = Path(f"{base}.steps.json")
    cmds.write_text(json.dumps(steps), encoding="utf-8")
    # Le .vectorcraft d'abord : --reuse compare les dates des deux fichiers.
    out = run(vc, "run", "--in", png, "--commands", cmds, "--export", f"{base}.vectorcraft", "--export", f"{base}.svg")
    cmds.unlink()
    for line in out.splitlines():
        if '"imageTrace.makeAndExpand"' in line:
            r = json.loads(line)["result"]
            print(f"VectorCraft {Path(base).name} : {r['paths']} formes, {r['anchors']} ancres, {r['colors']} couleurs", *r["warnings"])
    return f"{base}.svg"


def trace_fills(o, vc, im, px):
    png = o.out / "aplats.png"
    im.save(png)
    p = {"mode": "color", "palette": "documentLibrary", "library": "document", "colorGroup": "Fils",
         "colors": max(2, len(o.colors)), "paths": 50, "corners": 50, "noise": max(1, round(o.noise_mm2 * px * px)),
         # « abutting » ajoute des traits de jointure entre couleurs, qu'OpenStitch coudrait.
         "method": "overlapping", "fills": True, "strokes": False}
    colors = o.colors
    if (np.asarray(im) == rgb(HOLE)).all(-1).any():
        colors = o.colors + [HOLE]
        p.update(colors=len(colors), ignoreWhite=True, ignoreColor=HOLE, ignoreBackground=False)
    return trace(vc, png, o.out / "aplats", [
        {"command": "swatch.newGroup", "params": {"name": "Fils", "colors": colors}},
        {"command": "select.all", "params": {}},
        {"command": "imageTrace.makeAndExpand", "params": {"params": p}}])


def trace_lines(o, vc, im, px):
    png = o.out / "traits.png"
    im.save(png)
    return trace(vc, png, o.out / "traits", [
        {"command": "select.all", "params": {}},
        {"command": "imageTrace.makeAndExpand", "params": {"params": {
            "mode": "blackAndWhite", "threshold": 128, "ignoreWhite": True, "fills": True, "strokes": True,
            "strokeWidth": max(1, round(o.stroke_mm * px)), "noise": max(1, round(o.line_noise_mm2 * px * px)),
            "paths": 40, "corners": 40}}}])


def refresh(vc, base):
    """Retouche manuelle : réexporte le SVG si le .vectorcraft est plus récent."""
    src, svg = Path(f"{base}.vectorcraft"), Path(f"{base}.svg")
    if src.exists() and (not svg.exists() or src.stat().st_mtime > svg.stat().st_mtime + 2):
        run(vc, "convert", src, svg)
        print(f"retouche reprise : {src.name}")
    if not svg.exists():
        sys.exit(f"{svg} absent : lancer d'abord sans --reuse")
    return str(svg)


def take_gradients(vc, o):
    """Sort les formes en dégradé de --over : l'import SVG n'en garde que la couleur moyenne.

    Rend (SVG sans elles, image du dessin, [(SVG de la forme, couleurs, angle des rangées)]).
    """
    tree = ET.parse(o.over)
    ids = {e.get("id"): e for e in tree.iter() if e.tag.split("}")[-1] in ("linearGradient", "radialGradient")}
    found = []
    for parent in list(tree.getroot().iter()):
        for e in list(parent):
            m = re.match(r"url\(#(.+?)\)", e.get("fill") or "")
            if m and m[1] in ids:
                parent.remove(e)
                found.append((e, ids[m[1]]))
    if not found:
        return str(o.over), None, []
    png, rest, out = o.out / "degrades.png", o.out / "dessus_plat.svg", []
    tree.write(rest, encoding="utf-8", xml_declaration=True)
    # Couleurs lues sans les formes posées dessus : sinon le fondu les imite et fait des franges autour.
    only = ET.parse(o.over)
    for parent in list(only.getroot().iter()):
        for e in list(parent):
            if e.tag.split("}")[-1] in DRAWN and not (e.get("fill") or "").startswith("url("):
                parent.remove(e)
    only.write(o.out / "degrades.svg", encoding="utf-8", xml_declaration=True)
    run(vc, "convert", o.out / "degrades.svg", png)
    for i, (e, g) in enumerate(found):
        colors = [st.get("stop-color") for st in g if st.get("stop-color")]
        x1, y1, x2, y2 = (float(g.get(k, d)) for k, d in (("x1", 0), ("y1", 0), ("x2", 1), ("y2", 0)))
        # Rangées perpendiculaires au dégradé : chaque rangée garde un seul fil, presque sans coupe.
        angle = 90 - math.degrees(math.atan2(y2 - y1, x2 - x1)) if g.tag.endswith("linearGradient") else 0
        root = ET.Element(f"{{{SVG_NS}}}svg", {"viewBox": tree.getroot().get("viewBox")})
        e.set("fill", colors[0])
        root.append(e)
        path = o.out / f"degrade_{i + 1}.svg"
        ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=True)
        out.append((path, list(dict.fromkeys(colors)), round(angle % 180, 1)))
    return str(rest), png, out


def sew_gradients(osc, osp, base, w, png, shapes, source):
    """Chaque dégradé devient un fondu dont les parts sont lues dans l'image du dessin."""
    apply(osc, osp, [{"op": "set_source_image", "path": str(png.resolve()), "mm_per_px": w / Image.open(png).width}])
    for svg, colors, angle in shapes:
        before = {e["id"] for e in objects(osc, osp)}
        apply(osc, osp, [{**base, "file": str(svg), "layers": "stack", "stitch_type": "tatami", "name": "Degrade"}])
        for e in objects(osc, osp):
            if e["id"] not in before:
                apply(osc, osp, [{"op": "image_blend", "object": e["id"], "colors": colors, "angle": angle, "max_mix": 2}])
        print(f"dégradé cousu en fondu : {', '.join(colors)}, rangées à {angle}°")
    apply(osc, osp, [source])


def split_svg(svg, color=None, base=None):
    """Lignes ouvertes (à coudre en point droit) et formes pleines, dans deux fichiers ; None si vide."""
    out = []
    for want in ("lignes", "pleins"):
        tree = ET.parse(svg)
        n = 0
        for parent in list(tree.getroot().iter()):
            for e in list(parent):
                if e.tag.split("}")[-1] not in DRAWN:
                    continue
                line = e.get("stroke") not in (None, "none")
                if line != (want == "lignes"):
                    parent.remove(e)
                else:
                    if color:
                        e.set("stroke" if line else "fill", color)
                    n += 1
        path = f"{base or svg[:-4]}_{want}.svg"
        tree.write(path, encoding="utf-8", xml_declaration=True)
        out.append(path if n else None)
    return out


# --- OpenStitch -----------------------------------------------------------------------------------

def apply(osc, osp, ops):
    lot = Path(f"{osp}.lot.json")
    lot.write_text(json.dumps({"schema": "openstitch.batch/1", "operations": ops}), encoding="utf-8")
    try:
        return as_json(run(osc, "project", "apply", osp, lot, "-o", osp, "--json"))
    finally:
        lot.unlink()


def objects(osc, osp):
    return as_json(run(osc, "project", "inspect", osp, "--json"))["embroidery_objects"]


def try_satin(osc, osp, oid, accept):
    """Essaie le satin sur une copie ; ne la garde que si `accept(résultat)`."""
    tmp = f"{osp}.essai.osp"
    r = subprocess.run([osc, "project", "op", str(osp), "auto_satin", "--arg", f"object={oid}", "--arg", "strategy=best",
                        "--arg", "compact_axis=true", "-o", tmp, "--json"], capture_output=True, text=True, encoding="utf-8", errors="replace")
    good = r.returncode == 0 and accept(as_json(r.stdout)["outcomes"][0]["result"])
    if good:
        shutil.move(tmp, osp)
    Path(tmp).unlink(missing_ok=True)
    return good


def clean_satin(r):
    return (r["satinability"].startswith("Suitable") and r["coverage_ratio"] >= .95 and r["slant_ratio"] <= .15
            and r["pinched_ratio"] <= .1 and r["max_crossing_mm"] <= 7)


def paint_ground(o, osc, osp, base, w, h):
    """Fond peint : une surface dont la part de chaque fil est lue dans l'image.

    Grille partagée (pas `continuous`, qui laisse des jours de tissu) ; 2 fils au plus par point et une
    localité forte : sinon des fils éloignés se mélangent et font des rayures.
    """
    svg = o.out / "fond.svg"
    if not svg.exists():  # remplaçable par un tracé VectorCraft : une forme = une zone de fondu
        svg.write_text(f'<svg xmlns="{SVG_NS}" viewBox="0 0 {w * 10:.0f} {h * 10:.0f}"><rect width="{w * 10:.0f}" '
                       f'height="{h * 10:.0f}" fill="#808080"/></svg>', encoding="utf-8")
    apply(osc, osp, [{**base, "file": str(svg), "layers": "flatten", "stitch_type": "tatami", "name": "Fond"}])
    for e in objects(osc, osp):
        op = {"op": "image_blend", "object": e["id"], "angle": 0, "cell_mm": 3, "min_share": .15, "max_mix": 2, "locality": .5}
        op.update({"colors": o.blend_colors.split(",")} if o.blend_colors else {"threads": o.blend_threads})
        r = apply(osc, osp, [op])["outcomes"][0]["result"]
        print("fondu du fond :", json.dumps({k: v for k, v in r.items() if k in ("colors", "palette", "threads", "layers")}, ensure_ascii=False))


def build(o, osc, fills, lines, solids):
    im = Image.open(o.image)
    w, h = o.width_mm, o.width_mm * im.height / im.width
    osp = o.out / "broderie.osp"
    run(osc, "project", "new", osp, "--width-mm", w + 20, "--height-mm", h + 20, "--margin-mm", 5)
    base = {"op": "import_svg", "clip_to_view": True, "width_mm": w}
    source = {"op": "set_source_image", "path": str(o.image.resolve()), "mm_per_px": w / im.width}
    if o.paint:
        apply(osc, osp, [source])
        paint_ground(o, osc, osp, base, w, h)
    ops = [] if o.paint else [source]
    if fills:
        ops.append({**base, "file": fills, "layers": "flatten", "stitch_type": "auto", "name": "Aplats"})
    if o.over:
        flat, png, shapes = take_gradients(o.vc, o)
        if shapes:
            if ops:
                apply(osc, osp, ops)
                ops = []
            sew_gradients(osc, osp, base, w, png, shapes, source)
        over_lines, over_fills = split_svg(flat, base=o.out / "dessus")
        for f, layers in ((over_fills, "flatten"), (over_lines, "stack")):
            if f:
                ops.append({**base, "file": f, "layers": layers, "stitch_type": "auto", "name": "Dessus"})
    if solids:
        ops.append({**base, "file": solids, "layers": "stack", "stitch_type": "tatami", "name": "Pleins"})
    if lines:
        ops.append({**base, "file": lines, "layers": "stack", "stitch_type": "auto", "name": "Traits"})
    if ops:
        apply(osc, osp, ops)
    objs = objects(osc, osp)
    if lines or o.over:
        runs = [e["id"] for e in objs if e["type"] == "running" and ("Traits" in e["name"] or "Dessus" in e["name"])]
        apply(osc, osp, [{"op": "set_params", "object": i, "params": {"stitch_length_mm": 1.6}} for i in runs])
    # Une petite forme pleine (iris, truffe, bouton) est importée en contour creux ou en trois rangées de tatami.
    todo = [e["id"] for e in objs if ("Aplats" in e["name"] or "Dessus" in e["name"]) and .6 <= (e["region_area_mm2"] or 0) <= 12
            and (e["type"] == "tatami" or e["name"].startswith("Contour"))]
    n = sum(try_satin(osc, osp, i, lambda r: r["coverage_ratio"] >= .9 and r["max_crossing_mm"] <= 7 and r["slant_ratio"] <= .4) for i in todo)
    if todo:
        print(f"petites formes en satin : {n} sur {len(todo)}")
    todo = [e for e in objs if "Pleins" in e["name"]]
    n = sum(try_satin(osc, osp, e["id"], lambda r: r["coverage_ratio"] >= .8) for e in todo)
    if todo:
        print(f"pois en satin : {n} sur {len(todo)}")
    if o.satin:
        todo = []
        for e in objs:
            b = e["geometry_bounds"]
            wide = (e["region_area_mm2"] or 0) / max(.1, math.hypot(b["width_mm"], b["height_mm"]))
            if e["type"] == "tatami" and "Aplats" in e["name"] and .9 <= wide <= 5:
                todo.append(e["id"])
        n = sum(try_satin(osc, osp, i, clean_satin) for i in todo)
        print(f"satins propres gardés : {n} sur {len(todo)} formes étroites")
    if o.blend:
        r = apply(osc, osp, [{"op": "propose_boundary_blends", "apply": True, "min_transition": o.blend}])
        print("fondus entre aplats :", json.dumps(r["outcomes"][0]["result"], ensure_ascii=False)[:400])
    if lines and not o.blend:
        # Réordonner n'aide que les traits ; sur des aplats, cela ajoute des changements de fil.
        apply(osc, osp, [{"op": "set_finishing", "auto_join": True},
                         {"op": "optimize_order", "strategy": "color_then_proximity", "improve": True}])
        # L'optimisation regroupe par fil sans regarder les superpositions : remettre les traits dessus.
        top = [e["id"] for e in objects(osc, osp) if any(k in e["name"] for k in ("Traits", "Pleins", "Dessus"))]
        apply(osc, osp, [{"op": "stack_order", "objects": top, "move": "front"}])
    return osp


def measure(o, osc, osp):
    dst, png = o.out / "broderie.dst", o.out / "rendu.png"
    m = {k: as_json(run(osc, "project", k, osp, "--json", ok=(0, 1, 2))) for k in ("density", "diagnose", "fidelity")}
    run(osc, "project", "export", osp, "-o", dst)
    m["stats"] = as_json(run(osc, "stats", dst, "--json"))
    run(osc, "project", "render", osp, "-o", png, "--px-per-mm", 8, "--fabric", o.fabric)
    (o.out / "mesures.json").write_text(json.dumps(m, ensure_ascii=False, indent=1), encoding="utf-8")
    s, a = m["stats"], m["density"]["area_over_mm2"]
    print(f"{s['stitches']} points, {s['trims']} coupes, {s['color_changes'] + 1} fils, "
          f"{s['width_mm']} x {s['height_mm']} mm, {a['4_layers']:.0f} mm² à 4 épaisseurs ou plus")
    for f in m["diagnose"]["findings"]:
        print(f"  {f['severity']} {f['code']} : {f['message']}")
    # Source et rendu à la même échelle : le rendu a une marge, la source non.
    left, right = opaque(o.image), Image.open(png).convert("RGB")
    height = 1200
    pair = [i.resize((round(i.width * height / i.height), height), Image.LANCZOS) for i in (left, right)]
    sheet = Image.new("RGB", (sum(i.width for i in pair) + 10, height), "white")
    sheet.paste(pair[0], (0, 0))
    sheet.paste(pair[1], (pair[0].width + 10, 0))
    sheet.save(o.out / "comparaison.png")
    print(f"à regarder : {o.out / 'comparaison.png'}")


def cmd_broder(o):
    vc, osc = tools()
    o.vc = vc
    o.out.mkdir(parents=True, exist_ok=True)
    o.colors = [c.strip() for c in (o.palette or "").split(",") if c.strip()]
    lines = solids = None
    if o.reuse:
        fills = refresh(vc, o.out / "aplats") if (o.out / "aplats.vectorcraft").exists() else None
        if (o.out / "traits.vectorcraft").exists():
            lines, solids = split_svg(refresh(vc, o.out / "traits"), o.line_color)
    else:
        if not o.colors and not o.paint and not o.over:
            sys.exit("--palette est obligatoire : choisir les fils en regardant l'image (voir `teintes`)")
        for old in ("aplats", "traits"):
            for ext in ("svg", "vectorcraft"):
                (o.out / f"{old}.{ext}").unlink(missing_ok=True)
        if o.lines:
            flat, ink, px = split_lines(o)
            fills = trace_fills(o, vc, flat, px)
            lines, solids = split_svg(trace_lines(o, vc, ink, px), o.line_color)
        elif o.paint:
            fills = None
            if o.colors:
                im, px = split_details(o)
                fills = trace_fills(o, vc, im, px)
        elif not o.colors:
            fills = None  # tout est dessiné dans --over
        else:
            im, px = prepare(o)
            fills = trace_fills(o, vc, Image.fromarray(drop_background(o, np.asarray(im))), px)
    measure(o, osc, build(o, osc, fills, lines, solids))


def main():
    for s in (sys.stdout, sys.stderr):
        s.reconfigure(encoding="utf-8", errors="replace")
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("teintes")
    t.add_argument("image", type=Path)
    t.add_argument("--n", type=int, default=14)
    t.add_argument("--at", nargs="*", default=[], metavar="x,y")
    b = sub.add_parser("broder")
    b.add_argument("image", type=Path)
    b.add_argument("--width-mm", type=float, required=True, help="largeur brodée de l'image entière")
    b.add_argument("--out", type=Path, required=True)
    b.add_argument("--palette", help="fils, séparés par des virgules")
    b.add_argument("--background", help="couleur du fond à ne pas broder")
    b.add_argument("--background-tol", type=float, default=10, help="écart CIELAB au fond")
    b.add_argument("--edge-mm", type=float, default=0, help="photo : frange floue du fond recolorée comme sa voisine (.4)")
    b.add_argument("--background-everywhere", action="store_true", help="aussi à l'intérieur du motif (tissu visible)")
    b.add_argument("--lines", action="store_true", help="dessin au trait : traits tracés à part, cousus par-dessus")
    b.add_argument("--line-color", default="#1c1b19")
    b.add_argument("--line-tol", type=float, default=30, help="écart CIELAB au trait")
    b.add_argument("--line-noise-mm2", type=float, default=.15, help="points de trait plus petits ignorés")
    b.add_argument("--stroke-mm", type=float, default=.9, help="plus large : forme pleine et non trait")
    b.add_argument("--noise-mm2", type=float, default=4, help="formes plus petites absorbées par leur voisine")
    b.add_argument("--smooth-mm", type=float, default=.75, help="lissage avant tracé (0 : aucun)")
    b.add_argument("--over", type=Path, help="SVG dessiné à la main, cadré comme l'image, cousu par-dessus")
    b.add_argument("--satin", action="store_true", help="essaie le satin sur les formes étroites, ne garde que les propres")
    b.add_argument("--blend", type=float, metavar="MM", help="fond les aplats voisins dont la limite est douce dans l'image sur au moins MM")
    b.add_argument("--paint", action="store_true", help="peinture : fond en fondu lu dans l'image, détails tracés par-dessus")
    b.add_argument("--blend-threads", type=int, default=6, help="--paint : fils du fondu (2 à 8)")
    b.add_argument("--blend-colors", help="--paint : fils du fondu imposés, dans l'ordre de couture")
    b.add_argument("--detail-tol", type=float, default=12, help="--paint : écart CIELAB à l'entourage qui fait un détail")
    b.add_argument("--detail-mm", type=float, default=6, help="--paint : rayon de cet entourage")
    b.add_argument("--detail-box", nargs="*", default=[], metavar="x0,y0,x1,y1", help="--paint : zones (px source) où chercher les détails")
    b.add_argument("--fabric", default="#FFFFFF")
    b.add_argument("--reuse", action="store_true", help="reprend les fichiers retouchés dans VectorCraft")
    o = p.parse_args()
    if not o.image.is_file():
        sys.exit(f"image introuvable : {o.image}")
    try:
        (cmd_teintes if o.cmd == "teintes" else cmd_broder)(o)
    except RuntimeError as e:
        sys.exit(str(e))


if __name__ == "__main__":
    main()
