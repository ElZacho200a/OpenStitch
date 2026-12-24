# SPDX-License-Identifier: Apache-2.0
"""Fidelite d'un dessin a l'image source : ecart de couleur CIELAB pixel a pixel.

Le modele peut redessiner une image tout a fait autre chose (formes deplacees, visage absent).
Comparer son rendu a la source detecte ce cas sans rien savoir du contenu : un bon dessin a
aplats reste proche de la source presque partout, un dessin rate en differe sur de grandes zones.
Les deux images sont reduites (au plus 256 px) et legerement adoucies avant la comparaison :
on mesure la forme et la couleur des zones, pas le grain ni les contours d'un pixel.
"""
from __future__ import annotations

# Ecart CIELAB (CIE76) au-dela duquel un pixel est « mal redessine » : environ deux fois l'ecart
# entre deux teintes voisines d'un nuancier de fils.
BAD_DELTA_E = 25.0


def _lab(rgb):
    import numpy as np

    c = rgb.astype(np.float64) / 255.0
    c = np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)
    m = np.array([[0.4124564, 0.3575761, 0.1804375],
                  [0.2126729, 0.7151522, 0.0721750],
                  [0.0193339, 0.1191920, 0.9503041]])
    xyz = c @ m.T / np.array([0.95047, 1.0, 1.08883])
    f = np.where(xyz > 216 / 24389, np.cbrt(xyz), (24389 / 27 * xyz + 16) / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])],
                    axis=-1)


def border_color(source) -> tuple[int, int, int]:
    """Couleur dominante du bord de l'image (mediane par canal) : son fond, s'il est uni."""
    import numpy as np

    a = np.asarray(source.convert("RGB"))
    edge = np.concatenate([a[0], a[-1], a[:, 0], a[:, -1]])
    return tuple(int(v) for v in np.median(edge, axis=0))  # type: ignore[return-value]


def on_background(drawing, color: tuple[int, int, int]):
    """Dessin pose sur un fond uni. Le modele laisse souvent le fond transparent ; converti tel quel
    en RGB, ce fond devient NOIR et un bon dessin passe pour rate."""
    from PIL import Image

    rgba = drawing.convert("RGBA")
    flat = Image.new("RGB", rgba.size, color)
    flat.paste(rgba, mask=rgba.getchannel("A"))
    return flat


def fidelity(source, drawing) -> dict:
    """`source`, `drawing` : images PIL RGB de meme taille. Rend {mean_delta_e, bad_fraction}."""
    import numpy as np
    from PIL import Image, ImageFilter

    scale = min(1.0, 256.0 / max(source.size))
    size = (max(1, round(source.size[0] * scale)), max(1, round(source.size[1] * scale)))
    prep = [im.resize(size, Image.Resampling.BOX).filter(ImageFilter.GaussianBlur(1.0))
            for im in (source.convert("RGB"), drawing.convert("RGB"))]
    a, b = (_lab(np.asarray(im)) for im in prep)
    delta = np.sqrt(((a - b) ** 2).sum(axis=-1))
    return {"mean_delta_e": round(float(delta.mean()), 2),
            "bad_fraction": round(float((delta > BAD_DELTA_E).mean()), 3)}
