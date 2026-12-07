# SPDX-License-Identifier: Apache-2.0
"""Scene synthetique « entites et parties » du banc de segmentation (SEG-ENTITY-01).

Une entite (famille du manifeste) doit sortir comme UNE region, quelle que soit sa couleur ;
deux entites de meme couleur ne doivent pas fusionner. Cas couverts, CC0, deterministes :

- montagne multicolore (roche, neige, foret) : une entite, trois couleurs ;
- calamar : manteau et quatre tentacules SEPARES de meme couleur, oeil = trou ;
- arbre : tronc et houppier, le houppier partage la couleur de la foret de la montagne ;
- deux pommes rouges qui se touchent, sans frontiere de couleur entre elles ;
- aqueduc : un mur a trois arches ouvertes vers le bas (concavites, pas des trous) ;
- fond tissu : serge a deux tons proches, qui n'est pas un sujet.

Genere par `fixtures.py` (ne pas editer les PNG a la main) ; manifeste `entity-manifest.json`.
"""
from __future__ import annotations

import fixtures as fx

CASE_ID = "entity-synth-01"
MANIFEST = "entity-manifest.json"

FOREST = (60, 110, 60)
BARK = (90, 55, 30)
SQUID = (150, 60, 140)
APPLE = (200, 30, 30)
FABRIC_LIGHT, FABRIC_DARK = (222, 210, 190), (208, 195, 172)

# (semantic_id, famille = entite, genre, couleur, requis)
OBJECTS = [
    ("fabric.ground", "fabric", "area", FABRIC_LIGHT, False),
    ("mountain.rock", "mountain", "area", (120, 115, 110), True),
    ("mountain.snow", "mountain", "area", (245, 245, 245), True),
    ("mountain.forest", "mountain", "area", FOREST, True),
    ("aqueduct.stone", "aqueduct", "area", (190, 170, 130), True),
    ("tree.crown", "tree", "area", FOREST, True),
    ("tree.trunk", "tree", "area", BARK, True),
    ("squid.mantle", "squid", "area", SQUID, True),
    ("squid.tentacles", "squid", "area", SQUID, True),
    ("squid.eye", "squid", "area", (30, 20, 30), False),
    ("apple_left.fruit", "apple_left", "area", APPLE, True),
    ("apple_left.stem", "apple_left", "area", BARK, False),
    ("apple_right.fruit", "apple_right", "area", APPLE, True),
    ("apple_right.stem", "apple_right", "area", BARK, False),
]
MAIN_FAMILIES = ["mountain", "aqueduct", "tree", "squid", "apple_left", "apple_right"]
PROTECT_HOLES = {"squid.mantle"}  # l'oeil
RELATIONS = {
    "mountain.snow": {"over": ["mountain.rock"]},
    "mountain.forest": {"over": ["mountain.rock"]},
    "squid.eye": {"over": ["squid.mantle"]},
    "apple_right.fruit": {"over": ["apple_left.fruit"]},
}
SCENE_PLAN = [{"family": "mountain", "phrase": "a mountain"},
              {"family": "aqueduct", "phrase": "an aqueduct"},
              {"family": "tree", "phrase": "a tree"},
              {"family": "squid", "phrase": "a squid"},
              {"family": "apple_left", "phrase": "the left apple"},
              {"family": "apple_right", "phrase": "the right apple"}]


def _label(sid: str) -> int:
    return [o[0] for o in OBJECTS].index(sid) + 1


def _thick_line(canvas, x0, y0, x1, y1, label, half=1):
    for d in range(-half, half + 1):
        fx._line(canvas, x0 + d, y0, x1 + d, y1, label)


def render_labels() -> bytearray:
    """Carte d'etiquettes visibles, ordre de peinture = ordre de superposition."""
    W, H = fx.WIDTH, fx.HEIGHT
    c = bytearray(W * H)
    L = _label
    fx._rect(c, 0, 0, W, H, L("fabric.ground"))
    # montagne : triangle de roche, calotte de neige a bord dentele, bande de foret
    fx._fill_polygon(c, [(5, 215), (80, 35), (155, 215)], L("mountain.rock"))
    # neige et foret recolorent la roche seulement : pas d'eclat de roche le long des flancs
    rock = L("mountain.rock")
    for y in range(H):
        for x in range(W):
            if c[y * W + x] != rock:
                continue
            if y < 72 + (6 if (x // 6) % 2 else 0):  # bord dentele
                c[y * W + x] = L("mountain.snow")
            elif y >= 170:
                c[y * W + x] = L("mountain.forest")
    # aqueduc : tablier + mur, trois arches ouvertes vers le bas (concavites)
    fx._rect(c, 112, 14, 232, 24, L("aqueduct.stone"))
    fx._rect(c, 116, 24, 228, 58, L("aqueduct.stone"))
    for x0 in (128, 162, 196):
        fx._rect(c, x0, 34, x0 + 20, 58, L("fabric.ground"))
        fx._disc(c, x0 + 10, 34, 10, L("fabric.ground"))
    # arbre : tronc puis houppier de la meme couleur que la foret de la montagne
    fx._rect(c, 175, 150, 186, 216, L("tree.trunk"))
    fx._disc(c, 180, 130, 26, L("tree.crown"))
    # calamar : manteau, oeil (trou du manteau), quatre tentacules separes de meme couleur
    fx._fill_polygon(c, [(265, 66), (284, 84), (282, 124), (248, 124), (246, 84)], L("squid.mantle"))
    fx._disc(c, 265, 104, 3, L("squid.eye"))
    for x0, x1 in ((251, 238), (259, 254), (271, 276), (279, 293)):
        _thick_line(c, x0, 124, x1, 168, L("squid.tentacles"))
    # deux pommes rouges qui se touchent (aucune frontiere de couleur), queues couleur du tronc
    fx._rect(c, 234, 172, 237, 180, L("apple_left.stem"))
    fx._rect(c, 268, 172, 271, 180, L("apple_right.stem"))
    fx._disc(c, 235, 198, 18, L("apple_left.fruit"))
    fx._disc(c, 269, 198, 18, L("apple_right.fruit"))
    return c


def texture(label: int, x: int, y: int):
    """Serge du fond : bandes diagonales de 3 px, deux tons proches."""
    if label != _label("fabric.ground"):
        return None
    return FABRIC_DARK if ((x + y) // 3) % 2 else FABRIC_LIGHT


def build_entity_case():
    return fx.build_case(
        CASE_ID, OBJECTS, render_labels(), main_families=MAIN_FAMILIES, relations=RELATIONS,
        protect_holes=PROTECT_HOLES, scene_plan=SCENE_PLAN, texture=texture,
        notes="Entites et parties (SEG-ENTITY-01) : montagne multicolore, calamar a tentacules separes "
        "de meme couleur, arbre dont le houppier partage la couleur de la foret, deux pommes de meme "
        "couleur qui se touchent, aqueduc a arches, fond tissu en serge. Une entite = une famille.",
        extra_case={"fabric_texture": {"kind": "twill", "period_px": 6,
                                       "colors_rgb": [list(FABRIC_LIGHT), list(FABRIC_DARK)]}})
