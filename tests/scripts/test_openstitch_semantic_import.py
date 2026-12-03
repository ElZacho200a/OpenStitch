"""Tests for the semantic import agent bridge."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import openstitch_semantic_import as tool


class SemanticImportTest(unittest.TestCase):
    def test_occlusion_topological_sort(self):
        scene = [{"semantic_id": "front", "over": ["back"]},
                 {"semantic_id": "back"}]
        self.assertEqual([x["semantic_id"] for x in tool.ordering(scene)],
                         ["back", "front"])

    def test_reject_cycle(self):
        with self.assertRaises(ValueError):
            tool.ordering([{"semantic_id": "a", "under": ["b"]},
                           {"semantic_id": "b", "under": ["a"]}])

    def test_raster_surfaces_in_svg(self):
        try:
            import cv2
            import numpy as np
        except ImportError:
            self.skipTest("opencv-python-headless unavailable")
        masks = [
            (["1"], 1),
            (["1" * 100], 1),
            (["1"] * 100, 1),
            (["11"] * 10, 1),
            (["11111", "10001", "10001", "11111"], 1),
            (["1100", "1100", "0011", "0011"], 2),
            (["1000", "0111", "0010", "0010"], 2),
            (["11111", "10001", "10101", "10001", "11111"], 2),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "mask.png"
            destination = Path(tmp) / "mask.svg"
            for rows, count in masks:
                with self.subTest(rows=rows):
                    mask = np.array([[int(pixel) for pixel in row] for row in rows], dtype="uint8")
                    height, width = mask.shape
                    self.assertTrue(cv2.imwrite(str(source), mask * 255))
                    self.assertEqual(tool.mask_to_svg(source, destination, width, height,
                                                     width, height), count)
                    paths = list(ET.parse(destination).getroot())
                    self.assertEqual(len(paths), count)
                    rings = [
                        [np.array([tuple(map(int, point.split(",")))
                                   for point in ring.strip()[2:].split(" L ")], dtype="int32")
                         for ring in path.attrib["d"].split(" Z") if ring.strip()]
                        for path in paths
                    ]
                    for y in range(height):
                        for x in range(width):
                            coverage = sum(
                                sum(cv2.pointPolygonTest(ring, (x + .5, y + .5), False) > 0
                                    for ring in component) % 2
                                for component in rings)
                            self.assertEqual(coverage, int(mask[y, x]), (x, y))

    def test_import_real_cli(self):
        cli = os.environ.get("OPENSTITCH_CLI")
        if not cli:
            self.skipTest("OPENSTITCH_CLI not set")
        try:
            import cv2
            import numpy as np
        except ImportError:
            self.skipTest("opencv-python-headless unavailable")
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            mask = np.zeros((40, 50), dtype="uint8")
            mask[5:35, 10:40] = 255
            mask[6:34, 11:39] = 0
            mask[35, 40] = 255
            cv2.imwrite(str(folder / "mask.png"), mask)
            scene = {"schema": "openstitch.semantic/1",
                     "source_image": {"width_px": 50, "height_px": 40},
                     "design": {"width_mm": 100, "height_mm": 80},
                     "regions": [{"semantic_id": "walrus.body", "family": "walrus",
                                  "role": "body", "priority": "protected",
                                  "thread_rgb": "#E08040", "mask_path": "mask.png",
                                  "stitch_intent": "tatami"}]}
            (folder / "scene.json").write_text(json.dumps(scene))
            output = folder / "scene.osp"
            mapping = tool.import_manifest(folder / "scene.json", output, cli)
            self.assertIn("walrus.body", mapping["objects"])
            inspection = tool.call(cli, "project", "inspect", str(output))
            self.assertEqual(len(inspection["embroidery_objects"]), 2)
            self.assertTrue(all(obj["name"].startswith("sem:walrus.body")
                                for obj in inspection["embroidery_objects"]))
            with self.assertRaises(FileExistsError):
                tool.import_manifest(folder / "scene.json", output, cli)


if __name__ == "__main__":
    unittest.main()
