#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Banc Unlimited-SVG : quand le modele redessine-t-il bien une image ?

Pour chaque image d'un dossier :
  - indicateur « aplats » (cout negligeable, calcule aussi par OpenStitch pour conseiller le moteur) :
    part des pixels couverts par les 16 couleurs dominantes (quantification 4 bits par canal) ;
  - avec --run : analyse complete par le worker (`--vllm-url` conseille), fidelite du dessin
    (`quality.bad_fraction`, part de l'image mal redessinee) et duree.
Sortie : un CSV, et un resume qui confronte l'indicateur a la fidelite mesuree.

    python scripts/bench/unlimited_svg_bench.py Broderies50 --out bench.csv
    python scripts/bench/unlimited_svg_bench.py Broderies50 --run --limit 12 --worker-python <py> \
        --model-dir <dossier> --vllm-url http://127.0.0.1:10000/v1 --out bench.csv
"""
from __future__ import annotations

import argparse
import csv
import json
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORKER = ROOT / "ai-worker" / "openstitch_ai_worker.py"


def flat_share(path: Path) -> float:
    """Part des pixels dans les 16 couleurs dominantes (image reduite a 256 px, 4 bits/canal)."""
    import numpy as np
    from PIL import Image

    with Image.open(path) as im:
        rgba = im.convert("RGBA")
        flat = Image.new("RGB", rgba.size, (255, 255, 255))
        flat.paste(rgba, mask=rgba.getchannel("A"))
    flat.thumbnail((256, 256))
    a = np.asarray(flat).astype(np.uint32) >> 4
    keys = (a[..., 0] << 8) | (a[..., 1] << 4) | a[..., 2]
    counts = np.sort(np.bincount(keys.ravel(), minlength=4096))[::-1]
    return float(counts[:16].sum() / counts.sum())


def edge_density(path: Path) -> float:
    """Part des pixels qui different nettement d'un voisin (pelage, hachures, photo : eleve)."""
    import numpy as np
    from PIL import Image

    with Image.open(path) as im:
        rgba = im.convert("RGBA")
        flat = Image.new("RGB", rgba.size, (255, 255, 255))
        flat.paste(rgba, mask=rgba.getchannel("A"))
    flat.thumbnail((256, 256))
    a = np.asarray(flat).astype(np.int32)
    dx = np.abs(a[:, 1:] - a[:, :-1]).sum(axis=-1)[:-1, :]
    dy = np.abs(a[1:, :] - a[:-1, :]).sum(axis=-1)[:, :-1]
    return float((np.maximum(dx, dy) > 48).mean())


def run_worker(path: Path, args) -> dict:
    job = Path(tempfile.mkdtemp(prefix="usvg-bench-"))
    try:
        shutil.copy(path, job / "input.png")
        cmd = [args.worker_python, str(WORKER), "--backend", "unlimited-svg", "--model-dir", args.model_dir,
               "--max-new-tokens", str(args.max_new_tokens)]
        if args.vllm_url:
            cmd += ["--vllm-url", args.vllm_url]
        p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                             text=True, encoding="utf-8")
        start = time.monotonic()
        p.stdin.write(json.dumps({"id": "p", "type": "predict", "job_dir": str(job),
                                  "protocol": "openstitch.ai.backend/1"}) + "\n")
        p.stdin.flush()
        result: dict = {}
        for line in p.stdout:
            msg = json.loads(line)
            if msg.get("type") in ("result", "error"):
                result = msg
                break
        p.stdin.write(json.dumps({"id": "s", "type": "shutdown", "protocol": "openstitch.ai.backend/1"}) + "\n")
        p.stdin.flush()
        p.wait(60)
        elapsed = time.monotonic() - start
        if result.get("type") != "result":
            return {"status": "echec", "detail": result.get("message", "?"), "seconds": round(elapsed)}
        q = result.get("quality") or {}
        return {"status": "ok", "seconds": round(elapsed), "masks": len(result.get("masks", [])),
                "bad_fraction": q.get("bad_fraction"), "mean_delta_e": q.get("mean_delta_e")}
    finally:
        shutil.rmtree(job, ignore_errors=True)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("images", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--run", action="store_true", help="lancer aussi le modele (long)")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--worker-python", default=sys.executable)
    ap.add_argument("--model-dir")
    ap.add_argument("--vllm-url")
    ap.add_argument("--max-new-tokens", type=int, default=30000)
    args = ap.parse_args(argv)
    images = sorted(p for p in args.images.iterdir() if p.suffix.lower() in (".png", ".jpg", ".jpeg"))
    if args.limit:
        images = images[: args.limit]
    rows = []
    for path in images:
        row = {"image": path.name, "flat_share": round(flat_share(path), 3),
               "edge_density": round(edge_density(path), 3)}
        if args.run:
            row.update(run_worker(path, args))
        rows.append(row)
        print(json.dumps(row, ensure_ascii=False), flush=True)
    fields = sorted({k for r in rows for k in r}, key=lambda k: (k != "image", k))
    with args.out.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
