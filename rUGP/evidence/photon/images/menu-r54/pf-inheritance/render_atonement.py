"""Rebuild the PF Atonement plates and title artwork beside PF Inheritance."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import map_coordinates
from scipy.optimize import least_squares

from prepare_plates import compose_plates
from render_inheritance import LANCZOS, draw_title_pair, load_rgba, make_review, polygon_mask, verify


def register(original, generated, crop, fit_area, excluded, center, shift_limit, *,
             generated_bounds=None):
    """Fit the generated patch to intact image content surrounding the title."""
    left, top, right, bottom = crop
    reference = np.asarray(original.crop(crop).convert("RGB"), dtype=float)
    with Image.open(generated) as image:
        repair = image.convert("RGB")
        if generated_bounds is not None:
            repair = repair.crop(generated_bounds)
        patch = np.asarray(repair.resize((right - left, bottom - top), LANCZOS), dtype=float)
    x0, y0, x1, y1 = fit_area
    fit = np.zeros((original.height, original.width), dtype=bool)
    fit[y0:y1, x0:x1] = True
    fit &= ~polygon_mask(original.size, excluded)
    y, x = np.where(fit[top:bottom, left:right])
    y, x = y[::2], x[::2]
    target = reference[y, x]
    cx, cy = center[0] - left, center[1] - top

    def sample(params, x_coord, y_coord):
        dx, dy, xx, xy, yx, yy = params[:6]
        x_rel, y_rel = x_coord - cx, y_coord - cy
        coordinates = (y_coord + dy + yx * x_rel + yy * y_rel,
                       x_coord + dx + xx * x_rel + xy * y_rel)
        pixels = np.stack([map_coordinates(channel, coordinates, order=1, mode="nearest")
                           for channel in patch.transpose(2, 0, 1)], axis=-1)
        return pixels * params[6:9] + params[9:12]

    limits = [shift_limit, shift_limit, .24, .17, .17, .24]
    params = least_squares(
        lambda values: (sample(values, x, y) - target).ravel(),
        [0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0],
        bounds=([-limit for limit in limits] + [.70] * 3 + [-42] * 3,
                limits + [1.30] * 3 + [42] * 3),
        loss="soft_l1", f_scale=4, max_nfev=100,
    ).x
    ys, xs = np.indices(reference.shape[:2], dtype=float)
    pixels = np.clip(np.rint(sample(params, xs, ys)), 0, 255).astype(np.uint8)
    fitted = original.copy()
    fitted.paste(Image.fromarray(pixels), (left, top))
    return fitted


def render(source, generated, inheritance, out, font):
    config = json.loads(Path(__file__).with_name("parameters.json").read_text(encoding="utf-8"))
    if hashlib.sha256(font.read_bytes()).hexdigest() != config["font_sha256"]:
        raise ValueError("Font does not match the registered Noto Serif SC")
    config["full"]["text"] = "～赎罪～"
    config["thumbnail_large"].update(
        text="赎罪",
        ink_center_px=[160.4, 95.3],
        mask=[[126, 85], [133, 78], [152, 77], [162, 79], [176, 77], [187, 78],
              [190, 83], [190, 111], [180, 112], [131, 112], [126, 108]],
    )
    full = load_rgba(source / "G1274-ja.png", (1280, 750))
    thumb = load_rgba(source / "G454-ja.png", (194, 116))
    full_patch = register(
        full, generated / "G1274-imagegen.png", (45, 355, 397, 593), (95, 414, 347, 535),
        [(124, 438), (315, 438), (315, 509), (124, 509)], (220, 474), 9,
    )
    thumb_patch = register(
        thumb, generated / "G454-imagegen.png", (100, 58, 191, 113), (105, 60, 190, 113),
        [(125, 82), (133, 76), (189, 75), (191, 81), (191, 112), (125, 112)],
        (159, 95), 5, generated_bounds=(0, 0, 1546, 934),
    )
    full_plate, thumb_plate = compose_plates(
        full, thumb, full_patch, thumb_patch, config, opaque_neighbors=True,
    )
    full_new, thumb_new = draw_title_pair(full_plate, thumb_plate, config, font)
    out.mkdir(parents=True, exist_ok=True)
    for name, original, plate, finished, mask_keys in (
        ("G1274", full, full_plate, full_new, ("full",)),
        ("G454", thumb, thumb_plate, thumb_new, ("thumbnail_large", "thumbnail_small")),
    ):
        verify(original, finished, [config[key]["mask"] for key in mask_keys])
        plate.save(out / f"{name}-textless.png")
        finished.save(out / f"{name}.png")
    make_review([full, full_new], [thumb, thumb_new], out, font, config["weight"],
                filename="赎罪-原版与新版.png")
    make_review([load_rgba(inheritance / "G1277.png", full.size), full_new],
                [load_rgba(inheritance / "G458.png", thumb.size), thumb_new],
                out, font, config["weight"], filename="继承与赎罪-新版.png",
                headings=("继承", "赎罪"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--generated", type=Path, required=True)
    parser.add_argument("--inheritance", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--font", type=Path, default=Path("C:/Windows/Fonts/NotoSerifSC-VF.ttf"))
    args = parser.parse_args()
    render(args.source, args.generated, args.inheritance, args.out, args.font)
