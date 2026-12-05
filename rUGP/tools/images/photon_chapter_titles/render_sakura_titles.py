"""Build full-screen PF Sakura titles from native contours and approved clean plates."""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter, ImageFont
from scipy import ndimage as ndi

from render_sakura import G449_DEFAULT, G449_LAYOUTS, G452_EXISTING, SCALE, chinese_glyph, read_rgba


EDIT_CROP = (576, 72, 1280, 424)
FRAME = (1280, 750)
# Uniform registration from the Japanese banner face to its native title face.
# Each entry is (scale, x translation, y translation) in native pixels.
TRANSFORMS = {
    1272: (2.28663553, 476.28952713, 20.09397173),
    1273: (2.29016282, 472.73815075, 17.50477202),
}
G1272_OPTICAL_X = (-1.0, 0.0, 2.6, 1.0)
G1273_NATIVE_IDS = ((1, 2), (4,), (3, 14, 15), (5, 6, 7))
# Offsets from 我, in banner units, fitted against the visible G452 lettering
# including its pink border. The large white contours keep their native width.
G1273_BANNER_OFFSETS = (0.0, 59.55, 101.1, 126.35, 179.45)
NEIGHBORS = np.ones((3, 3), dtype=bool)
WHITE = (254, 254, 254)
KEYLINE = (124, 200, 254)
SHADOW = (44, 75, 221)
OUTLINE = 1.45
SHADOW_OPACITY = 0.78
SHADOW_SIGMA = 1.9
SHADOW_OFFSET = (1.75, 2.7)


def native_labels(original):
    r, g, b = np.asarray(original)[:, :, :3].transpose(2, 0, 1)
    face = np.zeros(r.shape, dtype=bool)
    face[134:302, 620:1233] = ((r >= 220) & (g >= 243) & (b >= 247))[134:302, 620:1233]
    return ndi.label(face, NEIGHBORS)[0]


def glyph_from_native(original, labels, ids):
    rgb = np.asarray(original, dtype=np.float32)[:, :, :3]
    keyline = np.asarray(KEYLINE, dtype=np.float32)
    direction = np.asarray(WHITE, dtype=np.float32) - keyline
    coverage = ((rgb - keyline) * direction).sum(2) / (direction @ direction)
    selected = np.isin(labels, ids)
    neighbors = ndi.binary_dilation(selected, NEIGHBORS) & ((labels == 0) | selected)
    face = Image.fromarray(np.rint(np.clip(coverage, 0, 1) * 255 * neighbors).astype("uint8"))
    return face.crop(face.getbbox())


def glyphs_for(chapter, original, labels, font, alignment="left"):
    transform, tx, ty = TRANSFORMS[chapter]
    if chapter == 1272:
        specs = G449_LAYOUTS[G449_DEFAULT]
        masks = [glyph_from_native(original, labels, ids) for ids in ((1, 10), (3,))]
        masks.extend(chinese_glyph(letter, font) for letter in "为武")
        return [(mask, left / SCALE * transform + tx + adjust, top * transform + ty,
                 height * transform) for mask, (top, height, left), adjust in
                zip(masks, specs, G1272_OPTICAL_X)]

    masks = [glyph_from_native(original, labels, ids) for ids in G1273_NATIVE_IDS]
    tops = [box[1] for _, box in G452_EXISTING]
    heights = [mask.height for mask in masks]
    masks.insert(2, chinese_glyph("为", font))
    tops.insert(2, 89)
    heights.insert(2, 28 * transform)
    japanese = np.nonzero(labels)[1]
    native_left = japanese.min() - 1
    native_right = japanese.max() + 2
    offset = native_left
    if alignment == "center":
        width = G1273_BANNER_OFFSETS[-1] * transform + masks[-1].width
        offset = (native_left + native_right - width) / 2
    return [(mask, offset + x * transform, top * transform + ty, height)
            for mask, x, top, height in zip(masks, G1273_BANNER_OFFSETS, tops, heights)]


def title_face(chapter, original, labels, font, alignment="left"):
    left, top, right, bottom = EDIT_CROP
    face = np.zeros(((bottom - top) * SCALE, (right - left) * SCALE), dtype=np.uint8)
    for glyph, x, y, height in glyphs_for(chapter, original, labels, font, alignment):
        h = round(height * SCALE)
        w = round(glyph.width * height * SCALE / glyph.height)
        x = round((x - left) * SCALE)
        y = round((y - top) * SCALE)
        scaled = np.asarray(glyph.resize((w, h), Image.Resampling.LANCZOS))
        view = face[y:y+h, x:x+w]
        np.maximum(view, scaled, out=view)
    return face


def finish(chapter, original, plate, labels, erased_mask, font, alignment="left"):
    left, top, right, bottom = EDIT_CROP
    size = (right - left, bottom - top)
    face = title_face(chapter, original, labels, font, alignment)
    high = face.shape[::-1]
    # One keyline and one shadow for the entire line at supersampled resolution.
    distance = ndi.distance_transform_edt(face < 128)
    outline = Image.fromarray(np.uint8(np.clip(0.5 + OUTLINE * SCALE - distance, 0, 1) * 255))
    shadow = outline.filter(ImageFilter.GaussianBlur(SHADOW_SIGMA * SCALE))
    shadow = shadow.point(lambda value: round(value * SHADOW_OPACITY))
    layer = Image.new("RGBA", high)
    for color, mask, offset in (
        (SHADOW, shadow, SHADOW_OFFSET), (KEYLINE, outline, (0, 0)), (WHITE, Image.fromarray(face), (0, 0))
    ):
        ink = Image.new("RGBA", high, color)
        ink.putalpha(mask)
        layer.alpha_composite(ink, tuple(round(value * SCALE) for value in offset))
    layer = layer.resize(size, Image.Resampling.LANCZOS)

    final = plate.copy()
    final.paste(Image.alpha_composite(plate.crop(EDIT_CROP), layer), (left, top))
    final.putalpha(original.getchannel("A"))
    edit_mask = erased_mask.copy()
    edit_mask[top:bottom, left:right] |= np.asarray(layer.getchannel("A")) > 0
    # The entire PNG, including RGB below transparent pixels, is unchanged
    # outside the title's removal and new typesetting footprints.
    if not np.array_equal(np.asarray(final)[~edit_mask], np.asarray(original)[~edit_mask]):
        raise ValueError("Rendered pixels changed outside the title mask")
    return final


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--plates", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--fonts", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for chapter, weight in ((1272, "ExtraBold"), (1273, "Heavy")):
        stem = f"G{chapter}"
        original = read_rgba(args.source / f"{stem}-ja.png", FRAME)
        plate = read_rgba(args.plates / f"{stem}-textless.png", FRAME)
        original_pixels, plate_pixels = np.asarray(original), np.asarray(plate)
        erased = np.any(original_pixels != plate_pixels, axis=2)
        left, top, right, bottom = EDIT_CROP
        permitted = np.zeros_like(erased)
        permitted[top:bottom, left:right] = True
        if (erased & ~permitted).any() or not np.array_equal(original_pixels[..., 3], plate_pixels[..., 3]):
            raise ValueError(f"{stem}: clean plate must preserve alpha and pixels outside the title crop")
        font = ImageFont.truetype(str(args.fonts / f"GlowSansSC-Normal-{weight}.otf"),
                                  280, layout_engine=ImageFont.Layout.RAQM)
        final = finish(chapter, original, plate, native_labels(original), erased, font)
        final.save(args.output / f"{stem}.png")


if __name__ == "__main__":
    main()
