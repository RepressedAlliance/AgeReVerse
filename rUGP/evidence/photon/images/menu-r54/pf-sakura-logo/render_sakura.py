"""Render the PF sakura chapter banners using the retail glyph contours and Heavy SC glyphs."""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy import ndimage


SIZE = (348, 152)
INTERIOR = (62, 44, 331, 131)
SCALE = 6
NEIGHBORS = np.ones((3, 3), dtype=bool)

# White-face component numbers in the original inner frame. Each destination
# is (left, top, right, bottom). The smaller connector sits near the bottom.
LAYOUT = {
    "G449": [
        ((1, 10, 11), (65, 53, 127, 115)),
        ((3,), (126, 63, 181, 112)),
        ("为", (181, 91, 208, 119)),
        ("武", (208, 54, 327, 118)),
    ],
    "G452": [
        ((2, 3), (68, 53, 137, 117)),
        ((7,), (137, 69, 195, 115)),
        ("为", (197, 89, 226, 117)),
        ((4, 20, 21), (229, 58, 279, 113)),
        ((8, 12, 13), (281, 70, 325, 117)),
    ],
}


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
    if letter == "武":
        # Match the rightward thrust of the three original katakana without
        # tilting the horizontal crossbars.
        glyph = glyph.transform(
            glyph.size, Image.Transform.AFFINE, (1, 0.17, -31, 0, 1, 0),
            resample=Image.Resampling.BICUBIC,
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


def render(image_id, original, plate, font):
    regions, coverage = retail_faces(original)
    face = Image.new("L", scaled_box(SIZE))
    for glyph, (left, top, right, bottom) in LAYOUT[image_id]:
        sample = (
            chinese_glyph(glyph, font)
            if isinstance(glyph, str)
            else retail_glyph(regions, coverage, glyph)
        )
        sample = sample.resize(
            scaled_box((right - left, bottom - top)), Image.Resampling.LANCZOS
        )
        face.paste(sample, scaled_box((left, top)))
    return compose(original, plate, face)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", type=Path, help="Directory containing G449/G452-ja.png and -plate.png")
    parser.add_argument("output", type=Path)
    parser.add_argument("--font", type=Path, required=True, help="Noto Sans SC variable font")
    args = parser.parse_args()
    font = ImageFont.truetype(str(args.font), 280, layout_engine=ImageFont.Layout.RAQM)
    font.set_variation_by_axes([900])
    args.output.mkdir(parents=True, exist_ok=True)
    for image_id in LAYOUT:
        original = Image.open(args.inputs / f"{image_id}-ja.png")
        plate = Image.open(args.inputs / f"{image_id}-plate.png")
        render(image_id, original, plate, font).save(args.output / f"{image_id}.png")
