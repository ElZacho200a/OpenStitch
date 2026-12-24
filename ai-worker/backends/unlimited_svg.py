# SPDX-License-Identifier: Apache-2.0
"""Backend Unlimited-SVG (baidu/Unlimited-SVG, MIT ; base DeepSeek-OCR, MIT) : image -> SVG -> masques.

Le modele redessine l'image en SVG structure (calques, ordre du peintre, formes cachees
reconstruites). Le backend :
  1. prepare l'image comme le script officiel (EXIF, alpha sur blanc, `ImageOps.pad` 2048 gris) ;
  2. genere le SVG (glouton, `max_new_tokens` 12 000 par defaut, ~6 min), annulable et avec
     progression ; un SVG coupe par cette limite est repare (elements complets gardes) ;
  3. rend une carte d'etiquettes (une couleur par forme, sans anticrenelage, via resvg) : chaque
     pixel porte la forme VISIBLE au-dessus ;
  4. ecrit un masque PNG par forme visible, a la resolution SOURCE (protocole).
Le SVG brut et son rendu restent dans `job_dir` (`unlimited_svg.svg`, `unlimited_svg_preview.png`).

Exige `trust_remote_code` (code du depot du modele) : epingler la revision telechargee
(fichier `REVISION` du dossier du modele, cf. docs/ai/licences-modeles.md). GPU CUDA BF16 seulement.
"""
from __future__ import annotations

import base64
import contextlib
import hashlib
import io
import json
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

from backend import BackendError, Backend, Cancelled, Context, PredictRequest
from common import pick_device, sha256_file
from fidelity import border_color, fidelity, on_background
from hiding_shapes import drop_hiding_shapes
from svg_layers import SvgError, crop_to_image, extract_svg, is_looping, label_svg, repair_truncated_svg

CANVAS = 2048
PAD_GRAY = (127, 127, 127)
PROMPT = "<image> SVG:"
ARTIFACT_SVG = "unlimited_svg_view.svg"
PREVIEW_FILE = "unlimited_svg_progress.png"
PREVIEW_CANVAS = 512   # apercu progressif : rendu reduit, quelques dizaines de ms
LOOP_EVERY = 256       # jetons entre deux controles de boucle
PREVIEW_EVERY = 1536   # jetons entre deux apercus (~25 s a 66 jetons/s)
# Part de l'image mal redessinee au-dela de laquelle le dessin est signale peu fidele. Mesure du
# 2026-12-15 : lampe a aplats 0,6-2,5 %, lapin au pelage realiste (dessin rate) 22-25 %.
POOR_FIDELITY = 0.12
WEIGHTS = "model-00001-of-000001.safetensors"
# ~6 min a 32 jetons/s (RTX 5060 Ti) ; le plafond officiel (30 000) peut depasser 15 min.
DEFAULT_MAX_NEW_TOKENS = 12000


def pad_box(width: int, height: int, canvas: int = CANVAS) -> tuple[int, int, int, int]:
    """Boite (x, y, w, h) de l'image dans le carre `canvas`, identique a `ImageOps.pad` centre."""
    if width / height > 1:
        w, h = canvas, round(height / width * canvas)
    else:
        w, h = round(width / height * canvas), canvas
    return round((canvas - w) * 0.5), round((canvas - h) * 0.5), w, h


class UnlimitedSvgBackend(Backend):
    backend_id = "unlimited-svg"

    def __init__(self, model_dir: str, device: str = "auto",
                 max_new_tokens: int = DEFAULT_MAX_NEW_TOKENS, vllm_url: str | None = None,
                 vllm_start: list[str] | None = None, vllm_start_timeout: int = 600) -> None:
        self.model_dir, self.device_pref = Path(model_dir), device
        self.max_new_tokens = max_new_tokens
        # Mode serveur : le modele tourne dans vLLM (WSL), ce processus ne charge ni torch ni
        # poids ; `vllm_start` (commande du fichier de backends) lance le serveur s'il est absent.
        self.vllm_url = vllm_url.rstrip("/") if vllm_url else None
        self.vllm_start, self.vllm_start_timeout = vllm_start, vllm_start_timeout
        self._model = self._tokenizer = None
        self._hash: str | None = None
        self._lock = threading.Lock()

    def _revision(self) -> str:
        rev = self.model_dir / "REVISION"
        return rev.read_text(encoding="utf-8").strip() if rev.is_file() else self.model_dir.name

    def capabilities(self) -> dict:
        weights = self.model_dir / WEIGHTS
        with self._lock:
            if self._hash is None and weights.is_file():
                # 6,7 Go : empreinte mise en cache a cote des poids (cle taille + date), sinon
                # chaque sondage depasse le delai de `capabilities`.
                stat = weights.stat()
                key = f"{stat.st_size}:{stat.st_mtime_ns}"
                cache = self.model_dir / (WEIGHTS + ".sha256")
                cached = cache.read_text(encoding="utf-8").split() if cache.is_file() else []
                if len(cached) == 2 and cached[0] == key:
                    self._hash = cached[1]
                else:
                    self._hash = sha256_file(weights)
                    with contextlib.suppress(OSError):
                        cache.write_text(f"{key} {self._hash}\n", encoding="utf-8")
        return {"backend_id": self.backend_id, "backend_revision": self._revision(),
                "display_name": "Unlimited-SVG (image -> SVG en calques)", "model_id": "baidu/Unlimited-SVG",
                "model_hash": self._hash, "prompts": ["automatic"], "devices": ["cuda"],
                "license_code": "MIT", "license_weights": "MIT", "experimental": True}

    def preload(self) -> None:
        # Bibliotheques natives importees dans le fil principal (cf. Backend.preload) : sans torch,
        # c'est numpy qui ne rendrait jamais la main s'il etait importe depuis le fil de la tache.
        with contextlib.suppress(ImportError):
            import numpy  # noqa: F401
            import resvg_py  # noqa: F401
            from PIL import Image  # noqa: F401
        if self.vllm_url:
            return
        with contextlib.suppress(ImportError):  # absent : `health` le signale, le worker demarre
            import torch  # noqa: F401
            import transformers  # noqa: F401

    def health(self) -> dict:
        if self.vllm_url:
            try:
                import resvg_py  # noqa: F401
            except ImportError as exc:
                return {"state": "unavailable", "detail": f"dependance absente : {exc.name}"}
            if self._vllm_alive() or self.vllm_start:
                return {"state": "ready", "detail": ""}
            return {"state": "unavailable", "detail": f"serveur vLLM injoignable : {self.vllm_url}"}
        if not (self.model_dir / WEIGHTS).is_file():
            return {"state": "unavailable", "detail": f"{WEIGHTS} absent de {self.model_dir}"}
        try:
            import resvg_py  # noqa: F401
            import torch
            import transformers  # noqa: F401
        except ImportError as exc:
            return {"state": "unavailable", "detail": f"dependance absente : {exc.name}"}
        if not torch.cuda.is_available():
            return {"state": "unavailable", "detail": "GPU CUDA requis (BF16)"}
        return {"state": "ready", "detail": ""}

    def unload(self) -> None:
        self._model = self._tokenizer = None
        with contextlib.suppress(ImportError):
            import torch
            torch.cuda.empty_cache()

    def _vllm_alive(self) -> bool:
        try:
            with urllib.request.urlopen(self.vllm_url + "/models", timeout=2) as r:
                return r.status == 200
        except (OSError, urllib.error.URLError):
            return False

    def _vllm_ensure(self, ctx: Context) -> None:
        if self._vllm_alive():
            return
        if not self.vllm_start:
            raise BackendError("BACKEND_UNAVAILABLE", f"serveur vLLM injoignable : {self.vllm_url}")
        ctx.progress("starting_server")   # plusieurs minutes : l'interface le dit
        # Detache : le serveur survit au worker (relance ~1-2 min evitee aux analyses suivantes).
        flags = getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0) | getattr(subprocess, "DETACHED_PROCESS", 0)
        server = subprocess.Popen(self.vllm_start, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL, creationflags=flags)
        deadline = time.monotonic() + self.vllm_start_timeout
        while time.monotonic() < deadline:
            ctx.check_cancelled()
            if self._vllm_alive():
                return
            # Sortie en erreur : inutile d'attendre le delai entier. Une sortie 0 est normale, le
            # script rend la main quand un autre lancement charge deja le modele.
            if server.poll():
                raise BackendError("BACKEND_UNAVAILABLE", "le serveur vLLM s'est arrete au demarrage",
                                   f"code {server.returncode}, commande : {' '.join(self.vllm_start)}")
            time.sleep(2)
        raise BackendError("BACKEND_UNAVAILABLE", "le serveur vLLM n'a pas demarre a temps",
                           f"{self.vllm_start_timeout} s, commande : {' '.join(self.vllm_start)}")

    def _generate_vllm(self, canvas, ctx: Context, max_tokens: int, on_partial=None) -> str:
        """Requete en flux vers le serveur compatible OpenAI (parametres du script officiel)."""
        buffer = io.BytesIO()
        canvas.save(buffer, format="PNG")
        url = "data:image/png;base64," + base64.b64encode(buffer.getvalue()).decode("ascii")
        body = {"model": "Unlimited-SVG", "stream": True, "temperature": 0, "top_p": 1, "top_k": 0,
                "repetition_penalty": 1, "max_tokens": max_tokens,
                "messages": [{"role": "user", "content": [
                    {"type": "image_url", "image_url": {"url": url}},
                    {"type": "text", "text": PROMPT}]}]}
        request = urllib.request.Request(self.vllm_url + "/chat/completions", data=json.dumps(body).encode(),
                                         headers={"Content-Type": "application/json"})
        parts, count = [], 0
        try:
            with urllib.request.urlopen(request, timeout=600) as response:
                for line in response:
                    if ctx.cancel_event.is_set():
                        break  # fermer le flux interrompt la requete cote vLLM
                    line = line.strip()
                    if not line.startswith(b"data:") or line == b"data: [DONE]":
                        continue
                    chunk = json.loads(line[5:])
                    for choice in chunk.get("choices", []):
                        parts.append((choice.get("delta") or {}).get("content") or "")
                    count += 1
                    # Boucle : tout ce qui suit serait le meme motif, jusqu'au plafond (minutes perdues).
                    if count % LOOP_EVERY == 0 and is_looping("".join(parts[-1300:])):
                        break  # fermer le flux arrete aussi la generation cote vLLM
                    if on_partial is not None and count % PREVIEW_EVERY == 0:
                        on_partial("".join(parts), min(0.95, count / max_tokens))
                    elif count % 256 == 0:
                        ctx.progress("generating_svg", min(0.95, count / max_tokens))
        except (OSError, urllib.error.URLError, ValueError) as exc:
            raise BackendError("INFERENCE_FAILED", "echec de la requete vLLM", str(exc)) from exc
        ctx.check_cancelled()
        return "".join(parts)

    def _load(self, ctx: Context):
        if self._model is None:
            ctx.progress("loading_model")
            try:
                import torch
                from transformers import AutoModel, AutoTokenizer
            except ImportError as exc:
                raise BackendError("MODEL_NOT_INSTALLED", "transformers/torch absents", str(exc)) from exc
            if pick_device(self.device_pref) != "cuda":
                raise BackendError("INFERENCE_FAILED", "Unlimited-SVG exige un GPU CUDA (BF16)")
            import transformers.modeling_utils as modeling_utils

            path = str(self.model_dir)
            # Poids publies sans metadonnees safetensors, que transformers 4.46 refuse. Le script
            # officiel charge alors tout l'etat en RAM (pic ~2x 6,7 Go) ; on declare plutot le
            # format manquant, ce qui garde le chargement paresseux (memmap, pic ~1x).
            original_safe_open = modeling_utils.safe_open

            class _SafeOpen:
                def __init__(self, *args, **kwargs):
                    self._inner = original_safe_open(*args, **kwargs)

                def __enter__(self):
                    self._handle = self._inner.__enter__()
                    return self

                def __exit__(self, *exc):
                    return self._inner.__exit__(*exc)

                def metadata(self):
                    return self._handle.metadata() or {"format": "pt"}

                def __getattr__(self, name):
                    return getattr(self._handle, name)

            modeling_utils.safe_open = _SafeOpen
            try:
                # Code distant du depot du modele, limite au dossier local epingle (aucun telechargement).
                self._tokenizer = AutoTokenizer.from_pretrained(path, trust_remote_code=True, local_files_only=True)
                self._model = AutoModel.from_pretrained(
                    path, trust_remote_code=True, use_safetensors=True, local_files_only=True,
                    torch_dtype=torch.bfloat16, attn_implementation="eager", low_cpu_mem_usage=True).eval().cuda()
            finally:
                modeling_utils.safe_open = original_safe_open
        return self._model, self._tokenizer

    def _generate(self, model, tokenizer, image_path: Path, work: Path, ctx: Context, max_tokens: int) -> str:
        import torch
        from transformers import StoppingCriteria, StoppingCriteriaList

        class Watch(StoppingCriteria):
            def __init__(self) -> None:
                self.start = None

            def __call__(self, input_ids, scores, **kwargs) -> bool:
                n = input_ids.shape[-1]
                self.start = n if self.start is None else self.start
                done = n - self.start
                if done % 256 == 0:
                    ctx.progress("generating_svg", min(0.95, done / max_tokens))
                return ctx.cancel_event.is_set()

        original = model.generate

        def generate(*args, **kwargs):
            kwargs.pop("temperature", None)
            kwargs.update(max_new_tokens=max_tokens, no_repeat_ngram_size=0, do_sample=False,
                          repetition_penalty=1, stopping_criteria=StoppingCriteriaList([Watch()]))
            return original(*args, **kwargs)

        model.generate = generate
        try:
            # Le code du modele ecrit sur stdout : stdout est reserve au protocole.
            with torch.inference_mode(), contextlib.redirect_stdout(sys.stderr):
                raw = model.infer(tokenizer, prompt=PROMPT, image_file=str(image_path), output_path=str(work),
                                  base_size=CANVAS, image_size=CANVAS, crop_mode=False, eval_mode=True)
        except torch.cuda.OutOfMemoryError as exc:
            raise BackendError("CUDA_OUT_OF_MEMORY", "memoire GPU insuffisante", str(exc)) from exc
        finally:
            model.generate = original
        ctx.check_cancelled()
        return raw if isinstance(raw, str) else str(raw)

    def predict(self, request: PredictRequest, ctx: Context) -> dict:
        try:
            import numpy as np
            import resvg_py
            from PIL import Image, ImageOps
        except ImportError as exc:
            raise BackendError("MODEL_NOT_INSTALLED", "numpy/Pillow/resvg_py absents", str(exc)) from exc
        for prompt in request.prompts:
            if prompt.get("kind") != "automatic":
                raise BackendError("UNSUPPORTED_PROMPT", "unlimited-svg ne gere que l'invite automatic")
        job = Path(request.job_dir)
        image_path = job / request.image_file
        try:
            data = image_path.read_bytes()
            with Image.open(image_path) as src:
                src = ImageOps.exif_transpose(src)
                rgba = src.convert("RGBA")
        except OSError as exc:
            raise BackendError("IMAGE_LOAD_FAILED", "image illisible", str(exc)) from exc
        sw, sh = rgba.size
        flat = Image.new("RGB", rgba.size, (255, 255, 255))
        flat.paste(rgba, mask=rgba.getchannel("A"))
        # Ce que le modele ne dessine pas est le fond de l'image (le tissu), pas du noir.
        paper = border_color(flat)
        bx, by, bw, bh = pad_box(sw, sh)
        canvas = Image.new("RGB", (CANVAS, CANVAS), PAD_GRAY)
        canvas.paste(flat.resize((bw, bh), Image.Resampling.BICUBIC), (bx, by))

        max_tokens = int(request.options.get("max_new_tokens", self.max_new_tokens))
        if self.vllm_url:
            self._vllm_ensure(ctx)

            def on_partial(text: str, fraction: float) -> None:
                # Apercu progressif : le modele dessine du fond vers le dessus, l'image se
                # construit sous les yeux et une derive se voit tot (annulable).
                try:
                    partial = repair_truncated_svg(text)
                    png = bytes(resvg_py.svg_to_bytes(svg_string=partial, width=PREVIEW_CANVAS,
                                                      height=PREVIEW_CANVAS))
                    k = PREVIEW_CANVAS / CANVAS
                    box = (round(bx * k), round(by * k), round((bx + bw) * k), round((by + bh) * k))
                    on_background(Image.open(io.BytesIO(png)), paper).crop(box).save(job / PREVIEW_FILE)
                    ctx.progress("generating_svg", fraction, PREVIEW_FILE)
                except (SvgError, OSError, ValueError):
                    ctx.progress("generating_svg", fraction)  # SVG pas encore exploitable

            raw = self._generate_vllm(canvas, ctx, max_tokens, on_partial)
        else:
            model, tokenizer = self._load(ctx)
            ctx.check_cancelled()
            with tempfile.TemporaryDirectory(prefix="unlimited-svg-") as tmp:
                prepared = Path(tmp) / "prepared.png"
                canvas.save(prepared)
                raw = self._generate(model, tokenizer, prepared, Path(tmp), ctx, max_tokens)
        warnings = []
        try:
            svg = extract_svg(raw)
        except SvgError:
            (job / "unlimited_svg_raw.txt").write_text(raw, encoding="utf-8")
            try:
                svg = repair_truncated_svg(raw)
            except SvgError as exc:
                raise BackendError("INFERENCE_FAILED", str(exc), "sortie brute : unlimited_svg_raw.txt") from exc
            if is_looping(raw):
                warnings.append("le modele s'est mis a repeter le meme motif : dessin arrete la, les derniers "
                                "details du premier plan peuvent manquer")
            else:
                warnings.append(f"SVG coupe a {max_tokens} jetons : formes completes gardees, les derniers "
                                "details du premier plan peuvent manquer (augmenter --max-new-tokens)")
        def render(text: str, side: int) -> bytes:
            return bytes(resvg_py.svg_to_bytes(svg_string=text, width=side, height=side))

        (job / "unlimited_svg.svg").write_text(svg, encoding="utf-8")  # sortie du modele, telle quelle
        ctx.progress("checking_drawing", 0.95)
        try:
            svg, hiding = drop_hiding_shapes(svg, flat, (bx, by, bw, bh), CANVAS, paper, render,
                                             ctx.check_cancelled)
        except Cancelled:
            raise
        except Exception:   # resvg leve des types variables : le controle plus bas donnera l'erreur claire
            hiding = 0
        if hiding:
            warnings.append(f"{hiding} formes retirees : elles cachaient une partie juste du dessin")
        # Artefact vectoriel : la vue recadree sur l'image, pour un import direct en objets.
        (job / ARTIFACT_SVG).write_text(crop_to_image(svg, (bx, by, bw, bh), CANVAS, (sw, sh)),
                                        encoding="utf-8")

        ctx.progress("labelling_layers", 0.96)
        labelled, layers = label_svg(svg)
        try:
            png = bytes(resvg_py.svg_to_bytes(svg_string=labelled, width=CANVAS, height=CANVAS))
            preview = bytes(resvg_py.svg_to_bytes(svg_string=svg, width=CANVAS, height=CANVAS))
        except Exception as exc:  # resvg leve des erreurs de types variables
            raise BackendError("INFERENCE_FAILED", "rendu du SVG impossible", str(exc)) from exc
        drawing = on_background(Image.open(io.BytesIO(preview)), paper).crop((bx, by, bx + bw, by + bh)).resize(
            (sw, sh), Image.Resampling.LANCZOS)
        drawing.save(job / "unlimited_svg_preview.png")
        # Le modele peut redessiner tout autre chose : son rendu est compare a la source.
        quality = fidelity(flat, drawing)
        if quality["bad_fraction"] > POOR_FIDELITY:
            warnings.append(f"dessin peu fidele : {quality['bad_fraction']:.0%} de l'image mal redessinee "
                            f"(ecart moyen {quality['mean_delta_e']})")
        label_img = Image.open(io.BytesIO(png)).convert("RGBA").crop((bx, by, bx + bw, by + bh))
        label_img = label_img.resize((sw, sh), Image.Resampling.NEAREST)
        arr = np.asarray(label_img).astype(np.uint32)
        labels = (arr[..., 0] << 16) | (arr[..., 1] << 8) | arr[..., 2]
        labels[(arr[..., 3] < 255) | (labels > len(layers))] = 0

        min_area = int(request.options.get("min_region_px", max(16, sw * sh // 20000)))
        max_masks = int(request.options.get("max_masks", 256))
        counts = np.bincount(labels.ravel(), minlength=len(layers) + 1)
        keep = [i for i in range(1, len(layers) + 1) if counts[i] >= min_area]
        keep.sort(key=lambda i: (-int(counts[i]), i))
        if len(keep) > max_masks:
            warnings.append(f"{len(keep) - max_masks} formes ecartees au-dela de max_masks={max_masks}")
            keep = keep[:max_masks]
        dropped = sum(1 for i in range(1, len(layers) + 1) if 0 < counts[i] < min_area)
        if dropped:
            warnings.append(f"{dropped} formes visibles sous {min_area} px ignorees (min_region_px)")
        hidden = sum(1 for i in range(1, len(layers) + 1) if counts[i] == 0)
        if hidden:
            warnings.append(f"{hidden} formes entierement cachees par d'autres")

        (job / "masks").mkdir(parents=True, exist_ok=True)
        masks = []
        for n, i in enumerate(sorted(keep)):
            ctx.check_cancelled()
            mask = labels == i
            name = f"masks/mask_{n:04d}.png"
            Image.fromarray(mask.astype(np.uint8) * 255, mode="L").save(job / name)
            ys, xs = mask.nonzero()
            layer = layers[i - 1]
            masks.append({"id": f"svg{i}", "file": name, "area_px": int(mask.sum()),
                          "bbox_xywh": [int(xs.min()), int(ys.min()), int(xs.max() - xs.min() + 1),
                                        int(ys.max() - ys.min() + 1)],
                          "prompt_index": 0, "label": layer["fill"] or ""})
        warnings.append(f"SVG brut : unlimited_svg.svg ({len(layers)} formes, {len(masks)} masques)")
        return {"image_sha256": hashlib.sha256(data).hexdigest(),
                "transform": {"source_width": sw, "source_height": sh, "width": CANVAS, "height": CANVAS,
                              "scale": bw / sw, "crop": None},
                "masks": masks, "warnings": warnings, "artifacts": {"svg": ARTIFACT_SVG},
                "quality": quality}
