# SPDX-License-Identifier: Apache-2.0
"""Test d'entites par points sur une image reelle sans masque or (SEG-ENTITY-01 L4).

Annoter un masque or d'une illustration reelle coute cher ; ce protocole demande seulement quelques
points par entite (`points.json`) :

    {"image": "source.png", "sha256": "...", "rights": {...},
     "entities": {"galion": {"pos": [[x, y], ...], "neg": [[x, y], ...]}, ...}}

Une entite est rendue en UNE region si une meme region contient tous ses points `pos` (des parties
de couleurs differentes : coque, voiles...) et aucun point `neg` (ciel entre les mats, nuage voisin).
C'est une condition necessaire, pas suffisante : une region trop large qui evite les points `neg`
passe. D'ou les images de controle a inspecter, une par configuration.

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


def entity_ok(entity: dict, found) -> bool:
    return bool(found and found[1] == len(entity["pos"]) and found[2] == 0)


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
    args = ap.parse_args(argv)

    corpus, out = Path(args.corpus), Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    spec, data = load_spec(corpus)
    w, h, ch, px = pngio.decode(data)
    rgb = px if ch == 3 else b"".join(px[i : i + 3] for i in range(0, len(px), ch))
    grid = metrics.Grid(w, h)
    case = {"case_id": corpus.name, "source": {"path": spec["image"], "sha256": ""}, "px_per_mm": args.px_per_mm}
    configs = ([("cielab", bk.Cielab(args.cli))] if args.cli else []) + [
        (f"sam2:{p}", bk.Sam2(args.sam_models, profile=p, python=args.sam_python)) for p in args.profiles.split(",")]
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
            for ename, ent in spec["entities"].items():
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
    (out / "results.json").write_text(json.dumps(rows, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
