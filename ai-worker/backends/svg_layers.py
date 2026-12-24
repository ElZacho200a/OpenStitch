# SPDX-License-Identifier: Apache-2.0
"""SVG genere par un modele -> carte d'etiquettes, une etiquette par forme VISIBLE.

Bibliotheque standard seule (xml.etree) : testable sans modele ni GPU. Le rendu lui-meme est
delegue a un moteur SVG (resvg) par le backend.

Principe : chaque forme dessinable recoit une couleur d'identifiant unique, opaque, sans
anticrenelage (`shape-rendering="crispEdges"`). Le moteur SVG applique l'ordre du peintre, les
transformations, les `<use>` et les `clip-path` ; chaque pixel du rendu porte donc l'identifiant
de la forme visible au-dessus. Les degrades, motifs et transparences de l'original ne servent
qu'a choisir la couleur informative (`fill`) de chaque forme, jamais sa geometrie.
"""
from __future__ import annotations

import copy
import re
import xml.etree.ElementTree as ET

SVG_NS = "http://www.w3.org/2000/svg"
XLINK_NS = "http://www.w3.org/1999/xlink"
DRAWABLE = {"path", "rect", "circle", "ellipse", "polygon", "polyline", "line"}
NOT_RENDERED = {"defs", "clipPath", "mask", "pattern", "symbol", "linearGradient", "radialGradient",
                "marker", "filter", "metadata", "title", "desc", "style", "script", "text"}
PAINT_PROPS = ("fill", "stroke", "opacity", "fill-opacity", "stroke-opacity", "stroke-width", "display",
               "visibility")
# En dessous de cette opacite cumulee, une forme est un voile (ombre, reflet) : elle ne masque pas
# ce qui est dessous et ne devient pas une region.
MIN_OPACITY = 0.35


class SvgError(ValueError):
    pass


_ATTR = re.compile(r"""\s([A-Za-z_:][\w:.-]*)\s*=\s*("[^"]*"|'[^']*')""")


def _drop_duplicate_attributes(svg: str) -> str:
    """Le modele ecrit parfois deux fois le meme attribut dans une balise (XML invalide) : on garde
    la premiere occurrence, comme le font les navigateurs."""
    def fix_tag(match: re.Match) -> str:
        seen: set[str] = set()

        def keep(attr: re.Match) -> str:
            name = attr.group(1)
            if name in seen:
                return ""
            seen.add(name)
            return attr.group(0)
        return _ATTR.sub(keep, match.group(0))
    return re.sub(r"<[A-Za-z][^<>]*>", fix_tag, svg)


_TAG = re.compile(r"<(/?)([A-Za-z][\w:.-]*)[^<>]*?(/?)>")


def _balance_tags(svg: str) -> str:
    """Balises desequilibrees (le modele ecrit parfois `<g .../>` puis `</g>`) : une fermeture
    orpheline est retiree, une ouverture oubliee est fermee avant la fermeture du parent."""
    out, stack, pos = [], [], 0
    for m in _TAG.finditer(svg):
        out.append(svg[pos:m.start()])
        pos = m.end()
        closing, name, selfclosing = m.group(1), m.group(2), m.group(3)
        if not closing:
            out.append(m.group(0))
            if not selfclosing:
                stack.append(name)
        elif name in stack:
            while stack[-1] != name:
                out.append(f"</{stack.pop()}>")
            stack.pop()
            out.append(m.group(0))
    out.append(svg[pos:])
    return "".join(out) + "".join(f"</{name}>" for name in reversed(stack))


RESOURCES = {"linearGradient", "radialGradient", "pattern", "clipPath", "mask", "filter", "marker"}
_ID = re.compile(r"""(\sid\s*=\s*)(["'])([^"']*)\2""")


def separate_shared_ids(svg: str) -> str:
    """Le modele nomme souvent pareil un degrade et le groupe qui l'utilise (`<linearGradient
    id="sky">` puis `<g id="sky">`). `url(#sky)` designe alors le groupe et la forme n'est plus
    peinte : tout un ciel disparait. La ressource recoit un nom a elle ; le groupe garde le sien,
    qui nomme les objets importes."""
    resources: set[str] = set()
    others: set[str] = set()
    for m in _TAG.finditer(svg):
        found = None if m.group(1) else _ID.search(m.group(0))
        if found:
            (resources if m.group(2) in RESOURCES else others).add(found.group(3))
    shared = resources & others
    if not shared:
        return svg

    def rename(m: re.Match) -> str:
        tag = m.group(0)
        if m.group(1) or m.group(2) not in RESOURCES:
            return tag
        tag = _ID.sub(lambda i: f"{i.group(1)}{i.group(2)}{i.group(3)}--paint{i.group(2)}"
                      if i.group(3) in shared else i.group(0), tag, count=1)
        return re.sub(r"""(href\s*=\s*["']#)([^"']*)""",  # degrade qui herite d'un autre
                      lambda h: h.group(0) + "--paint" if h.group(2) in shared else h.group(0), tag)
    svg = _TAG.sub(rename, svg)
    return re.sub(r"""url\(\s*["']?#([^)"'\s]+)["']?\s*\)""",
                  lambda u: f"url(#{u.group(1)}--paint)" if u.group(1) in shared else u.group(0), svg)


def is_looping(text: str, span: int = 1200) -> bool:
    """Le modele repete-t-il sans fin le meme court motif ? Il ne s'arrete alors qu'au plafond."""
    tail = text[-span:]
    if len(tail) < span:
        return False
    return any(tail == (tail[-period:] * (span // period + 1))[-span:] for period in range(1, span // 6))


def _parse(svg: str) -> str:
    """SVG du modele -> SVG bien forme ; reparations minimales et seulement si necessaire."""
    svg = separate_shared_ids(svg)
    try:
        ET.fromstring(svg)
        return svg
    except ET.ParseError:
        fixed = _balance_tags(_drop_duplicate_attributes(svg))
        ET.fromstring(fixed)  # leve ParseError si autre chose est casse
        return fixed


def extract_svg(raw: str) -> str:
    """Premier `<svg ...>...</svg>` complet et bien forme du texte rendu par le modele."""
    match = re.search(r"<svg\b.*?</svg>", raw or "", re.DOTALL)
    if not match:
        raise SvgError("SVG incomplet : balise </svg> absente (sortie tronquee ?)")
    try:
        return _parse(match.group(0))
    except ET.ParseError as exc:
        raise SvgError(f"SVG mal forme : {exc}") from exc


def repair_truncated_svg(raw: str) -> str:
    """SVG coupe par la limite de jetons -> SVG valide limite aux elements COMPLETS.

    Le modele dessine de l'arriere-plan vers le premier plan : ce qui manque est la fin (les
    details du dessus), jamais une forme deja ecrite. On coupe apres la derniere balise complete,
    puis on ferme les elements restes ouverts."""
    start = (raw or "").find("<svg")
    if start < 0:
        raise SvgError("aucune balise <svg> dans la sortie du modele")
    body = raw[start:raw.rfind(">") + 1]
    stack: list[str] = []
    for m in re.finditer(r"<(/?)([A-Za-z][\w:.-]*)[^<>]*?(/?)>", body):
        closing, name, selfclosing = m.group(1), m.group(2), m.group(3)
        if closing:
            if stack and stack[-1] == name:
                stack.pop()
        elif not selfclosing:
            stack.append(name)
    svg = body + "".join(f"</{name}>" for name in reversed(stack))
    try:
        return _parse(svg)
    except ET.ParseError as exc:
        raise SvgError(f"SVG tronque irreparable : {exc}") from exc


def _local(tag: str) -> str:
    return tag.rsplit("}", 1)[-1] if isinstance(tag, str) else ""


def _style(el: ET.Element) -> dict[str, str]:
    out = {}
    for part in (el.get("style") or "").split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            out[k.strip()] = v.strip()
    return out


def _prop(el: ET.Element, name: str) -> str | None:
    value = _style(el).get(name)
    return value if value is not None else el.get(name)


def _float(value: str | None, default: float) -> float:
    try:
        return float(str(value).strip().rstrip("%")) / (100.0 if str(value).strip().endswith("%") else 1.0)
    except (TypeError, ValueError):
        return default


def _href(el: ET.Element) -> str | None:
    ref = el.get("href") or el.get(f"{{{XLINK_NS}}}href")
    return ref[1:] if ref and ref.startswith("#") else None


def _hex(value: str | None) -> tuple[int, int, int] | None:
    if not value:
        return None
    v = value.strip().lower()
    if re.fullmatch(r"#[0-9a-f]{6}", v):
        return int(v[1:3], 16), int(v[3:5], 16), int(v[5:7], 16)
    if re.fullmatch(r"#[0-9a-f]{3}", v):
        return tuple(int(c * 2, 16) for c in v[1:])  # type: ignore[return-value]
    m = re.fullmatch(r"rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)", v)
    if m:
        return tuple(min(255, int(g)) for g in m.groups())  # type: ignore[return-value]
    named = {"black": (0, 0, 0), "white": (255, 255, 255), "red": (255, 0, 0), "green": (0, 128, 0),
             "blue": (0, 0, 255), "gray": (128, 128, 128), "grey": (128, 128, 128), "yellow": (255, 255, 0)}
    return named.get(v)


def _paint_color(paint: str | None, ids: dict[str, ET.Element]) -> tuple[int, int, int] | None:
    """Couleur representative d'une peinture : hex/rgb directs, moyenne des arrets d'un degrade."""
    if not paint:
        return None
    m = re.match(r"url\(\s*#([^)\s]+)\s*\)", paint.strip())
    if not m:
        return _hex(paint)
    grad = ids.get(m.group(1))
    seen = set()
    while grad is not None and not list(grad.iter(f"{{{SVG_NS}}}stop")) and _href(grad) and _href(grad) not in seen:
        seen.add(_href(grad))
        grad = ids.get(_href(grad))
    if grad is None:
        return None
    colors = [c for c in (_hex(_prop(s, "stop-color")) for s in grad.iter(f"{{{SVG_NS}}}stop")) if c]
    if not colors:
        return None
    return tuple(round(sum(c[i] for c in colors) / len(colors)) for i in range(3))  # type: ignore[return-value]


def label_color(index: int) -> str:
    """Identifiant 1..N encode en RGB 24 bits (0 = aucune forme)."""
    return f"#{index:06x}"


def _expand_uses(root: ET.Element, ids: dict[str, ET.Element]) -> None:
    """Remplace chaque `<use>` par un `<g>` portant sa transformation et une copie de sa cible."""
    for _ in range(8):  # profondeur maximale d'imbrication des <use>
        changed = False
        for parent in list(root.iter()):
            for i, child in enumerate(list(parent)):
                if _local(child.tag) != "use":
                    continue
                target = ids.get(_href(child) or "")
                group = ET.Element(f"{{{SVG_NS}}}g")
                for k, v in child.attrib.items():
                    if k not in ("x", "y", "width", "height", "href", f"{{{XLINK_NS}}}href", "id"):
                        group.set(k, v)
                x, y = _float(child.get("x"), 0.0), _float(child.get("y"), 0.0)
                transform = (child.get("transform") or "") + (f" translate({x},{y})" if x or y else "")
                if transform.strip():
                    group.set("transform", transform.strip())
                if target is not None:
                    clone = copy.deepcopy(target)
                    if _local(clone.tag) == "symbol":
                        clone.tag = f"{{{SVG_NS}}}g"
                        for k in ("viewBox", "preserveAspectRatio", "x", "y", "width", "height"):
                            clone.attrib.pop(k, None)
                    clone.attrib.pop("id", None)
                    group.append(clone)
                parent.remove(child)
                parent.insert(i, group)
                changed = True
        if not changed:
            return


def crop_to_image(svg: str, box: tuple[int, int, int, int], canvas: int, size: tuple[int, int]) -> str:
    """SVG du modele (dessine sur le carre `canvas` borde de gris) -> meme dessin dont la vue est
    exactement la zone de l'image source : `viewBox` recadre sur `box` (x, y, l, h en pixels du
    carre), `width`/`height` = taille source en pixels. Importe avec la largeur physique de
    l'image, il se superpose a elle ; ce qui depasse (la bordure grise) est hors de la vue."""
    ET.register_namespace("", SVG_NS)
    ET.register_namespace("xlink", XLINK_NS)
    root = ET.fromstring(svg)
    vb = [float(v) for v in re.split(r"[\s,]+", (root.get("viewBox") or "").strip()) if v]
    if len(vb) != 4 or vb[2] <= 0 or vb[3] <= 0:
        vb = [0.0, 0.0, _float(root.get("width"), canvas), _float(root.get("height"), canvas)]
    sx, sy = vb[2] / canvas, vb[3] / canvas
    bx, by, bw, bh = box
    root.set("viewBox", f"{vb[0] + bx * sx:g} {vb[1] + by * sy:g} {bw * sx:g} {bh * sy:g}")
    root.set("width", str(size[0]))
    root.set("height", str(size[1]))
    root.attrib.pop("preserveAspectRatio", None)
    return ET.tostring(root, encoding="unicode")


def label_svg(svg: str) -> tuple[str, list[dict]]:
    """(SVG d'etiquettes, couches). Couche i (1..N) = {index, tag, fill, stroke_only, element_id}."""
    ET.register_namespace("", SVG_NS)
    ET.register_namespace("xlink", XLINK_NS)
    root = ET.fromstring(svg)
    ids = {el.get("id"): el for el in root.iter() if el.get("id")}
    _expand_uses(root, ids)
    layers: list[dict] = []

    def walk(el: ET.Element, inherited: dict, hidden: bool) -> None:
        tag = _local(el.tag)
        if tag in NOT_RENDERED:
            hidden = True
        state = dict(inherited)
        for name in ("fill", "stroke", "stroke-width", "fill-opacity", "visibility"):
            value = _prop(el, name)
            if value is not None and value != "inherit":
                state[name] = value
        state["opacity"] = inherited["opacity"] * _float(_prop(el, "opacity"), 1.0)
        if _prop(el, "display") == "none":
            hidden = True
        for name in PAINT_PROPS:
            el.attrib.pop(name, None)
        style = {k: v for k, v in _style(el).items() if k not in PAINT_PROPS}
        if style:
            el.set("style", ";".join(f"{k}:{v}" for k, v in style.items()))
        else:
            el.attrib.pop("style", None)
        el.attrib.pop("mask", None)
        el.attrib.pop("filter", None)

        if tag in DRAWABLE and not hidden:
            fill = state["fill"]
            stroke = state["stroke"]
            fill_alpha = state["opacity"] * _float(state["fill-opacity"], 1.0)
            has_fill = fill != "none" and tag not in ("line", "polyline") and fill_alpha >= MIN_OPACITY
            has_stroke = (stroke not in (None, "none") and _float(state["stroke-width"], 1.0) > 0
                          and state["opacity"] >= MIN_OPACITY)
            if state["visibility"] in ("hidden", "collapse") or not (has_fill or has_stroke):
                el.set("fill", "none")
                el.set("stroke", "none")
            else:
                index = len(layers) + 1
                color = label_color(index)
                el.set("fill", color if has_fill else "none")
                el.set("stroke", color if has_stroke else "none")
                if has_stroke:
                    el.set("stroke-width", state["stroke-width"])
                rgb = _paint_color(fill if has_fill else stroke, ids)
                layers.append({"index": index, "tag": tag, "stroke_only": not has_fill,
                               "fill": "#%02x%02x%02x" % rgb if rgb else None, "element_id": el.get("id")})
        for child in el:
            walk(child, state, hidden)

    walk(root, {"fill": "black", "stroke": "none", "stroke-width": "1", "fill-opacity": "1",
                "visibility": "visible", "opacity": 1.0}, False)
    root.set("shape-rendering", "crispEdges")
    return ET.tostring(root, encoding="unicode"), layers

