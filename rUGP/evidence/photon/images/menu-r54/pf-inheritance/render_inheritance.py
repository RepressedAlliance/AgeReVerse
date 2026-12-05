"""Compose PF's Chronicles title art over the original Japanese canvases."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy.ndimage import distance_transform_edt
from scipy.sparse import coo_matrix
from scipy.sparse.linalg import spsolve


LANCZOS = Image.Resampling.LANCZOS
SCALE = 16


def load_rgba(path, size):
    with Image.open(path) as image:
        if image.size != size or image.mode != "RGBA":
            raise ValueError(f"Unexpected source shape: {path}: {image.mode} {image.size}")
        return image.copy()


def polygon_mask(size, vertices):
    mask = Image.new("1", size)
    ImageDraw.Draw(mask).polygon([tuple(p) for p in vertices], fill=1)
    return np.asarray(mask)


def with_rgb(original, pixels):
    result = Image.fromarray(np.clip(np.rint(pixels), 0, 255).astype(np.uint8))
    result.putalpha(original.getchannel("A"))
    return result


def blend_plate(original, patch, vertices, feather, *, opaque_neighbors=False):
    """Carry the generated repair's texture in, and solve color continuity at the edge."""
    source = np.asarray(original, dtype=np.float64)[..., :3]
    generated = np.asarray(patch.convert("RGB"), dtype=np.float64)
    mask = polygon_mask(original.size, vertices)
    y, x = np.where(mask)
    index = np.full(mask.shape, -1)
    index[y, x] = np.arange(len(y))
    rhs = np.zeros((len(y), 3))
    opaque = np.asarray(original.getchannel("A")) == 255
    rows = [index[y, x]]
    cols = [index[y, x]]
    values = [np.full(len(y), 4.0)]
    for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        ny, nx = y + dy, x + dx
        other = index[ny, nx]
        inside = other >= 0
        rows.append(index[y[inside], x[inside]])
        cols.append(other[inside])
        values.append(np.full(np.count_nonzero(inside), -1.0))
        boundary = ~inside
        # The thumbnail's translucent white frame is outside the painting.
        # Exclude it from the color solve so it cannot brighten the repaired illustration.
        matches = boundary & opaque[ny, nx] if opaque_neighbors else boundary
        rhs[matches] += source[ny[matches], nx[matches]] - generated[ny[matches], nx[matches]]
    matrix = coo_matrix((np.concatenate(values), (np.concatenate(rows), np.concatenate(cols))),
                        shape=(len(y), len(y))).tocsc()
    correction = spsolve(matrix, rhs)
    alpha = np.clip(distance_transform_edt(mask)[mask] / feather, 0, 1)[:, None]
    source[mask] += alpha * (generated[mask] + correction - source[mask])
    return with_rgb(original, source)


def make_font(path, size, weight):
    font = ImageFont.truetype(str(path), round(size))
    font.set_variation_by_axes([weight])
    return font


def row_masks(config, font_file, weight):
    """Render one baseline and natural advances, then transform the whole row."""
    font = make_font(font_file, config["size_px"] * SCALE, weight)
    text = config["text"]
    ink = font.getbbox(text, anchor="ls")
    pad = 16 * SCALE
    width = ink[2] - ink[0] + 2 * pad
    height = ink[3] - ink[1] + 2 * pad
    position = pad - ink[0], pad - ink[1]
    face = Image.new("L", (width, height))
    ImageDraw.Draw(face).text(position, text, font=font, fill=255, anchor="ls")
    ratio = config["horizontal_scale"]
    new_size = round(width * ratio), height
    face = face.resize(new_size, LANCZOS)
    reference = face.point(lambda value: 255 if value >= 128 else 0).getbbox()
    if "stroke_px" in config:
        edge = Image.new("L", (width, height))
        ImageDraw.Draw(edge).text(position, text, font=font, fill=255, anchor="ls",
                                 stroke_width=round(config["stroke_px"] * SCALE), stroke_fill=255)
        edge = edge.resize(new_size, LANCZOS)
        edge = edge.filter(ImageFilter.GaussianBlur(config["edge_sigma_px"] * SCALE))
    else:
        # Dilate after adjusting the line width so each glyph gets the same screen-space halo.
        signed_distance = (distance_transform_edt(np.asarray(face) < 128)
                           - distance_transform_edt(np.asarray(face) >= 128))
        edge = Image.fromarray(np.rint(255 * np.clip(
            0.5 + config["spread_px"] * SCALE - signed_distance, 0, 1)).astype(np.uint8))
        edge = edge.filter(ImageFilter.GaussianBlur(config["sigma_px"] * SCALE))
        dx, dy = (offset * SCALE for offset in config["offset_px"])
        edge = edge.transform(new_size, Image.Transform.AFFINE, (1, 0, -dx, 0, 1, -dy),
                              Image.Resampling.BICUBIC)
        edge = edge.point([round(a * config["opacity"]) for a in range(256)])
    return face, edge, reference


def draw_title(plate, config, font_file, weight, vertices):
    face, edge, reference = row_masks(config, font_file, weight)
    center_x, center_y = ((a + b) / 2 for a, b in zip(reference[:2], reference[2:]))
    target_x, target_y = (value * SCALE for value in config["ink_center_px"])
    origin_x = int((target_x - center_x) // SCALE)
    origin_y = int((target_y - center_y) // SCALE)
    px = target_x - center_x - origin_x * SCALE
    py = target_y - center_y - origin_y * SCALE
    native_w = (face.width + SCALE - 1) // SCALE
    native_h = (face.height + SCALE - 1) // SCALE

    permitted = polygon_mask(plate.size, vertices)
    result = np.array(plate.convert("RGB"), dtype=np.float64)
    for layer, color in ((edge, config["edge_rgb"]), (face, config["face_rgb"])):
        shifted = layer.transform((native_w * SCALE, native_h * SCALE), Image.Transform.AFFINE,
                                  (1, 0, -px, 0, 1, -py), Image.Resampling.BICUBIC)
        alpha = Image.new("L", plate.size)
        alpha.paste(shifted.resize((native_w, native_h), LANCZOS), (origin_x, origin_y))
        coverage = np.where(permitted, np.asarray(alpha) / 255, 0)[..., None]
        result += coverage * (np.asarray(color) - result)
    return with_rgb(plate, result)


def project_small(image, size, config):
    scale = config["scale"]
    contents = image.resize((round(image.width * scale), round(image.height * scale)), LANCZOS)
    canvas = Image.new("RGB", size)
    canvas.paste(contents.convert("RGB"), tuple(config["offset_px"]))
    return canvas


def verify(original, output, permits):
    source = np.asarray(original)
    result = np.asarray(output)
    if output.mode != "RGBA" or output.size != original.size:
        raise ValueError("Output geometry changed")
    if not np.array_equal(source[..., 3], result[..., 3]):
        raise ValueError("Original alpha changed")
    allowed = np.logical_or.reduce([polygon_mask(output.size, p) for p in permits])
    if not np.array_equal(source[~allowed], result[~allowed]):
        raise ValueError("Pixels changed outside the authorized masks")


def make_review(full, thumb, out, font_path, font_weight,
                filename="继承-原版与新版.png", headings=("日文原版", "简体中文新版")):
    pairs = [
        ("全屏标题 · 原尺寸", full),
        ("全屏标题 · 标题局部 3 倍", [im.crop((68, 404, 369, 529)).resize(
            (903, 375), Image.Resampling.NEAREST) for im in full]),
        ("选篇缩略图 · 原尺寸", thumb),
        ("选篇缩略图 · 3 倍", [im.resize((582, 348), Image.Resampling.NEAREST) for im in thumb]),
    ]
    gap, margin, row_label = 24, 32, 42
    width = 2 * full[0].width + gap + 2 * margin
    height = 2 * margin + row_label + sum(images[0].height + row_label + 18 for _, images in pairs)
    sheet = Image.new("RGB", (width, height), "#1b2029")
    draw = ImageDraw.Draw(sheet)
    font = make_font(font_path, 27, font_weight)
    midpoint = width // 2
    for center, title in zip((midpoint // 2, midpoint * 3 // 2), headings):
        draw.text((center, margin), title, fill="#f3f5fb", font=font, anchor="mt")
    y = margin + row_label
    for title, images in pairs:
        draw.text((margin, y), title, fill="#c4d1e4", font=font)
        y += row_label
        for center, im in zip((midpoint // 2, midpoint * 3 // 2), images):
            sheet.paste(im, (center - im.width // 2, y), im.getchannel("A"))
        y += images[0].height + 18
    sheet.save(out / filename)


def draw_title_pair(full_plate, thumb_plate, cfg, font):
    full_mask = cfg["full"]["mask"]
    big_mask = cfg["thumbnail_large"]["mask"]
    small_mask = cfg["thumbnail_small"]["mask"]
    full_new = draw_title(full_plate, cfg["full"], font, cfg["weight"], full_mask)
    thumb_new = draw_title(thumb_plate, cfg["thumbnail_large"], font, cfg["weight"], big_mask)
    small_clean = np.asarray(project_small(full_plate, thumb_plate.size, cfg["thumbnail_small"]), dtype=float)
    small_new = np.asarray(project_small(full_new, thumb_plate.size, cfg["thumbnail_small"]), dtype=float)
    pixels = np.asarray(thumb_new.convert("RGB"), dtype=float).copy()
    sel = polygon_mask(thumb_plate.size, small_mask)
    pixels[sel] += (small_new - small_clean)[sel]
    thumb_new = with_rgb(thumb_plate, pixels)
    return full_new, thumb_new


def render(source, plates, out, params, font):
    cfg = json.loads(params.read_text(encoding="utf-8"))
    if hashlib.sha256(font.read_bytes()).hexdigest() != cfg["font_sha256"]:
        raise ValueError("Font does not match the registered Noto Serif SC")
    full = load_rgba(source / "G1277-ja.png", (1280, 750))
    thumb = load_rgba(source / "G458-ja.png", (194, 116))
    out.mkdir(parents=True, exist_ok=True)

    full_mask = cfg["full"]["mask"]
    big_mask = cfg["thumbnail_large"]["mask"]
    small_mask = cfg["thumbnail_small"]["mask"]
    full_plate = load_rgba(plates / "G1277-textless.png", full.size)
    thumb_plate = load_rgba(plates / "G458-textless.png", thumb.size)
    full_new, thumb_new = draw_title_pair(full_plate, thumb_plate, cfg, font)

    for name, original, plate, finished, masks in (
        ("G1277", full, full_plate, full_new, [full_mask]),
        ("G458", thumb, thumb_plate, thumb_new, [big_mask, small_mask]),
    ):
        for image in (plate, finished):
            verify(original, image, masks)
        plate.save(out / f"{name}-textless.png")
        finished.save(out / f"{name}.png")
    make_review([full, full_new], [thumb, thumb_new], out, font, cfg["weight"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--plates", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--font", type=Path, default=Path("C:/Windows/Fonts/NotoSerifSC-VF.ttf"))
    parser.add_argument("--params", type=Path, default=Path(__file__).with_name("parameters.json"))
    args = parser.parse_args()
    render(args.source, args.plates, args.out, args.params, args.font)
