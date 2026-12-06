"""Count player-visible artwork and image sequences in published image inventories."""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import re
from collections import defaultdict
from collections.abc import Collection
from io import BytesIO
from pathlib import Path, PurePosixPath
from zipfile import ZipFile

from PIL import Image


RELEASES = {
    "tda00": ("AGE2", "TDA00", "0.3.0"),
    "tda01": ("AGE2", "TDA01", "0.4.0"),
    "tda02": ("AGE2", "TDA02", "0.3.0"),
    "tda03": ("AGE2", "TDA03", "0.3.0"),
    "imperial-capital-burns": ("AGE2", "TM", "0.3.0"),
    "photonflowers": ("rUGP", "PF", "0.2.0"),
    "photonmelodies": ("rUGP", "PM", "0.2.0"),
}

HUD_FRAME = re.compile(r"(?P<stem>.+)_(?P<frame>\d+)\$?(?:![23])?_ck\.webp")
MOVIE_FRAME = re.compile(r"99ALTER_CODE991_(?P<frame>\d+)\$_ck\.webp")
SIZE_SLOT = re.compile(r"![23](?=_ck\.webp$)")
BOOT = "assets/data/gui/textures/boot/"
BOOT_NOTICE = {BOOT + "00_note000_zh.webp", BOOT + "00_v_note000_zh.webp"}
PM_WATERMELON_ROUTES = (
    "rUGP/evidence/photon/images/pm-watermelon-timer-runtime-routes-20260904.json"
)
IMAGE_SUFFIXES = {".avif", ".bmp", ".gif", ".jpeg", ".jpg", ".png", ".webp"}


def animation_frame(game: str, path: str) -> tuple[str, int] | None:
    member = PurePosixPath(path)
    if (
        game == "imperial-capital-burns"
        and member.parent.name.startswith("470HUDアニメ_")
        and member.parent.parent.name == "C953帝燃_HUDオブジェクト"
    ):
        match = HUD_FRAME.fullmatch(member.name)
        if not match:
            raise ValueError(f"Unclassified HUD animation member: {path}")
        return str(member.parent / match["stem"]), int(match["frame"])
    if game == "tda01" and member.parent.name == "100_クロニクルズ02Movie":
        match = MOVIE_FRAME.fullmatch(member.name)
        if match:
            return str(member.parent / "99ALTER_CODE991"), int(match["frame"])
    return None


def pixel_key(data: bytes, path: str, size: tuple[int, int]) -> str:
    with Image.open(BytesIO(data)) as image:
        if image.n_frames != 1:
            raise ValueError(f"Unclassified animated image: {path}")
        if image.size != size:
            raise ValueError(f"Image size differs from index: {path}")
        rgba = image.convert("RGBA")
    alpha = rgba.getchannel("A")
    box = alpha.getbbox()
    if box is None:
        raise ValueError(f"Unclassified fully transparent image: {path}")
    if alpha.getextrema()[0] == 0:
        visible = alpha.point([0] + [255] * 255)
        rgba = Image.composite(rgba, Image.new("RGBA", size), visible)
    cropped = rgba.crop(box)
    digest = hashlib.sha256(cropped.tobytes()).hexdigest()
    return f"{cropped.width}x{cropped.height}:{digest}"


def still_identity(engine: str, member: str, members: Collection[str]) -> str | None:
    if engine != "AGE2":
        return None
    if member in BOOT_NOTICE:
        return BOOT + "(startup notice)"
    # A matching !2/!3 resource pair is two size slots of the same drawing.
    if SIZE_SLOT.search(member) and all(
        SIZE_SLOT.sub(f"!{slot}", member) in members for slot in (2, 3)
    ):
        return SIZE_SLOT.sub("", member)
    return None


def pm_watermelon_groups(root: Path, members: dict[str, dict]) -> tuple[dict[str, int], set[str]]:
    routes = json.loads((root / PM_WATERMELON_ROUTES).read_text(encoding="utf-8"))["routes"]
    timer_frames = {}
    tutorial = set()
    for route in routes:
        member = "PhotonR2Assets/v6/" + route["sidecar"]
        if member not in members:
            raise ValueError(f"PM watermelon route not in release inventory: {member}")
        if route["kind"] == "dynamic_timer_layer":
            timer_frames[member] = int(route["timer"])
        elif route["kind"] == "embedded_tutorial_frame":
            tutorial.add(member)
        else:
            raise ValueError(f"Unclassified PM watermelon route: {route['kind']}")

    # Some timer frames also have a byte-identical payload copy.
    by_digest = {members[member]["SHA-256"].lower(): frame for member, frame in timer_frames.items()}
    if len(by_digest) != len(timer_frames):
        raise ValueError("The PM timer has more than one frame with the same source bytes")
    return {
        member: by_digest[row["SHA-256"].lower()]
        for member, row in members.items()
        if row["SHA-256"].lower() in by_digest
    }, tutorial


def count_game(root: Path, game: str, zip_dir: Path | None) -> dict:
    engine, zip_prefix, version = RELEASES[game]
    base = f"{engine}/games/{game}/images/zh-Hans/"
    source = root / base
    with (source / "images-index.csv").open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    by_member = {}
    for row in rows:
        path = row["游戏内路径"]
        if not path.startswith(base):
            raise ValueError(f"Image outside its release inventory: {path}")
        member = path.removeprefix(base)
        if member in by_member:
            raise ValueError(f"Duplicate indexed image path: {path}")
        by_member[member] = row
    if not by_member:
        raise ValueError(f"Empty release inventory: {game}")

    zip_name = f"{zip_prefix}-CN-Images-BETA-{version}.zip"
    if zip_dir is not None:
        zip_path = zip_dir / zip_name
        with ZipFile(zip_path) as archive:
            image_entries = [
                entry for entry in archive.infolist()
                if not entry.is_dir() and PurePosixPath(entry.filename).suffix.lower() in IMAGE_SUFFIXES
            ]
            actual = {entry.filename for entry in image_entries}
            if actual != by_member.keys() or len(actual) != len(image_entries):
                raise ValueError(f"ZIP image members differ from index: {zip_path}")
            for member, row in by_member.items():
                if hashlib.sha256(archive.read(member)).hexdigest() != row["SHA-256"].lower():
                    raise ValueError(f"ZIP image bytes differ from index: {zip_path}/{member}")

    pm_frames, pm_tutorial = pm_watermelon_groups(root, by_member) if game == "photonmelodies" else ({}, set())
    sequences = defaultdict(lambda: defaultdict(list))
    stills = {}
    pixel_cache = {}
    for member, row in by_member.items():
        data = (source / member).read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if digest != row["SHA-256"].lower():
            raise ValueError(f"Image bytes differ from index: {base}{member}")
        if member in pm_frames:
            frame = ("PM watermelon countdown", pm_frames[member])
        else:
            frame = animation_frame(game, member)
        if frame is not None:
            sequence, index = frame
            sequences[sequence][index].append(member)
        else:
            size = int(row["宽"]), int(row["高"])
            if digest not in pixel_cache:
                pixel_cache[digest] = pixel_key(data, member, size)
            stills[member] = pixel_cache[digest]

    # Connect aliases transitively: an exact copy can be stored under only one
    # of a drawing's size/layout paths.
    groups = {member: member for member in stills}

    def find(member: str) -> str:
        while groups[member] != member:
            groups[member] = groups[groups[member]]
            member = groups[member]
        return member

    first_path = {}
    for member, pixels in stills.items():
        identities = [("pixels", pixels)]
        variant = still_identity(engine, member, by_member.keys())
        if variant is not None:
            identities.append(("variant", variant))
        if member in pm_tutorial:
            identities.append(("variant", "PM watermelon tutorial"))
        for identity in identities:
            first = first_path.setdefault(identity, member)
            groups[find(member)] = find(first)

    aliases = defaultdict(list)
    for member in stills:
        aliases[find(member)].append(member)
    return {
        "images": len(aliases),
        "animations": len(sequences),
        "frames": sum(len(frames) for frames in sequences.values()),
        "files": len(by_member),
        "animation_files": sum(len(files) for frames in sequences.values() for files in frames.values()),
        "image_counts_may_include_unresolved_variants": True,
        "animation_sequences": {
            key: {index: sorted(files) for index, files in sorted(frames.items())}
            for key, frames in sorted(sequences.items())
        },
        "still_aliases": sorted(sorted(files) for files in aliases.values() if len(files) > 1),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[4])
    parser.add_argument("--zip-dir", type=Path, help="also compare release ZIP image paths and member bytes")
    parser.add_argument("--json", action="store_true", help="print the evidence paths and frame slots as JSON")
    args = parser.parse_args()
    result = {game: count_game(args.root, game, args.zip_dir) for game in RELEASES}
    if args.json:
        print(json.dumps(result, ensure_ascii=False, indent=2))
    else:
        print("Game\tStill images\tAnimations\tFrames\tFiles")
        for game, counts in result.items():
            print(game, *(counts[key] for key in ("images", "animations", "frames", "files")), sep="\t")


if __name__ == "__main__":
    main()
