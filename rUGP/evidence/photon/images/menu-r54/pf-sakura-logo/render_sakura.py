"""Render the PF sakura chapter banners using retail contours and Glow Sans SC."""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy import ndimage


SIZE = (348, 152)
INTERIOR = (62, 44, 331, 131)
SCALE = 6
NEIGHBORS = np.ones((3, 3), dtype=bool)

# G449 uses three sets of placements. Scale retail contours uniformly;
# fit new type to an ink height and retain the exact font proportions.
G449_LAYOUTS = {
    "高位": ((68, 51, 27, 70), (51, 64, 92, 49), (15, 14, 17)),
    "齐底": ((67, 50, 27, 63), (51, 68, 91, 55), (13, 14, 17)),
    "舒展": ((70, 51, 27, 68), (50, 66, 93, 51), (18, 15, 20)),
}
G449_DEFAULT = "高位"

# Freeze the four approved G452 letter masks at their original positions and
# sizes. Only the connector is drawn from the new font and scaled uniformly.
G452_EXISTING = (
    ((2, 3), (68, 53, 137, 117)),
    ((7,), (137, 69, 195, 115)),
    ((4, 20, 21), (229, 58, 279, 113)),
    ((8, 12, 13), (281, 70, 325, 117)),
)


def retail_faces(original):
    rgb = np.asarray(original, dtype=np.int16)[:, :, :3]
    red, green, blue = rgb.transpose(2, 0, 1)
    left, top, right, bottom = INTERIOR
    seeds = np.zeros((SIZE[1], SIZE[0]), dtype=bool)
    seeds[top:bottom, left:right] = (
        (red >= 249) & (green >= 225) & (blue >= 237)
    )[top:bottom, left:right]
    regions, _ = ndimage.label(seeds, NEIGHBORS)
    # Retail composites pale edge pixels between the near-white face and the
    # pink keyline. Reuse their coverage and apply one new keyline to all faces.
    coverage = np.clip((green - 135) / (254 - 135), 0, 1)
    coverage[(red < 247) | (blue < 186) | (blue < green - 1)] = 0
    return regions, coverage


def retail_glyph(regions, coverage, ids):
    core = np.isin(regions, ids)
    assert core.any(), ids
    neighbors = ndimage.binary_dilation(core, NEIGHBORS) & ((regions == 0) | core)
    glyph = Image.fromarray(np.uint8(np.rint(255 * coverage * neighbors)))
    return glyph.crop(glyph.getbbox())


def chinese_glyph(letter, font):
    glyph = Image.new("L", (384, 384))
    ImageDraw.Draw(glyph).text(
        (48, 44), letter, fill=255, font=font, anchor="lt", language="zh"
    )
    return glyph.crop(glyph.getbbox())


def scaled_box(box):
    return tuple(value * SCALE for value in box)


def compose(original, plate, face):
    mask = np.asarray(face)
    distance = ndimage.distance_transform_edt(mask < 128)
    outline = Image.fromarray(np.uint8(np.clip(1.0 + 1.35 * SCALE - distance, 0, 1) * 255))
    layer = Image.new("RGBA", face.size)
    treatments = (
        ((255, 104, 184), outline.filter(ImageFilter.GaussianBlur(2.1 * SCALE))
          .point(lambda value: round(value * 0.68)), (0, 1.0)),
        ((236, 93, 162), outline.filter(ImageFilter.GaussianBlur(0.4 * SCALE))
          .point(lambda value: round(value * 0.74)), (0.45, 1.65)),
        ((254, 124, 194), outline, (0, 0)),
        ((254, 254, 254), face, (0, 0)),
    )
    for color, channel, offset in treatments:
        ink = Image.new("RGBA", layer.size, color + (255,))
        ink.putalpha(channel)
        layer.alpha_composite(ink, tuple(round(value * SCALE) for value in offset))

    assert original.mode == plate.mode == "RGBA" and original.size == plate.size == SIZE
    inside = Image.alpha_composite(plate, layer.resize(SIZE, Image.Resampling.LANCZOS))
    inside.putalpha(original.getchannel("A"))
    result = original.copy()
    result.paste(inside.crop(INTERIOR), INTERIOR[:2])
    return result


def scaled_glyph(mask, native_height):
    height = native_height * SCALE
    width = round(mask.width * height / mask.height)
    return mask.resize((width, height), Image.Resampling.LANCZOS)


def render_g449(original, plate, font, layout=G449_DEFAULT):
    regions, coverage = retail_faces(original)
    contours = (
        retail_glyph(regions, coverage, (1, 10, 11)),
        retail_glyph(regions, coverage, (3,)),
        chinese_glyph("为", font),
        chinese_glyph("武", font),
    )
    heights, tops, gaps = G449_LAYOUTS[layout]
    glyphs = [scaled_glyph(mask, height) for mask, height in zip(contours, heights)]
    advances = (0, *gaps)
    total_width = sum(mask.width for mask in glyphs) + sum(gaps) * SCALE
    center = (INTERIOR[0] + INTERIOR[2]) / 2
    left = round(center * SCALE - total_width / 2)

    face = Image.new("L", scaled_box(SIZE))
    for glyph, top, gap in zip(glyphs, tops, advances):
        left += gap * SCALE
        face.paste(glyph, (left, top * SCALE))
        left += glyph.width
    return compose(original, plate, face)


def render_g452(original, plate, font):
    regions, coverage = retail_faces(original)
    face = Image.new("L", scaled_box(SIZE))
    for ids, (left, top, right, bottom) in G452_EXISTING:
        approved_mask = retail_glyph(regions, coverage, ids)
        approved_mask = approved_mask.resize(
            scaled_box((right - left, bottom - top)), Image.Resampling.LANCZOS
        )
        face.paste(approved_mask, scaled_box((left, top)))
    connector = scaled_glyph(chinese_glyph("为", font), 28)
    center = (197 + 226) * SCALE / 2
    face.paste(connector, (round(center - connector.width / 2), 89 * SCALE))
    return compose(original, plate, face)


def read_inputs(folder, image_id):
    return (
        Image.open(folder / f"{image_id}-ja.png"),
        Image.open(folder / f"{image_id}-plate.png"),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", type=Path, help="Directory containing G449/G452-ja.png and -plate.png")
    parser.add_argument("output", type=Path)
    parser.add_argument("--g449-font", type=Path, required=True, help="GlowSansSC-Normal-ExtraBold.otf")
    parser.add_argument("--g452-font", type=Path, required=True, help="GlowSansSC-Normal-Heavy.otf")
    parser.add_argument("--all-layouts", action="store_true", help="Also export each G449 layout")
    args = parser.parse_args()
    g449_font = ImageFont.truetype(str(args.g449_font), 280, layout_engine=ImageFont.Layout.RAQM)
    g452_font = ImageFont.truetype(str(args.g452_font), 280, layout_engine=ImageFont.Layout.RAQM)
    args.output.mkdir(parents=True, exist_ok=True)
    original, plate = read_inputs(args.inputs, "G449")
    render_g449(original, plate, g449_font).save(args.output / "G449.png")
    if args.all_layouts:
        for layout in G449_LAYOUTS:
            render_g449(original, plate, g449_font, layout).save(args.output / f"G449-{layout}.png")
    original, plate = read_inputs(args.inputs, "G452")
    render_g452(original, plate, g452_font).save(args.output / "G452.png")
