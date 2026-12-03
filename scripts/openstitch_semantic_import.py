#!/usr/bin/env python3
"""Import openstitch.semantic/1 masks as native editable OSP vector objects."""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from openstitch_semantic import validate


def call(cli, *args):
    r = subprocess.run([cli, *args, "--json"], text=True, capture_output=True,
                       encoding="utf-8", timeout=180, check=False)
    if r.returncode:
        raise RuntimeError(f"OpenStitch {args[:2]} failed: {r.stderr[:400]} {r.stdout[:400]}")
    data = json.loads(r.stdout)
    if data.get("ok") is False:
        raise RuntimeError(str(data))
    return data


def _boundary_segments(edges):
    """Trace directed cell edges with the filled area on the right."""
    steps = ((1, 0), (0, 1), (-1, 0), (0, -1))
    visited = set()
    for start in edges:
        if start in visited:
            continue
        x, y, direction = start
        vertices = []
        while True:
            visited.add((x, y, direction))
            dx, dy = steps[direction]
            x, y = x + dx, y + dy
            # At a corner contact, turn around the current pixel first.
            for turn in (1, 0, -1):
                next_direction = (direction + turn) % 4
                if (x, y, next_direction) in edges:
                    break
            if direction != next_direction:
                vertices.append(f"{x},{y}")
            direction = next_direction
            if (x, y, direction) == start:
                break
        yield "M " + " L ".join(vertices) + " Z"


def mask_to_svg(source, destination, width_px, height_px, width_mm, height_mm):
    try:
        import cv2
        import numpy as np
    except ImportError as exc:
        raise RuntimeError("pip install opencv-python-headless required") from exc
    bitmap = cv2.imread(str(source), cv2.IMREAD_UNCHANGED)
    if bitmap is None or bitmap.shape[:2] != (height_px, width_px):
        raise ValueError(f"Invalid mask size: {source}")
    if bitmap.ndim == 2:
        binary = bitmap > 127
    elif bitmap.shape[2] == 4:
        binary = bitmap[:, :, 3] > 127
    else:
        binary = cv2.cvtColor(bitmap, cv2.COLOR_BGR2GRAY) > 127
    count, labels = cv2.connectedComponents(binary.astype("uint8"), connectivity=4)
    if count == 1:
        raise ValueError(f"Empty mask: {source}")

    # Emit only exposed cell edges. Keep each component in its own SVG path
    # so the importer groups its holes without mixing corner-touching components.
    padded = np.pad(binary, 1)
    neighbours = (padded[:-2, 1:-1], padded[1:-1, 2:],
                  padded[2:, 1:-1], padded[1:-1, :-2])
    edges = [dict() for _ in range(count)]
    for direction, (neighbour, (dx, dy)) in enumerate(
            zip(neighbours, ((0, 0), (1, 0), (1, 1), (0, 1)))):
        ys, xs = np.nonzero(binary & ~neighbour)
        for y, x, label in zip(ys.tolist(), xs.tolist(), labels[ys, xs].tolist()):
            edges[label][x + dx, y + dy, direction] = None

    paths = ['<path fill-rule="evenodd" d="' + " ".join(_boundary_segments(component)) + '"/>'
             for component in edges[1:]]
    destination.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width_mm}mm" '
        f'height="{height_mm}mm" viewBox="0 0 {width_px} {height_px}">' +
        "".join(paths) + "</svg>", encoding="utf-8")
    return len(paths)


def ordering(regions):
    indexed = {r["semantic_id"]: r for r in regions}
    parents = {sid: set() for sid in indexed}
    for r in regions:
        sid = r["semantic_id"]
        for above in r.get("under", []):
            parents[above].add(sid)
        for below in r.get("over", []):
            parents[sid].add(below)
    result, done = [], set()
    while len(done) != len(indexed):
        ready = sorted(sid for sid in indexed if sid not in done and parents[sid] <= done)
        if not ready:
            raise ValueError("Occlusion cycle")
        sid = ready[0]
        done.add(sid)
        result.append(indexed[sid])
    return result


def import_manifest(source, output, cli):
    manifest = json.loads(source.read_text(encoding="utf-8"))
    validation = validate(manifest, source.parent)
    if not validation["ok"]:
        raise ValueError(json.dumps(validation["errors"]))
    sidecar = output.with_suffix(".semantic.json")
    if output.exists() or sidecar.exists():
        raise FileExistsError("Output or sidecar already exists")
    src = manifest["source_image"]
    design = manifest["design"]
    with tempfile.TemporaryDirectory(prefix="openstitch-semantic-") as tmp:
        folder = Path(tmp)
        project = folder / "stage.osp"
        call(cli, "project", "new", str(project), "--width-mm",
             str(design["width_mm"] + 2), "--height-mm", str(design["height_mm"] + 2))
        result = {}
        for i, r in enumerate(ordering(manifest["regions"])):
            intent = r.get("stitch_intent")
            if r.get("decision", "keep") != "keep" or intent in (None, "unstitched"):
                continue
            if intent not in ("tatami", "running", "auto_satin"):
                raise ValueError(f"Unsupported stitch intent without guides: {intent}")
            sid = r["semantic_id"]
            if len("sem:" + sid) > 118:
                raise ValueError(f"Semantic name exceeds OSP limit: {sid}")
            svg = folder / f"mask_{i:04}.svg"
            mask_to_svg((source.parent / r["mask_path"]).resolve(), svg,
                        src["width_px"], src["height_px"],
                        design["width_mm"], design["height_mm"])
            imported = call(cli, "project", "op", str(project), "import_svg",
                            "--arg", f"file={svg}", "--arg",
                            f'stitch_type={"running" if intent == "running" else "tatami"}',
                            "--arg", f'rgb={r.get("thread_rgb", "#5078C8")}',
                            "--arg", f"name=sem:{sid}")
            ids = imported["outcomes"][0]["result"]["created"]
            if not ids:
                raise ValueError(f"No objects generated: {sid}")
            if intent == "auto_satin":
                for ident in ids:
                    call(cli, "project", "op", str(project), "auto_satin",
                         "--arg", f"object={ident}", "--arg", "strategy=skeleton")
            result[sid] = {"ids": ids, "family": r["family"],
                           "parent_id": r.get("parent_id"), "mask_path": r["mask_path"]}
        if not result:
            raise ValueError("No stitchable regions")
        if not call(cli, "project", "inspect", str(project))["embroidery_objects"]:
            raise ValueError("Empty OSP")
        os.replace(project, output)
    sidecar.write_text(json.dumps({"schema": "openstitch.semantic-map/1",
                                   "objects": result}, sort_keys=True, indent=2) + "\n",
                       encoding="utf-8")
    return {"schema": "openstitch.semantic-import/1", "osp": str(output),
            "mapping": str(sidecar), "objects": result}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--cli", default=os.environ.get("OPENSTITCH_CLI", "openstitch-cli"))
    args = parser.parse_args()
    try:
        print(json.dumps(import_manifest(args.manifest.resolve(), args.out.resolve(), args.cli),
                         sort_keys=True))
        return 0
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
