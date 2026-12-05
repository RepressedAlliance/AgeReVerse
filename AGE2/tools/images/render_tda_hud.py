"""Render the production Chinese cockpit HUD from extracted AGE2 originals."""

import argparse
from importlib import import_module
import json
from pathlib import Path
import shutil

import numpy as np
from PIL import Image
from scipy import ndimage

lettering = import_module(
    "Localization-MakeGamesSpeak.Tools-LetToolsHandleRepetition.images.render_deterministic_localized_text"
)


def premul(arr):
    a = arr[..., 3:4] / 255.0
    return np.concatenate([arr[..., :3] * a, arr[..., 3:4]], axis=-1)


def unpremul(pm):
    a = np.clip(pm[..., 3:4], 0, 255)
    rgb = np.where(a > 0, pm[..., :3] * 255.0 / np.maximum(a, 1e-6), 0)
    return np.clip(np.concatenate([rgb, a], axis=-1).round(), 0, 255).astype(np.uint8)


def coverage(arr, bg, fg):
    """Find glyph coverage along the line between the premultiplied palette colors."""
    p = premul(arr)
    b = premul(np.array(bg, dtype=np.float64)[None, None, :])[0, 0]
    f = premul(np.array(fg, dtype=np.float64)[None, None, :])[0, 0]
    d = f - b
    return np.clip(((p - b) @ d) / (d @ d), 0, 1)


def compose(arr, mask, bg, fg, region):
    """Composite coverage into a solid or transparent palette inside the edit mask."""
    out = premul(arr.copy())
    b = premul(np.array(bg, dtype=np.float64)[None, None, :])[0, 0]
    f = premul(np.array(fg, dtype=np.float64)[None, None, :])[0, 0]
    m = mask[..., None]
    new = b + m * (f - b)
    out[region] = new[region]
    return unpremul(out)


def text_mask(m, region, max_comp=(60, 34)):
    """Find glyph components while excluding edges and HUD frame lines."""
    x0, y0, x1, y1 = region
    H, W = m.shape
    sub = np.zeros_like(m, dtype=bool)
    sub[y0:y1, x0:x1] = m[y0:y1, x0:x1] > 0.12
    lab, _ = ndimage.label(sub, structure=np.ones((3, 3)))
    keep = np.zeros_like(sub)
    for i, sl in enumerate(ndimage.find_objects(lab), 1):
        if sl is None:
            continue
        h = sl[0].stop - sl[0].start
        w = sl[1].stop - sl[1].start
        border = sl[0].start == 0 or sl[1].start == 0 or sl[0].stop == H or sl[1].stop == W
        spans = h >= (y1 - y0) - 2
        if not border and not spans and w <= max_comp[0] and h <= max_comp[1]:
            keep |= lab == i
    return keep


def extent(mask, thr=0.35):
    ys, xs = np.nonzero(mask > thr)
    return xs.min(), ys.min(), xs.max() + 1, ys.max() + 1


def render_image(original, lines, font, group, supersample):
    raw = np.asarray(original.convert("RGBA"))
    height, width = raw.shape[:2]
    current = raw.astype(np.float64)
    painted = np.zeros((height, width), dtype=bool)
    positions = []
    layout = {
        "horizontal_scale": group["horizontal_scale"],
        "tracking_px": group["tracking_px"],
        "supersample": supersample,
    }
    for line in lines:
        x0, y0, x1, y1 = line["region"]
        if not (0 <= x0 < x1 <= width and 0 <= y0 < y1 <= height):
            raise ValueError(f"Invalid text region {line['region']} for source size {original.size}")
        palette = line["bg"], line["fg"]
        existing = coverage(current, *palette)
        keep = text_mask(existing, line["region"], line.get("max_comp", (60, 34)))
        if not (np.where(keep, existing, 0) > 0.35).any():
            raise ValueError(f"No source text in {line['region']} for {line['jp']}")
        jx0, jy0, jx1, jy1 = extent(np.where(keep, existing, 0))
        probe = lettering.render_coverage_line(
            line["cn"], font, (width * 2, height * 2), origin_x=0.0, baseline_y=height, **layout
        )
        cx0, cy0, cx1, cy1 = extent(probe)
        if line["align"] == "left":
            origin = jx0 - cx0
        elif line["align"] == "right":
            origin = jx1 - cx1
        else:
            origin = (jx0 + jx1) / 2 - (cx0 + cx1) / 2
        baseline = height + ((jy0 + jy1) - (cy0 + cy1)) / 2
        new = lettering.render_coverage_line(
            line["cn"], font, (width, height), origin_x=origin, baseline_y=baseline, **layout
        )
        region = np.zeros((height, width), dtype=bool)
        region[y0:y1, x0:x1] = True
        erase = ndimage.binary_dilation(keep, iterations=1) & region
        merged = np.maximum(np.where(erase, 0.0, existing), new)
        paint = (erase | (new > 0.004)) & region
        current = compose(current, merged, *palette, paint).astype(np.float64)
        painted |= paint
        positions.append({"text": line["cn"], "origin_x": float(origin), "baseline_y": float(baseline)})
    result = raw.copy()
    result[painted] = current.round().clip(0, 255).astype(np.uint8)[painted]
    return Image.fromarray(result), positions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True, help="Extracted PNGs named 01.png to 32.png")
    parser.add_argument("--font", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True, help="New or empty output directory")
    parser.add_argument("--recipe", type=Path, default=Path(__file__).with_name("tda-hud.json"))
    parser.add_argument("--game", help="Select the production image IDs for this game")
    parser.add_argument("--ids", nargs="+", help="Limit the run to selected two-digit IDs")
    args = parser.parse_args()
    recipe = json.loads(args.recipe.read_text(encoding="utf-8"))
    rows = recipe["images"]
    valid_ids = [row["id"] for row in rows]
    if args.game:
        games = recipe.get("source_members", {})
        if args.game not in games:
            parser.error(f"unknown HUD game: {args.game}; expected one of {', '.join(games)}")
        valid_ids = list(games[args.game])
    ids = args.ids or valid_ids
    unknown = set(ids) - set(valid_ids)
    if unknown:
        parser.error(f"unknown HUD IDs: {', '.join(sorted(unknown))}")
    if args.output.exists() and any(args.output.iterdir()):
        parser.error("output directory must be new or empty")
    rows = [row for row in rows if row["id"] in ids]
    missing = [row["id"] for row in rows if not (args.source / f"{row['id']}.png").is_file()]
    if missing:
        parser.error(f"missing source PNGs: {', '.join(missing)}")
    args.output.mkdir(parents=True, exist_ok=True)
    positions = {}
    for row in rows:
        ident = row["id"]
        source = args.source / f"{ident}.png"
        target = args.output / source.name
        if row["group"] is None:
            shutil.copyfile(source, target)
            continue
        group = recipe["groups"][row["group"]]
        font, _ = lettering.load_variable_font(
            args.font, group["size_px"], group["weight"], recipe["supersample"], recipe["font_sha256"]
        )
        with Image.open(source) as original:
            image, layout = render_image(original, row["lines"], font, group, recipe["supersample"])
        image.save(target)
        positions[ident] = {"group": row["group"], "lines": layout}
    (args.output / "layout.json").write_text(
        json.dumps(positions, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )


if __name__ == "__main__":
    main()
