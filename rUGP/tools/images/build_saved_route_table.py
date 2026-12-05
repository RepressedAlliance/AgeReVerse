"""Compile compatible, authenticated locale pairs for the native story-save reader."""

from __future__ import annotations

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct

from rUGP.formats.rio.crypto import decode_encrypted_block, encode_extent_size
from rUGP.tools.images.audit_installed_routes import read_json

HEADER = "photon_v6_saved_route_table.generated.h"
SUPPORTED_CODECS = {"Cr6Ti": 1, "CRip008": 2, "CRip007": 3}
SAVED_CLASS_NAMES = {"Cr6Ti": (b"Cr6Ti",), "CRip008": (b"CRip008", b"CRip"), "CRip007": (b"CRip007", b"CRip")}


def locator(row: dict) -> tuple[int, int]:
    return row["raw_key"], encode_extent_size(row["record_bytes"])


def declared_class(story: bytes, marker: int, name: bytes) -> bool:
    start = marker - len(name)
    return (start >= 6 and story[start:marker] == name and story[start-6:start-4] == b"\xff\xff"
            and story[start-2:start] == bytes((len(name), 0)))


def compatible_draw(source: dict, peer: dict, provider_pair: int | None) -> bool:
    if source["draw"] == peer["draw"]:
        return True
    # The installed provider replaces the partial CRip008 title overlay with
    # a full image on the same canvas. The saved reference stores the image
    # locator, while the native CRip008 record supplies its drawing rectangle.
    if provider_pair is None or source["codec"] != "CRip008":
        return False
    width, height = source["size"]
    x, y, draw_width, draw_height = source["draw"]
    return (peer["draw"] == [0, 0, width, height]
            and 0 <= x < x + draw_width <= width and 0 <= y < y + draw_height <= height)


def build_routes(census: dict, game: str) -> tuple[list[tuple], dict]:
    if census["schema"] != "photon-installed-image-routes/v1":
        raise ValueError("Expected an installed image route audit")
    edges = defaultdict(set)
    excluded = defaultdict(list)
    for row in census["paired_routes"]:
        if row["game"] != game or row["source"] == row["peer"]:
            continue
        label = row["source"]
        source, peer = row["original"], row["stock_peer"]
        if not row["semantic_peer_proven"] or not row["approved_ids"]:
            excluded["missing-approval"].append(label)
        elif ("error" in source or "error" in peer
              or source["codec"] != peer["codec"] or source["codec"] not in SUPPORTED_CODECS
              or source["size"] != peer["size"] or not compatible_draw(source, peer, row.get("provider_pair"))):
            excluded["class-or-placement-differs"].append(label)
        elif not row["live_peer"].get("known_bindings"):
            excluded["translated-endpoint-has-no-proven-draw"].append(label)
        else:
            left, right = locator(source), locator(peer)
            codec = SUPPORTED_CODECS[source["codec"]]
            edges[1, *left].add((*right, codec))
            edges[0, *right].add((*left, codec))
            for historical in row.get("legacy_peers", []):
                if ("error" not in historical
                        and all(source[k] == historical[k] for k in ("codec", "size", "draw"))):
                    edges[0, *locator(historical)].add((*left, codec))
    entries = []
    for key, targets in sorted(edges.items()):
        if len(targets) != 1:
            excluded["ambiguous-source-by-locale"].append([f"0x{v:08X}" for v in key])
            continue
        entries.append((*key, *next(iter(targets))))
    return entries, {"game": game, "saved_reference_directions": len(entries),
                     "remaining": dict(excluded)}


def verify_saved_references(census: dict, game: str, entries: list[tuple], directory: Path) -> dict:
    """Check stock locale references in existing story saves without editing them."""
    paths = sorted(directory.glob("vmr*.uuc"))
    if not paths:
        raise ValueError(f"No ordinary Photon saves in {directory}")
    compiled = {entry[:3] for entry in entries}
    stock = defaultdict(set)
    for row in census["paired_routes"]:
        if row["game"] != game or row["source"] == row["peer"]:
            continue
        peers = [row["stock_peer"], *row.get("legacy_peers", [])]
        for language, record in [(1, row["original"]), *((0, peer) for peer in peers)]:
            if "error" not in record:
                stock[locator(record)].add((language, record["asset"], record["codec"]))

    matches = defaultdict(set)
    for path in paths:
        data = path.read_bytes()
        if data[:4] != b"\x34\x1e\xd2\x79":
            raise ValueError(f"Unsupported ordinary Photon save: {path.name}")
        story = decode_encrypted_block(data[4:], 0x0732CE9A).plaintext
        if story[:4] != b"\x16\0\0\0":
            raise ValueError(f"Unsupported Photon gameplay block: {path.name}")
        marker = story.find(b"\x08\xc1", 6)
        while 0 <= marker <= len(story) - 10:
            key = struct.unpack_from("<II", story, marker + 2)
            tag, = struct.unpack_from("<H", story, marker - 2)
            for language, asset, codec in stock.get(key, ()):
                names = SAVED_CLASS_NAMES.get(codec, ())
                if not (0x8001 <= tag < 0xFFFF or any(declared_class(story, marker, name) for name in names)):
                    continue
                if (language, *key) not in compiled:
                    raise ValueError(f"{path.name} has an image reference that needs explicit coverage: {asset}")
                matches[language, asset].add(path.name)
            marker = story.find(b"\x08\xc1", marker + 2)
    return {"saves_checked": len(paths),
            "stock_references": [{"language": language, "asset": asset, "saves": len(found)}
                                 for (language, asset), found in sorted(matches.items())]}


def write_header(path: Path, entries: list[tuple], *, replace: bool = False) -> None:
    guard = "PHOTON_V6_SAVED_ROUTE_TABLE_GENERATED_H"
    lines = [f"#ifndef {guard}", f"#define {guard}", "",
             f"#define PHOTON_V6_SAVED_ROUTE_COUNT {len(entries)}"]
    if entries:
        lines += ["", "static const PhotonV6SavedRoute photon_v6_saved_routes[] = {"]
        for language, offset, size, target_offset, target_size, codec in entries:
            codes = ", ".join(f"UINT32_C(0x{key:08X})"
                              for key in (offset, size, target_offset, target_size))
            lines.append(f"    {{ {language}U, {codes}, {codec}U }},")
        lines.append("};")
    with path.open("w" if replace else "x", encoding="utf-8", newline="\n") as output:
        output.write("\n".join([*lines, "", "#endif", ""]))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--census", type=Path, required=True)
    parser.add_argument("--game", choices=("pf", "pm"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    entries, report = build_routes(read_json(args.census), args.game)
    write_header(args.output, entries)
    with args.report.open("x", encoding="utf-8") as output:
        json.dump(report, output, indent=2)
        output.write("\n")
    print(json.dumps({**report, "remaining": {k: len(v) for k, v in report["remaining"].items()}}))


if __name__ == "__main__":
    main()
