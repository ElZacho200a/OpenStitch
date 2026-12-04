# SPDX-License-Identifier: Apache-2.0
"""Objets cliques -> fichier a calques OpenRaster (SEG-ENTITY-01 L7).

SAM separe les grands ensembles, la segmentation couleur d'OpenStitch garde les details : chaque
objet clique devient un calque detoure (transparent ailleurs) que `openstitch-cli project
digitize-layers` numerise SEUL, avec sa propre palette ; le calque du fond porte le reste de l'image.

Masque d'un objet : un clic sur son premier point `pos` et, parmi les trois candidats de SAM 2.1,
le premier qui contient tous ses points `pos` sans aucun point `neg` (ni point `pos` d'un autre
objet) ; a defaut, l'invite de tous ses points (inclure/exclure). C'est le geste d'un utilisateur qui
fait defiler les propositions puis ajoute des clics d'exclusion, simule par les points de
`points.json`. Les petits objets passent au-dessus des grands (ordre des calques = ordre de couture).

`--contours eau,rive` : ces objets sont nommes `nom [contours]` et cousus en traits (gravure),
les autres en aplats.

    python scripts/ai_bench/click_layers.py --corpus <dossier avec points.json> --out objets.ora \\
        --sam-models <dossier> --sam-python <python avec torch+sam2>
"""
from __future__ import annotations

import argparse
import json
import sys
import tempfile
import zipfile
from pathlib import Path
from xml.sax.saxutils import quoteattr

sys.path.insert(0, str(Path(__file__).resolve().parent))
import backends as bk  # noqa: E402
import metrics  # noqa: E402
import pngio  # noqa: E402
import points_probe as pp  # noqa: E402


def choose_masks(grid: metrics.Grid, regions: list[metrics.Region], entities: dict) -> list[tuple[str, int, str]]:
    """(nom, masque, comment) par entite : candidat d'un clic qui passe le test, sinon invite complete."""
    evaluated = pp.with_cross_negatives(entities)
    out = []
    for name, ent in evaluated.items():
        cands = sorted((r for r in regions if r.region_id.rsplit(":c", 1)[0] == name), key=lambda r: r.region_id)
        good = [r for r in cands if pp.entity_ok(ent, pp.best_region(grid, [r], ent))]
        if good:
            out.append((name, good[0].mask, "1 clic"))
            continue
        region = pp.pick(regions, name + "+", "score")
        if region is not None:
            out.append((name, region.mask, "clics inclure/exclure"))
    return out


def layer_stack(grid: metrics.Grid, chosen: list[tuple[str, int, str]]) -> list[tuple[str, int]]:
    """Calques du fond vers le dessus : reste, puis objets du plus grand au plus petit, sans recouvrement
    (un pixel appartient au plus petit objet qui le couvre)."""
    order = sorted(chosen, key=lambda c: (-metrics.count(c[1]), c[0]))
    owned = []
    taken = 0
    for name, mask, _ in reversed(order):  # du plus petit au plus grand
        own = mask & ~taken & grid.valid
        taken |= own
        owned.append((name, own))
    owned.reverse()
    return [("reste", grid.valid & ~taken)] + owned


def write_ora(path: Path, width: int, height: int, rgb: bytes, layers: list[tuple[str, bytes]]) -> None:
    """`layers` : (nom, masque 0/1 par pixel), du fond vers le dessus ; pixels hors masque transparents."""
    entries = []
    for k, (name, flat) in enumerate(layers):
        rgba = bytearray(width * height * 4)
        for i, keep in enumerate(flat):
            if keep:
                rgba[4 * i : 4 * i + 3] = rgb[3 * i : 3 * i + 3]
                rgba[4 * i + 3] = 255
        entries.append((name, f"data/calque{k:02d}.png", pngio.encode(width, height, "RGBA", bytes(rgba))))
    # stack.xml : le premier enfant est le calque du dessus
    xml = [f'<?xml version="1.0" encoding="UTF-8"?>\n<image version="0.0.5" w="{width}" h="{height}"><stack>']
    for name, src, _ in reversed(entries):
        xml.append(f"<layer name={quoteattr(name)} src={quoteattr(src)} x=\"0\" y=\"0\" visibility=\"visible\"/>")
    xml.append("</stack></image>\n")
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "image/openraster", compress_type=zipfile.ZIP_STORED)
        z.writestr("stack.xml", "".join(xml), compress_type=zipfile.ZIP_DEFLATED)
        for _, src, data in entries:
            z.writestr(src, data, compress_type=zipfile.ZIP_STORED)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--corpus", required=True, help="dossier contenant points.json et l'image PNG")
    ap.add_argument("--out", required=True, help="fichier .ora a produire")
    ap.add_argument("--sam-models", required=True)
    ap.add_argument("--sam-python")
    ap.add_argument("--contours", default="", help="objets cousus en traits, separes par des virgules")
    args = ap.parse_args(argv)

    corpus = Path(args.corpus)
    spec, data = pp.load_spec(corpus)
    w, h, ch, px = pngio.decode(data)
    rgb = px if ch == 3 else b"".join(px[i : i + 3] for i in range(0, len(px), ch))
    grid = metrics.Grid(w, h)
    with tempfile.TemporaryDirectory() as tmp:
        res = bk.Sam2(args.sam_models, python=args.sam_python).prompt(
            corpus / spec["image"], grid, Path(tmp), pp.prompts_for(spec["entities"]))
    if res.status != "ok":
        print(f"SAM indisponible : {res.reason}", file=sys.stderr)
        return 1
    chosen = choose_masks(grid, res.regions, spec["entities"])
    stack = layer_stack(grid, chosen)
    contours = {n for n in args.contours.split(",") if n}
    unknown = contours - set(spec["entities"]) - {"reste"}
    if unknown:
        print(f"objets inconnus : {', '.join(sorted(unknown))}", file=sys.stderr)
        return 2
    named = [(n + (" [contours]" if n in contours else ""), bytes(grid.unpack(m))) for n, m in stack]
    write_ora(Path(args.out), w, h, rgb, named)
    print(json.dumps({"ora": args.out, "calques": [n for n, _ in named],
                      "masques": {n: how for n, _, how in chosen}}, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
