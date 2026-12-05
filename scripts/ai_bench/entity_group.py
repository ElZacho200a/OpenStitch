# SPDX-License-Identifier: Apache-2.0
"""Regroupement *post hoc* de regions en entites (SEG-ENTITY-01, piste sans nouveau modele).

Entree : les regions d'un backend (masques SAM 2.1 qui se recouvrent). Sortie : des regions
« entite » supplementaires, chacune union de plusieurs morceaux ; les regions d'origine restent
(hierarchie entite -> parties, les parties ne sont pas perdues).

Methode, purement geometrique et deterministe :

1. Partition visible : chaque pixel prend la plus petite region qui le couvre (comme la carte
   d'etiquettes du backend SAM 2.1) ; les pixels non couverts forment l'etiquette 0. Les atomes
   sont les composantes 4-connexes de cette partition.
2. Fond : un atome qui touche au moins deux bords de l'image n'est jamais regroupe (tissu, ciel).
3. Agglomeration : on fusionne tant qu'une paire d'atomes (ou de groupes) adjacents verifie
   contact / min(perimetre_a, perimetre_b) >= CONTACT, en prenant toujours la paire au plus fort
   rapport. Les parties d'un meme objet s'emboitent (la neige borde la roche sur une grande part
   de son contour) ; deux objets distincts se touchent seulement (deux pommes rondes).

Seuil fixe AVANT mesure (2026-11-30) : CONTACT = 0,25, soit « le plus petit morceau passe au moins
un quart de son contour contre l'autre ». Ni appris ni ajuste sur le banc ; a revoir sur corpus reel.
Limite connue : une partie que le backend n'a pas detectee (tentacules fins absents des masques)
ne peut pas etre regroupee.
"""
from __future__ import annotations

from dataclasses import dataclass

from metrics import Grid, Region, count

CONTACT = 0.25
BORDER_SIDES_FOR_BACKGROUND = 2


@dataclass
class Atom:
    label: int  # region visible (0 = non couvert)
    pixels: list[int]
    sides: set[str]
    perimeter: int = 0


def visible_partition(grid: Grid, regions: list[Region]) -> list[int]:
    """Etiquette 1..n de la plus petite region couvrant chaque pixel (0 = aucune)."""
    labels = [0] * (grid.width * grid.height)
    order = sorted(range(len(regions)), key=lambda i: (-count(regions[i].mask), i))
    for i in order:
        for p, v in enumerate(grid.unpack(regions[i].mask)):
            if v:
                labels[p] = i + 1
    return labels


def atoms_of(grid: Grid, labels: list[int]) -> tuple[list[Atom], list[int]]:
    w, h = grid.width, grid.height
    owner = [-1] * (w * h)
    atoms: list[Atom] = []
    for start in range(w * h):
        if owner[start] >= 0:
            continue
        lab, k = labels[start], len(atoms)
        atom = Atom(lab, [], set())
        owner[start] = k
        stack = [start]
        while stack:
            p = stack.pop()
            atom.pixels.append(p)
            y, x = divmod(p, w)
            if x == 0:
                atom.sides.add("left")
            if x == w - 1:
                atom.sides.add("right")
            if y == 0:
                atom.sides.add("top")
            if y == h - 1:
                atom.sides.add("bottom")
            for ny, nx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1)):
                if 0 <= ny < h and 0 <= nx < w:
                    q = ny * w + nx
                    if owner[q] < 0 and labels[q] == lab:
                        owner[q] = k
                        stack.append(q)
        atoms.append(atom)
    return atoms, owner


def contacts(grid: Grid, atoms: list[Atom], owner: list[int]) -> dict[tuple[int, int], int]:
    """Longueur de frontiere commune (aretes de pixels 4-voisins) entre atomes ; remplit les perimetres."""
    w, h = grid.width, grid.height
    shared: dict[tuple[int, int], int] = {}
    for p in range(w * h):
        a = owner[p]
        y, x = divmod(p, w)
        for ny, nx in ((y, x + 1), (y + 1, x)):
            if nx >= w or ny >= h:
                continue
            b = owner[ny * w + nx]
            if a != b:
                atoms[a].perimeter += 1
                atoms[b].perimeter += 1
                key = (a, b) if a < b else (b, a)
                shared[key] = shared.get(key, 0) + 1
        # aretes du bord de l'image
        atoms[a].perimeter += (x == 0) + (x == w - 1) + (y == 0) + (y == h - 1)
    return shared


def group_regions(grid: Grid, regions: list[Region], contact: float = CONTACT) -> tuple[list[Region], dict]:
    """Regions « entite » (union d'au moins deux etiquettes visibles distinctes) et trace du calcul."""
    labels = visible_partition(grid, regions)
    atoms, owner = atoms_of(grid, labels)
    shared = contacts(grid, atoms, owner)
    background = {i for i, a in enumerate(atoms) if len(a.sides) >= BORDER_SIDES_FOR_BACKGROUND}

    # groupes courants : id -> membres, perimetre ; contacts entre groupes
    members = {i: [i] for i in range(len(atoms)) if i not in background}
    perim = {i: atoms[i].perimeter for i in members}
    links: dict[int, dict[int, int]] = {i: {} for i in members}
    for (a, b), n in shared.items():
        if a in members and b in members:
            links[a][b] = n
            links[b][a] = n
    merges = []
    while True:
        best = None
        for a in sorted(links):
            for b, n in links[a].items():
                if b <= a:
                    continue
                ratio = n / min(perim[a], perim[b])
                if ratio >= contact and (best is None or ratio > best[0]):
                    best = (ratio, a, b)
        if best is None:
            break
        ratio, a, b = best
        n = links[a].pop(b)
        links[b].pop(a)
        merges.append({"ratio": round(ratio, 4), "a_labels": sorted({atoms[i].label for i in members[a]}),
                       "b_labels": sorted({atoms[i].label for i in members[b]}), "contact_px": n})
        members[a] += members.pop(b)
        perim[a] = perim[a] + perim.pop(b) - 2 * n
        for c, m in links.pop(b).items():
            links[c].pop(b)
            links[a][c] = links[a].get(c, 0) + m
            links[c][a] = links[a][c]

    out: list[Region] = []
    for gid in sorted(members):
        labs = {atoms[i].label for i in members[gid]}
        if len(labs - {0}) < 2:
            continue  # un seul morceau visible : rien de nouveau par rapport aux regions d'origine
        flat = bytearray(grid.width * grid.height)
        for i in members[gid]:
            for p in atoms[i].pixels:
                flat[p] = 1
        out.append(Region(f"g{len(out)}", grid.pack(flat)))
    trace = {"contact_threshold": contact, "atoms": len(atoms), "background_atoms": len(background),
             "merges": merges, "groups": len(out)}
    return out, trace
