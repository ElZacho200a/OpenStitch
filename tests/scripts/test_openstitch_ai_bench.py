# SPDX-License-Identifier: Apache-2.0
"""Tests du benchmark de segmentation (PR-01) : hors ligne, sans modele, sans OpenCV."""
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "scripts" / "ai_bench"))

import backends as bk  # noqa: E402
import click_layers  # noqa: E402
import entity_group  # noqa: E402
import fixtures  # noqa: E402
import metrics  # noqa: E402
import openstitch_ai_bench as bench  # noqa: E402
import pngio  # noqa: E402
import points_probe  # noqa: E402

CORPUS = ROOT / "tests" / "fixtures" / "ai-benchmark"
ENTITY_MANIFEST = CORPUS / "entity-manifest.json"
FAKE_WORKER = Path(__file__).resolve().parent / "ai_bench_fake_worker.py"


def run_bench(out: Path, *args: str) -> dict:
    code = bench.main(["--out", str(out), *args])
    assert code == 0, code
    return json.loads((out / "report.json").read_text(encoding="utf-8"))


def result_of(report: dict, backend: str) -> dict:
    return next(r for r in report["cases"][0]["results"] if r["backend"] == backend)


class PngTests(unittest.TestCase):
    def test_roundtrip_and_determinism(self):
        px = bytes(range(12))
        data = pngio.encode(2, 2, "RGB", px)
        self.assertEqual(data, pngio.encode(2, 2, "RGB", px))
        self.assertEqual(pngio.decode(data), (2, 2, 3, px))

    def test_rejects_garbage(self):
        with self.assertRaises(pngio.PngError):
            pngio.decode(b"not a png")
        with self.assertRaises(pngio.PngError):
            pngio.decode(pngio.encode(2, 1, "L", b"\x00\x01")[:-20])


class FixtureTests(unittest.TestCase):
    def test_committed_corpus_matches_regeneration(self):
        self.assertEqual(fixtures.main(["--check", str(CORPUS)]), 0)

    def test_check_ignores_zlib_differences_but_not_pixels(self):
        import zlib as _zlib
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp) / "corpus"
            shutil.copytree(CORPUS, copy)
            target = copy / "marine-synth-01" / "gold" / "sky.png"
            w, h, ch, px = pngio.decode(target.read_bytes())
            # meme image, autre niveau de compression (autre implementation de zlib = octets differents)
            raw = b"".join(bytes([0]) + px[y * w:(y + 1) * w] for y in range(h))
            data = bytearray(pngio.encode(w, h, "L", px))
            self.assertNotEqual(_zlib.compress(raw, 1), _zlib.compress(raw, 9))
            target.write_bytes(bytes(data))
            self.assertEqual(fixtures.main(["--check", str(copy)]), 0)
            changed = bytearray(px)
            changed[0] ^= 255
            target.write_bytes(pngio.encode(w, h, "L", bytes(changed)))
            self.assertEqual(fixtures.main(["--check", str(copy)]), 2)

    def test_manifest_describes_the_required_scene(self):
        case = json.loads((CORPUS / "manifest.json").read_text(encoding="utf-8"))["cases"][0]
        ids = {o["semantic_id"] for o in case["objects"]}
        for needed in ("boat.hull", "boat.sail_main", "boat.sail_jib", "boat.mast", "boat.rigging",
                       "lighthouse.tower_white", "lighthouse.window", "sea.water", "sea.foam"):
            self.assertIn(needed, ids)
        self.assertEqual(case["rights"]["license"], "CC0-1.0")
        self.assertEqual(case["design"]["width_mm"], 160.0)
        # couleurs partagees entre objets distincts : le test ne se resout pas par la couleur
        colors = {}
        for o in case["objects"]:
            colors.setdefault(tuple(o["color_rgb"]), []).append(o["semantic_id"])
        self.assertTrue(any(len(v) > 1 for v in colors.values()))
        self.assertGreaterEqual(
            next(o for o in case["objects"] if o["semantic_id"] == "lighthouse.tower_white")["holes"], 1)


class EntityFixtureTests(unittest.TestCase):
    """Cas « entites et parties » (SEG-ENTITY-01) : la scene doit rester impossible a resoudre par la couleur."""

    def case(self):
        return json.loads(ENTITY_MANIFEST.read_text(encoding="utf-8"))["cases"][0]

    def test_entity_manifest_is_pinned_and_loadable(self):
        manifest = bench.load_manifest(ENTITY_MANIFEST)
        self.assertEqual(manifest["cases"][0]["case_id"], "entity-synth-01")
        self.assertEqual(manifest["cases"][0]["rights"]["license"], "CC0-1.0")

    def test_scene_covers_the_entity_traps(self):
        case = self.case()
        objs = {o["semantic_id"]: o for o in case["objects"]}
        # une entite multicolore : la montagne a trois couleurs distinctes
        mountain = {tuple(o["color_rgb"]) for o in case["objects"] if o["family"] == "mountain"}
        self.assertEqual(len(mountain), 3)
        # des parties separees de meme couleur : quatre tentacules, couleur du manteau
        self.assertEqual(objs["squid.tentacles"]["components"], 4)
        self.assertEqual(objs["squid.tentacles"]["color_rgb"], objs["squid.mantle"]["color_rgb"])
        self.assertEqual(objs["squid.mantle"]["holes"], 1)  # l'oeil
        # deux entites de meme couleur qui se touchent
        self.assertEqual(objs["apple_left.fruit"]["color_rgb"], objs["apple_right.fruit"]["color_rgb"])
        a, b = objs["apple_left.fruit"]["bbox_px"], objs["apple_right.fruit"]["bbox_px"]
        self.assertGreaterEqual(a[0] + a[2], b[0])
        # une couleur partagee entre deux entites eloignees (foret de la montagne / houppier)
        self.assertEqual(objs["mountain.forest"]["color_rgb"], objs["tree.crown"]["color_rgb"])
        self.assertIn("fabric", {f["family"] for f in case["families"] if not f["main_subject"]})


class MetricTests(unittest.TestCase):
    def setUp(self):
        self.grid = metrics.Grid(8, 6)

    def mask(self, cells):
        flat = bytearray(48)
        for x, y in cells:
            flat[y * 8 + x] = 1
        return self.grid.pack(flat)

    def test_pack_unpack_dilate_erode(self):
        m = self.mask([(3, 3)])
        self.assertEqual(metrics.count(m), 1)
        self.assertEqual(metrics.count(self.grid.dilate(m)), 9)
        self.assertEqual(metrics.count(self.grid.erode(self.grid.dilate(m))), 1)
        edge = self.mask([(7, 0)])
        self.assertEqual(metrics.count(self.grid.dilate(edge)), 4)  # pas de debordement de ligne

    def test_iou_dice(self):
        a, b = self.mask([(0, 0), (1, 0)]), self.mask([(1, 0), (2, 0)])
        self.assertAlmostEqual(metrics.iou(a, b), 1 / 3)
        self.assertAlmostEqual(metrics.dice(a, b), 0.5)
        self.assertIsNone(metrics.iou(0, 0))

    def test_holes_and_components(self):
        ring = bytearray(36)
        for x in range(1, 5):
            for y in range(1, 5):
                ring[y * 6 + x] = 1
        ring[2 * 6 + 2] = ring[2 * 6 + 3] = ring[3 * 6 + 2] = ring[3 * 6 + 3] = 0
        self.assertEqual(metrics.components_and_holes(ring, 6, 6), (1, 1))

    def test_gate_blocks_missing_required_object(self):
        def score(sid, fam, req, present):
            return metrics.ObjectScore(sid, fam, "area", req, True, present, 1, 1, 1, 1, "boundary_f",
                                       1, 1, 1, None, None, None)
        scores = [score("lighthouse.tower", "lighthouse", True, True), score("boat.hull", "boat", True, False)]
        gate = metrics.semantic_gate(scores, ["boat", "lighthouse"])
        self.assertFalse(gate["passed"])
        self.assertEqual(gate["required_missing"], ["boat.hull"])

    def test_one_region_over_two_entities_is_a_merge(self):
        # deux « pommes » 2x2 cote a cote, rendues en UNE region : chacune a IoU 0,5 avec elle,
        # donc « presente », mais aucune n'est une entite isolee
        left, right = self.mask([(0, 0), (1, 0), (0, 1), (1, 1)]), self.mask([(2, 0), (3, 0), (2, 1), (3, 1)])
        both = metrics.Region("both", left | right)
        golds = {"apple_left": left, "apple_right": right}
        scores = [metrics.score_family(self.grid, {"family": f, "main_subject": True}, g, [both])
                  for f, g in golds.items()]
        metrics.family_merges(scores, golds, [both])
        self.assertTrue(all(s.present for s in scores))
        self.assertEqual([s.merged_with for s in scores], [["apple_right"], ["apple_left"]])
        self.assertFalse(any(s.entity_ok for s in scores))

    def test_entity_needs_one_region_not_its_parts(self):
        # entite de trois parties : chaque partie seule reste sous le seuil d'entite
        parts = [self.mask([(x, y) for x in range(3)]) for y in range(3)]
        gold = parts[0] | parts[1] | parts[2]
        regions = [metrics.Region(f"p{i}", m) for i, m in enumerate(parts)]
        s = metrics.score_family(self.grid, {"family": "mountain", "main_subject": True}, gold, regions)
        metrics.family_merges([s], {"mountain": gold}, regions)
        self.assertTrue(s.present)  # union des parties
        self.assertEqual(s.pure_regions, 3)  # sur-segmentation mesuree
        self.assertFalse(s.entity_ok)
        whole = [metrics.Region("whole", gold)]
        s = metrics.score_family(self.grid, {"family": "mountain", "main_subject": True}, gold, whole)
        metrics.family_merges([s], {"mountain": gold}, whole)
        self.assertTrue(s.entity_ok)
        self.assertEqual((s.pure_regions, s.merged_with), (1, []))


class EntityGroupTests(unittest.TestCase):
    """Regroupement post hoc (SEG-ENTITY-01 L2) : parties emboitees regroupees, objets qui se touchent separes."""

    def setUp(self):
        self.grid = metrics.Grid(20, 12)

    def rect(self, x0, y0, x1, y1):
        return self.grid.pack(bytes(1 if x0 <= x < x1 and y0 <= y < y1 else 0
                                    for y in range(self.grid.height) for x in range(self.grid.width)))

    def regions(self, *masks):
        full = self.rect(0, 0, self.grid.width, self.grid.height)
        return [metrics.Region("bg", full)] + [metrics.Region(f"r{i}", m) for i, m in enumerate(masks)]

    def test_interlocking_parts_become_one_entity(self):
        # « neige » sur « roche » : frontiere commune = 6 px pour un contour de 18 px (0,33 >= 0,25)
        snow, rock = self.rect(2, 2, 8, 5), self.rect(2, 5, 8, 8)
        groups, trace = entity_group.group_regions(self.grid, self.regions(snow, rock))
        self.assertEqual([g.mask for g in groups], [snow | rock])
        self.assertEqual(trace["background_atoms"], 1)  # le fond touche les quatre bords : jamais regroupe

    def test_objects_that_only_touch_stay_apart(self):
        # deux « pommes » 4x4 qui se touchent sur 1 px de cote : 1/16 < 0,25
        left, right = self.rect(2, 2, 6, 6), self.rect(6, 5, 10, 9)
        groups, _ = entity_group.group_regions(self.grid, self.regions(left, right))
        self.assertEqual(groups, [])

    def test_grouping_is_deterministic_and_keeps_parts(self):
        masks = [self.rect(2, 2, 8, 5), self.rect(2, 5, 8, 8), self.rect(12, 2, 16, 6), self.rect(16, 5, 19, 9)]
        first, _ = entity_group.group_regions(self.grid, self.regions(*masks))
        second, _ = entity_group.group_regions(self.grid, self.regions(*reversed(masks)))
        self.assertEqual([g.mask for g in first], [g.mask for g in second])

    def test_sam2_entities_scores_parts_on_parts_only(self):
        # faux worker : un masque par composante de couleur ; la montagne tricolore n'est une
        # entite qu'au niveau des groupes, et une seule inference sert les deux backends
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            models = tmp / "models"
            models.mkdir()
            (models / "sam2.1_hiera_small.pt").write_bytes(b"fake-weights")
            sam = bk.Sam2(str(models), worker=FAKE_WORKER, timeout=60)
            calls = []
            real = sam._run
            sam._run = lambda *a: calls.append(1) or real(*a)
            case = bench.load_manifest(ENTITY_MANIFEST)["cases"][0]
            plain, _ = bench.evaluate(case, CORPUS, sam, tmp / "w", 0.5)
            grouped, res = bench.evaluate(case, CORPUS, bk.Sam2Entities(sam), tmp / "w", 0.5)
            self.assertEqual(len(calls), 1)
            self.assertEqual(grouped["objects"], plain["objects"])  # parties inchangees
            self.assertGreater(len(res.entity_regions), 0)
            self.assertEqual(plain["entities"]["entity_regions_spanning"], [])
            # limite connue : le faux worker rend la serge du fond en centaines de bandes ; elles
            # s'enchainent et un groupe avale toute la scene. La metrique doit le signaler.
            self.assertTrue(grouped["entities"]["entity_regions_spanning"])


class PointsProbeTests(unittest.TestCase):
    """Test d'entite par points (images reelles sans masque or)."""

    def setUp(self):
        self.grid = metrics.Grid(7, 5)

    def test_point_bit_matches_grid_packing(self):
        flat = bytearray(7 * 5)
        flat[3 * 7 + 6] = 1
        self.assertEqual(self.grid.pack(flat), points_probe.point_bit(self.grid, 6, 3))

    def test_entity_needs_all_positive_points_and_no_negative(self):
        def rect(x0, x1):
            return self.grid.pack(bytes(1 if x0 <= x < x1 else 0 for y in range(5) for x in range(7)))
        ent = {"pos": [[0, 0], [3, 2]], "neg": [[6, 4]]}
        part = [metrics.Region("part", rect(0, 2))]
        self.assertFalse(points_probe.entity_ok(ent, points_probe.best_region(self.grid, part, ent)))
        whole = part + [metrics.Region("whole", rect(0, 5))]
        found = points_probe.best_region(self.grid, whole, ent)
        self.assertEqual((found[0].region_id, found[1], found[2]), ("whole", 2, 0))
        self.assertTrue(points_probe.entity_ok(ent, found))
        # une region qui deborde sur un point negatif ne compte pas, meme si elle couvre tout le reste
        self.assertFalse(points_probe.entity_ok(
            ent, points_probe.best_region(self.grid, [metrics.Region("all", rect(0, 7))], ent)))

    def test_other_entities_positive_points_count_as_negatives(self):
        ents = {"train": {"pos": [[1, 1]], "neg": []}, "bridge": {"pos": [[1, 3], [5, 3]], "neg": [[6, 0]]}}
        ev = points_probe.with_cross_negatives(ents)
        self.assertEqual(ev["bridge"]["neg"], [[6, 0], [1, 1]])
        self.assertEqual(ev["train"]["neg"], [[1, 3], [5, 3]])
        self.assertEqual(ev["bridge"]["pos"], ents["bridge"]["pos"])
        # une region pont + train n'est plus acceptee comme pont
        flat = bytearray([1] * 35)
        flat[0 * 7 + 6] = 0  # le point neg propre au pont reste hors de la region
        everything = metrics.Region("all", self.grid.pack(bytes(flat)))
        self.assertTrue(points_probe.entity_ok(ents["bridge"], points_probe.best_region(self.grid, [everything], ents["bridge"])))
        self.assertFalse(points_probe.entity_ok(ev["bridge"], points_probe.best_region(self.grid, [everything], ev["bridge"])))

    def test_click_prompts_and_candidate_choice(self):
        ents = {"boat": {"pos": [[1, 1], [2, 2]], "neg": [[6, 4]]}}
        self.assertEqual(points_probe.prompts_for(ents), [
            {"id": "boat", "points": [[1, 1]], "labels": [1]},
            {"id": "boat+", "points": [[1, 1], [2, 2], [6, 4]], "labels": [1, 1, 0]}])
        small = metrics.Region("boat:c0", self.grid.pack(bytes([1] * 5 + [0] * 30)), 0.9)
        large = metrics.Region("boat:c1", self.grid.pack(bytes([1] * 20 + [0] * 15)), 0.6)
        other = metrics.Region("boat+:c0", self.grid.pack(bytes([1] * 35)), 0.99)
        regions = [small, large, other]
        self.assertIs(points_probe.pick(regions, "boat", "score"), small)
        self.assertIs(points_probe.pick(regions, "boat", "large"), large)
        self.assertIs(points_probe.pick(regions, "boat+", "score"), other)
        self.assertIsNone(points_probe.pick(regions, "sun", "score"))

    def test_click_layers_choose_a_passing_candidate_else_the_full_prompt(self):
        ents = {"boat": {"pos": [[0, 0], [1, 0]], "neg": [[6, 4]]},
                "sun": {"pos": [[6, 4]], "neg": [[0, 4]]}}
        regions = [metrics.Region("boat:c0", self.grid.pack(bytes([1] + [0] * 34)), 0.9),  # manque (1,0)
                   metrics.Region("boat:c1", self.grid.pack(bytes([1] * 20 + [0] * 15)), 0.5),
                   metrics.Region("sun:c0", self.grid.pack(bytes([1] * 35)), 0.9),  # couvre (0,4) : refuse
                   metrics.Region("sun+:c0", self.grid.pack(bytes([0] * 34 + [1])), 0.8)]
        chosen = click_layers.choose_masks(self.grid, regions, ents)
        self.assertEqual([(n, how) for n, _, how in chosen], [("boat", "1 clic"), ("sun", "clics inclure/exclure")])
        self.assertEqual(chosen[0][1], regions[1].mask)
        self.assertEqual(chosen[1][1], regions[3].mask)

    def test_click_layers_stack_is_a_partition_and_the_archive_is_openraster(self):
        import zipfile
        g = self.grid
        big = g.pack(bytes([1] * 20 + [0] * 15))
        small = g.pack(bytes([1] * 5 + [0] * 30))
        stack = click_layers.layer_stack(g, [("soleil", small, "1 clic"), ("ciel", big, "1 clic")])
        self.assertEqual([n for n, _ in stack], ["reste", "ciel", "soleil"])  # fond, grand, petit
        masks = [m for _, m in stack]
        self.assertEqual(masks[0] | masks[1] | masks[2], g.valid)
        self.assertEqual([masks[0] & masks[1], masks[0] & masks[2], masks[1] & masks[2]], [0, 0, 0])
        self.assertEqual([metrics.count(m) for m in masks], [15, 15, 5])  # le petit objet garde ses pixels
        rgb = bytes(range(105))
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "objets.ora"
            click_layers.write_ora(path, g.width, g.height, rgb, [(n, bytes(g.unpack(m))) for n, m in stack])
            with zipfile.ZipFile(path) as z:
                first = z.infolist()[0]
                self.assertEqual((first.filename, first.compress_type), ("mimetype", zipfile.ZIP_STORED))
                self.assertEqual(z.read("mimetype"), b"image/openraster")
                xml = z.read("stack.xml").decode("utf-8")
                self.assertLess(xml.index('name="soleil"'), xml.index('name="reste"'))  # le dessus d'abord
                w, h, ch, px = pngio.decode(z.read("data/calque02.png"))
                self.assertEqual((w, h, ch), (g.width, g.height, 4))
                self.assertEqual(sum(1 for a in px[3::4] if a), 5)  # transparent hors de l'objet
                self.assertEqual(px[0:4], rgb[0:3] + b"\xff")

    def test_real_case_is_pinned_and_points_fit_the_image(self):
        # galion-couchant-01 : illustration reelle versee avec ses droits ; pas de masque or, des points
        spec, data = points_probe.load_spec(CORPUS / "galion-couchant-01")
        self.assertTrue(spec["rights"]["redistributable"])
        self.assertEqual(spec["rights"]["license"], "Apache-2.0")
        w, h, _, _ = pngio.decode(data)
        self.assertEqual((w, h), (spec["width_px"], spec["height_px"]))
        self.assertEqual(sorted(spec["entities"]), ["falaise", "galion", "soleil", "voilier_centre", "voilier_droite"])
        for name, ent in spec["entities"].items():
            self.assertTrue(ent["pos"] and ent["neg"], name)
            pts = [tuple(p) for p in ent["pos"] + ent["neg"]]
            self.assertEqual(len(pts), len(set(pts)), name)  # aucun point a la fois positif et negatif
            self.assertTrue(all(0 <= x < w and 0 <= y < h for x, y in pts), name)
        # le galion est l'entite multicolore du cas : coque et voiles, donc plusieurs points positifs
        self.assertGreaterEqual(len(spec["entities"]["galion"]["pos"]), 5)

    def test_every_real_case_is_pinned_and_redistributable(self):
        cases = sorted(p.parent.name for p in CORPUS.glob("*/points.json"))
        self.assertEqual(cases, ["galion-couchant-01", "lac-monochrome-01", "train-viaduc-01"])
        for name in cases:
            spec, data = points_probe.load_spec(CORPUS / name)  # empreinte verifiee
            self.assertEqual(spec["case_id"], name)
            self.assertTrue(spec["rights"]["redistributable"], name)
            w, h, _, _ = pngio.decode(data)
            self.assertEqual((w, h), (spec["width_px"], spec["height_px"]), name)
            for ent in spec["entities"].values():
                pts = [tuple(p) for p in ent["pos"] + ent["neg"]]
                self.assertTrue(ent["pos"] and ent["neg"])
                self.assertTrue(all(0 <= x < w and 0 <= y < h for x, y in pts), name)

    def test_tampered_image_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "points.json").write_text(json.dumps({"image": "x.png", "sha256": "0" * 64, "entities": {}}),
                                           encoding="utf-8")
            (d / "x.png").write_bytes(b"pas une image")
            with self.assertRaises(ValueError):
                points_probe.load_spec(d)


class RunnerTests(unittest.TestCase):
    def test_controls_validate_the_metric(self):
        with tempfile.TemporaryDirectory() as tmp:
            report = run_bench(Path(tmp), "--backends", "", "--controls")
            oracle, lh = result_of(report, "oracle"), result_of(report, "lighthouse_only")
            self.assertTrue(oracle["gate"]["passed"])
            self.assertEqual(oracle["aggregate"]["mean_union_iou_protected"], 1.0)
            self.assertEqual(oracle["aggregate"]["holes_lost"], [])
            # critere produit principal : phare parfait mais voilier absent = echec bloquant
            self.assertFalse(lh["gate"]["passed"])
            self.assertIn("boat.hull", lh["gate"]["required_missing"])
            self.assertTrue(all(o["present"] for o in lh["objects"] if o["family"] == "lighthouse"))
            # niveau famille : le voilier est absent, le phare present
            self.assertTrue(oracle["family_gate"]["passed"])
            self.assertFalse(lh["family_gate"]["passed"])
            self.assertEqual(lh["family_gate"]["main_missing"], ["boat"])
            self.assertTrue((Path(tmp) / "summary.md").is_file())
            self.assertTrue((Path(tmp) / "compare_marine-synth-01_oracle.png").is_file())

    def test_entity_controls_separate_parts_from_entities(self):
        with tempfile.TemporaryDirectory() as tmp:
            report = run_bench(Path(tmp), "--manifest", str(ENTITY_MANIFEST), "--backends", "", "--controls")
            parts, entities = result_of(report, "oracle"), result_of(report, "entity_oracle")
            # l'oracle de parties passe la porte des objets mais pas celle des entites multicolores
            self.assertTrue(parts["gate"]["passed"])
            fam = {f["family"]: f for f in parts["family_gate"]["families"]}
            self.assertFalse(fam["mountain"]["entity_ok"])
            self.assertFalse(fam["squid"]["entity_ok"])
            self.assertEqual(fam["mountain"]["pure_regions"], 3)
            # l'oracle d'entites : six entites en une region, aucune fusion, mais parties absentes
            self.assertEqual(entities["entities"]["single_region_ok"], "6/6")
            self.assertEqual(entities["entities"]["merged"], [])
            self.assertFalse(entities["gate"]["passed"])
            self.assertIn("entités en 1 région", (Path(tmp) / "summary.md").read_text(encoding="utf-8"))

    def test_missing_cli_and_weights_are_explicit_skips(self):
        with tempfile.TemporaryDirectory() as tmp:
            report = run_bench(Path(tmp), "--backends", "cielab,sam2", "--cli", str(Path(tmp) / "absent"))
            for name in ("cielab", "sam2"):
                r = result_of(report, name)
                self.assertEqual(r["status"], "skipped")
                self.assertTrue(r["reason"])
                self.assertIsNone(r["aggregate"])  # jamais de metrique inventee
                self.assertIsNone(r["entities"])

    def test_report_is_byte_reproducible(self):
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            run_bench(Path(a), "--backends", "", "--controls")
            run_bench(Path(b), "--backends", "", "--controls")
            self.assertEqual((Path(a) / "report.json").read_bytes(), (Path(b) / "report.json").read_bytes())

    def test_tampered_corpus_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp) / "corpus"
            shutil.copytree(CORPUS, copy)
            victim = copy / "marine-synth-01" / "source.png"
            victim.write_bytes(victim.read_bytes()[:-1] + b"\x00")
            with self.assertRaises(bench.ManifestError):
                bench.load_manifest(copy / "manifest.json")

    def test_path_traversal_in_manifest_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp) / "corpus"
            shutil.copytree(CORPUS, copy)
            doc = json.loads((copy / "manifest.json").read_text(encoding="utf-8"))
            doc["cases"][0]["source"]["path"] = "../escape.png"
            (copy / "manifest.json").write_text(json.dumps(doc), encoding="utf-8")
            with self.assertRaises(bench.ManifestError):
                bench.load_manifest(copy / "manifest.json")

    def test_pipeline_without_commands_is_an_explicit_skip(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg = Path(tmp) / "pipelines.json"
            cfg.write_text(json.dumps({"plan+seg": {}}), encoding="utf-8")
            report = run_bench(Path(tmp) / "out", "--backends", "plan+seg", "--pipelines", str(cfg))
            r = result_of(report, "plan+seg")
            self.assertEqual(r["status"], "skipped")
            self.assertIn("non configuree", r["reason"])

    def test_unknown_backend_is_a_usage_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(bench.main(["--out", tmp, "--backends", "nope"]), 2)


class Sam2BackendTests(unittest.TestCase):
    """Chemin SAM 2 complet (protocole v1) contre un faux worker, sans poids ni torch."""

    def models(self, tmp: Path) -> str:
        d = tmp / "models"
        d.mkdir()
        (d / "sam2.1_hiera_small.pt").write_bytes(b"fake-weights")
        return str(d)

    def test_fake_worker_end_to_end(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            backend = bk.Sam2(self.models(tmp), worker=FAKE_WORKER, timeout=60)
            manifest = bench.load_manifest(CORPUS / "manifest.json")
            entry, res = bench.evaluate(manifest["cases"][0], CORPUS, backend, tmp / "w", 0.5)
            self.assertEqual(entry["status"], "ok", entry["reason"])
            self.assertEqual(entry["meta"]["worker_protocol_version"], 1)
            self.assertEqual(len(entry["meta"]["model_sha256"]), 64)
            # un masque par composante de couleur : le phare et le voilier sont retrouves
            self.assertGreater(entry["aggregate"]["regions"], 10)
            self.assertTrue(next(o for o in entry["objects"] if o["semantic_id"] == "lighthouse.lantern")["present"])

    def test_profile_union_loads_once_and_drops_duplicates(self):
        # « balanced+detail » : deux requetes de segmentation dans la meme session du worker ; le faux
        # worker rend les memes masques aux deux profils, l'union n'en garde donc qu'un exemplaire
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            case = bench.load_manifest(CORPUS / "manifest.json")["cases"][0]
            one, _ = bench.evaluate(case, CORPUS, bk.Sam2(self.models(tmp), worker=FAKE_WORKER, timeout=60),
                                    tmp / "a", 0.5)
            both, res = bench.evaluate(case, CORPUS, bk.Sam2(str(tmp / "models"), profile="balanced+detail",
                                                            worker=FAKE_WORKER, timeout=60), tmp / "b", 0.5)
            self.assertEqual(both["status"], "ok", both["reason"])
            self.assertEqual(both["aggregate"]["regions"], one["aggregate"]["regions"])
            self.assertTrue(all(r.region_id.startswith("balanced:") for r in res.regions))
            self.assertEqual(both["meta"]["profile"], "balanced+detail")

    def test_worker_error_becomes_skip_with_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            backend = bk.Sam2(self.models(tmp), worker=FAKE_WORKER, timeout=60)
            # le faux worker lit --fail-load dans argv : on le relaie par un script intermediaire
            shim = tmp / "shim.py"
            shim.write_text(
                "import sys, runpy\nsys.argv += ['--fail-load', 'SAM2_NOT_INSTALLED']\n"
                f"runpy.run_path({str(FAKE_WORKER)!r}, run_name='__main__')\n", encoding="utf-8")
            backend.worker = shim
            manifest = bench.load_manifest(CORPUS / "manifest.json")
            entry, _ = bench.evaluate(manifest["cases"][0], CORPUS, backend, tmp / "w", 0.5)
            self.assertEqual(entry["status"], "skipped")
            self.assertIn("SAM2_NOT_INSTALLED", entry["reason"])

    def test_missing_checkpoint_is_a_skip(self):
        with tempfile.TemporaryDirectory() as tmp:
            empty = Path(tmp) / "empty"
            empty.mkdir()
            manifest = bench.load_manifest(CORPUS / "manifest.json")
            entry, _ = bench.evaluate(manifest["cases"][0], CORPUS, bk.Sam2(str(empty)), Path(tmp) / "w", 0.5)
            self.assertEqual(entry["status"], "skipped")
            self.assertIn("checkpoint absent", entry["reason"])


class CielabBackendTests(unittest.TestCase):
    def test_regions_png_components_and_project_check(self):
        class FakeCli(bk.Cielab):
            def __init__(self):
                super().__init__("python")  # chemin resolu ; _run est remplace

            def _run(self, args):
                import subprocess
                if args[0:2] == ["project", "digitize"]:
                    out = Path(args[args.index("--debug-dir") + 1])
                    out.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(args[2], out / "regions.png")  # la source sert de "carte de regions"
                    return subprocess.CompletedProcess(args, 0, "", "")
                return subprocess.CompletedProcess(
                    args, 0, json.dumps({"summary": {"errors": 0, "warnings": 1}, "sequence": {"stitches": 5}}), "")

        with tempfile.TemporaryDirectory() as tmp:
            manifest = bench.load_manifest(CORPUS / "manifest.json")
            entry, _ = bench.evaluate(manifest["cases"][0], CORPUS, FakeCli(), Path(tmp), 0.5)
            self.assertEqual(entry["status"], "ok", entry["reason"])
            self.assertEqual(entry["project_check"]["summary"]["warnings"], 1)
            # composantes de couleur exacte de la source = quasi-oracle : les sujets principaux sont presents
            self.assertTrue(entry["gate"]["passed"])


if __name__ == "__main__":
    unittest.main()
