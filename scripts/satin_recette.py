#!/usr/bin/env python3
"""Recette reproductible des satins OpenStitch (SATIN-RECETTE-01, lot L0).

Quatre commandes, aucune ne modifie un fichier existant sans --force :

  corpus   ecrit le corpus de 22 formes minimales (SVG en mm + manifest.json), genere de
           facon deterministe : le corpus versionne doit etre identique octet pour octet.
  run      pour chaque forme et chaque strategie d'auto-satin reelle, cree un projet vide,
           importe la forme, applique `auto_satin` avec le moteur, puis mesure via
           `project inspect` et `project check` : statut ou refus nomme, points, sauts,
           couverture, debordement et orientation des fils REELLEMENT emis (°/mm, par fil),
           plus les mesures visuelles de `satin_visual_metrics` (trous, cassures, paquets).
           Ecrit results.json (trie, epingle au SHA) et results.csv.
  measure  applique les memes mesures visuelles aux satins de vrais projets .osp, points
           regeneres par le moteur indique. Ecrit satins.json et satins.csv.
  compare  confronte deux results.json (baseline -> candidat) et liste les regressions
           selon des tolerances explicites ; code 3 si au moins une regression.

Les durees sont mesurees a titre indicatif (champ `timing`) et ne sont jamais comparees :
elles dependent de la machine. Une mesure n'est pas une recette textile.
"""
from __future__ import annotations

import argparse
import csv
import io
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import satin_visual_metrics as visual  # noqa: E402

SCHEMA = 'openstitch.satin-recette/1'
CORPUS_SCHEMA = 'openstitch.satin-recette-corpus/1'
MEASURE_SCHEMA = 'openstitch.satin-measure/1'
STRATEGIES = ('skeleton', 'parallel_sweep', 'medial_axis', 'guided_satin', 'directional_satin')
SVG_SIZE_MM = 40.0
SVG_CENTER = (SVG_SIZE_MM / 2.0, SVG_SIZE_MM / 2.0)  # centre de la viewBox du corpus
DEFAULT_CORPUS = Path(__file__).resolve().parents[1] / 'tests/fixtures/satin-recette'

# Tolerances de regression (baseline -> candidat). Volontairement explicites et modestes :
# elles signalent, elles ne jugent pas. A recalibrer avec SATIN-ORIENT-01.
TOLERANCES = {
    'coverage_drop': 0.005,         # part de surface couverte perdue
    'overflow_rise': 0.005,         # part de debordement gagnee
    'p95_deg_per_mm_rise': 1.0,     # degres par mm (absolu)
    'p95_deg_per_mm_ratio': 0.10,   # ... et relatif
    'stitches_ratio': 0.05,         # variation du nombre de points
}
# Idem pour les mesures visuelles (toutes : plus petit = mieux).
VISUAL_TOLERANCES = {
    'gap_mm': 0.05,
    'spill_mm': 0.05,
    'break_ratio': 0.005,
    'density_peak': 0.05,
    'oblique_ratio': 0.03,
}
CRUMB_AREA_MM2 = 1.0                # en dessous, trop petit pour une vraie colonne de satin


# --------------------------------------------------------------------------------------------
# Corpus
# --------------------------------------------------------------------------------------------

def _r(v: float) -> float:
    return round(v + 0.0, 3)


def _band(center: list[tuple[float, float]], half_width) -> list[tuple[float, float]]:
    """Polygone d'une bande le long d'une ligne centrale ; half_width(t) avec t dans [0, 1]."""
    n = len(center)
    left, right = [], []
    for i, (x, y) in enumerate(center):
        a = center[max(i - 1, 0)]
        b = center[min(i + 1, n - 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]
        norm = math.hypot(dx, dy) or 1.0
        nx, ny = -dy / norm, dx / norm
        w = half_width(i / (n - 1) if n > 1 else 0.0)
        left.append((x + nx * w, y + ny * w))
        right.append((x - nx * w, y - ny * w))
    return left + right[::-1]


def _band_bar(center, half_width, i, terminal=False):
    """Barreau bord a bord de la bande `_band(center, half_width)` a la station i : ses deux
    extremites sont exactement des sommets du contour (gauche -> droite)."""
    poly = _band(center, half_width)
    n = len(center)
    return (poly[i], poly[2 * n - 1 - i], terminal)


def _bar(x0, y0, x1, y1, terminal=False):
    return ((x0, y0), (x1, y1), terminal)


def _arc(cx, cy, r, a0, a1, steps=48):
    return [(cx + r * math.cos(a0 + (a1 - a0) * k / steps),
             cy + r * math.sin(a0 + (a1 - a0) * k / steps)) for k in range(steps + 1)]


def _line(x0, y0, x1, y1, steps=30):
    return [(x0 + (x1 - x0) * k / steps, y0 + (y1 - y0) * k / steps) for k in range(steps + 1)]


def _circle(cx, cy, r, steps=96):
    return [(cx + r * math.cos(2 * math.pi * k / steps), cy + r * math.sin(2 * math.pi * k / steps))
            for k in range(steps)]


def corpus_shapes() -> list[dict]:
    """Formes minimales (mm, repere SVG). `rings` = contour exterieur puis trous ;
    `guide` = ligne centrale pour la strategie guidee (absente : non applicable) ;
    `bars` = barreaux bord a bord du satin directionnel (absents : non applicable)."""
    shapes = []

    def add(name, description, rings, guide=None, bars=None):
        shapes.append({'name': name, 'description': description,
                       'rings': [[(_r(x), _r(y)) for x, y in ring] for ring in rings],
                       'guide': [(_r(x), _r(y)) for x, y in guide] if guide else None,
                       'bars': [{'a': [_r(a[0]), _r(a[1])], 'b': [_r(b[0]), _r(b[1])],
                                 **({'terminal': True} if t else {})}
                                for a, b, t in bars] if bars else None})

    straight = _line(5, 20, 35, 20)
    hw2 = lambda t: 2.0  # noqa: E731
    add('rectangle', 'Bande droite 30 x 4 mm', [_band(straight, hw2)], straight,
        [_band_bar(straight, hw2, 5), _band_bar(straight, hw2, 25)])
    add('biseau', 'Bande 30 x 4 mm, extremite coupee a 45 degres',
        [[(5, 18), (33, 18), (37, 22), (5, 22)]], _line(5, 20, 35, 20),
        [_bar(10, 22, 10, 18), _bar(35, 22, 31, 18)])
    tip = lambda t: 2.0 if t < 0.7 else max(2.0 * (1 - t) / 0.3, 0.0)  # noqa: E731
    add('pointe', 'Bande 4 mm se terminant en pointe', [_band(straight, tip)], straight,
        [_band_bar(straight, tip, 5), _band_bar(straight, tip, 18)])
    wide = _arc(20, 40, 22, math.pi * 1.25, math.pi * 1.75)
    add('courbe_large', 'Arc de bande 4 mm, rayon 22 mm', [_band(wide, hw2)], wide,
        [_band_bar(wide, hw2, i) for i in (8, 24, 40)])
    tight = _arc(20, 20, 5, 0.0, math.pi)
    add('courbe_serree', 'Demi-cercle de bande 4 mm, rayon median 5 mm',
        [_band(tight, hw2)], tight, [_band_bar(tight, hw2, i) for i in (6, 24, 42)])
    elbow = _line(5, 10, 20, 10, 15) + _line(20, 10, 20, 30, 20)[1:]
    add('coude', 'Bande 4 mm coudee a 90 degres', [[(5, 8), (22, 8), (22, 30), (18, 30), (18, 12),
                                                     (5, 12)]], elbow,
        [_bar(10, 12, 10, 8), _bar(18, 12, 22, 8), _bar(18, 25, 22, 25)])
    teeth = [(5, 18), (35, 18)]
    for k in range(10, 0, -1):
        x = 5 + 3 * k
        teeth += [(x, 22), (x - 0.75, 23.2), (x - 1.5, 22)]
    teeth += [(5, 22)]
    add('dents', 'Bande 4 mm, dents fines de 1,2 mm sur un bord', [teeth], _line(5, 20, 35, 20),
        [_bar(9, 22, 9, 18), _bar(30, 22, 30, 18)])
    add('trou', 'Bande 30 x 8 mm percee d un trou de 2 x 2 mm',
        [[(5, 16), (35, 16), (35, 24), (5, 24)], [(19, 19), (19, 21), (21, 21), (21, 19)]],
        _line(5, 20, 35, 20), [_bar(10, 24, 10, 16), _bar(30, 24, 30, 16)])
    add('concavite', 'Bande 6 mm avec une encoche de 2 mm sur un bord',
        [[(5, 17), (35, 17), (35, 23), (23, 23), (20, 21), (17, 23), (5, 23)]],
        _line(5, 20, 35, 20), [_bar(10, 23, 10, 17), _bar(30, 23, 30, 17)])
    noisy = _line(5, 20, 35, 20, 60)
    bumpy = lambda t: 2.0 + 0.15 * math.sin(97.0 * t) * math.cos(41.0 * t)  # noqa: E731
    add('rail_bruite', 'Bande 4 mm aux bords bruites (+/- 0,15 mm, deterministe)',
        [_band(noisy, bumpy)], noisy, [_band_bar(noisy, bumpy, 10), _band_bar(noisy, bumpy, 50)])
    add('rail_partiel', 'Bande dont un bord (20 mm) est plus court que l autre (30 mm)',
        [[(5, 18), (35, 18), (30, 22), (10, 22)]], _line(7, 20, 33, 20),
        [_bar(12, 22, 12, 18), _bar(28, 22, 28, 18)])
    add('anneau', 'Anneau de 4 mm, rayon median 12 mm', [_circle(20, 20, 14), _circle(20, 20, 10)],
        None, [_bar(34, 20, 30, 20)])
    add('micro', 'Micro-region 1,5 x 1 mm', [[(10, 10), (11.5, 10), (11.5, 11), (10, 11)]], None,
        [_bar(10.75, 11, 10.75, 10)])
    grow = lambda t: 1.0 + 3.0 * t  # noqa: E731
    add('largeur_variable', 'Bande de 2 a 8 mm de large', [_band(straight, grow)], straight,
        [_band_bar(straight, grow, 5), _band_bar(straight, grow, 25)])
    s_curve = _arc(14, 20, 6, math.pi, 0.0, 24)[:-1] + _arc(26, 20, 6, math.pi, 2 * math.pi, 24)
    add('s', 'Bande 4 mm en S', [_band(s_curve, hw2)], s_curve,
        [_band_bar(s_curve, hw2, i) for i in (6, 24, 42)])
    u_curve = _line(10, 35, 10, 20, 15) + _arc(20, 20, 10, math.pi, 2 * math.pi, 24)[1:] + \
        _line(30, 20, 30, 35, 15)[1:]
    add('u', 'Bande 4 mm en U (rail long)', [_band(u_curve, hw2)], u_curve,
        [_band_bar(u_curve, hw2, i) for i in (5, 27, 50)])
    # --- Cas du satin directionnel (SATIN-DIR-01 L5) : barreaux pieges ---------------------
    vertical = _line(20, 5, 20, 35)
    add('bascule_179_1', 'Bande verticale 4 mm, barreaux a 1 puis 179 degres (ecart reel 2 degres)',
        [_band(vertical, hw2)], vertical,
        [_bar(18, 10, 22, 10.07), _bar(18, 30.07, 22, 30)])
    add('rotation_courte', 'Bande 30 x 6 mm, barreaux a 90 puis 47 degres en 3,3 mm (13 deg/mm)',
        [[(5, 17), (35, 17), (35, 23), (5, 23)]], _line(5, 20, 35, 20),
        [_bar(10, 23, 10, 17), _bar(16, 23, 10.5, 17), _bar(30, 23, 30, 17)])
    add('u_barreau_vide', 'U de 4 mm, un barreau relie les deux jambages a travers le vide',
        [_band(u_curve, hw2)], u_curve,
        [_band_bar(u_curve, hw2, 5), _bar(12, 25, 28, 25), _band_bar(u_curve, hw2, 50)])
    add('barreaux_croises', 'Bande 30 x 4 mm, deux barreaux qui se croisent',
        [_band(straight, hw2)], straight, [_bar(10, 22, 20, 18), _bar(10, 18, 20, 22)])
    add('barreaux_inverses', 'Bande 30 x 4 mm, barreaux donnes du bord B vers le bord A',
        [_band(straight, hw2)], straight,
        [(b, a, t) for a, b, t in (_band_bar(straight, hw2, 5), _band_bar(straight, hw2, 25))])
    add('branches', 'Forme en T (trois bras), un barreau par bras',
        [[(5, 18), (35, 18), (35, 22), (22, 22), (22, 35), (18, 35), (18, 22), (5, 22)]], None,
        [_bar(10, 22, 10, 18), _bar(30, 22, 30, 18), _bar(18, 30, 22, 30)])
    return shapes


def shape_svg(shape: dict) -> str:
    def ring(points):
        head, *tail = points
        return 'M' + f'{head[0]:g} {head[1]:g}' + ''.join(f' L{x:g} {y:g}' for x, y in tail) + ' Z'
    d = ' '.join(ring(r) for r in shape['rings'])
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="40mm" height="40mm" '
            'viewBox="0 0 40 40">\n'
            f'<path fill-rule="evenodd" d="{d}"/>\n</svg>\n')


def write_corpus(out: Path, force: bool = False) -> list[Path]:
    out.mkdir(parents=True, exist_ok=True)
    shapes = corpus_shapes()
    files = {f"{s['name']}.svg": shape_svg(s) for s in shapes}
    manifest = {'schema': CORPUS_SCHEMA,
                'note': 'Genere par scripts/satin_recette.py corpus ; ne pas editer a la main.',
                'shapes': [{'name': s['name'], 'file': f"{s['name']}.svg",
                            'description': s['description'],
                            'holes': len(s['rings']) - 1,
                            'guide_mm': s['guide'], 'bars_mm': s['bars']} for s in shapes]}
    files['manifest.json'] = json.dumps(manifest, indent=2, sort_keys=True,
                                        ensure_ascii=False) + '\n'
    written = []
    for name, text in sorted(files.items()):
        path = out / name
        if path.exists() and not force and path.read_text(encoding='utf-8') != text:
            raise RuntimeError(f'{path} differe du generateur (relancer avec --force)')
        path.write_text(text, encoding='utf-8', newline='\n')
        written.append(path)
    return written


# --------------------------------------------------------------------------------------------
# Execution
# --------------------------------------------------------------------------------------------

def call(cli: str, *args: str, accepted: tuple[int, ...] = (0,), timeout: int = 300) -> dict:
    try:
        p = subprocess.run([cli, *args], capture_output=True, text=True, encoding='utf-8',
                           errors='replace', timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise RuntimeError(f'CLI indisponible : {exc}') from exc
    try:
        result = json.loads(p.stdout)
    except json.JSONDecodeError as exc:
        raise RuntimeError(f'JSON CLI invalide ({" ".join(args[:2])}) : {p.stderr[:250]}') from exc
    if p.returncode not in accepted:
        raise RuntimeError(f'code {p.returncode} : {result.get("error") or p.stderr[:300]}')
    return result


def visual_metrics(cli: str, osp: Path, object_id: int, detail: dict, work: Path) -> dict | None:
    """Mesures visuelles d'un objet, sur ses points (osp2svg) et son contour (--geometry)."""
    paths = (detail.get('geometry') or {}).get('paths') or []
    if not paths:
        return None
    rings = [[tuple(xy) for xy in ring['nodes_mm']]
             for path in paths for ring in (path['outer'], *path.get('holes', []))]
    svg = work / f'{osp.stem}.{object_id}.svg'
    p = subprocess.run([cli, 'osp2svg', str(osp), str(svg), '--only', str(object_id)],
                       capture_output=True, text=True, encoding='utf-8', errors='replace',
                       timeout=300)
    if p.returncode != 0 or not svg.is_file():
        raise RuntimeError(f'osp2svg code {p.returncode} : {p.stderr[:250]}')
    return visual.measure(visual.segments_from_svg(svg.read_text(encoding='utf-8')), rings)


def _orientation(stitches: dict) -> dict:
    o = stitches.get('orientation') or {}
    keys = ('threads', 'comparisons', 'max_deg_per_mm', 'p95_deg_per_mm', 'max_deg_per_thread',
            'p95_deg_per_thread', 'over_15_deg_per_mm')
    return {k: o.get(k) for k in keys}


def run_one(cli: str, corpus: Path, shape: dict, strategy: str, spacing: float,
            work: Path) -> dict:
    row = {'shape': shape['name'], 'strategy': strategy, 'status': 'rejected'}
    if strategy == 'guided_satin' and not shape.get('guide_mm'):
        row.update(status='not_applicable', reason='aucune ligne centrale pour cette forme')
        return row
    if strategy == 'directional_satin' and not shape.get('bars_mm'):
        row.update(status='not_applicable', reason='aucun barreau pour cette forme')
        return row
    stem = f"{shape['name']}.{strategy}"
    empty, out = work / f'{stem}.empty.osp', work / f'{stem}.osp'
    call(cli, 'project', 'new', str(empty), '--json')
    op = {'op': 'auto_satin', 'object': '$s', 'strategy': strategy, 'spacing_mm': spacing}
    if strategy == 'guided_satin':
        # Repere SVG -> modele, comme `import_svg` : origine au centre de la viewBox, Y vers
        # le haut (verifie : bornes importees du U = [-12 ; 12] x [-15 ; 12] mm).
        cx, cy = SVG_CENTER
        op['guides'] = [{'path_mm': [[_r(x - cx), _r(cy - y)] for x, y in shape['guide_mm']]}]
    if strategy == 'directional_satin':
        # Barreaux : guides a deux extremites (anchor_mm = bord A, bar_end_mm = bord B).
        cx, cy = SVG_CENTER
        op['guides'] = [{'anchor_mm': [_r(b['a'][0] - cx), _r(cy - b['a'][1])],
                         'bar_end_mm': [_r(b['b'][0] - cx), _r(cy - b['b'][1])],
                         **({'terminal': True} if b.get('terminal') else {})}
                        for b in shape['bars_mm']]
    batch = {'schema': 'openstitch.batch/1', 'operations': [
        {'op': 'import_svg', 'as': 's', 'file': str((corpus / shape['file']).resolve()),
         'stitch_type': 'tatami'}, op]}
    batch_path = work / f'{stem}.batch.json'
    batch_path.write_text(json.dumps(batch, sort_keys=True), encoding='utf-8')
    started = time.perf_counter()
    applied = call(cli, 'project', 'apply', str(empty), str(batch_path), '-o', str(out), '--json',
                   accepted=(0, 1, 3))
    elapsed = time.perf_counter() - started
    if not applied.get('ok'):
        outcomes = applied.get('outcomes') or []
        failed = next((o for o in outcomes if not o.get('ok')), {})
        error = failed.get('error') or applied.get('error') or {}
        row['reason'] = error.get('code') if isinstance(error, dict) else str(error)
        if isinstance(error, dict) and error.get('details', {}).get('reason_code'):
            row['reason'] = error['details']['reason_code']
        return row
    satin = applied['outcomes'][-1].get('result', {})
    object_id = satin.get('id')
    detail = call(cli, 'project', 'inspect', str(out), '--object', str(object_id),
                  '--geometry', '--json')
    stitches = detail.get('object', {}).get('stitches') or {}
    quality = call(cli, 'project', 'check', str(out), '--only', str(object_id), '--json',
                   accepted=(0, 2))
    measured = next((x for x in quality.get('objects', []) if x.get('id') == object_id), {})
    row.update(status='ok' if stitches.get('total', 0) > 0 else 'rejected',
               columns=satin.get('columns'), stitches=stitches.get('total', 0),
               top=stitches.get('top'), jumps=stitches.get('jumps', 0),
               engine_coverage=_round(satin.get('coverage_ratio')),
               coverage=_round(measured.get('covered_ratio')),
               overflow=_round(measured.get('overflow_ratio')),
               max_crossing_mm=_round(satin.get('max_crossing_mm')),
               orientation=_orientation(stitches),
               visual=visual_metrics(cli, out, object_id, detail, work), timing={'apply_s': round(elapsed, 3)})
    if row['status'] != 'ok':
        row['reason'] = 'aucun point produit'
    return row


def _round(v):
    return None if v is None else round(float(v), 4)


def git_sha() -> str | None:
    try:
        p = subprocess.run(['git', 'rev-parse', 'HEAD'], capture_output=True, text=True,
                           cwd=Path(__file__).resolve().parents[1], timeout=10)
        return p.stdout.strip() or None
    except (OSError, subprocess.TimeoutExpired):
        return None


def run(cli: str, corpus: Path, out: Path, spacing: float, strategies, shapes_filter,
        sha: str | None, force: bool, timing: bool = True) -> dict:
    manifest = json.loads((corpus / 'manifest.json').read_text(encoding='utf-8'))
    if manifest.get('schema') != CORPUS_SCHEMA:
        raise RuntimeError('manifest.json : schema de corpus inattendu')
    out.mkdir(parents=True, exist_ok=True)
    target = out / 'results.json'
    if target.exists() and not force:
        raise RuntimeError(f'{target} existe deja (aucun ecrasement sans --force)')
    rows = []
    with tempfile.TemporaryDirectory(prefix='satin-recette-') as tmp:
        for shape in manifest['shapes']:
            if shapes_filter and shape['name'] not in shapes_filter:
                continue
            for strategy in strategies:
                try:
                    rows.append(run_one(cli, corpus, shape, strategy, spacing, Path(tmp)))
                except RuntimeError as exc:
                    rows.append({'shape': shape['name'], 'strategy': strategy,
                                 'status': 'error', 'reason': str(exc)})
    rows.sort(key=lambda r: (r['shape'], r['strategy']))
    if not timing:
        # Baseline versionnee : sans durees, le fichier est reproductible octet pour octet.
        for r in rows:
            r.pop('timing', None)
    result = {'schema': SCHEMA, 'sha': sha, 'spacing_mm': spacing,
              'strategies': list(strategies), 'corpus': manifest['schema'],
              'shapes': len({r['shape'] for r in rows}), 'rows': rows,
              'summary': summarize(rows),
              'warning': 'Mesures geometriques sur les points emis ; pas une recette textile.'}
    target.write_text(json.dumps(result, indent=2, sort_keys=True, ensure_ascii=False) + '\n',
                      encoding='utf-8')
    (out / 'results.csv').write_text(to_csv(rows), encoding='utf-8')
    return result


def measure_projects(cli: str, projects: list[Path], out: Path, sha: str | None, force: bool,
                     jobs: int) -> dict:
    """Mesure tous les objets auto-satin de vrais projets. Les projets ne sont jamais ecrits."""
    target = out / 'satins.json'
    if target.exists() and not force:
        raise RuntimeError(f'{target} existe deja (aucun ecrasement sans --force)')
    out.mkdir(parents=True, exist_ok=True)

    def one(task):
        osp, obj, work = task
        row = {'project': osp.stem, 'object': obj['id'], 'area_mm2': obj.get('region_area_mm2'),
               'strategy': (obj.get('params') or {}).get('strategy'), 'visual': None}
        try:
            detail = call(cli, 'project', 'inspect', str(osp), '--object', str(obj['id']),
                          '--geometry', '--json')
            if not (detail['object'].get('stitches') or {}).get('total'):
                row['error'] = 'aucun point produit'   # la forme disparait de la broderie
                return row
            row['visual'] = visual_metrics(cli, osp, obj['id'], detail, work)
        except RuntimeError as exc:
            row['error'] = str(exc)
        return row

    with tempfile.TemporaryDirectory(prefix='satin-measure-') as tmp:
        tasks = []
        for index, osp in enumerate(projects):
            work = Path(tmp) / str(index)   # deux projets peuvent porter le meme nom
            work.mkdir()
            listing = call(cli, 'project', 'inspect', str(osp), '--no-stitches', '--json')
            tasks += [(osp, o, work) for o in listing['embroidery_objects']
                      if o['type'] == 'auto_satin']
        with ThreadPoolExecutor(max(1, jobs)) as pool:
            rows = list(pool.map(one, tasks))
    result = {'schema': MEASURE_SCHEMA, 'sha': sha, 'limits': visual.VISUAL_LIMITS, 'rows': rows,
              'summary': summarize_visual(rows, lambda r: 'miette' if
                                          (r['area_mm2'] or 0) < CRUMB_AREA_MM2 else 'colonne')}
    target.write_text(json.dumps(result, indent=2, sort_keys=True, ensure_ascii=False) + '\n',
                      encoding='utf-8')
    fields = ('project', 'object', 'area_mm2', 'strategy', *visual.VISUAL_LIMITS, 'defects')
    buf = io.StringIO()
    writer = csv.DictWriter(buf, fieldnames=fields, lineterminator='\n')
    writer.writeheader()
    for r in rows:
        writer.writerow({**{k: r.get(k) for k in fields}, **_flat_visual(r)})
    (out / 'satins.csv').write_text(buf.getvalue(), encoding='utf-8')
    return result


def _flat_visual(row: dict) -> dict:
    v = row.get('visual') or {}
    return {**{k: v.get(k) for k in visual.VISUAL_LIMITS},
            'defects': ' '.join(v.get('defects') or [])}


def summarize_visual(rows: list[dict], group) -> dict:
    """Par groupe : essais mesures, sans defaut, et nombre d'essais touches par defaut."""
    out: dict = {}
    for r in rows:
        g = out.setdefault(group(r), {'measured': 0, 'unmeasured': 0, 'empty': 0, 'clean': 0, 'defects': {}})
        v = r.get('visual')
        if not v:
            g['unmeasured'] += 1
            g['empty'] += r.get('error') == 'aucun point produit'
            continue
        g['measured'] += 1
        g['clean'] += not v['defects']
        for d in v['defects']:
            g['defects'][d] = g['defects'].get(d, 0) + 1
    return out


def summarize(rows: list[dict]) -> dict:
    by_status: dict[str, int] = {}
    for r in rows:
        by_status[r['status']] = by_status.get(r['status'], 0) + 1
    rates = [r['orientation']['p95_deg_per_mm'] for r in rows
             if r['status'] == 'ok' and r.get('orientation', {}).get('p95_deg_per_mm') is not None]
    return {'by_status': dict(sorted(by_status.items())),
            'worst_p95_deg_per_mm': max(rates) if rates else None,
            'visual': summarize_visual(rows, lambda r: r['strategy'])}


CSV_FIELDS = ('shape', 'strategy', 'status', 'reason', 'columns', 'stitches', 'top', 'jumps',
              'coverage', 'overflow', 'engine_coverage', 'max_crossing_mm', 'threads',
              'p95_deg_per_mm', 'max_deg_per_mm', 'p95_deg_per_thread', 'max_deg_per_thread',
              'over_15_deg_per_mm', *visual.VISUAL_LIMITS, 'defects')


def to_csv(rows: list[dict]) -> str:
    buf = io.StringIO()
    writer = csv.DictWriter(buf, fieldnames=CSV_FIELDS, lineterminator='\n')
    writer.writeheader()
    for r in rows:
        flat = {k: r.get(k) for k in CSV_FIELDS}
        flat.update({k: v for k, v in (r.get('orientation') or {}).items() if k in CSV_FIELDS})
        flat.update(_flat_visual(r))
        writer.writerow(flat)
    return buf.getvalue()


# --------------------------------------------------------------------------------------------
# Comparaison
# --------------------------------------------------------------------------------------------

def compare(baseline: dict, candidate: dict, tolerances=TOLERANCES) -> dict:
    for doc in (baseline, candidate):
        if doc.get('schema') != SCHEMA:
            raise RuntimeError('results.json : schema de recette inattendu')
    base = {(r['shape'], r['strategy']): r for r in baseline['rows']}
    cand = {(r['shape'], r['strategy']): r for r in candidate['rows']}
    regressions, improvements = [], []

    def note(target, key, metric, before, after):
        target.append({'shape': key[0], 'strategy': key[1], 'metric': metric,
                       'before': before, 'after': after})

    for key in sorted(set(base) | set(cand)):
        b, c = base.get(key), cand.get(key)
        if b is None or c is None:
            note(regressions if c is None else improvements, key, 'presence',
                 b and b['status'], c and c['status'])
            continue
        if b['status'] != c['status']:
            worse = b['status'] == 'ok'
            note(regressions if worse else improvements, key, 'status', b['status'], c['status'])
            continue
        if b['status'] != 'ok':
            continue
        if b.get('coverage') is not None and c.get('coverage') is not None:
            delta = c['coverage'] - b['coverage']
            if delta < -tolerances['coverage_drop']:
                note(regressions, key, 'coverage', b['coverage'], c['coverage'])
            elif delta > tolerances['coverage_drop']:
                note(improvements, key, 'coverage', b['coverage'], c['coverage'])
        if b.get('overflow') is not None and c.get('overflow') is not None:
            if c['overflow'] - b['overflow'] > tolerances['overflow_rise']:
                note(regressions, key, 'overflow', b['overflow'], c['overflow'])
        rb = (b.get('orientation') or {}).get('p95_deg_per_mm')
        rc = (c.get('orientation') or {}).get('p95_deg_per_mm')
        if rb is not None and rc is not None:
            limit = max(tolerances['p95_deg_per_mm_rise'], rb * tolerances['p95_deg_per_mm_ratio'])
            if rc - rb > limit:
                note(regressions, key, 'p95_deg_per_mm', rb, rc)
            elif rb - rc > limit:
                note(improvements, key, 'p95_deg_per_mm', rb, rc)
        sb, sc = b.get('stitches') or 0, c.get('stitches') or 0
        if sb and abs(sc - sb) / sb > tolerances['stitches_ratio']:
            note(regressions, key, 'stitches', sb, sc)
        # Une baseline anterieure a ces mesures ne les a pas : rien a comparer.
        vb, vc = b.get('visual') or {}, c.get('visual') or {}
        for metric, tolerance in VISUAL_TOLERANCES.items():
            before, after = vb.get(metric), vc.get(metric)
            if before is None or after is None:
                continue
            if after - before > tolerance:
                note(regressions, key, metric, before, after)
            elif before - after > tolerance:
                note(improvements, key, metric, before, after)
    return {'schema': 'openstitch.satin-recette-compare/1',
            'baseline_sha': baseline.get('sha'), 'candidate_sha': candidate.get('sha'),
            'tolerances': {**tolerances, **VISUAL_TOLERANCES}, 'regressions': regressions, 'improvements': improvements}


# --------------------------------------------------------------------------------------------

def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest='command', required=True)
    p_corpus = sub.add_parser('corpus', help='ecrire le corpus deterministe')
    p_corpus.add_argument('--out', type=Path, default=DEFAULT_CORPUS)
    p_corpus.add_argument('--force', action='store_true')
    p_run = sub.add_parser('run', help='executer le corpus avec le moteur')
    p_run.add_argument('--cli', default=os.environ.get('OPENSTITCH_CLI') or
                       shutil.which('openstitch-cli'))
    p_run.add_argument('--corpus', type=Path, default=DEFAULT_CORPUS)
    p_run.add_argument('--out-dir', type=Path, required=True)
    p_run.add_argument('--spacing-mm', type=float, default=0.4)
    p_run.add_argument('--strategy', action='append', choices=STRATEGIES)
    p_run.add_argument('--shape', action='append')
    p_run.add_argument('--sha', help='SHA a epingler (defaut : git rev-parse HEAD)')
    p_run.add_argument('--force', action='store_true')
    p_run.add_argument('--no-timing', action='store_true',
                       help='omettre les durees (baseline versionnee reproductible)')
    p_mes = sub.add_parser('measure', help='mesurer les satins de vrais projets .osp')
    p_mes.add_argument('projects', type=Path, nargs='+')
    p_mes.add_argument('--cli', default=os.environ.get('OPENSTITCH_CLI') or
                       shutil.which('openstitch-cli'))
    p_mes.add_argument('--out-dir', type=Path, required=True)
    p_mes.add_argument('--sha', help='SHA du moteur (defaut : git rev-parse HEAD)')
    p_mes.add_argument('--jobs', type=int, default=4)
    p_mes.add_argument('--force', action='store_true')
    p_cmp = sub.add_parser('compare', help='comparer deux results.json')
    p_cmp.add_argument('baseline', type=Path)
    p_cmp.add_argument('candidate', type=Path)
    args = parser.parse_args(argv)
    try:
        if args.command == 'corpus':
            written = write_corpus(args.out, args.force)
            print(json.dumps({'schema': CORPUS_SCHEMA, 'ok': True, 'files': len(written)}))
            return 0
        if args.command == 'run':
            if not 0.1 <= args.spacing_mm <= 1.5:
                parser.error('--spacing-mm dans [0.1; 1.5]')
            if not args.cli or not Path(args.cli).is_file():
                raise RuntimeError('Client CLI absent : --cli ou OPENSTITCH_CLI requis')
            result = run(args.cli, args.corpus, args.out_dir, args.spacing_mm,
                         tuple(args.strategy or STRATEGIES), set(args.shape or ()),
                         args.sha or git_sha(), args.force, not args.no_timing)
            print(json.dumps({'schema': SCHEMA, 'ok': True, 'summary': result['summary']},
                             sort_keys=True))
            return 0
        if args.command == 'measure':
            if not args.cli or not Path(args.cli).is_file():
                raise RuntimeError('Client CLI absent : --cli ou OPENSTITCH_CLI requis')
            result = measure_projects(args.cli, args.projects, args.out_dir,
                                      args.sha or git_sha(), args.force, args.jobs)
            print(json.dumps({'schema': MEASURE_SCHEMA, 'ok': True,
                              'summary': result['summary']}, sort_keys=True))
            return 0
        report = compare(json.loads(args.baseline.read_text(encoding='utf-8')),
                         json.loads(args.candidate.read_text(encoding='utf-8')))
        print(json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False))
        return 3 if report['regressions'] else 0
    except (RuntimeError, OSError, json.JSONDecodeError) as exc:
        print(json.dumps({'schema': SCHEMA, 'ok': False, 'error': str(exc)}, ensure_ascii=False))
        return 2


if __name__ == '__main__':
    sys.exit(main())
