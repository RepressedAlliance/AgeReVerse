"""Build full-screen PF Sakura titles from native contours and ImageGen plates."""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter, ImageFont
from scipy import ndimage as ndi, sparse
from scipy.sparse.linalg import spsolve

from render_sakura import G449_DEFAULT, G449_LAYOUTS, G452_EXISTING, SCALE, chinese_glyph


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


def align_imagegen(source, full, generated_crop, known, chapter):
    width, height = source.shape[1], source.shape[0]
    y, x = np.mgrid[:height, :width].astype(np.float32)
    # Preserve the original surrounding edges. Register overlapping patches of
    # the generated continuation against the visible native pixels.
    blurred_source = ndi.gaussian_filter(source, (0.85, 0.85, 0))
    blurred_full = ndi.gaussian_filter(full, (0.70, 0.70, 0))
    blurred_crop = ndi.gaussian_filter(generated_crop, (1.3, 1.3, 0))
    weight = np.zeros((height, width), dtype=np.float32)
    accum = np.zeros_like(source)
    for center_y in range(48, 258, 24):
        for center_x in range(57, width - 29, 25):
            tile = np.s_[center_y-22:center_y+23, center_x-23:center_x+24]
            valid = known[tile]
            if valid.all():
                continue
            near = ndi.distance_transform_edt(valid)
            weights = np.exp(-((x[tile] - center_x) / 15)**2 - ((y[tile] - center_y) / 15)**2)
            match_weights = weights * valid * (0.55 + 0.45 * np.minimum(near, 4) / 4)
            best = None
            for image, base in ((blurred_full, full), (blurred_crop, generated_crop)):
                for dx, dy in ((0, 0), (-2, 0), (2, 0), (0, -3), (0, 3), (-5, 0), (5, 0),
                               (0, -6), (0, 6), (-4, -4), (4, 4), (-4, 4), (4, -4)):
                    ref = np.s_[center_y-22+dy:center_y+23+dy, center_x-23+dx:center_x+24+dx]
                    residual = blurred_source[tile] - image[ref]
                    bias = np.sum(residual * match_weights[:, :, None], axis=(0, 1))
                    bias /= max(match_weights.sum(), 1)
                    loss = (np.minimum(np.abs(residual - bias), 50) * match_weights[:, :, None]).sum()
                    # The crop edit is deliberately sharper. Prefer the first
                    # plate in defocused scenery when the registrations tie.
                    loss /= max(match_weights.sum(), 1)
                    crop_cost = 10.0 if chapter == 1272 else 2.6
                    loss += (abs(dx) + abs(dy)) * 0.35 + (image is blurred_crop) * crop_cost
                    if best is None or loss < best[0]:
                        best = (loss, base[ref] + 0.5 * bias)
            accum[tile] += best[1] * weights[:, :, None]
            weight[tile] += weights
    return np.divide(accum, weight[:, :, None], out=full.copy(), where=weight[:, :, None] > 0)


def plate_from_imagegen(original, labels, full_path, crop_path, chapter):
    # A tight footprint follows the original ink and the longer lower-right shadow.
    original_rgb = np.asarray(original, dtype=np.float32)[:, :, :3]
    core = labels > 0
    counts = np.bincount(labels.ravel())
    core &= counts[labels] >= 6
    if chapter == 1272:
        core &= labels <= 10
    distance = ndi.distance_transform_edt(~core)
    shadow_dist = ndi.shift(distance, (3, 2), order=0, cval=32)
    edit_mask = (distance <= 5.0) | (shadow_dist <= 8.2)
    if chapter == 1272:
        # Capture the longer title shadow where its blue overlaps the hair.
        y, x = np.mgrid[:core.shape[0], :core.shape[1]]
        edit_mask |= (((x - (769 + 0.29 * (y - 258))) / 34)**2
                      + ((y - 258) / 49)**2 <= 1)
    left, top, right, bottom = EDIT_CROP
    region = np.s_[top:bottom, left:right]
    source = original_rgb[region]
    mask = edit_mask[region]
    full = np.asarray(
        Image.open(full_path).convert("RGB").resize(FRAME, Image.Resampling.LANCZOS),
        dtype=np.float32,
    )[region]
    crop = np.asarray(
        Image.open(crop_path).convert("RGB").resize((right - left, bottom - top), Image.Resampling.LANCZOS),
        dtype=np.float32,
    )
    proposal = align_imagegen(source, full, crop, ~mask, chapter)
    if chapter == 1272:
        # The first generation tracks the oblique hair and ribbon edges closely.
        # Keep that single continuous texture rather than blending multiple edges.
        weight = np.clip((240 - np.arange(source.shape[1])) / 28, 0, 1)
        proposal = proposal * (1 - weight[None, :, None]) + full * weight[None, :, None]
        # Register the horizontal ledge as one continuous edge, including
        # under ケ and ル where tile-dependent edits can split the sill.
        y, x = np.mgrid[top:bottom, left:right]
        ledge = np.clip((x - 1018) / 19, 0, 1) * np.clip((278 - y) / 23, 0, 1)
        ledge = ledge * np.clip((y - 184) / 38, 0, 1)
        sill = ndi.gaussian_filter(ndi.shift(crop, (-2, 0, 0), order=1), (2.0, 2.0, 0))
        proposal += (sill - proposal) * ledge[:, :, None]

    # Solve for the per-channel colour correction to the generated gradients
    # while pinning the entire visible boundary to the native image.
    k = np.arange(mask.sum())
    indices = np.full(mask.shape, -1, dtype=int)
    indices[mask] = k
    ys, xs = np.where(mask)
    edge_difference = source - proposal
    row_ids, col_ids, data = [k], [k], [np.full(k.size, 4.0)]
    rhs = np.zeros((k.size, 3))
    for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
        neighbor = indices[ys + dy, xs + dx]
        inside = neighbor >= 0
        row_ids.append(k[inside])
        col_ids.append(neighbor[inside])
        data.append(np.full(inside.sum(), -1.0))
        rhs[~inside] += edge_difference[(ys + dy)[~inside], (xs + dx)[~inside]]
    matrix = sparse.csr_matrix(
        (np.concatenate(data), (np.concatenate(row_ids), np.concatenate(col_ids))),
        shape=(k.size, k.size),
    )
    result = np.asarray(original).copy()
    result[region][mask, :3] = np.rint(np.clip(proposal[mask] + spsolve(matrix, rhs), 0, 255))
    return Image.fromarray(result), edit_mask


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
    assert np.array_equal(np.asarray(final)[~edit_mask], np.asarray(original)[~edit_mask])
    assert np.array_equal(np.asarray(plate)[~erased_mask], np.asarray(original)[~erased_mask])
    return final, edit_mask


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--fonts", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for chapter, weight in ((1272, "ExtraBold"), (1273, "Heavy")):
        stem = f"G{chapter}"
        original = Image.open(args.inputs / f"{stem}-ja.png")
        assert original.size == FRAME and original.mode == "RGBA"
        labels = native_labels(original)
        plate, erase_mask = plate_from_imagegen(
            original, labels, args.inputs / f"{stem}-imagegen.png",
            args.inputs / f"{stem}-imagegen-crop.png", chapter
        )
        font = ImageFont.truetype(str(args.fonts / f"GlowSansSC-Normal-{weight}.otf"),
                                  280, layout_engine=ImageFont.Layout.RAQM)
        final, mask = finish(chapter, original, plate, labels, erase_mask, font)
        plate.save(args.output / f"{stem}-textless.png")
        final.save(args.output / f"{stem}.png")
        Image.fromarray(mask).save(args.output / f"{stem}-mask.png")


if __name__ == "__main__":
    main()
