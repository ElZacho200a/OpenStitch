# SPDX-License-Identifier: Apache-2.0
"""Tests du worker generique `openstitch.ai.backend/1` : bibliotheque standard, aucun modele."""
import json
import queue
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORKER = ROOT / "ai-worker" / "openstitch_ai_worker.py"


PNG_SIGNATURE = bytes([137, 80, 78, 71, 13, 10, 26, 10])


class pngio:  # PNG minimal (filtre 0 seulement, 8 bits) : suffit pour les masques du faux backend
    @staticmethod
    def encode(w, h, mode, pixels):
        ch = 3 if mode == "RGB" else 1
        raw = b"".join(bytes([0]) + pixels[y * w * ch:(y + 1) * w * ch] for y in range(h))

        def chunk(n, p):
            return struct.pack(">I", len(p)) + n + p + struct.pack(">I", zlib.crc32(n + p))

        return (PNG_SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2 if ch == 3 else 0, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

    @staticmethod
    def decode(data):
        w, h, _, ctype = struct.unpack(">IIBB", data[16:26])
        pos, idat = 8, b""
        while pos < len(data):
            n, name = struct.unpack(">I4s", data[pos:pos + 8])
            if name == b"IDAT":
                idat += data[pos + 8:pos + 8 + n]
            pos += 12 + n
        ch = 3 if ctype == 2 else 1
        raw = zlib.decompress(idat)
        stride = w * ch
        return w, h, ch, b"".join(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)] for y in range(h))


class Session:
    """Un worker en sous-processus ; chaque ligne de stdout DOIT etre du JSON (sinon l'echec est enregistre)."""

    def __init__(self, *args: str) -> None:
        self.proc = subprocess.Popen([sys.executable, str(WORKER), *args], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                                     encoding="utf-8", bufsize=1)
        self.q: "queue.Queue[dict | None]" = queue.Queue()
        self.non_json: list[str] = []
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        for line in self.proc.stdout:
            try:
                self.q.put(json.loads(line))
            except ValueError:
                self.non_json.append(line.strip())
        self.q.put(None)

    def send(self, payload) -> None:
        self.proc.stdin.write((payload if isinstance(payload, str) else json.dumps(payload)) + "\n")
        self.proc.stdin.flush()

    def recv(self, timeout: float = 20.0):
        return self.q.get(timeout=timeout)

    def until(self, wanted: str, timeout: float = 20.0) -> dict:
        while True:
            msg = self.recv(timeout)
            if msg is None or msg.get("type") == wanted:
                return msg

    def close(self) -> None:
        try:
            self.send({"id": "bye", "type": "shutdown"})
        except OSError:
            pass
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        for stream in (self.proc.stdin, self.proc.stdout):
            try:
                stream.close()
            except OSError:
                pass  # worker deja mort (test de crash)


def make_job(tmp: Path, w=32, h=24) -> Path:
    job = tmp / "job"
    job.mkdir()
    (job / "input.png").write_bytes(pngio.encode(w, h, "RGB", bytes([200, 100, 50]) * (w * h)))
    return job


class WorkerTests(unittest.TestCase):
    def open(self, *args: str) -> Session:
        s = Session(*args)
        self.addCleanup(s.close)
        return s

    def test_hello_capabilities_health(self):
        s = self.open("--backend", "fake-grid")
        hello = s.recv()
        self.assertEqual((hello["type"], hello["protocol"], hello["backend_id"]),
                         ("hello", "openstitch.ai.backend/1", "fake-grid"))
        s.send({"id": "c", "type": "capabilities"})
        caps = s.until("capabilities")["backend"]
        self.assertEqual(caps["prompts"], ["automatic", "box", "point"])
        self.assertIn("license_weights", caps)
        s.send({"id": "h", "type": "health"})
        self.assertEqual(s.until("health")["state"], "ready")

    def test_predict_automatic_and_box_write_source_size_masks(self):
        with tempfile.TemporaryDirectory() as tmp:
            job = make_job(Path(tmp))
            s = self.open("--backend", "fake-grid")
            s.until("hello")
            s.send({"id": "p1", "type": "predict", "job_dir": str(job),
                    "prompts": [{"kind": "automatic"}, {"kind": "box", "box_xywh": [2, 3, 10, 8]}]})
            res = s.until("result")
            self.assertEqual(res["id"], "p1")
            self.assertEqual(len(res["masks"]), 5)
            self.assertEqual(res["transform"]["source_width"], 32)
            self.assertEqual(len(res["image_sha256"]), 64)
            self.assertGreaterEqual(res["elapsed_ms"], 0)
            for m in res["masks"]:
                w, h, ch, px = pngio.decode((job / m["file"]).read_bytes())
                self.assertEqual((w, h, ch), (32, 24, 1))
                self.assertEqual(sum(1 for v in px if v), m["area_px"])
            self.assertEqual(res["masks"][4]["prompt_index"], 1)
            self.assertEqual(res["masks"][4]["bbox_xywh"], [2, 3, 10, 8])

    def test_point_prompt_gives_three_candidates_of_the_same_prompt(self):
        # SEG-ENTITY-01 L7 : un clic -> plusieurs candidats emboites, tous rattaches a l'invite.
        with tempfile.TemporaryDirectory() as tmp:
            job = make_job(Path(tmp))
            s = self.open("--backend", "fake-grid")
            s.until("hello")
            s.send({"id": "p", "type": "predict", "job_dir": str(job),
                    "prompts": [{"kind": "point", "points": [[16, 12], [1, 1]], "labels": [1, 0]}]})
            res = s.until("result")
            self.assertEqual([m["prompt_index"] for m in res["masks"]], [0, 0, 0])
            areas = [m["area_px"] for m in res["masks"]]
            self.assertEqual(areas, sorted(areas))
            self.assertLess(areas[0], areas[2])

    def test_invalid_point_prompt_is_refused_and_the_worker_survives(self):
        with tempfile.TemporaryDirectory() as tmp:
            job = make_job(Path(tmp))
            s = self.open("--backend", "fake-grid")
            s.until("hello")
            for i, bad in enumerate([{"points": [[99, 0]], "labels": [1]},   # hors image
                                     {"points": [[1, 1]], "labels": [0]},    # rien a inclure
                                     {"points": [[1, 1]], "labels": [1, 0]}]):  # longueurs differentes
                s.send({"id": f"b{i}", "type": "predict", "job_dir": str(job), "prompts": [{"kind": "point", **bad}]})
                err = s.until("error")
                self.assertEqual((err["id"], err["code"]), (f"b{i}", "INVALID_REQUEST"))
            s.send({"id": "h", "type": "health"})
            self.assertEqual(s.until("health")["state"], "ready")

    def test_unsupported_prompt_is_a_typed_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "fake-flaky")
            s.until("hello")
            s.send({"id": "p", "type": "predict", "job_dir": str(make_job(Path(tmp))),
                    "prompts": [{"kind": "box", "box_xywh": [0, 0, 1, 1]}]})
            err = s.until("error")
            self.assertEqual((err["id"], err["code"]), ("p", "UNSUPPORTED_PROMPT"))

    def test_cancellation_is_cooperative_and_worker_stays_alive(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "fake-grid")
            s.until("hello")
            s.send({"id": "slow", "type": "predict", "job_dir": str(make_job(Path(tmp))),
                    "options": {"delay_ms": 5000}})
            s.until("progress")
            s.send({"id": "x", "type": "cancel", "target_id": "slow"})
            msg = s.until("cancelled")
            self.assertEqual(msg["target_id"], "slow")
            s.send({"id": "h", "type": "health"})
            self.assertEqual(s.until("health")["state"], "ready")

    def test_second_task_while_busy_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "fake-grid")
            s.until("hello")
            job = str(make_job(Path(tmp)))
            s.send({"id": "a", "type": "predict", "job_dir": job, "options": {"delay_ms": 5000}})
            s.until("progress")
            s.send({"id": "b", "type": "predict", "job_dir": job})
            err = s.until("error")
            self.assertEqual((err["id"], err["code"]), ("b", "BACKEND_BUSY"))
            s.send({"id": "x", "type": "cancel", "target_id": "a"})
            s.until("cancelled")

    def test_backend_failure_and_bad_input_do_not_kill_the_worker(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "fake-flaky")
            s.until("hello")
            s.send({"id": "f", "type": "predict", "job_dir": str(make_job(Path(tmp))), "options": {"mode": "fail"}})
            self.assertEqual(s.until("error")["code"], "INFERENCE_FAILED")
            s.send("{not json")
            self.assertEqual(s.until("error")["code"], "INVALID_REQUEST")
            s.send({"id": "u", "type": "frobnicate"})
            self.assertEqual(s.until("error")["code"], "INVALID_REQUEST")
            s.send({"id": "h", "type": "health"})
            self.assertEqual(s.until("health")["detail"], "fake-flaky")

    def test_protocol_mismatch_is_refused_explicitly(self):
        s = self.open("--backend", "fake-grid")
        s.until("hello")
        s.send({"id": "v", "protocol": "openstitch.ai.backend/2", "type": "capabilities"})
        self.assertEqual(s.until("error")["code"], "PROTOCOL_MISMATCH")
        s.send({"id": "v2", "protocol": "openstitch.ai.backend/1", "type": "capabilities"})
        self.assertEqual(s.until("capabilities")["id"], "v2")

    def test_incompatible_worker_advertises_its_version(self):
        s = self.open("--backend", "fake-grid", "--advertise-protocol", "openstitch.ai.backend/9")
        self.assertEqual(s.recv()["protocol"], "openstitch.ai.backend/9")

    def test_stdout_carries_protocol_lines_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "fake-grid")
            s.until("hello")
            s.send({"id": "p", "type": "predict", "job_dir": str(make_job(Path(tmp)))})
            s.until("result")
            s.send({"id": "h", "type": "health"})
            s.until("health")
            self.assertEqual(s.non_json, [])

    def test_crash_ends_the_stream(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "fake-flaky")
            s.until("hello")
            s.send({"id": "c", "type": "predict", "job_dir": str(make_job(Path(tmp))), "options": {"mode": "crash"}})
            while s.recv() is not None:
                pass
            self.assertEqual(s.proc.wait(timeout=10), 3)

    def test_sam2_backend_reports_unavailable_without_weights(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "sam2", "--models-dir", tmp)
            self.assertEqual(s.recv()["backend_id"], "sam2")
            s.send({"id": "c", "type": "capabilities"})
            caps = s.until("capabilities")["backend"]
            self.assertIsNone(caps["model_hash"])
            self.assertEqual(caps["prompts"], ["automatic"])
            self.assertEqual(caps["license_code"], "Apache-2.0")
            s.send({"id": "h", "type": "health"})
            health = s.until("health")
            self.assertEqual(health["state"], "unavailable")
            self.assertIn("checkpoint absent", health["detail"])
            s.send({"id": "p", "type": "predict", "job_dir": str(make_job(Path(tmp)))})
            self.assertIn(s.until("error")["code"], {"CHECKPOINT_NOT_FOUND", "SAM2_NOT_INSTALLED", "MODEL_NOT_INSTALLED"})

    def test_unlimited_svg_backend_reports_unavailable_without_weights(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.open("--backend", "unlimited-svg", "--model-dir", tmp)
            self.assertEqual(s.recv()["backend_id"], "unlimited-svg")
            s.send({"id": "c", "type": "capabilities"})
            caps = s.until("capabilities")["backend"]
            self.assertIsNone(caps["model_hash"])
            self.assertEqual(caps["prompts"], ["automatic"])
            self.assertEqual((caps["license_code"], caps["license_weights"]), ("MIT", "MIT"))
            s.send({"id": "h", "type": "health"})
            health = s.until("health")
            self.assertEqual(health["state"], "unavailable")
            self.assertIn("absent", health["detail"])


sys.path.insert(0, str(ROOT / "ai-worker" / "backends"))
import svg_layers  # noqa: E402


class SvgLayersTest(unittest.TestCase):
    """SVG du modele -> SVG d'etiquettes : une couleur d'identifiant par forme visible."""

    def test_extract_svg_refuses_truncated_output(self):
        self.assertTrue(svg_layers.extract_svg('bla <svg xmlns="http://www.w3.org/2000/svg"><rect/></svg> x')
                        .startswith("<svg"))
        with self.assertRaises(svg_layers.SvgError):
            svg_layers.extract_svg('<svg xmlns="http://www.w3.org/2000/svg"><path d="M0 0')

    def test_truncated_svg_keeps_complete_shapes_only(self):
        raw = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10"><g id="fond">'
               '<rect width="10" height="10" fill="#fff"/><path d="M0 0L5 5" fill="#f00"/></g>'
               '<g id="dessus"><circle cx="5" cy="5" r="2" fill="#00f"/><path d="M1 1 L2')
        svg = svg_layers.repair_truncated_svg(raw)
        _, layers = svg_layers.label_svg(svg)
        self.assertEqual([l["tag"] for l in layers], ["rect", "path", "circle"])
        with self.assertRaises(svg_layers.SvgError):
            svg_layers.repair_truncated_svg("pas de svg")

    def test_model_xml_slips_are_repaired(self):
        raw = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10"><g id="a" fill="#fff" fill="#000">'
               '<rect width="4" height="4"/><g id="b" opacity=".5" d="M0 0Z"/></g></g>'
               '<circle cx="5" cy="5" r="2" fill="#00f"/></svg>')
        _, layers = svg_layers.label_svg(svg_layers.extract_svg(raw))
        self.assertEqual([(l["tag"], l["fill"]) for l in layers], [("rect", "#ffffff"), ("circle", "#0000ff")])

    def test_crop_to_image_frames_the_source_area(self):
        svg = svg_layers.crop_to_image('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><rect/></svg>',
                                       (462, 0, 1124, 2048), 2048, (548, 999))
        self.assertIn('viewBox="231 0 562 1024"', svg)
        self.assertIn('width="548"', svg)

    def test_each_visible_shape_gets_a_unique_flat_label(self):
        svg = ('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 10 10">'
               '<defs><linearGradient id="g"><stop offset="0" stop-color="#000000"/>'
               '<stop offset="1" stop-color="#ffffff"/></linearGradient>'
               '<symbol id="s"><circle cx="1" cy="1" r="1" fill="#00ff00"/></symbol></defs>'
               '<g fill="#ff0000" opacity="0.9"><rect width="10" height="10"/>'
               '<path d="M0 0L5 5" fill="none" stroke="#0000ff" stroke-width="2"/></g>'
               '<rect width="3" height="3" fill="url(#g)"/>'
               '<rect width="2" height="2" fill="#123456" opacity="0.2"/>'
               '<use xlink:href="#s" x="4" y="4"/><text>ignore</text></svg>')
        out, layers = svg_layers.label_svg(svg)
        self.assertEqual([(l["tag"], l["fill"], l["stroke_only"]) for l in layers],
                         [("rect", "#ff0000", False), ("path", "#0000ff", True),
                          ("rect", "#808080", False), ("circle", "#00ff00", False)])
        self.assertIn('shape-rendering="crispEdges"', out)
        for i in range(1, 5):
            self.assertIn(svg_layers.label_color(i), out)
        self.assertNotIn("opacity", out)
        self.assertNotIn("url(#g)", out)
        self.assertNotIn("<use", out)



class ModelQuirksTest(unittest.TestCase):
    """Defauts reels d'Unlimited-SVG releves le 2026-12-22."""

    def test_a_gradient_named_like_its_group_still_paints(self):
        raw = ('<svg xmlns="http://www.w3.org/2000/svg"><defs>'
               '<linearGradient id="sky"><stop stop-color="#e8c58b"/></linearGradient>'
               '<linearGradient id="dusk" href="#sky"/><linearGradient id="sea"><stop stop-color="#112233"/>'
               '</linearGradient></defs><g id="sky"><path fill="url(#sky)" d="M0 0H9V9z"/>'
               '<path fill="url(#dusk)" d="M0 0H9V9z"/><path fill="url(#sea)" d="M0 0H9V9z"/></g></svg>')
        svg = svg_layers.extract_svg(raw)
        self.assertEqual([x["fill"] for x in svg_layers.label_svg(svg)[1]], ["#e8c58b", "#e8c58b", "#112233"])
        self.assertIn('<g id="sky">', svg)      # le groupe nomme les objets importes
        self.assertIn("url(#sea)", svg)         # rien d'autre n'est renomme
        cut = svg_layers.repair_truncated_svg(raw[:raw.index("</g>")])
        self.assertEqual(svg_layers.label_svg(cut)[1][0]["fill"], "#e8c58b")

    def test_a_shape_that_hides_a_right_one_is_removed(self):
        try:
            import io
            import numpy  # noqa: F401
            from PIL import Image, ImageDraw
            from hiding_shapes import drop_hiding_shapes
        except ImportError as exc:
            self.skipTest(str(exc))
        import xml.etree.ElementTree as ET

        def render(svg, side):   # rectangles seuls, dans un carre de 100
            image = Image.new("RGBA", (side, side), (0, 0, 0, 0))
            for el in ET.fromstring(svg).iter():
                if el.tag.endswith("rect"):
                    x, y, w, h = (float(el.get(k)) * side / 100 for k in ("x", "y", "width", "height"))
                    ImageDraw.Draw(image).rectangle((x, y, x + w - 1, y + h - 1), fill=el.get("fill"))
            out = io.BytesIO()
            image.save(out, "PNG")
            return out.getvalue()

        def rect(name, x, y, w, h, fill):
            return f'<rect id="{name}" x="{x}" y="{y}" width="{w}" height="{h}" fill="{fill}"/>'
        head, tail = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100"><g>', '</g></svg>'
        good = rect("lune", 10, 10, 60, 60, "#f3df00") + rect("oeil", 20, 20, 12, 12, "#202020")
        source = Image.open(io.BytesIO(render(head + good + tail, 400)))
        flat = Image.new("RGB", source.size, (255, 255, 255))
        flat.paste(source, mask=source.getchannel("A"))

        def fix(shapes):
            return drop_hiding_shapes(head + shapes + tail, flat, (0, 0, 100, 100), 100, (255, 255, 255), render)
        # Un voile sombre pose entre la lune et son oeil : lui seul s'en va.
        veil = rect("voile", 10, 10, 60, 60, "#303039")
        fixed, count = fix(good.replace('<rect id="oeil"', veil + '<rect id="oeil"'))
        self.assertEqual(count, 1)
        self.assertNotIn("voile", fixed)
        self.assertIn("lune", fixed)
        self.assertIn("oeil", fixed)
        # « Annuler » interrompt la verification au lieu d'etre avale.

        class Stop(Exception):
            pass

        def stop():
            raise Stop
        with self.assertRaises(Stop):
            drop_hiding_shapes(head + good + veil + tail, flat, (0, 0, 100, 100), 100, (255, 255, 255), render, stop)
        # Un dessin juste ressort a l'octet pres.
        self.assertEqual(fix(good), (head + good + tail, 0))

    def _server(self, code, **kwargs):
        sys.path.insert(0, str(ROOT / "ai-worker"))
        try:
            from unlimited_svg import UnlimitedSvgBackend
        except ImportError as exc:   # numpy ou Pillow absents
            self.skipTest(str(exc))
        stages = []

        class Ctx:
            def progress(self, stage, *_):
                stages.append(stage)

            def check_cancelled(self):
                pass

        # Port 9 : personne n'y ecoute, le serveur reste injoignable.
        backend = UnlimitedSvgBackend("absent", vllm_url="http://127.0.0.1:9/v1",
                                      vllm_start=[sys.executable, "-c", f"raise SystemExit({code})"], **kwargs)
        with self.assertRaises(Exception) as caught:
            backend._vllm_ensure(Ctx())
        return stages, str(caught.exception)

    def test_a_server_that_dies_at_startup_is_reported_at_once(self):
        begin = time.monotonic()
        stages, message = self._server(3, vllm_start_timeout=120)
        self.assertLess(time.monotonic() - begin, 60)   # et non le delai entier
        self.assertEqual(stages, ["starting_server"])
        self.assertIn("arrete au demarrage", message)

    def test_a_launcher_that_hands_over_is_not_a_failure(self):
        self.assertIn("a temps", self._server(0, vllm_start_timeout=5)[1])

    def test_an_endless_repetition_is_recognised(self):
        self.assertTrue(svg_layers.is_looping('<path d="M0 192' + " 1024" * 900))
        self.assertTrue(svg_layers.is_looping('<path d="M0 0H9V9z" fill="#f4d69b"/>\n' * 60))
        drawing = "\n".join(f'<path d="M{i} {i * 7 % 93}L{i * 3 % 77} 5"/>' for i in range(400))
        self.assertFalse(svg_layers.is_looping(drawing))
        self.assertFalse(svg_layers.is_looping(" 1024" * 20))


try:
    import numpy  # noqa: F401
    from PIL import Image
    HAVE_IMAGING = True
except ImportError:
    HAVE_IMAGING = False


@unittest.skipUnless(HAVE_IMAGING, "numpy et Pillow requis")
class FidelityTest(unittest.TestCase):
    def test_same_drawing_is_faithful_and_a_wrong_one_is_not(self):
        import fidelity
        source = Image.new("RGB", (64, 64), (240, 240, 240))
        source.paste((200, 30, 30), (16, 16, 48, 48))
        self.assertLess(fidelity.fidelity(source, source.copy())["bad_fraction"], 0.01)
        wrong = Image.new("RGB", (64, 64), (240, 240, 240))
        wrong.paste((30, 30, 200), (0, 0, 64, 32))
        result = fidelity.fidelity(source, wrong)
        self.assertGreater(result["bad_fraction"], 0.3)
        self.assertGreater(result["mean_delta_e"], 10)

    def test_an_undrawn_background_is_fabric_not_black(self):
        # Le modele laisse souvent le fond transparent : le motif est juste, seul le fond manque.
        import fidelity
        for paper in ((255, 255, 255), (250, 235, 200)):
            source = Image.new("RGB", (64, 64), paper)
            source.paste((200, 30, 30), (16, 16, 48, 48))
            drawing = Image.new("RGBA", (64, 64), (0, 0, 0, 0))
            drawing.paste((200, 30, 30, 255), (16, 16, 48, 48))
            self.assertEqual(fidelity.border_color(source), paper)
            flat = fidelity.on_background(drawing, fidelity.border_color(source))
            self.assertLess(fidelity.fidelity(source, flat)["bad_fraction"], 0.01)
            # Un motif oublie reste un dessin rate.
            empty = fidelity.on_background(Image.new("RGBA", (64, 64), (0, 0, 0, 0)), paper)
            self.assertGreater(fidelity.fidelity(source, empty)["bad_fraction"], 0.2)


if __name__ == "__main__":
    unittest.main()
