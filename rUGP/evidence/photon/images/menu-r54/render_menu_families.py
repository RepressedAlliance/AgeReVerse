"""Render Photon menu families on one shared baseline per family, and make review sheets."""

from collections import Counter, defaultdict
from functools import lru_cache
from hashlib import sha256
from pathlib import Path
from statistics import median
import argparse
import json

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

SCALE = 8
FOOTER_ROIS = {
    "页码": (65, 0, 175, 80),
    "默认设置": (700, 0, 1000, 80),
    "返回": (1000, 0, 1200, 80),
}
FOOTER_RECIPE = "repairs_20260906/navigation/footer_repairs/manifest.json"
HEX_RECIPES = {
    "pf": "repairs_20260906/unassociated_reading_focus_v1/pf_hex_family_v1/typography_v2/manifest.json",
    "pm": "repairs_20260906/hex_family_style/typography_v3/manifest.json",
}
BACK = (48, 52, 60)


def read(path):
    return json.loads(path.read_bytes())


def rgba(path):
    with Image.open(path) as image:
        return image.convert("RGBA")


@lru_cache(maxsize=80)
def glyphs(text, path, size, weight, canvas, anchor, bold=0):
    """Draw outlines for the whole label with a fixed alphabetic baseline."""
    font = ImageFont.truetype(str(path), size * SCALE)
    if weight is not None:
        font.set_variation_by_axes([weight])
    mask = Image.new("L", tuple(n * SCALE for n in canvas))
    ImageDraw.Draw(mask).text(
        tuple(round(n * SCALE) for n in anchor),
        text, font=font, anchor="ms", fill=255, stroke_width=round(bold * SCALE),
    )
    return mask


def colored(mask, color):
    layer = Image.new("RGBA", mask.size, tuple(color))
    layer.putalpha(mask)
    return layer


def hex_layer(text, font, size, baseline, center, face, opacity):
    mask = glyphs(text, font, size, 850, (340, 128), (center, baseline))
    shadow = Image.new("L", mask.size)
    for dy in range(1, 9):
        shifted = Image.new("L", mask.size)
        shifted.paste(mask, (SCALE, dy * SCALE))
        shadow = ImageChops.lighter(shadow, shifted)
    shadow = shadow.filter(ImageFilter.GaussianBlur(SCALE * 0.6))
    shadow = shadow.point([round(i * opacity) for i in range(256)])
    return Image.alpha_composite(colored(shadow, (0, 0, 0)), colored(mask, face)).resize(
        (340, 128), Image.Resampling.LANCZOS,
    )


def group_geometry(texts, font, max_size, width, center_y, weight=None):
    """Choose a size and baseline from the entire group's outlines."""
    size = max_size
    while size:
        high = ImageFont.truetype(str(font), size * SCALE)
        if weight is not None:
            high.set_variation_by_axes([weight])
        boxes = [high.getbbox(text, anchor="ms") for text in texts]
        if max(right - left for left, _, right, _ in boxes) <= width * SCALE:
            top = min(box[1] for box in boxes)
            bottom = max(box[3] for box in boxes)
            return size, round((center_y - (top + bottom) / (2 * SCALE)) * 2) / 2
        size -= 1
    raise ValueError(f"No whole-group fit for {texts}")


def hex_centers(recipes, font, size):
    centers = defaultdict(list)
    for row in recipes:
        left, _, right, _ = row["native_core_bbox"]
        centers[row["text"]].append((left + right) / 2)
    high = ImageFont.truetype(str(font), size * SCALE)
    high.set_variation_by_axes([850])
    anchors = {}
    for text, native_centers in centers.items():
        left, _, right, _ = high.getbbox(text, anchor="ms")
        minimum, maximum = 41 - left / SCALE, 299 - right / SCALE
        anchors[text] = round(max(minimum, min(maximum, median(native_centers))) * 2) / 2
    return anchors


def footer_palette(reference, has_outer):
    data = np.asarray(reference)
    opaque = data[..., 3] == 255
    counts = Counter(map(tuple, data[opaque, :3]))
    edges = [tuple(map(int, color)) for color, _ in counts.most_common(2)]
    samples = []
    for y, row in enumerate(data):
        colors = row[opaque[y], :3].astype(float)
        if has_outer:
            colors = colors[colors[:, 0] >= 250]
        if len(colors):
            color = colors[np.argmax(colors @ [0.2126, 0.7152, 0.0722])]
            if np.linalg.norm(color - np.asarray(edges[0])) >= 35:
                samples.append((y, *color))
    if len(samples) < 8:
        raise ValueError("Footer face gradient could not be sampled")
    return edges, np.asarray(samples)


def round_expand(mask, radius):
    # Two offset axis and four diagonal taps approximate a round stroke without
    # OpenCV or per-letter rasterization.
    r = round(radius * SCALE)
    diag = round(r / np.sqrt(2))
    out = mask
    for x, y in ((r, 0), (-r, 0), (0, r), (0, -r), (diag, diag),
                 (diag, -diag), (-diag, diag), (-diag, -diag)):
        shifted = Image.new("L", mask.size)
        shifted.paste(mask, (x, y))
        out = ImageChops.lighter(out, shifted)
    return out


def footer_layer(text, font, size, anchor, reference, has_outer=False):
    mask = glyphs(text, font, size, None, reference.size, anchor, bold=0.25)
    edges, samples = footer_palette(reference, has_outer)
    canvas = colored(round_expand(mask, 2.25), edges[1]) if has_outer else Image.new("RGBA", mask.size)
    canvas = Image.alpha_composite(canvas, colored(round_expand(mask, 1.35), edges[0]))
    rows = (np.arange(mask.height) + 0.5) / SCALE - 0.5
    colors = np.column_stack([np.interp(rows, samples[:, 0], samples[:, i]) for i in (1, 2, 3)])
    pixels = np.empty((mask.height, mask.width, 4), np.uint8)
    pixels[..., :3] = np.rint(colors[:, None, :])
    pixels[..., 3] = np.asarray(mask)
    return Image.alpha_composite(canvas, Image.fromarray(pixels)).resize(
        reference.size, Image.Resampling.LANCZOS,
    )


def render_footer(source, previous, row, font, size, baseline, registrations):
    out = previous.copy()
    if source.width == 1280:
        boxes = [(label, region, False, None) for label, region in FOOTER_ROIS.items()
                 if label != "默认设置" or "默认设置" in row["title"] or row["title"] == "设置分页与操作"]
    else:
        registration = next((registrations[ref] for ref in row["refs"] if ref in registrations), None)
        if not registration:
            raise ValueError(f"No Japanese normal/selected registration for {row['id']}")
        label = "默认设置" if "默认设置" in row["title"] else "返回"
        outer = registration["offset"][1] == -7 or label == "默认设置"
        boxes = [(label, (0, 0, *source.size), outer, registration)]
    for label, region, outer, reg in boxes:
        reference = source.crop(region)
        bbox = reference.getchannel("A").getbbox()
        if not bbox:
            continue
        if reg:
            left, _, right, _ = reg["normal_box"]
            dx, dy = reg["offset"]
            anchor = ((left + right) / 2 + dx, baseline + dy)
        else:
            anchor = ((bbox[0] + bbox[2]) / 2, baseline - region[1])
        layer = footer_layer(label, font, size, anchor, reference, outer)
        out.paste(layer, region[:2])
    if source.width == 1280 and not any(label == "默认设置" for label, *_ in boxes):
        middle = FOOTER_ROIS["默认设置"]
        if out.crop(middle).tobytes() != previous.crop(middle).tobytes():
            raise ValueError(f"Page digits changed: {row['id']}")
    return out


def exposed_frame(image):
    """Sample the artwork away from the lettering to identify reused palette states."""
    pixels = np.asarray(image, dtype=np.int16)
    return np.concatenate([
        pixels[20:36, 54:286, :3].ravel(),
        pixels[100:107, 54:286, :3].ravel(),
        pixels[36:100, 40:68, :3].ravel(),
        pixels[36:100, 276:300, :3].ravel(),
    ])


def match_hex_state(image, registered, choices, frames):
    exposed = exposed_frame(image)
    distance = lambda recipe: np.abs(exposed - frames[id(recipe)]).mean()
    closest = min(choices[registered["text"]], key=distance)
    return closest if distance(registered) - distance(closest) > 1.5 else registered


def render_hex(row, target, recipe, font, geometry, center):
    previous = rgba(target)
    source = rgba(recipe["source"]["path"] if row["game"] == "pf" else recipe["official"])
    clean = rgba(recipe["clean_plate"])
    fixed_frame = np.asarray(Image.open(recipe.get("native_frame_mask_path") or recipe["native_frame_mask"])) != 0
    overlay = hex_layer(recipe["text"], font, *geometry, center, recipe["face_rgb"], recipe.get("shadow_opacity", 0.64))
    edited = np.asarray(Image.open(recipe["edit_mask"])) != 0
    layer = np.asarray(overlay)[..., 3] != 0
    original_typography = np.asarray(rgba(recipe["text_overlay"]))[..., 3] != 0
    replacement = np.asarray(Image.alpha_composite(clean, overlay))
    former = np.asarray(previous)
    if previous.size != source.size or not np.array_equal(former[..., 3], np.asarray(clean)[..., 3]):
        raise ValueError(f"Unexpected hex dimensions or alpha: {row['id']}: {target}")
    allowed = (edited | layer | original_typography) & ~fixed_frame
    # Post-baseline redraws sometimes have a different ink extent. Restore those
    # pixels only where they differ from the same title's known clean plate and
    # lie within the central lettering area, away from the clipping frame.
    old_ink = np.any(former != np.asarray(clean), axis=2)
    letter_window = np.zeros_like(allowed)
    letter_window[22:103, 29:311] = True
    allowed |= old_ink & letter_window & ~fixed_frame
    return Image.fromarray(np.where(allowed[..., None], replacement, former))


def compare(rows, output):
    groups = defaultdict(list)
    for row in rows:
        groups[row["game"], row["group"]].append(row)
    for (game, group), labels in groups.items():
        for page, start in enumerate(range(0, len(labels), 7), 1):
            for factor in (1, 2):
                items = labels[start:start + 7]
                images = []
                for row in items:
                    frames = [rgba(row[part]) for part in ("official", "old", "file")]
                    if frames[0].size == (1280, 80):
                        strips = []
                        for frame in frames:
                            strip = Image.new("RGBA", (560, 80))
                            for x, crop in ((0, (70, 0, 170, 80)), (121, (730, 0, 960, 80)),
                                            (395, (1030, 0, 1195, 80))):
                                strip.paste(frame.crop(crop), (x, 0))
                            strips.append(strip)
                        frames = strips
                    images.append((row, frames))
                width = max(f[0].width for _, f in images) * factor
                height = sum(f[0].height * factor + 24 for _, f in images) + 29
                paper = Image.new("RGB", (width * 3 + 24, height), BACK)
                draw = ImageDraw.Draw(paper)
                font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 14)
                for i, label in enumerate(("日版原图", "旧版中文", "候选中文")):
                    draw.text((6 + i * (width + 8), 4), label, font=font, fill="white")
                y = 28
                for row, frames in images:
                    for i, frame in enumerate(frames):
                        x = 6 + i * (width + 8)
                        draw.text((x, y + 2), row["id"] + " · " + row["title"], font=font, fill="white")
                        if factor != 1:
                            frame = frame.resize((frame.width * factor, frame.height * factor), Image.Resampling.NEAREST)
                        paper.paste(frame, (x, y + 23), frame)
                    y += frames[0].height + 24
                paper.save(output / f"{game}-{group}-{page:02}-{factor}x.png")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--evidence", required=True, type=Path)
    cli.add_argument("--historical", required=True, type=Path)
    cli.add_argument("--rounded-font", required=True, type=Path)
    cli.add_argument("--hex-font", type=Path, default=Path("C:/Windows/Fonts/NotoSansSC-VF.ttf"))
    args = cli.parse_args()
    out = args.evidence / "菜单制作"
    panels = out / "对照"
    panels.mkdir(parents=True, exist_ok=True)
    rows = read(args.evidence / "基线图索引.json")
    recipes = {}
    for game, path in HEX_RECIPES.items():
        recipe_rows = read(args.historical / path)["rows"]
        recipes[game] = {r.get("asset_id", r.get("aid")): r for r in recipe_rows}
    regs = {
        r["asset_id"]: r["registration"]
        for r in read(args.historical / FOOTER_RECIPE)["rows"]
        if r.get("registration")
    }
    geometries = {
        game: group_geometry({r["text"] for r in recipes[game].values()}, args.hex_font, 42, 255, 60, 850)
        for game in recipes
    }
    centers = {
        game: hex_centers(recipes[game].values(), args.hex_font, geometries[game][0])
        for game in recipes
    }
    by_text = defaultdict(list)
    frames = {}
    for game, recipes_for_game in recipes.items():
        for recipe in recipes_for_game.values():
            by_text[game, recipe["text"]].append(recipe)
            frames[id(recipe)] = exposed_frame(rgba(recipe["clean_plate"]))
    labels = {game: {text: group for (owner, text), group in by_text.items() if owner == game}
              for game in recipes}
    footer_size, footer_baseline = group_geometry(FOOTER_ROIS, args.rounded_font, 25, 153, 31)
    results = []
    for row in rows:
        game, ident = row["game"], row["id"]
        category = "游戏内操作" if row["group"] == "游戏内操作" else "设置底栏"
        if category == "游戏内操作":
            recipe = next((recipes[game][ref] for ref in row["refs"] if ref in recipes[game]), None)
            if not recipe:
                raise ValueError(f"No historical hex asset {game} {ident}")
        elif row["group"] == "存读档分页与返回":
            category = "存读档底栏"
        elif not (row["group"].startswith("08") and row["title"] in
                  {"页码／返回／默认设置", "设置分页与操作", "恢复默认设置", "返回"}):
            continue
        rendered = {}
        for i, target in enumerate(row["targets"]):
            if target["sha256"] in rendered:
                if rendered[target["sha256"]] is not None:
                    rendered[target["sha256"]]["targets"].append(target)
                continue
            rendered[target["sha256"]] = None
            previous = rgba(target["file"])
            official = row["official"]
            if category == "游戏内操作":
                state = match_hex_state(previous, recipe, labels[game], frames)
                result = render_hex(row, target["file"], state, args.hex_font, geometries[game],
                                    centers[game][recipe["text"]])
                official = state["source"]["path"] if game == "pf" else state["official"]
            else:
                result = render_footer(rgba(official), previous, row, args.rounded_font,
                                       footer_size, footer_baseline, regs)
            label = f"{ident}-{i + 1}" if i else ident
            if previous.tobytes() == result.tobytes():
                continue
            dest = out / game / f"{label}.png"
            dest.parent.mkdir(exist_ok=True)
            result.save(dest)
            results.append(dict(row, id=label, group=category, official=official, old=target["file"],
                                title=recipe["text"] if category == "游戏内操作" else row["title"],
                                file=str(dest), targets=[target], new_sha256=sha256(dest.read_bytes()).hexdigest()))
            rendered[target["sha256"]] = results[-1]
    print("group size and baseline:", footer_size, footer_baseline, geometries, flush=True)
    print("changed canonical and aliases:", len(results), sum(len(r["targets"]) for r in results), flush=True)
    (out / "菜单改动.json").write_text(json.dumps(results, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    compare(results, panels)


if __name__ == "__main__":
    main()
