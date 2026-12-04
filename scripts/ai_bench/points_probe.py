# SPDX-License-Identifier: Apache-2.0
"""Test d'entites par points sur une image reelle sans masque or (SEG-ENTITY-01 L4).

Annoter un masque or d'une illustration reelle coute cher ; ce protocole demande seulement quelques
points par entite (`points.json`) :

    {"image": "source.png", "sha256": "...", "rights": {...},
     "entities": {"galion": {"pos": [[x, y], ...], "neg": [[x, y], ...]}, ...}}

Une entite est rendue en UNE region si une meme region contient tous ses points `pos` (des parties
de couleurs differentes : coque, voiles...) et aucun point `neg` (ciel entre les mats, nuage voisin)
ni aucun point `pos` d'une autre entite (`with_cross_negatives`).
C'est une condition necessaire, pas suffisante : une region trop large qui evite les points `neg`
passe. D'ou les images de controle a inspecter, une par configuration.

Invites par clics (L6, requete `segment_points` du worker) : un seul clic par entite, sur son premier
point `pos` (« l'utilisateur clique sur l'objet »), puis l'un des trois masques candidats de SAM 2.1,
celui de meilleure IoU predite (`1clic-score`) ou le plus large (`1clic-large`). Le test porte sur les
AUTRES points, que le modele ne voit pas. `tous-points` donne tous les points en invite : borne haute
optimiste (le test relit les points de l'invite), pas une mesure de generalisation.
`1clic-un-des-3` : l'entite passe si l'UN des trois candidats passe (l'utilisateur les fait defiler) ;
borne haute d'un clic avec choix humain du candidat.

Une image n'entre dans le depot que si ses droits sont consignes dans `rights` (cas verse :
`tests/fixtures/ai-benchmark/galion-couchant-01`) ; sinon elle reste hors depot.

    python scripts/ai_bench/points_probe.py --corpus <dossier avec points.json> --out <dossier> \\
        --sam-models <dossier> --sam-python <python avec torch+sam2> [--cli <openstitch-cli>]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import backends as bk  # noqa: E402
import entity_group  # noqa: E402
import metrics  # noqa: E402
import pngio  # noqa: E402


def point_bit(grid: metrics.Grid, x: int, y: int) -> int:
    """Bit du pixel (x, y) dans un masque `Grid.pack` (un octet par pixel, colonne de garde)."""
    return 1 << (8 * (y * grid.stride + x))


def best_region(grid: metrics.Grid, regions: list[metrics.Region], entity: dict):
    """Region qui contient le plus de points `pos` et le moins de points `neg` (la plus petite a egalite).
    Retourne (region, pos, neg) ou None si aucune region ne touche un point `pos`."""
    best = None
    for r in regions:
        pos = sum(1 for x, y in entity["pos"] if r.mask & point_bit(grid, x, y))
        neg = sum(1 for x, y in entity["neg"] if r.mask & point_bit(grid, x, y))
        key = (pos - 10 * neg, -metrics.count(r.mask))
        if pos and (best is None or key > best[0]):
            best = (key, r, pos, neg)
    return None if best is None else best[1:]


def with_cross_negatives(entities: dict) -> dict:
    """Entites a evaluer : les points `pos` des AUTRES entites deviennent des `neg` (L6, 2026-12-01).
    Une region qui couvre le viaduc ET le train n'est pas le viaduc, meme sans point `neg` pose sur le
    train. Ne sert qu'a l'evaluation ; les invites par clics n'en recoivent rien."""
    return {name: {"pos": ent["pos"],
                   "neg": ent["neg"] + [p for other, o in entities.items() if other != name for p in o["pos"]]}
            for name, ent in entities.items()}


def entity_ok(entity: dict, found) -> bool:
    return bool(found and found[1] == len(entity["pos"]) and found[2] == 0)


def prompts_for(entities: dict) -> list[dict]:
    """Invites du worker : `nom` = un clic (premier point pos), `nom+` = tous les points pos/neg."""
    out = []
    for name, ent in entities.items():
        out.append({"id": name, "points": [ent["pos"][0]], "labels": [1]})
        out.append({"id": name + "+", "points": ent["pos"] + ent["neg"],
                    "labels": [1] * len(ent["pos"]) + [0] * len(ent["neg"])})
    return out


def pick(regions: list[metrics.Region], prompt_id: str, policy: str):
    """Candidat retenu pour une invite : meilleure IoU predite (`score`) ou le plus large (`large`)."""
    cands = [r for r in regions if r.region_id.rsplit(":c", 1)[0] == prompt_id]
    if not cands:
        return None
    if policy == "large":
        return max(cands, key=lambda r: (metrics.count(r.mask), r.region_id))
    return max(cands, key=lambda r: (r.score or 0.0, r.region_id))


def overlay(path: Path, grid: metrics.Grid, rgb: bytes, chosen: list) -> None:
    """Image de controle : source assombrie, region retenue de chaque entite en couleur."""
    colors = [(0, 255, 120), (255, 220, 0), (0, 200, 255), (255, 80, 200), (255, 140, 0), (160, 120, 255)]
    out = bytearray(v // 3 for v in rgb)
    for k, region in enumerate(chosen):
        if region is None:
            continue
        c = colors[k % len(colors)]
        for i, v in enumerate(grid.unpack(region.mask)):
            if v:
                for j in range(3):
                    out[3 * i + j] = (rgb[3 * i + j] + 2 * c[j]) // 3
    path.write_bytes(pngio.encode(grid.width, grid.height, "RGB", bytes(out)))


def load_spec(corpus: Path) -> tuple[dict, bytes]:
    """`points.json` et les octets de l'image ; refuse une image dont l'empreinte ne correspond pas."""
    spec = json.loads((corpus / "points.json").read_text(encoding="utf-8"))
    data = (corpus / spec["image"]).read_bytes()
    if "sha256" in spec and hashlib.sha256(data).hexdigest() != spec["sha256"]:
        raise ValueError(f"{corpus / spec['image']} : empreinte sha256 differente de points.json")
    return spec, data


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--corpus", required=True, help="dossier contenant points.json et l'image PNG")
    ap.add_argument("--out", required=True)
    ap.add_argument("--sam-models")
    ap.add_argument("--sam-python")
    ap.add_argument("--cli", help="openstitch-cli pour la baseline CIELAB (facultatif)")
    ap.add_argument("--profiles", default="balanced,detail,balanced+detail")
    ap.add_argument("--px-per-mm", type=float, default=4.0)
    ap.add_argument("--no-clicks", action="store_true", help="sans les invites par clics (L6)")
    args = ap.parse_args(argv)

    corpus, out = Path(args.corpus), Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    spec, data = load_spec(corpus)
    w, h, ch, px = pngio.decode(data)
    rgb = px if ch == 3 else b"".join(px[i : i + 3] for i in range(0, len(px), ch))
    grid = metrics.Grid(w, h)
    evaluated = with_cross_negatives(spec["entities"])
    case = {"case_id": corpus.name, "source": {"path": spec["image"], "sha256": ""}, "px_per_mm": args.px_per_mm}
    configs = ([("cielab", bk.Cielab(args.cli))] if args.cli else []) + [
        (f"sam2:{p}", bk.Sam2(args.sam_models, profile=p, python=args.sam_python)) for p in args.profiles.split(",") if p]
    rows = []
    for label, backend in configs:
        with tempfile.TemporaryDirectory() as tmp:
            t0 = time.perf_counter()
            res = backend.run(case, corpus, grid, Path(tmp))
            t_seg = time.perf_counter() - t0
        if res.status != "ok":
            rows.append({"config": label, "status": res.status, "reason": res.reason})
            continue
        variants = [(label, res.regions, {})]
        if label.startswith("sam2"):
            t0 = time.perf_counter()
            groups, trace = entity_group.group_regions(grid, res.regions)
            variants.append((label + "+regroupement", res.regions + groups,
                             {"t_regroupement_s": round(time.perf_counter() - t0, 1), "groupes": trace["groups"]}))
        for name, regions, extra in variants:
            row = {"config": name, "status": "ok", "regions": len(regions), "t_backend_s": round(t_seg, 1), **extra}
            chosen, ok = [], 0
            for ename, ent in evaluated.items():
                found = best_region(grid, regions, ent)
                good = entity_ok(ent, found)
                ok += good
                row[ename] = {"ok": good, "pos": found[1] if found else 0, "neg": found[2] if found else 0,
                              "of_pos": len(ent["pos"])}
                chosen.append(found[0] if found else None)
            row["entities_ok"] = f"{ok}/{len(spec['entities'])}"
            rows.append(row)
            overlay(out / (name.replace(":", "_").replace("+", "_") + ".png"), grid, rgb, chosen)
            print(f"{name}: {row['entities_ok']}")
    if args.sam_models and not args.no_clicks:
        sam = bk.Sam2(args.sam_models, python=args.sam_python)
        with tempfile.TemporaryDirectory() as tmp:
            t0 = time.perf_counter()
            res = sam.prompt(corpus / spec["image"], grid, Path(tmp), prompts_for(spec["entities"]))
            t_seg = round(time.perf_counter() - t0, 1)
        if res.status != "ok":
            rows.append({"config": "sam2:clics", "status": res.status, "reason": res.reason})
        else:
            for name, suffix, policy in (("sam2:1clic-score", "", "score"), ("sam2:1clic-large", "", "large"),
                                         ("sam2:1clic-un-des-3", "", "oracle"), ("sam2:tous-points", "+", "score")):
                row = {"config": name, "status": "ok", "t_backend_s": t_seg}
                chosen, ok = [], 0
                for ename, ent in evaluated.items():
                    if policy == "oracle":  # l'utilisateur fait defiler les candidats et garde le bon
                        cands = [r for r in res.regions if r.region_id.rsplit(":c", 1)[0] == ename]
                        good_ones = [r for r in cands if entity_ok(ent, best_region(grid, [r], ent))]
                        region = good_ones[0] if good_ones else pick(res.regions, ename, "score")
                    else:
                        region = pick(res.regions, ename + suffix, policy)
                    found = best_region(grid, [region], ent) if region else None
                    good = entity_ok(ent, found)
                    ok += good
                    row[ename] = {"ok": good, "pos": found[1] if found else 0, "neg": found[2] if found else 0,
                                  "of_pos": len(ent["pos"]), "area_px": metrics.count(region.mask) if region else 0}
                    chosen.append(region)
                row["entities_ok"] = f"{ok}/{len(spec['entities'])}"
                rows.append(row)
                overlay(out / (name.replace(":", "_") + ".png"), grid, rgb, chosen)
                print(f"{name}: {row['entities_ok']}")
    (out / "results.json").write_text(json.dumps(rows, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
