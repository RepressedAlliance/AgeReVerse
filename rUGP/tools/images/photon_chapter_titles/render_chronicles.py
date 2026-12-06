"""Compose PF's Chronicles title art over the original Japanese canvases."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy.ndimage import distance_transform_edt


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


def render(recipe, source, plates, output, font):
    config = json.loads(Path(__file__).with_name("chronicles.json").read_text(encoding="utf-8"))
    chapter = config["chapters"][recipe]
    if hashlib.sha256(font.read_bytes()).hexdigest() != config["font_sha256"]:
        raise ValueError("Font does not match the production Noto Serif SC")
    full_id, thumb_id = chapter["full_id"], chapter["thumbnail_id"]
    full = load_rgba(source / f"{full_id}-ja.png", (1280, 750))
    thumb = load_rgba(source / f"{thumb_id}-ja.png", (194, 116))
    full_plate = load_rgba(plates / f"{full_id}-textless.png", full.size)
    thumb_plate = load_rgba(plates / f"{thumb_id}-textless.png", thumb.size)

    full_style = {**config["full"], "text": chapter["full_text"]}
    big_style = {**config["thumbnail_large"], **chapter["thumbnail_large"]}
    small_style = config["thumbnail_small"]
    full_mask, big_mask, small_mask = (style["mask"] for style in (full_style, big_style, small_style))
    verify(full, full_plate, [full_mask])
    verify(thumb, thumb_plate, [big_mask, small_mask])
    full_new = draw_title(full_plate, full_style, font, config["weight"], full_mask)
    thumb_new = draw_title(thumb_plate, big_style, font, config["weight"], big_mask)

    small_clean = np.asarray(project_small(full_plate, thumb.size, small_style), dtype=float)
    small_new = np.asarray(project_small(full_new, thumb.size, small_style), dtype=float)
    pixels = np.asarray(thumb_new.convert("RGB"), dtype=float).copy()
    selected = polygon_mask(thumb.size, small_mask)
    pixels[selected] += (small_new - small_clean)[selected]
    thumb_new = with_rgb(thumb, pixels)

    verify(full, full_new, [full_mask])
    verify(thumb, thumb_new, [big_mask, small_mask])
    output.mkdir(parents=True, exist_ok=True)
    full_new.save(output / f"{full_id}.png")
    thumb_new.save(output / f"{thumb_id}.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("chapter", choices=("inheritance", "atonement"))
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--plates", type=Path, required=True)
    parser.add_argument("--font", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    render(args.chapter, args.source, args.plates, args.output, args.font)


if __name__ == "__main__":
    main()
