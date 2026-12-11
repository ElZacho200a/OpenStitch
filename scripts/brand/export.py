#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build standalone OpenStitch vectors, raster previews and the Windows ICO."""
import argparse
from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET

from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont
from resvg_py import svg_to_bytes


ROOT = Path(__file__).resolve().parents[2]
BRAND = ROOT / "resources/brand"
NUNITO = ROOT / "resources/themes/bubblegum/assets/fonts/Nunito[wght].ttf"
NS = "http://www.w3.org/2000/svg"
ET.register_namespace("", NS)

SIZES = (16, 24, 32, 48, 64, 128, 256, 512)
NIGHT, VIOLET, ORCHID, PINK, WHITE = (
    "#10132F", "#7118E8", "#B52DD7", "#F52D78", "#F7F5F9"
)
# Background, needle and three stops along the same thread.
THEMES = {
    "neo": ("#21183D", WHITE, "#A967FF", "#D14CEA", "#FF578D"),
    "abysse": ("#062536", WHITE, "#208AFF", "#20C2EF", "#54F1E0"),
    "marin": ("#102748", "#E9F7FF", "#4FAFFF", "#8ED8FF", "#E1F7FF"),
    "clair": ("#F6E8CB", NIGHT, "#22284E", "#303A65", "#4B5483"),
}


def element(parent, tag, **attrs):
    return ET.SubElement(parent, f"{{{NS}}}{tag}", attrs)


def svg(width, height, title):
    root = ET.Element(f"{{{NS}}}svg", {"viewBox": f"0 0 {width} {height}"})
    element(root, "title").text = title
    return root


def mark(name, needle=NIGHT, stops=(VIOLET, ORCHID, PINK), mono=None):
    root = ET.parse(BRAND / "source" / f"{name}.svg").getroot()
    colors = dict(zip((NIGHT, VIOLET, ORCHID, PINK), (needle, *stops)))
    for node in root.iter():
        for attr in ("fill", "stroke", "stop-color"):
            color = node.get(attr)
            if color in colors:
                node.set(attr, colors[color])
            if name == "heritage" and color == WHITE and attr == "fill":
                node.set(attr, WHITE if needle == NIGHT else "#21183D")

    if mono:
        root.remove(root.find(f"{{{NS}}}defs"))
        for path in root.findall(f"{{{NS}}}path"):
            path.set("fill", needle if mono == "plein" else "none")
            if mono == "contour":
                path.set("stroke", needle)
                path.set("stroke-width", "3.5")
                path.set("stroke-linejoin", "round")
    return root


def place(parent, source, transform):
    group = element(parent, "g", transform=transform)
    for child in list(source)[1:]:  # Title fourni par le SVG de destination.
        group.append(child)


def lettering():
    """Contour de chaque demi-mot dans le repère du texte, en unités de police."""
    with TTFont(NUNITO) as font:
        glyphs = font.getGlyphSet(location={"wght": 850})
        cmap = font.getBestCmap()
        paths = []
        bounds = BoundsPen(glyphs)
        advance = 0
        for word in ("Open", "Stitch"):
            pen = SVGPathPen(glyphs, ntos=lambda value: f"{value:.2f}".rstrip("0").rstrip("."))
            for char in word:
                glyph = glyphs[cmap[ord(char)]]
                matrix = (1, 0, 0, -1, advance, 0)
                glyph.draw(TransformPen(pen, matrix))
                glyph.draw(TransformPen(bounds, matrix))
                advance += glyph.width - 18
            paths.append(pen.getCommands())
    return paths, bounds.bounds


def signature(layout, dark, outlines):
    ink = WHITE if dark else NIGHT
    stops = ("#A967FF", "#D14CEA", "#FF578D") if dark else (VIOLET, ORCHID, PINK)
    if layout == "horizontale":
        root = svg(840, 220, "OpenStitch — Signature horizontale")
        place(root, mark("heritage", ink, stops), "translate(12 8) scale(.6)")
        area = (290, 40, 520, 140)
    else:
        root = svg(480, 450, "OpenStitch — Signature verticale")
        place(root, mark("heritage", ink, stops), "translate(30 12)")
        area = (30, 353, 420, 83)

    paths, (left, top, right, bottom) = outlines
    x, y, width, height = area
    scale = min(width / (right - left), height / (bottom - top))
    offset_x = x + (width - (left + right) * scale) / 2
    offset_y = y + (height - (top + bottom) * scale) / 2
    words = element(root, "g", transform=f"translate({offset_x:.3f} {offset_y:.3f}) scale({scale:.6f})")
    for path, color in zip(paths, (ink, stops[0])):
        element(words, "path", fill=color, d=path)
    return root


def badge(name):
    background, ink, *stops = THEMES[name]
    root = svg(320, 320, f"OpenStitch — Icône {name.title()}")
    element(root, "rect", x="3", y="3", width="314", height="314", rx="73", fill=background)
    place(root, mark("minimal", ink, stops), "translate(34 34) scale(.7875)")
    return root


def document_icon():
    root = svg(320, 320, "Projet OpenStitch (.osp)")
    element(root, "path", fill=WHITE, stroke=NIGHT, d="M66 21 H202 L265 85 V299 H66 Z",
            **{"stroke-width": "13", "stroke-linejoin": "round"})
    element(root, "path", fill="none", stroke=NIGHT, d="M202 21 V85 H265",
            **{"stroke-width": "13", "stroke-linejoin": "round"})
    place(root, mark("minimal"), "translate(71 99) scale(.56)")
    return root


def splash_mark(name, thread_only=False):
    _, ink, *stops = THEMES[name]
    root = mark("minimal", ink, stops)
    if thread_only:
        paths = {path.get("id"): path for path in root.findall(f"{{{NS}}}path")}
        root.remove(paths["needle"])
        outer, _, _ = paths["tentacle"].get("d").partition("Z")
        paths["tentacle"].set("d", outer + "Z")
    return root


def serialize(root):
    ET.indent(root, space="  ")
    return ET.tostring(root, encoding="unicode") + "\n"


def render(document, size):
    png = svg_to_bytes(svg_string=document, width=size)
    return Image.open(BytesIO(png)).convert("RGBA")


def save_icon(document, output, png_prefix=None):
    sizes = SIZES[:-1]
    frames = [render(document, size) for size in sizes]
    if png_prefix:
        for size, frame in zip(sizes, frames):
            frame.save(output.parent / f"{png_prefix}-{size}.png")
    frames[-1].save(output, sizes=[(size, size) for size in sizes], append_images=frames[:-1])


def preview(documents, output):
    board = Image.new("RGB", (1100, 1510), "#ECE8F2")
    draw = ImageDraw.Draw(board)
    title = ImageFont.load_default(size=30)
    label = ImageFont.load_default(size=17)
    draw.text((34, 24), "OpenStitch / Kit vectoriel", font=title, fill=NIGHT)
    for index, (variant, background) in enumerate((("clair", WHITE), ("sombre", "#21183D"))):
        y = 81 + index * 159
        draw.rounded_rectangle((34, y, 1066, y + 145), radius=15, fill=background)
        signed = render(documents[f"signature-horizontale-{variant}"], 500)
        board.paste(signed, (62, y + 7), signed)
        for col, key in enumerate(("minimal", "mono-plein", "mono-contour")):
            art = f"{key}-sombre" if index == 1 else key
            image = render(documents[art], 98)
            x = 660 + col * 122
            board.paste(image, (x, y + 9), image)
            draw.text((x, y + 114), ("Minimaliste", "Mono plein", "Mono contour")[col],
                      font=label, fill=NIGHT if index == 0 else WHITE)

    for index, name in enumerate(THEMES):
        x = 104 + index * 265
        icon = render(documents[f"icone-{name}"], 90)
        board.paste(icon, (x, 411), icon)
        draw.text((x + 45, 514), name.title(), font=label, fill=NIGHT, anchor="mt")

    dark_panel = "#10132F"
    small_sizes = SIZES[:6]
    for index, (background, ink) in enumerate(((WHITE, NIGHT), (dark_panel, WHITE))):
        y = 558 + index * 185
        draw.rounded_rectangle((34, y, 1066, y + 173), radius=15, fill=background)
        for col, size in enumerate(small_sizes):
            x = 120 + col * 168
            icon = render(documents["icone-neo"], size)
            board.paste(icon, (x - size // 2, y + 74 - size // 2), icon)
            draw.text((x, y + 148), f"{size} px", font=label, fill=ink, anchor="mt")
    for x, size in ((215, 256), (726, 512)):
        icon = render(documents["icone-neo"], size)
        board.paste(icon, (x - size // 2, 1186 - size // 2), icon)
        draw.text((x, 1460), f"{size} px", font=label, fill=NIGHT, anchor="mt")
    board.save(output)


def generate(output):
    outlines = lettering()
    roots = {
        "heritage": mark("heritage"),
        "minimal": mark("minimal"),
        "minimal-sombre": mark("minimal", WHITE, ("#A967FF", "#D14CEA", "#FF578D")),
        "mono-plein": mark("minimal", mono="plein"),
        "mono-contour": mark("minimal", mono="contour"),
    }
    for mode in ("plein", "contour"):
        roots[f"mono-{mode}-sombre"] = mark("minimal", WHITE, mono=mode)
    for layout in ("horizontale", "verticale"):
        for appearance in ("clair", "sombre"):
            roots[f"signature-{layout}-{appearance}"] = signature(layout, appearance == "sombre", outlines)
    for name in THEMES:
        roots[f"icone-{name}"] = badge(name)
    roots["icone-projet"] = document_icon()
    documents = {name: serialize(root) for name, root in roots.items()}
    for name, document in documents.items():
        (output / f"{name}.svg").write_text(document, encoding="utf-8", newline="\n")

    for name in roots:
        render(documents[name], 512).save(output / f"{name}-512.png")

    save_icon(documents["icone-neo"], output / "openstitch.ico", png_prefix="icone-neo")
    save_icon(documents["icone-projet"], output / "openstitch-projet.ico")
    for theme in ("abysse", "marin", "clair"):
        name = f"icone-{theme}"
        render(documents[name], 64).save(output / f"{name}-64.png")
    for theme in THEMES:
        for layer, thread_only in (("fil", True), ("embleme", False)):
            render(serialize(splash_mark(theme, thread_only)), 256).save(
                output / f"demarrage-{layer}-{theme}.png"
            )
    preview(documents, output / "planche-recette.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Comparer les exports versionnés aux sources.")
    args = parser.parse_args()
    output = BRAND / "exports"
    if args.check:
        with TemporaryDirectory() as temporary:
            generated = Path(temporary)
            generate(generated)
            existing = {path.name for path in output.iterdir() if path.is_file()}
            expected = {path.name for path in generated.iterdir()}
            different = sorted(
                (existing ^ expected) |
                {name for name in existing & expected
                 if (output / name).read_bytes() != (generated / name).read_bytes()}
            )
            if different:
                parser.exit(1, "Exports divergents : " + ", ".join(different) + "\n")
            print(f"{len(expected)} exports conformes aux sources.")
    else:
        output.mkdir(parents=True, exist_ok=True)
        generate(output)


if __name__ == "__main__":
    main()
