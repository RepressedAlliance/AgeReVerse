"""Extend PM's tutorial image bindings to original-bank records held by saves."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import shutil

from rUGP.formats.images.cr6ti_decode import HEADER_SIZE, parse_standard_cr6ti_record
from rUGP.formats.rio.crypto import encode_extent_offset
from rUGP.formats.rio.ruo import read_footer
from rUGP.tools.images.integrate_bundle import BLOCK, digest, png_info, table_rows
from rUGP.tools.images.register_bindings import register_headers
from rUGP.tools.images.replay_shared_surfaces import fnv1a64


ROUTES = Path(__file__).resolve().parents[2] / "evidence/photon/images/pm-watermelon-timer-runtime-routes-20260904.json"
ARCHIVE_NAME = "photonmelodies11.rio"
SELECTOR = "photon_v6_pm_special40_table.generated.h"
SPECIAL = "photon_v6_special57_table.generated.h"
ORDINARY = "photon_v6_pm_exact_rgba_table.generated.h"


def locked(path: Path, data: bytes) -> dict:
    return {"path": str(path), "sha256": digest(data)}


def write_json(path: Path, value: dict) -> None:
    with path.open("x", encoding="utf-8") as stream:
        json.dump(value, stream, ensure_ascii=False, indent=2)
        stream.write("\n")


def original_record(archive: Path, offset: int, expected_size: list[int]) -> tuple[bytes, bytes]:
    with archive.open("rb") as stream:
        stream.seek(offset)
        header = stream.read(HEADER_SIZE)
        length = int.from_bytes(header[32:36], "little")
        if not 0 < length < 1024 * 1024:
            raise ValueError("Unexpected tutorial Cr6Ti payload length")
        record = header + stream.read(length + 2)
    parsed = parse_standard_cr6ti_record(record)
    if ([parsed.width, parsed.height] != expected_size
            or (parsed.x_offset, parsed.y_offset) != (0, 0)
            or [parsed.draw_width, parsed.draw_height] != expected_size):
        raise ValueError("Original-bank tutorial image differs from approved geometry")
    return record, record[HEADER_SIZE:-2]


def register(game_root: Path, original_headers: Path, output: Path) -> None:
    route_data = ROUTES.read_bytes()
    relationship = json.loads(route_data)
    if relationship.get("schema") != "photon-pm-watermelon-timer-runtime-routes/v2":
        raise ValueError("Unsupported tutorial relationship data")
    headers = {name: (original_headers / name).read_text(encoding="utf-8")
               for name in (SELECTOR, SPECIAL, ORDINARY)}
    ordinary = table_rows(headers[ORDINARY], "pm")
    special = [row for row in table_rows(headers[SPECIAL], "special") if row["game"] == "pm"]
    index = {(row["payload_bytes"], row["payload_fnv1a64"], row["path"]): row
             for row in ordinary + special}
    existing = {(row["payload_bytes"], row["payload_fnv1a64"]) for row in ordinary + special}
    selector_rows = [match[0] for match in BLOCK.finditer(headers[SELECTOR])]
    first_index = len(selector_rows)
    archive = game_root / ARCHIVE_NAME
    redirects = {entry.source_raw_offset for entry in
                 read_footer(game_root / (ARCHIVE_NAME + ".ruo1"), 4)[1]}
    output.mkdir(parents=True, exist_ok=False)
    generated = output / "generated"
    shutil.copytree(original_headers, generated)
    authority_dir = output / "authority"
    authority_dir.mkdir()
    payload_dir = output / "payloads"
    payload_dir.mkdir()
    registrations = []
    replay = []
    accepted = {}
    for route in relationship["routes"]:
        if (route.get("semantic_peer_proven") is not True or route.get("route_authority") !=
                "official_pm_raw_locale_table_source_then_translation_field"):
            raise ValueError("Tutorial image requires an explicit locale pair")
        source = route["source_asset_id"]
        offset = int(source.rsplit(":", 1)[1], 16)
        if encode_extent_offset(offset, 4) in redirects:
            raise ValueError("Original-bank tutorial image is redirected in this installation")
        relative = "PhotonR2Assets/v6/" + route["sidecar"]
        donor = index[(route["payload_bytes"], route["payload_fnv1a64"], relative)]
        png = (game_root / relative).read_bytes()
        size, rgba = png_info(png)
        if (size, digest(png), rgba) != (route["size"], donor["png_sha256"], donor["rgba_sha256"]):
            raise ValueError("Tutorial sidecar differs from the approved current tables")
        record, payload = original_record(archive, offset, size)
        physical = (len(payload), fnv1a64(payload))
        payload_sha = digest(payload)
        if physical in accepted:
            if accepted[physical] != (payload_sha, relative):
                raise ValueError("Shared tutorial payload has inconsistent sidecars")
            continue
        accepted[physical] = payload_sha, relative
        context = f"PM_SHARED_CR6:{physical[0]}:{physical[1]}:{payload_sha.upper()}"
        identity = {
            "source_asset_id": source, "archive": ARCHIVE_NAME, "codec": "Cr6Ti",
            "record": {"path": str(archive), "offset": offset, "bytes": len(record), "sha256": digest(record)},
            "payload": {"offset": HEADER_SIZE, "bytes": physical[0], "fnv1a64": physical[1], "sha256": payload_sha},
        }
        authority = {
            "schema": "photon-static-binding-authority/v1",
            "game": "pm", "source_asset_id": source, "codec": "Cr6Ti",
            "payload_bytes": physical[0], "payload_fnv1a64": physical[1], "payload_sha256": payload_sha,
            "size": size, "transport": "special", "language_mode": "shared", "context": context,
            "admission": "translation-state-required", "evidence": [locked(ROUTES, route_data)],
            "translation_donor": route["target_asset_id"],
        }
        authority_path = authority_dir / f"{offset:08x}.json"
        write_json(authority_path, authority)
        stable = first_index + len(registrations) + 1
        if physical in existing:
            prior = index.get((*physical, relative))
            selector = [int(hit[1]) for row in selector_rows
                        if (hit := re.search(rf'"{re.escape(source)}",\s*"{re.escape(context)}",\s*(\d+)U', row))
                        and f'UINT64_C(0x{physical[1]})' in row]
            if (prior is None or prior["asset"] != source or prior["context"] != context
                    or prior["png_sha256"] != donor["png_sha256"] or len(selector) != 1):
                raise ValueError("Original-bank tutorial payload already has a different binding")
            stable = selector[0]
        else:
            registrations.append({
                "id": source,
                "selected": {**locked(game_root / relative, png), "size": size},
                "target": {
                    "game": "pm", "path": relative, "transport": "special", "integration": "new",
                    "stable_identity": stable, "identity": identity,
                    "language": {"mode": "shared", "context": context, "translation_witness": False},
                    "placement": {"size": size, "clip": None, "alpha": "straight-rgba"},
                    "registration": {"authority": locked(authority_path, authority_path.read_bytes()),
                                     "reuse_existing_sidecar": True},
                },
            })
        payload_file = payload_dir / f"{offset:08x}.bin"
        with payload_file.open("xb") as stream:
            stream.write(payload)
        replay.append({
            "id": source, "game": "PM", "codec": "Cr6Ti", "transport": "special",
            "source_asset_id": source, "context_identity_key": context, "stable_identity": stable,
            "translation_witness": False, "target_index": stable - 1,
            "payload_bytes": physical[0], "payload_fnv1a64": physical[1], "payload_sha256": payload_sha,
            "payload_path": payload_file.relative_to(output).as_posix(),
            "relative_path": route["sidecar"], "source_size": size,
            "png_sha256": digest(png), "rgba_sha256": rgba,
        })
    if len(accepted) != 22:
        raise ValueError("Expected eleven unique original-bank tutorial frames and eleven timer layers")
    register_headers({"pm": headers}, registrations, output)
    for name, text in headers.items():
        (generated / name).write_text(text, encoding="utf-8", newline="\n")
    write_json(output / "bindings.json", {"registrations": registrations, "rows": replay})


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-root", type=Path, required=True)
    parser.add_argument("--generated-root", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    register(args.game_root.resolve(strict=True), args.generated_root.resolve(strict=True), args.output.resolve())


if __name__ == "__main__":
    main()
