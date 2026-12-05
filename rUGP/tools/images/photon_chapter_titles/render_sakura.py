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

# (Top, height, left) for each glyph. The left value is on the 6x canvas,
# where the adjacent faces sit about 1.7 native pixels apart at their nearest
# point. This lets the 1.35 px keylines meet without merging the white faces.
G449_LAYOUTS = {
    "高位": ((52, 73, 521), (49, 69, 871), (89, 35, 1199), (49, 76, 1388)),
    "齐底": ((53, 72, 533), (50, 69, 883), (90, 34, 1211), (52, 73, 1394)),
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
    face = np.zeros((SIZE[1] * SCALE, SIZE[0] * SCALE), dtype=np.uint8)
    for contour, (top, height, left) in zip(contours, G449_LAYOUTS[layout]):
        glyph = np.asarray(scaled_glyph(contour, height))
        y = top * SCALE
        region = face[y:y + glyph.shape[0], left:left + glyph.shape[1]]
        np.maximum(region, glyph, out=region)
    return compose(original, plate, Image.fromarray(face))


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


def read_rgba(path, size):
    with Image.open(path) as image:
        if (image.mode, image.size) != ("RGBA", size):
            raise ValueError(f"{path} must be an RGBA image of size {size}")
        return image.copy()


def read_inputs(source, plates, image_id):
    return (read_rgba(source / f"{image_id}-ja.png", SIZE),
            read_rgba(plates / f"{image_id}-plate.png", SIZE))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True, help="Directory containing G449/G452-ja.png")
    parser.add_argument("--plates", type=Path, required=True, help="Directory containing G449/G452-plate.png")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--g449-font", type=Path, required=True, help="GlowSansSC-Normal-ExtraBold.otf")
    parser.add_argument("--g452-font", type=Path, required=True, help="GlowSansSC-Normal-Heavy.otf")
    parser.add_argument("--all-layouts", action="store_true", help="Also export each G449 layout")
    args = parser.parse_args()
    g449_font = ImageFont.truetype(str(args.g449_font), 280, layout_engine=ImageFont.Layout.RAQM)
    g452_font = ImageFont.truetype(str(args.g452_font), 280, layout_engine=ImageFont.Layout.RAQM)
    args.output.mkdir(parents=True, exist_ok=True)
    original, plate = read_inputs(args.source, args.plates, "G449")
    render_g449(original, plate, g449_font).save(args.output / "G449.png")
    if args.all_layouts:
        for layout in G449_LAYOUTS:
            render_g449(original, plate, g449_font, layout).save(args.output / f"G449-{layout}.png")
    original, plate = read_inputs(args.source, args.plates, "G452")
    render_g452(original, plate, g452_font).save(args.output / "G452.png")


if __name__ == "__main__":
    main()
