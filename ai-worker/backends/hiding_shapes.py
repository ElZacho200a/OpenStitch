# SPDX-License-Identifier: Apache-2.0
"""Retire du dessin les formes posees par erreur sur ce qu'elles cachent.

Le modele dessine parfois la bonne forme, puis la recouvre d'une autre : une lune jaune juste,
cachee par un croissant sombre de la meme taille. L'image source tranche : une forme dont le
retrait rapproche nettement le dessin de l'image est une erreur. Rien n'est redessine ni deplace,
et une forme utile n'est jamais retiree puisque son absence eloignerait le dessin de l'image.
"""
from __future__ import annotations

import io
import xml.etree.ElementTree as ET

from fidelity import BAD_DELTA_E, _lab, on_background
from svg_layers import DRAWABLE, NOT_RENDERED, SVG_NS, XLINK_NS, _local

# Taille du rendu de comparaison (cote du carre du modele) : la question porte sur des zones.
SIDE = 256
# Part de l'image qui doit devenir juste pour retirer une forme. En dessous, c'est un detail et la
# mesure ne suffit pas a decider.
MIN_GAIN = 0.005


def _drawables(root: ET.Element) -> list[tuple[ET.Element, ET.Element]]:
    """(parent, forme) dans l'ordre du dessin, ressources (degrades, decoupes...) exclues."""
    out = []

    def walk(el: ET.Element) -> None:
        for child in el:
            if _local(child.tag) in NOT_RENDERED:
                continue
            if _local(child.tag) in DRAWABLE:
                out.append((el, child))
            walk(child)
    walk(root)
    return out


def drop_hiding_shapes(svg: str, source, box, canvas: int, paper, render, check=lambda: None) -> tuple[str, int]:
    """(SVG corrige, nombre de formes retirees).

    `source` : image PIL RGB ; `box` : sa zone (x, y, l, h) dans le carre `canvas` du modele ;
    `render(svg, cote)` : octets PNG du carre ; `check` : appele a chaque essai (annulation)."""
    import numpy as np
    from PIL import Image

    k = SIDE / canvas
    x, y, w, h = box
    crop = (round(x * k), round(y * k), max(round(x * k) + 1, round((x + w) * k)),
            max(round(y * k) + 1, round((y + h) * k)))
    target = _lab(np.asarray(source.convert("RGB").resize((crop[2] - crop[0], crop[3] - crop[1]),
                                                          Image.Resampling.BOX)))

    def measure(root: ET.Element) -> tuple[float, float]:
        png = render(ET.tostring(root, encoding="unicode"), SIDE)
        drawing = on_background(Image.open(io.BytesIO(png)), paper).crop(crop)
        delta = np.sqrt(((_lab(np.asarray(drawing)) - target) ** 2).sum(axis=-1))
        return float((delta > BAD_DELTA_E).mean()), float(delta.mean())

    ET.register_namespace("", SVG_NS)
    ET.register_namespace("xlink", XLINK_NS)
    root = ET.fromstring(svg)
    bad, mean = measure(root)
    dropped = 0
    # Du dessus vers le dessous : ce qui cache est au-dessus de ce qui est cache.
    for parent, shape in reversed(_drawables(root)):
        if bad < MIN_GAIN:
            break  # plus rien a gagner
        check()
        rank = list(parent).index(shape)
        parent.remove(shape)
        new_bad, new_mean = measure(root)
        if bad - new_bad >= MIN_GAIN and new_mean < mean:
            bad, mean = new_bad, new_mean
            dropped += 1
        else:
            parent.insert(rank, shape)
    return (ET.tostring(root, encoding="unicode") if dropped else svg), dropped
