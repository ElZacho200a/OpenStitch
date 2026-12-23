# SPDX-License-Identifier: Apache-2.0
"""Génère les polices de broderie intégrées (`resources/fonts/*.osfont`).

    python scripts/fonts/build_osfont.py [--check]

Dessin original : chaque lettre est décrite par les LIGNES CENTRALES de ses traits (segments et
arcs d'ellipse). Le script en tire :
  - des colonnes satin de largeur constante (rails et barreaux) ou des points droits ;
  - l'ordre et le sens de couture qui demandent le moins de sauts, avec des passages en point droit
    cachés SOUS les satins encore à coudre (jamais par-dessus un trait déjà fini) ;
  - le crénage, d'après l'écart réel entre les profils de deux lettres voisines.

Aucune dépendance. Sortie déterministe : `--check` échoue si les fichiers versionnés diffèrent.
Unités du dessin : mm, hauteur de capitale 10 mm ; Y vers le haut ; ligne de base en 0.
"""

from __future__ import annotations

import heapq
import json
import math
import sys
from dataclasses import dataclass, field, replace
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
C, X, D = 10.0, 6.9, -2.9  # capitale, minuscule, descendante
SCHEMA = 6

Pt = tuple[float, float]


@dataclass
class Stroke:
    pts: list[Pt]
    cut0: str = "n"  # coupe du bout : n = perpendiculaire au trait, h = horizontale
    cut1: str = "n"
    marks: set[int] = field(default_factory=set)  # indices des jonctions droite / arc
    ring: bool = False
    w: float = 1.0  # épaisseur relative (accents plus fins que la lettre)


def lerp(a: Pt, b: Pt, t: float) -> Pt:
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)


def arc(cx, cy, rx, ry, a0, a1) -> list[Pt]:
    n = max(2, math.ceil(abs(a1 - a0) / 9.0))
    return [
        (cx + rx * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
         cy + ry * math.sin(math.radians(a0 + (a1 - a0) * i / n)))
        for i in range(n + 1)
    ]


def stroke(*parts, cut="nn") -> Stroke:
    """Enchaîne points et arcs ; les jonctions deviennent des barreaux obligatoires."""
    pts: list[Pt] = []
    marks: set[int] = set()
    for part in parts:
        for p in part if isinstance(part, list) else [part]:
            if not pts or math.dist(p, pts[-1]) > 1e-6:
                pts.append(p)
        marks.add(len(pts) - 1)
        if isinstance(part, list):
            marks.add(max(0, len(pts) - len(part)))
    return Stroke(pts, cut[0], cut[1], marks)


def ring(cx, cy, rx, ry, start=270.0) -> Stroke:
    s = stroke(arc(cx, cy, rx, ry, start, start + 364.0))
    s.ring = True
    return s


def shift(strokes: list[Stroke], dx: float, dy: float = 0.0) -> list[Stroke]:
    return [replace(s, pts=[(x + dx, y + dy) for x, y in s.pts]) for s in strokes]


# --- Dessin des lettres ---------------------------------------------------------------------------


def draw(h: float) -> dict[str, tuple[list[Stroke], float]]:
    """Lettres pour une demi-épaisseur de trait `h` : {caractère: (traits, largeur)}."""
    g: dict[str, tuple[list[Stroke], float]] = {}
    b, t, xt = h, C - h, X - h
    e = 1.08 * h  # débord horizontal d'un trait oblique coupé à l'horizontale

    def thin(s: Stroke) -> Stroke:
        return replace(s, w=0.72)

    def seg(x0, y0, x1, y1, cut="nn"):
        return stroke((x0, y0), (x1, y1), cut=cut)

    def halves(s: Stroke, t=0.5) -> list[Stroke]:
        """Trait croisé en son milieu par un autre, cousu en deux moitiés sous celui-ci : l'aiguille
        repart du croisement, sans saut ni coupe."""
        a, z = s.pts
        return [Stroke([a, lerp(a, z, t)], s.cut0, "n"), Stroke([lerp(a, z, t), z], "n", s.cut1)]

    def dot(x, y):
        r = max(h * 1.25, 0.35)
        return stroke((x, y + r * 0.9), (x, y - r * 0.9), cut="dd")

    # Capitales
    apex = 4.0
    foot = (e, 0.0)
    left = lerp(foot, (apex, C), 0.3)
    g["A"] = ([seg(*foot, apex, C, "hh"), seg(left[0], 3.0, 8 - left[0], 3.0),
               seg(apex, C, 8 - e, 0, "hh")], 8.0)
    m = 5.3
    g["B"] = ([seg(h, 0, h, C),
               stroke((h, t), (3.3, t), arc(3.3, (t + m) / 2, 2.3, (t - m) / 2, 90, -90), (h, m)),
               stroke((3.2, m), (3.5, m), arc(3.5, (m + b) / 2, 3.3 - h, (m - b) / 2, 90, -90),
                      (h, b))], 6.8)
    g["C"] = ([stroke(arc(4.3, 5, 4.3 - h, 5 - h, 48, 312))], 7.6)
    g["D"] = ([seg(h, 0, h, C),
               stroke((h, t), (3.0, t), arc(3.0, 5, 4.7 - h, 5 - h, 90, -90), (h, b))], 7.7)
    g["E"] = ([seg(h, 0, h, C), seg(h, t, 6.0, t), seg(h, 5.1, 5.4, 5.1), seg(h, b, 6.0, b)], 6.0)
    g["F"] = ([seg(h, 0, h, C), seg(h, t, 5.9, t), seg(h, 5.0, 5.3, 5.0)], 5.9)
    g["G"] = ([stroke(arc(4.3, 5, 4.3 - h, 5 - h, 48, 352)), seg(4.7, 4.6, 8.6 - h, 4.6)], 8.6)
    g["H"] = ([seg(h, 0, h, C), seg(h, 5.1, 7.4 - h, 5.1), seg(7.4 - h, C, 7.4 - h, 0)], 7.4)
    g["I"] = ([seg(h, 0, h, C)], 2 * h)
    jr = (5.2 - 2 * h) / 2
    g["J"] = ([stroke((5.2 - h, C), (5.2 - h, h + 2.3), arc(h + jr, h + 2.3, jr, 2.3, 0, -165))], 5.2)
    arm0, arm1 = (6.5, C), (h, 3.7)
    knee = lerp(arm0, arm1, 0.62)
    g["K"] = ([seg(h, 0, h, C), seg(*arm0, *arm1, "hn"), seg(*knee, 6.9 - e * 0.1, 0, "nh")], 7.5)
    g["L"] = ([seg(h, C, h, 0), seg(h, b, 5.7, b)], 5.7)
    g["M"] = ([seg(h, 0, h, C), seg(h, C, 4.6, 1.9, "hh"), seg(4.6, 1.9, 9.2 - h, C, "hh"),
               seg(9.2 - h, C, 9.2 - h, 0)], 9.2)
    g["N"] = ([seg(h, 0, h, C), seg(h, C, 7.7 - h, 0, "hh"), seg(7.7 - h, 0, 7.7 - h, C)], 7.7)
    g["O"] = ([ring(4.35, 5, 4.35 - h, 5 - h)], 8.7)
    m = 4.5
    bowl = stroke((h, t), (3.5, t), arc(3.5, (t + m) / 2, 3.2 - h, (t - m) / 2, 90, -90), (h, m))
    g["P"] = ([seg(h, 0, h, C), bowl], 6.7)
    g["Q"] = ([ring(4.35, 5, 4.35 - h, 5 - h), seg(5.0, 2.9, 7.9, -0.4)], 8.7)
    g["R"] = ([seg(h, 0, h, C), bowl, seg(3.3, m, 6.4, 0, "nh")], 7.0)
    g["S"] = ([ess(3.35, 3.35 - h, b, t)], 6.7)
    g["T"] = ([seg(0, t, 7.4, t), seg(3.7, t, 3.7, 0)], 7.4)
    ur = (7.3 - 2 * h) / 2
    g["U"] = ([stroke((h, C), (h, h + 3.0), arc(h + ur, h + 3.0, ur, 3.0, 180, 360),
                      (7.3 - h, C))], 7.3)
    g["V"] = ([seg(e, C, 3.95, 0, "hh"), seg(3.95, 0, 7.9 - e, C, "hh")], 7.9)
    g["W"] = ([seg(e, C, 3.2, 0, "hh"), seg(3.2, 0, 5.8, C, "hh"), seg(5.8, C, 8.4, 0, "hh"),
               seg(8.4, 0, 11.6 - e, C, "hh")], 11.6)
    g["X"] = ([*halves(seg(e * 1.1, C, 7.4 - e * 1.1, 0, "hh")),
               seg(e * 1.1, 0, 7.4 - e * 1.1, C, "hh")], 7.4)
    g["Y"] = ([seg(e * 1.1, C, 3.75, 4.5, "hn"), seg(7.5 - e * 1.1, C, 3.75, 4.5, "hn"),
               seg(3.75, 5.0, 3.75, 0)], 7.5)
    g["Z"] = ([seg(0.2, t, 6.7, t), seg(6.7 - e * 1.3, t, e * 1.3, b, "hh"), seg(0, b, 6.9, b)], 6.9)

    # Minuscules
    w = 6.0
    rx, ry, cy = (w - 2 * h) / 2, (X - 2 * h) / 2, X / 2
    cx = w / 2
    to_right = stroke(arc(cx, cy, rx, ry, 24, 336))
    to_left = stroke(arc(cx, cy, rx, ry, 156, -156))
    g["a"] = ([to_right, seg(w - h, X, w - h, 0)], w)
    g["b"] = ([seg(h, C, h, 0), to_left], w)
    g["c"] = ([stroke(arc(cx, cy, rx, ry, 48, 312))], 5.3)
    g["d"] = ([to_right, seg(w - h, C, w - h, 0)], w)
    g["e"] = ([seg(h, cy, w - h, cy), stroke(arc(cx, cy, rx, ry, 0, 314))], w)
    fx = 1.0 + h
    g["f"] = ([stroke((fx, 0), (fx, C - h - 1.9), arc(fx + 1.8, C - h - 1.9, 1.8, 1.9, 180, 72)),
               *halves(seg(0, xt, 3.6, xt), fx / 3.6)], 3.9)
    hook = D + h + 1.8
    g["g"] = ([to_right, stroke((w - h, X), (w - h, hook), arc(cx, hook, rx, 1.8, 0, -150))], w)
    aw = 5.8
    ar = (aw - 2 * h) / 2

    def arch(x):
        return stroke((x, xt - 2.7), (x, xt - 2.4), arc(x + ar, xt - 2.4, ar, 2.4, 180, 0),
                      (x + 2 * ar, 0))

    g["h"] = ([seg(h, C, h, 0), arch(h)], aw)
    ix = max(h, h * 1.25)
    dy = X + 2.0
    dotless = seg(ix, X, ix, 0)
    g["i"] = ([dotless, dot(ix, dy)], 2 * ix)
    g["ı"] = ([dotless], 2 * ix)
    jx = 1.6 + h
    g["j"] = ([stroke((jx, X), (jx, hook), arc(jx - 1.7, hook, 1.7, 1.8, 0, -95)), dot(jx, dy)],
              jx + ix)
    arm0, arm1 = (4.9, X), (h, 2.5)
    knee = lerp(arm0, arm1, 0.6)
    g["k"] = ([seg(h, C, h, 0), seg(*arm0, *arm1, "hn"), seg(*knee, 5.1, 0, "nh")], 5.8)
    g["l"] = ([seg(h, C, h, 0)], 2 * h)
    g["n"] = ([seg(h, X, h, 0), arch(h)], aw)
    mr = (4.9 - 2 * h) / 2
    arch1 = stroke((h, xt - 2.7), (h, xt - 2.4), arc(h + mr, xt - 2.4, mr, 2.4, 180, 0),
                   (h + 2 * mr, 0))
    g["m"] = ([seg(h, X, h, 0), arch1, *shift([arch1], 2 * mr)], 2 * h + 4 * mr)
    g["o"] = ([ring(3.1, cy, 3.1 - h, ry)], 6.2)
    g["p"] = ([seg(h, X, h, D), to_left], w)
    g["q"] = ([to_right, seg(w - h, X, w - h, D)], w)
    g["r"] = ([seg(h, X, h, 0), stroke((h, xt - 2.7), (h, xt - 2.4),
                                       arc(h + 2.1, xt - 2.4, 2.1, 2.4, 180, 62))], 3.9)
    g["s"] = ([ess(2.6, 2.6 - h, b, xt)], 5.2)
    g["t"] = ([stroke((fx, 9.1), (fx, h + 1.9), arc(fx + 1.7, h + 1.9, 1.7, 1.9, 180, 285)),
               *halves(seg(0, xt, 3.7, xt), fx / 3.7)], 4.0)
    g["u"] = ([stroke((h, X), (h, h + 2.4), arc(h + ar, h + 2.4, ar, 2.4, 180, 342)),
               seg(aw - h, X, aw - h, 0)], aw)
    g["v"] = ([seg(e, X, 3.0, 0, "hh"), seg(3.0, 0, 6.0 - e, X, "hh")], 6.0)
    g["w"] = ([seg(e, X, 2.6, 0, "hh"), seg(2.6, 0, 4.6, X, "hh"), seg(4.6, X, 6.6, 0, "hh"),
               seg(6.6, 0, 9.2 - e, X, "hh")], 9.2)
    g["x"] = ([*halves(seg(e * 1.15, X, 5.8 - e * 1.15, 0, "hh")),
               seg(e * 1.15, 0, 5.8 - e * 1.15, X, "hh")], 5.8)
    slope = (6.0 - e - 3.0) / X
    g["y"] = ([seg(e, X, 3.0, 0, "hh"), seg(6.0 - e, X, 3.0 + slope * D, D, "hh")], 6.0)
    g["z"] = ([seg(0.1, xt, 5.2, xt), seg(5.2 - e * 1.4, xt, e * 1.4, b, "hh"), seg(0, b, 5.4, b)],
              5.4)

    # Chiffres
    g["0"] = ([ring(3.4, 5, 3.4 - h, 5 - h)], 6.8)
    g["1"] = ([seg(0.4, 7.7, 2.6, C - h * 0.8), seg(2.6, C, 2.6, 0)], 2.6 + h)
    r = 3.2 - h
    g["2"] = ([stroke(arc(3.25, t - r, r, r, 160, -38), (e * 1.3, b)), seg(0, b, 6.5, b)], 6.5)
    m = 5.3
    g["3"] = ([stroke(arc(3.0, (t + m) / 2, 2.9 - h, (t - m) / 2, 148, -90), (2.3, m)),
               stroke((2.6, m), arc(3.0, (m + b) / 2, 3.3 - h, (m - b) / 2, 90, -152))], 6.3)
    g["4"] = ([seg(4.9, C, h * 1.4, 2.6, "hh"), seg(0.1, 2.6, 7.0, 2.6), seg(4.9, C, 4.9, 0)], 7.0)
    g["5"] = ([seg(1.0, t, 5.9, t), seg(1.3 + h * 0.4, t, 0.7 + h * 0.4, 4.6),
               stroke(arc(3.1, 3.25, 3.3 - h, 3.25 - h, 142, -152))], 6.4)
    six = [stroke(arc(h + 4.6, 3.3, 4.6, t - 3.3, 78, 180)), ring(3.4, 3.3, 3.4 - h, 3.3 - h, 180)]
    g["6"] = (six, 6.8)
    g["7"] = ([seg(0, t, 6.3, t), seg(6.3 - e, t, 2.2, 0, "hh")], 6.3)
    g["8"] = ([ring(3.4, (t + 5.2) / 2, 3.1 - h, (t - 5.2) / 2), ring(3.4, (5.2 + b) / 2, 3.4 - h,
                                                                     (5.2 - b) / 2, 90)], 6.8)
    g["9"] = ([replace(s, pts=[(6.8 - x, C - y) for x, y in s.pts]) for s in six], 6.8)

    # Ponctuation et signes
    lo = max(h * 1.25, 0.35) * 0.95
    g["."] = ([dot(ix, lo)], 2 * ix)
    g[":"] = ([dot(ix, 5.4), dot(ix, lo)], 2 * ix)
    tail = seg(ix * 1.2, 2 * lo * 0.8, ix * 0.5, -1.7)
    g[","] = ([tail], 2 * ix)
    g[";"] = ([dot(ix, 5.4), tail], 2 * ix)
    g["!"] = ([seg(ix, C, ix, 3.2), dot(ix, lo)], 2 * ix)
    g["?"] = ([stroke(arc(2.9, t - 2.35 + h * 0.3, 2.9 - h, 2.35 - h * 0.3, 160, -62), (2.9, 4.6),
                      (2.9, 3.2)), dot(2.9, lo)], 5.8)
    g["'"] = ([seg(h, C, h, 6.9)], 2 * h)
    g['"'] = ([seg(h, C, h, 6.9), seg(3 * h + 0.9, C, 3 * h + 0.9, 6.9)], 4 * h + 0.9)
    g["-"] = ([seg(0, 3.7, 3.5, 3.7)], 3.5)
    g["–"] = ([seg(0, 3.7, 5.5, 3.7)], 5.5)
    g["_"] = ([seg(0, -1.5, 6.0, -1.5)], 6.0)
    g["+"] = ([*halves(seg(0, 4.4, 6.2, 4.4)), seg(3.1, 7.5, 3.1, 1.3)], 6.2)
    g["="] = ([seg(0, 5.9, 6.0, 5.9), seg(0, 3.0, 6.0, 3.0)], 6.0)
    g["/"] = ([seg(e, 0, 4.9 - e, C, "hh")], 4.9)
    g["("] = ([stroke(arc(h + 3.2, 4.2, 3.2, 6.6, 118, 242))], 2.4 + h)
    g[")"] = ([stroke(arc(2.4 - 3.2, 4.2, 3.2, 6.6, 62, -62))], 2.4 + h)
    g["*"] = ([seg(2.2 + 2.0 * math.cos(math.radians(a)), 7.6 + 2.0 * math.sin(math.radians(a)),
                   2.2 - 2.0 * math.cos(math.radians(a)), 7.6 - 2.0 * math.sin(math.radians(a)))
               for a in (90, 30, 150)], 4.4)
    g["#"] = ([seg(2.0, 0.6, 2.9, 9.4), seg(5.2, 0.6, 6.1, 9.4), seg(0, 3.4, 7.7, 3.4),
               seg(0.3, 6.7, 8.0, 6.7)], 8.0)
    f = 0.72 * h  # signes à deux étages : trait fin
    g["%"] = ([thin(ring(1.9, 7.9, 1.9 - f, 2.1 - f)), thin(seg(1.9, 0, 7.1, C, "hh")),
               thin(ring(7.1, 2.1, 1.9 - f, 2.1 - f))], 9.0)
    g["@"] = (shift([thin(ring(5.2, 4.1, 2.1, 2.2, 0)),
                     thin(stroke((7.3, 6.4), (7.3, 3.3), arc(8.55, 3.3, 1.25, 1.4, 180, 360),
                                 arc(5.4, 3.6, 4.4, 5.0, 0, 300)))], f - 1.0), 8.8 + 2 * f)
    g["$"] = ([ess(3.35, 3.35 - h, b, t), thin(seg(3.35, C + 1.3, 3.35, C - h)),
               thin(seg(3.35, h, 3.35, -1.3))], 6.7)
    q = 1.7 + 0.6 * h
    chevron = [seg(q + 0.5, 6.2, 0.7 * h + 0.2, 3.7), seg(0.7 * h + 0.2, 3.7, q + 0.5, 1.2)]
    step = 1.2 + 2.6 * h
    g["«"] = ([*chevron, *shift(chevron, step)], q + 0.5 + step + 0.6 * h)
    qw = g["«"][1]
    g["»"] = ([replace(s, pts=[(qw - x, y) for x, y in s.pts]) for s in g["«"][0]], qw)
    g["°"] = ([thin(ring(1.5 + h * 0.8, C - 1.5 - h * 0.8, 1.5, 1.5))], 3.0 + 1.6 * h)
    g["€"] = ([*shift([stroke(arc(4.3, 5, 4.3 - h, 5 - h, 50, 310))], 0.7), seg(0, 5.9, 5.2, 5.9),
               seg(0, 3.7, 4.9, 3.7)], 8.0)
    g["&"] = ([stroke(arc(3.1, 7.7, 2.0, t - 7.7, 205, -48), (1.7, 4.4),
                      arc(3.0, 2.75, 3.0 - h, 2.75 - h, 128, 350)), seg(1.6, 6.9, 7.3, 0, "nh")], 7.9)

    # Lettres accentuées et ligatures
    def over(base: str, accent: str) -> tuple[list[Stroke], float]:
        body, width = g["ı" if base == "i" else base]
        top = (C if base.isupper() else X) + 0.75
        mid = {"a": 3.0, "d": 3.0}.get(base, width / 2)
        a = 0.72 * h
        s = 0.5 * a  # épaisseur horizontale prise par un accent oblique
        if accent == "acute":
            extra = [seg(mid + 0.9 + s, top + 2.2, mid - 0.5, top + 0.2)]
        elif accent == "grave":
            extra = [seg(mid - 0.9 - s, top + 2.2, mid + 0.5, top + 0.2)]
        elif accent == "circ":
            extra = [seg(mid - 1.7 - s, top + 0.3, mid, top + 2.0),
                     seg(mid, top + 2.0, mid + 1.7 + s, top + 0.3)]
        elif accent == "uml":
            gap = 0.55 + 1.25 * h
            extra = [dot(mid - gap, top + 1.0), dot(mid + gap, top + 1.0)]
        elif accent == "tilde":
            extra = [stroke([(mid + 0.38 * k - 1.9, top + 1.05 + 0.42 * math.sin(k * math.pi / 5))
                             for k in range(11)])]
        elif accent == "ring":
            extra = [ring(mid, top + 1.3, 1.0 + 0.3 * a, 1.0 + 0.3 * a)]
        else:  # cédille
            extra = [seg(mid + 0.5, b, mid - 0.7, D + 0.2)]
        if accent != "uml":
            extra = [thin(x) for x in extra]
        # Lettre étroite (î, ï...) : la chasse suit l'accent, qui sinon toucherait la voisine.
        lo = min(x for k in extra for x, _ in k.pts) - 1.25 * h
        hi = max(x for k in extra for x, _ in k.pts) + 1.25 * h
        pad = max(0.0, -lo, hi - width)
        return shift([*body, *extra], pad), width + 2 * pad

    table = {
        "acute": ("éáíóúýÉÁÍÓÚÝ", "eaiouyEAIOUY"), "grave": ("èàìòùÈÀÌÒÙ", "eaiouEAIOU"),
        "circ": ("êâîôûÊÂÎÔÛ", "eaiouEAIOU"), "uml": ("ëäïöüÿËÄÏÖÜŸ", "eaiouyEAIOUY"),
        "tilde": ("ñãõÑÃÕ", "naoNAO"), "ring": ("åÅ", "aA"), "cedil": ("çÇ", "cC"),
    }
    for accent, (chars, bases) in table.items():
        for ch, base in zip(chars, bases):
            g[ch] = over(base, accent)
    oe = g["o"][1] - 2 * h
    g["œ"] = ([*g["o"][0], *shift(g["e"][0], oe)], oe + w)
    g["æ"] = ([to_right, *shift([*g["e"][0]], w - 2 * h)], 2 * w - 2 * h)
    g["Œ"] = ([*g["O"][0], *shift(g["E"][0], 8.7 - 2.4 * h)], 14.7 - 2.4 * h)
    g["Æ"] = ([seg(e, 0, 5.2, C, "hh"), seg(2.2, 3.0, 5.6, 3.0), seg(5.6, 0, 5.6, C),
               *shift(g["E"][0][1:], 5.6 - h)], 11.6 - h)
    g["ø"] = ([*g["o"][0], seg(0.5, -0.5, 5.7, X + 0.5)], 6.2)
    g["Ø"] = ([*g["O"][0], seg(0.9, -0.5, 7.8, C + 0.5)], 8.7)
    return g


def ess(cx, rx, low, high) -> Stroke:
    m = low + (high - low) * 0.52
    return stroke(arc(cx, (high + m) / 2, rx * 0.95, (high - m) / 2, 38, 270),
                  arc(cx, (m + low) / 2, rx, (m - low) / 2, 90, -142))


# --- Du trait aux objets de broderie --------------------------------------------------------------


def tangents(s: Stroke) -> list[Pt]:
    seg = [math.atan2(b[1] - a[1], b[0] - a[0]) for a, b in zip(s.pts, s.pts[1:])]
    for i in range(1, len(seg)):
        while seg[i] - seg[i - 1] > math.pi:
            seg[i] -= 2 * math.pi
        while seg[i] - seg[i - 1] < -math.pi:
            seg[i] += 2 * math.pi
    out = [seg[0]]
    for i in range(1, len(seg)):
        out.append((seg[i - 1] + seg[i]) / 2)
    out.append(seg[-1])
    if len(seg) > 2:  # bout d'un arc : tangente extrapolée
        if 0 < abs(seg[1] - seg[0]) < 0.4:
            out[0] = seg[0] - (seg[1] - seg[0]) / 2
        if 0 < abs(seg[-1] - seg[-2]) < 0.4:
            out[-1] = seg[-1] + (seg[-1] - seg[-2]) / 2
    return [(math.cos(a), math.sin(a)) for a in out]


def rails(s: Stroke, h: float) -> tuple[list[Pt], list[Pt], list[int]]:
    """Rails gauche et droit (sens du trait) et indices des barreaux."""
    if s.cut0 == "d":  # point rond : deux arcs dont les bouts gardent une largeur
        (x, y0), (_, y1) = s.pts
        r = max(h * 1.25, 0.35)
        cy = (y0 + y1) / 2
        assert s.w == 1.0
        left = arc(x, cy, r, r, 64, -64)
        right = arc(x, cy, r, r, 116, 244)
        return left, right, list(range(0, len(left), 2))
    h *= s.w
    left, right = [], []
    tan = tangents(s)
    last = len(s.pts) - 1
    for i, ((x, y), (tx, ty)) in enumerate(zip(s.pts, tan)):
        a, b = (x - ty * h, y + tx * h), (x + ty * h, y - tx * h)
        if (i == 0 and s.cut0 == "h") or (i == last and s.cut1 == "h"):
            a = (a[0] + tx * (y - a[1]) / ty, y)
            b = (b[0] + tx * (y - b[1]) / ty, y)
        left.append(a)
        right.append(b)
    keep = {0, last} | {m for m in s.marks if m <= last}
    since = 0
    for i in range(1, last):
        since += 1
        if i in keep:
            since = 0
        elif since >= 3 and i + 1 not in keep and i + 2 not in keep:
            keep.add(i)
            since = 0
    return left, right, sorted(keep)


def resample(pts: list[Pt], step=0.35) -> list[Pt]:
    out = [pts[0]]
    for a, b in zip(pts, pts[1:]):
        n = max(1, math.ceil(math.dist(a, b) / step))
        out += [lerp(a, b, i / n) for i in range(1, n + 1)]
    return out


JUMP = 60.0  # un saut coûte autant que 60 mm de passage caché


def plan(strokes: list[Stroke], h: float, over_sewn: bool):
    """Ordre et sens de couture : programmation dynamique exacte sur les traits déjà cousus.

    Renvoie [(indice, inversé, passage caché avant ce trait ou None)]. `over_sewn` autorise un
    passage sur un trait déjà cousu (police en point droit : le fil y est de toute façon visible).
    """
    n = len(strokes)
    samples = [resample(s.pts) for s in strokes]
    nodes = [(i, p) for i, pts in enumerate(samples) for p in pts]
    first = []
    at = 0
    for pts in samples:
        first.append(at)
        at += len(pts)
    reach = max(h * 0.95, 0.25)
    adj: list[list[tuple[int, float]]] = [[] for _ in nodes]
    for a, (i, p) in enumerate(nodes):
        for c in range(a + 1, len(nodes)):
            j, q = nodes[c]
            d = math.dist(p, q)
            if (i == j and c == a + 1) or (i != j and d <= reach):
                adj[a].append((c, d))
                adj[c].append((a, d))
    ends = [(first[i], first[i] + len(samples[i]) - 1) for i in range(n)]

    memo: dict[tuple[int, int], dict[int, tuple[float, list[int]]]] = {}

    def travel(sewn: int, source: int):
        """Plus courts chemins depuis `source` sans passer sur un trait cousu."""
        key = (sewn, source)
        if key in memo:
            return memo[key]
        dist = {source: 0.0}
        prev: dict[int, int] = {}
        heap = [(0.0, source)]
        while heap:
            d, u = heapq.heappop(heap)
            if d > dist[u]:
                continue
            for v, w in adj[u]:
                if not over_sewn and sewn >> nodes[v][0] & 1:
                    continue
                if d + w < dist.get(v, 1e18) - 1e-12:
                    dist[v] = d + w
                    prev[v] = u
                    heapq.heappush(heap, (d + w, v))
        out = {}
        for pair in ends:
            for target in pair:
                if target in dist:
                    path = [target]
                    while path[-1] != source:
                        path.append(prev[path[-1]])
                    out[target] = (dist[target], path[::-1])
        memo[key] = out
        return out

    # état : (traits cousus, nœud où est l'aiguille)
    best: dict[tuple[int, int], tuple[float, list]] = {}
    for i in range(n):
        for rev in (False, True):
            start, stop = ends[i][::-1] if rev else ends[i]
            x, y = nodes[start][1]
            cost = 0.15 * x + 0.05 * abs(y)  # entrer à gauche, près de la ligne de base
            state = (1 << i, stop)
            if state not in best or cost < best[state][0] - 1e-9:
                best[state] = (cost, [(i, rev, None)])
    for sewn in range(1, 1 << n):
        for stop in range(len(nodes)):
            if (sewn, stop) not in best:
                continue
            cost, steps = best[(sewn, stop)]
            for i in range(n):
                if sewn >> i & 1:
                    continue
                for rev in (False, True):
                    start, end = ends[i][::-1] if rev else ends[i]
                    way = travel(sewn, stop).get(start)
                    gap = math.dist(nodes[stop][1], nodes[start][1])
                    extra, path = (JUMP + 3 * gap, None) if way is None else (way[0], way[1])
                    if gap <= reach:
                        extra, path = gap, None  # bouts voisins : rien à ajouter
                    state = (sewn | 1 << i, end)
                    if state not in best or cost + extra < best[state][0] - 1e-9:
                        best[state] = (cost + extra, [*steps, (i, rev, path)])
    full = (1 << n) - 1
    right = max(p[0] for _, p in nodes)
    finals = [(c + 0.15 * (right - nodes[e][1][0]) + 0.05 * abs(nodes[e][1][1]), e, s)
              for (sewn, e), (c, s) in best.items() if sewn == full]
    _, _, steps = min(finals, key=lambda f: (f[0], f[1]))
    return [(i, rev, None if path is None else [nodes[k][1] for k in path])
            for i, rev, path in steps]


def um(p: Pt, dx: float) -> list[int]:
    return [round((p[0] + dx) * 1000), round(p[1] * 1000)]


def path_json(pts: list[Pt], closed: bool, dx: float) -> dict:
    nodes = []
    for p in pts:
        pos = um(p, dx)
        if not nodes or nodes[-1]["pos"] != pos:
            nodes.append({"pos": pos})
    return {"closed": closed, "nodes": nodes}


def simplify(pts: list[Pt], tol=0.02) -> list[Pt]:
    if len(pts) < 3:
        return pts
    a, b = pts[0], pts[-1]
    length = math.dist(a, b)
    worst, at = -1.0, 0
    for i in range(1, len(pts) - 1):
        p = pts[i]
        d = (abs((b[0] - a[0]) * (a[1] - p[1]) - (a[0] - p[0]) * (b[1] - a[1])) / length
             if length > 1e-9 else math.dist(a, p))
        if d > worst:
            worst, at = d, i
    if worst <= tol:
        return [a, b]
    return simplify(pts[:at + 1], tol)[:-1] + simplify(pts[at:], tol)


SATIN = {
    "type": "satin", "density": 400, "pullCompensation": 150, "centerUnderlay": True,
    "maxWidth": 9000, "maxWidthHard": 48000, "shortStitch": 3, "underlayMode": 1,
}


def running(repeats: int, style: int, length: int) -> dict:
    return {"type": "running", "stitchLength": length, "minLength": 400, "repeats": repeats,
            "style": style, "stemOffset": 300, "chordTolerance": 0}


def trimmed(pts: list[Pt], cut=0.45) -> list[Pt]:
    """Passage raccourci aux deux bouts : ses extrémités sont déjà des points d'aiguille."""
    length = sum(math.dist(a, b) for a, b in zip(pts, pts[1:]))
    if length < 3 * cut:
        return []
    out, at = [], 0.0
    for a, b in zip(pts, pts[1:]):
        d = math.dist(a, b)
        for want in (cut, length - cut):
            if at <= want < at + d:
                out.append(lerp(a, b, (want - at) / d))
        if cut < at + d < length - cut:
            out.append(b)
        at += d
    return out


def glyph_json(strokes: list[Stroke], width: float, h: float, satin: bool, bearing: float) -> dict:
    vectors, embroideries = [], []

    def add(paths: list[dict], params: dict):
        vid = 2 * len(vectors) + 1
        vectors.append({"id": vid, "name": "", "rgb": [0, 0, 0], "paths": paths})
        embroideries.append({"id": vid + 1, "name": "", "sourceVector": vid, "rgb": [0, 0, 0],
                             "intent": 1, "join": 2, "params": params})

    def line(pts: list[Pt], params: dict):
        add([{"outer": path_json(simplify(pts), False, bearing), "holes": []}], params)

    for index, reverse, way in plan(strokes, h, not satin):
        s = strokes[index]
        way = trimmed(way) if way is not None else []
        if len(way) > 1:
            line(way, running(1, 0, 1800))
        if not satin:
            if s.cut0 == "d":  # point sur un i : petite barre cousue trois fois
                line(s.pts[::-1] if reverse else s.pts, running(1, 1, 2000))
                continue
            line(s.pts[::-1] if reverse else s.pts, running(1, 1, 1200 if len(s.pts) > 2 else 1800))
            continue
        a, c, marks = rails(s, h)
        if reverse:
            a, c = c[::-1], a[::-1]
            marks = [len(a) - 1 - m for m in reversed(marks)]
        if s.ring:  # l'anneau se referme sur lui-même : contour extérieur et trou séparés
            loops = [a[:-1], c[:-1]]
            loops.sort(key=lambda p: -abs(area(p)))
            outer, hole = loops
            paths = [{"outer": path_json(outer, True, bearing),
                      "holes": [path_json(hole, True, bearing)]}]
        else:
            paths = [{"outer": path_json(a + c[::-1], True, bearing), "holes": []}]
        rungs = [{"ax": um(a[m], bearing)[0], "ay": um(a[m], bearing)[1],
                  "bx": um(c[m], bearing)[0], "by": um(c[m], bearing)[1]} for m in marks]
        add(paths, {**SATIN, "railA": path_json(a, False, bearing),
                    "railB": path_json(c, False, bearing), "rungs": rungs})
    return {"advance": round((width + 2 * bearing) * 1000), "schemaVersion": SCHEMA,
            "vectorObjects": vectors, "embroideryObjects": embroideries}


def area(p: list[Pt]) -> float:
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(p, p[1:] + p[:1])) / 2


# --- Crénage --------------------------------------------------------------------------------------

BAND = 0.5


def profile(strokes: list[Stroke], h: float) -> dict[int, tuple[float, float]]:
    """Bords gauche et droit de la lettre par bande horizontale."""
    out: dict[int, tuple[float, float]] = {}
    for s in strokes:
        half = h * (1.25 if s.cut0 == "d" else s.w)
        for x, y in resample(s.pts, 0.2):
            for k in range(math.floor((y - half) / BAND), math.floor((y + half) / BAND) + 1):
                lo, hi = out.get(k, (1e9, -1e9))
                out[k] = (min(lo, x - half), max(hi, x + half))
    return out


def kerning(glyphs, h: float, bearing: float) -> dict[str, int]:
    letters = [c for c in glyphs if c.isalpha() or c in ".,'-"]
    prof = {c: profile(glyphs[c][0], h) for c in letters}
    target = 2 * bearing  # écart de deux fûts voisins
    pairs = {}
    for a in letters:
        for b in letters:
            if a.isupper() is False and b.isupper() and a.isalpha():
                continue  # minuscule puis capitale : pas de crénage
            gap = 1e9
            for k, (_, hi) in prof[a].items():
                for d in range(-3, 4):  # voisinage vertical : pas d'accroche en biais
                    if k + d in prof[b]:
                        side = glyphs[a][1] - hi + prof[b][k + d][0]
                        gap = min(gap, side + target + 0.12 * d * d)
            if gap > 1e8:
                continue  # rien en face (apostrophe et point) : chasses normales
            adjust = -min(gap - target, 1.6)
            if adjust < -0.45:
                pairs[a + b] = round(adjust * 20) * 50
    return pairs


# --- Polices --------------------------------------------------------------------------------------

FONTS = [
    dict(file="OpenStitchSatin.osfont", name="OpenStitch Satin", h=0.65, satin=True, bearing=0.75,
         lo=8000, hi=50000,
         description="Lettres droites en colonnes satin de largeur constante (13 % de la hauteur "
                     "de capitale), passages cachés sous le satin."),
    dict(file="OpenStitchFil.osfont", name="OpenStitch Fil", h=0.2, satin=False, bearing=0.85,
         lo=4000, hi=20000,
         description="Lettres d'un seul trait en point triple, pour les petits textes où une "
                     "colonne satin serait trop étroite."),
]


def build(font: dict) -> str:
    glyphs = draw(font["h"])
    out = {
        "format": "openstitch-font", "version": 1, "name": font["name"],
        "author": "Contributeurs OpenStitch", "license": "Apache-2.0",
        "description": font["description"], "capHeight": 10000, "minCapHeight": font["lo"],
        "maxCapHeight": font["hi"], "spaceAdvance": 3800,
        "kerning": kerning(glyphs, font["h"], font["bearing"]),
        "glyphs": {c: glyph_json(s, w, font["h"], font["satin"], font["bearing"])
                   for c, (s, w) in sorted(glyphs.items())},
    }
    return json.dumps(out, ensure_ascii=False, separators=(",", ":"), sort_keys=True) + "\n"


def main() -> int:
    check = "--check" in sys.argv[1:]
    status = 0
    for font in FONTS:
        path = ROOT / "resources" / "fonts" / font["file"]
        text = build(font)
        if check:
            same = path.is_file() and path.read_text(encoding="utf-8") == text
            print(f"{path.name} : {'à jour' if same else 'DIFFÉRENT'}")
            status |= 0 if same else 1
        else:
            path.write_text(text, encoding="utf-8", newline="\n")
            data = json.loads(text)
            print(f"{path.name} : {len(data['glyphs'])} lettres, {len(data['kerning'])} paires, "
                  f"{len(text) // 1024} Kio")
    return status


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    raise SystemExit(main())
