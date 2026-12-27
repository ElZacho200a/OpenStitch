"""Mesures visuelles d'un satin : ce que l'oeil voit et que la couverture cache.

La couverture est une moyenne de surface : un trou de 0,5 mm au bout d'une colonne n'y pese
presque rien. Ces mesures cherchent le pire endroit, dans l'ordre d'importance visuelle :

  gap_mm        profondeur du plus grand trou : distance du point de la forme le moins bien
                couvert au bord du fil le plus proche, la ou un fil peut tenir (une pointe plus
                fine que le fil n'est pas un trou) ;
  spill_mm      plus grande sortie du fil (son axe) hors du contour ;
  break_ratio   part de surface ou la direction du fil casse (> 25 degres en 0,5 mm) : le
                reflet y change brusquement ;
  density_peak  95e centile / mediane de l'epaisseur de fil lissee sur 1 mm : paquets ;
  oblique_ratio part des extremites de fil qui touchent le bord a moins de 45 degres : fil
                couche le long de la forme, bord en escalier.

Bibliotheque standard seule, deterministe, coordonnees en mm. Une mesure n'est pas une recette
textile : le fil est un trait de 0,4 mm sans tirage ni gonflement.
"""
from __future__ import annotations

import math
import re

THREAD_RADIUS_MM = 0.2
BREAK_DEG = 25.0
BREAK_DISTANCE_MM = 0.5
OBLIQUE_DEG = 45.0
EDGE_REACH_MM = 0.3        # une extremite plus loin du bord est interieure (couture, jonction)
SMALL_AREA_MM2 = 10.0      # en dessous, grille deux fois plus fine

# Seuils provisoires, a caler sur le jugement de l'utilisateur puis sur un essai brode.
VISUAL_LIMITS = {
    'gap_mm': 0.2,
    'spill_mm': 0.2,
    'break_ratio': 0.01,
    'density_peak': 1.5,    # un satin radial parfait donne deja 1,4 dans un virage serre
    'oblique_ratio': 0.1,
}

_PATH = re.compile(r'\sd="([^"]+)"')
_SEGMENT = re.compile(r'M(-?[\d.]+) (-?[\d.]+)L(-?[\d.]+) (-?[\d.]+)')


def segments_from_svg(svg: str) -> list[tuple[float, float, float, float]]:
    """Points cousus d'un SVG `osp2svg` (sans --outlines), repere modele : Y vers le haut."""
    out = []
    for path in _PATH.findall(svg):
        for m in _SEGMENT.findall(path):
            x0, y0, x1, y1 = map(float, m)
            out.append((x0, -y0, x1, -y1))
    return out


def _turn(a, b) -> float:
    """Changement de cap (0 a 180 degres) entre deux points de couture."""
    d = math.atan2(b[3] - b[1], b[2] - b[0]) - math.atan2(a[3] - a[1], a[2] - a[0])
    return abs(math.degrees(math.atan2(math.sin(d), math.cos(d))))


def crossings(segments) -> list[tuple[float, float, float, float]]:
    """Traversees du zigzag, un fil fractionne comptant pour un seul. Les points d'arret (aller
    et retour exacts) et la sous-couche centrale (sans demi-tour) sont ecartes."""
    threads: list[list] = []   # [segment, suit le precedent sans saut]
    for s in segments:
        if math.hypot(s[2] - s[0], s[3] - s[1]) < 1e-6:
            continue
        if threads:
            last = threads[-1][0]
            joined = math.hypot(s[0] - last[2], s[1] - last[3]) < 1e-6
            if joined and _turn(last, s) < 3.0:
                threads[-1][0] = (last[0], last[1], s[2], s[3])
                continue
            threads.append([s, joined])
        else:
            threads.append([s, False])

    def lock(a, b):
        return math.hypot(a[0] - b[2], a[1] - b[3]) < 1e-6 and \
            math.hypot(a[2] - b[0], a[3] - b[1]) < 1e-6

    linked = [(i, i + 1) for i in range(len(threads) - 1) if threads[i + 1][1]]
    locks = {k for i, j in linked if lock(threads[i][0], threads[j][0]) for k in (i, j)}
    # Un demi-tour contre un point d'arret ne fait pas une traversee.
    crossing = {k for i, j in linked if i not in locks and j not in locks and
                _turn(threads[i][0], threads[j][0]) > 100.0 for k in (i, j)}
    return [threads[k][0] for k in sorted(crossing)]


def _axis(s) -> tuple[float, float]:
    """Direction sans sens : angle double, pour moyenner modulo 180 degres."""
    a = 2.0 * math.atan2(s[3] - s[1], s[2] - s[0])
    return math.cos(a), math.sin(a)


def _directions(threads) -> list[tuple[float, float]]:
    """Direction locale : l'aller et le retour du zigzag different de atan(pas/largeur), ce qui
    n'est pas une cassure. Ponderation 1-2-1 le long de la colonne, sans franchir un saut."""
    axes = [_axis(t) for t in threads]
    out = []
    for i, t in enumerate(threads):
        cx, cy = 2.0 * axes[i][0], 2.0 * axes[i][1]
        around = []
        if i and math.hypot(threads[i - 1][2] - t[0], threads[i - 1][3] - t[1]) < 1e-6:
            around.append(axes[i - 1])
        if i + 1 < len(threads) and \
                math.hypot(threads[i + 1][0] - t[2], threads[i + 1][1] - t[3]) < 1e-6:
            around.append(axes[i + 1])
        for ax, ay in around * (2 if len(around) == 1 else 1):
            cx, cy = cx + ax, cy + ay
        norm = math.hypot(cx, cy) or 1.0
        out.append((cx / norm, cy / norm))
    return out


def _edges(rings):
    return [(r[i][0], r[i][1], r[(i + 1) % len(r)][0], r[(i + 1) % len(r)][1])
            for r in rings for i in range(len(r)) if r[i] != r[(i + 1) % len(r)]]


def _point_segment(px, py, s) -> float:
    dx, dy = s[2] - s[0], s[3] - s[1]
    n = dx * dx + dy * dy
    t = 0.0 if n == 0.0 else min(1.0, max(0.0, ((px - s[0]) * dx + (py - s[1]) * dy) / n))
    return math.hypot(px - s[0] - t * dx, py - s[1] - t * dy)


def _inside(px, py, edges) -> bool:
    hit = False
    for x0, y0, x1, y1 in edges:
        if (y0 > py) != (y1 > py) and px < x0 + (py - y0) * (x1 - x0) / (y1 - y0):
            hit = not hit
    return hit


def area_mm2(rings) -> float:
    """Aire pair-impair : contour exterieur moins les trous."""
    a = [abs(sum(r[i][0] * r[(i + 1) % len(r)][1] - r[(i + 1) % len(r)][0] * r[i][1]
                 for i in range(len(r)))) / 2.0 for r in rings]
    return a[0] - sum(a[1:]) if a else 0.0


def _grid(edges, step):
    """Echantillons interieurs {(i, j)} et origine. Decalage irregulier : une grille alignee sur
    les fils tomberait pile sur leurs bords."""
    x0 = min(min(e[0], e[2]) for e in edges) + 0.4137 * step
    y0 = min(min(e[1], e[3]) for e in edges) + 0.3871 * step
    ny = int((max(max(e[1], e[3]) for e in edges) - y0) / step) + 1
    cells = set()
    for j in range(ny):
        y = y0 + j * step
        xs = sorted(a + (y - b) * (c - a) / (d - b) for a, b, c, d in edges if (b > y) != (d > y))
        for left, right in zip(xs[::2], xs[1::2]):
            for i in range(math.ceil((left - x0) / step), math.floor((right - x0) / step) + 1):
                cells.add((i, j))
    return cells, x0, y0


def _covered_cells(s, x0, y0, step, radius):
    """Cellules dont le centre est a moins de `radius` du fil."""
    i0 = math.ceil((min(s[0], s[2]) - radius - x0) / step)
    i1 = math.floor((max(s[0], s[2]) + radius - x0) / step)
    j0 = math.ceil((min(s[1], s[3]) - radius - y0) / step)
    j1 = math.floor((max(s[1], s[3]) + radius - y0) / step)
    dx, dy = s[2] - s[0], s[3] - s[1]
    n = dx * dx + dy * dy or 1e-12
    r2 = radius * radius
    for j in range(j0, j1 + 1):
        ry = y0 + j * step - s[1]
        lo, hi = i0, i1
        if abs(dy) > 1e-9:   # seule la tranche proche de la droite est parcourue
            mid = s[0] + ry * dx / dy
            half = radius * math.sqrt(n) / abs(dy) + radius
            lo = max(lo, math.ceil((mid - half - x0) / step))
            hi = min(hi, math.floor((mid + half - x0) / step))
        for i in range(lo, hi + 1):
            rx = x0 + i * step - s[0]
            t = min(1.0, max(0.0, (rx * dx + ry * dy) / n))
            ex, ey = rx - t * dx, ry - t * dy
            if ex * ex + ey * ey <= r2:
                yield i, j


def _gap(threads, edges, cells, covered, x0, y0, step) -> float:
    points = [(x0 + i * step, y0 + j * step) for i, j in cells if (i, j) not in covered]
    for a, b, c, d in edges:
        n = max(1, math.ceil(math.hypot(c - a, d - b) / step))
        points += [(a + (c - a) * k / n, b + (d - b) * k / n) for k in range(n)]
    deep: dict = {}
    span = math.ceil(THREAD_RADIUS_MM / step) + 1

    def fits(px, py) -> bool:
        """Un fil peut couvrir ce point sans sortir de la forme (ouverture morphologique)."""
        ci, cj = round((px - x0) / step), round((py - y0) / step)
        for j in range(cj - span, cj + span + 1):
            for i in range(ci - span, ci + span + 1):
                qx, qy = x0 + i * step, y0 + j * step
                if (i, j) not in cells or \
                        math.hypot(qx - px, qy - py) > THREAD_RADIUS_MM + step / 2:
                    continue
                if (i, j) not in deep:
                    deep[(i, j)] = min(_point_segment(qx, qy, e) for e in edges) >= \
                        THREAD_RADIUS_MM - step / 2
                if deep[(i, j)]:
                    return True
        return False

    worst = 0.0
    for px, py in points:
        best = math.inf
        for s in threads:
            # Boite d'abord : la plupart des fils ne peuvent pas etre plus proches.
            bx = max(min(s[0], s[2]) - px, px - max(s[0], s[2]), 0.0)
            by = max(min(s[1], s[3]) - py, py - max(s[1], s[3]), 0.0)
            if bx * bx + by * by >= best * best:
                continue
            best = min(best, _point_segment(px, py, s))
            if best - THREAD_RADIUS_MM <= worst:
                break
        else:
            if fits(px, py):
                worst = max(worst, best - THREAD_RADIUS_MM)
    return worst


def _spill(threads, edges, step) -> float:
    worst = 0.0
    for s in threads:
        n = max(1, math.ceil(math.hypot(s[2] - s[0], s[3] - s[1]) / step))
        for k in range(n + 1):
            px, py = s[0] + (s[2] - s[0]) * k / n, s[1] + (s[3] - s[1]) * k / n
            if not _inside(px, py, edges):
                worst = max(worst, min(_point_segment(px, py, e) for e in edges))
    return worst


def _oblique(threads, directions, edges) -> float | None:
    """Pres d'un angle du contour, le cote le plus favorable compte : pas de faux positif."""
    total = low = 0
    for s, (cx, cy) in zip(threads, directions):
        for px, py in ((s[0], s[1]), (s[2], s[3])):
            near = [(_point_segment(px, py, e), e) for e in edges]
            closest = min(d for d, _ in near)
            if closest > EDGE_REACH_MM:
                continue
            best = 0.0
            for d, e in near:
                if d <= closest + 0.15:
                    ex, ey = _axis(e)
                    dot = max(-1.0, min(1.0, cx * ex + cy * ey))
                    best = max(best, math.degrees(math.acos(dot)) / 2.0)
            total += 1
            low += best < OBLIQUE_DEG
    return low / total if total else None


def measure(segments, rings) -> dict | None:
    """Mesures d'un objet satin. `rings` : contour exterieur puis trous, en mm. None si l'objet
    n'a aucune traversee ou aucune surface."""
    threads = crossings(segments)
    edges = _edges(rings)
    if not threads or not edges:
        return None
    area = area_mm2(rings)
    step = 0.05 if area < SMALL_AREA_MM2 else 0.1
    cells, x0, y0 = _grid(edges, step)
    if not cells:
        return None
    directions = _directions(threads)
    count: dict = {}
    top: dict = {}
    for index, s in enumerate(threads):
        for cell in _covered_cells(s, x0, y0, step, THREAD_RADIUS_MM):
            if cell in cells:
                count[cell] = count.get(cell, 0) + 1
                top[cell] = index   # le dernier cousu est celui qu'on voit

    reach = round(BREAK_DISTANCE_MM / step)
    limit = math.cos(math.radians(2.0 * BREAK_DEG))
    broken = set()
    for (i, j), a in top.items():
        for other in ((i + reach, j), (i, j + reach)):
            b = top.get(other)
            if b is not None and a != b and \
                    directions[a][0] * directions[b][0] + directions[a][1] * directions[b][1] \
                    < limit:
                broken.add((i, j))

    # Moyenne glissante de 1 mm, sur les seuls echantillons interieurs (pas d'effet de bord).
    half = round(0.5 / step)
    rows: dict = {}
    for i, j in sorted(cells):
        rows.setdefault(j, []).append(i)
    horizontal = {}
    for j, line in rows.items():
        inside = set(line)
        for i in line:
            hits = [k for k in range(i - half, i + half + 1) if k in inside]
            horizontal[(i, j)] = (sum(count.get((k, j), 0) for k in hits), len(hits))
    smooth = []
    for i, j in cells:
        near = [horizontal[(i, k)] for k in range(j - half, j + half + 1) if (i, k) in horizontal]
        smooth.append(sum(v for v, _ in near) / sum(n for _, n in near))
    smooth.sort()
    median = smooth[len(smooth) // 2]
    peak = smooth[min(len(smooth) - 1, int(0.95 * len(smooth)))] / median if median > 0 else None

    oblique = _oblique(threads, directions, edges)
    values = {'gap_mm': _gap(threads, edges, cells, top, x0, y0, step),
              'spill_mm': _spill(threads, edges, 0.1),
              'break_ratio': len(broken) / len(top) if top else None,
              'density_peak': peak, 'oblique_ratio': oblique}
    result = {k: None if v is None else round(v, 3) for k, v in values.items()}
    result['defects'] = defects(result)
    return result


def defects(values: dict, limits=VISUAL_LIMITS) -> list[str]:
    """Noms des mesures hors seuil, dans l'ordre d'importance visuelle."""
    return [k for k, limit in limits.items() if values.get(k) is not None and values[k] > limit]
