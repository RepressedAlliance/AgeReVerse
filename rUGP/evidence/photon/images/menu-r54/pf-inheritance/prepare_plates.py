"""Composite registered ImageGen patches into the two Japanese source images."""
import argparse
import json
from pathlib import Path

from PIL import Image

from render_inheritance import blend_plate, load_rgba, project_small, verify


def compose_plates(full, thumb, full_patch, thumb_patch, config, *, opaque_neighbors=False):
    full_mask = config["full"]["mask"]
    big_mask = config["thumbnail_large"]["mask"]
    small = config["thumbnail_small"]
    full_plate = blend_plate(full, full_patch, full_mask, 3.0)
    thumb_plate = blend_plate(thumb, thumb_patch, big_mask, 1.25,
                              opaque_neighbors=opaque_neighbors)
    reduced = project_small(full_plate, thumb.size, small)
    thumb_plate = blend_plate(thumb_plate, reduced, small["mask"], 1.25)
    verify(full, full_plate, [full_mask])
    verify(thumb, thumb_plate, [big_mask, small["mask"]])
    return full_plate, thumb_plate


def prepare(source, registered, out, params):
    config = json.loads(params.read_text(encoding="utf-8"))
    full = load_rgba(source / "G1277-ja.png", (1280, 750))
    thumb = load_rgba(source / "G458-ja.png", (194, 116))

    full_patch = full.copy()
    with Image.open(registered / "G1277-fitted.png") as patch:
        if patch.size != (424, 284):
            raise ValueError("Unexpected registered full-size patch size")
        full_patch.paste(patch, (34, 338))
    with Image.open(registered / "G458-guided-fitted.png") as thumb_patch:
        if thumb_patch.size != thumb.size:
            raise ValueError("Unexpected registered thumbnail patch size")
        full_plate, thumb_plate = compose_plates(full, thumb, full_patch, thumb_patch, config)
    out.mkdir(parents=True, exist_ok=True)
    full_plate.save(out / "G1277-textless.png")
    thumb_plate.save(out / "G458-textless.png")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--registered", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--params", type=Path, default=Path(__file__).with_name("parameters.json"))
    args = parser.parse_args()
    prepare(args.source, args.registered, args.out, args.params)
