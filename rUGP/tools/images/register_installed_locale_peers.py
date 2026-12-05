"""Fill gaps in the installed translation bank from the approved images."""

from __future__ import annotations

import argparse
from collections import defaultdict
import json
from pathlib import Path
import shutil

from rUGP.tools.images.audit_installed_routes import read_json
from rUGP.tools.images.build_saved_route_table import (
    HEADER, build_routes, verify_saved_references, write_header,
)
from rUGP.tools.images.integrate_bundle import digest, png_info, safe_target, table_rows
from rUGP.tools.images.register_bindings import register_headers
from rUGP.tools.images.replay_shared_surfaces import fnv1a64


def write_json(path: Path, value: dict) -> None:
    with path.open("x", encoding="utf-8") as stream:
        json.dump(value, stream, indent=2, ensure_ascii=False)
        stream.write("\n")


def specification(path: Path) -> dict:
    return {"path": str(path), "sha256": digest(path.read_bytes())}


def prepare(census_path: Path, game: str, root: Path, generated: Path, output: Path,
            *, saves: Path | None = None) -> dict:
    census = read_json(census_path)
    routes = [row for row in census["paired_routes"] if row["game"] == game]
    # Ordinary bindings admit translation-exclusive payloads. A hash shared
    # with an original bank cannot acquire this admission just by reusing a PNG.
    original_fingerprints = {row["live_original"].get("payload_sha256") for row in routes}
    target_groups = defaultdict(list)
    legacy_choices = defaultdict(set)
    for row in routes:
        peer = row["live_peer"]
        if (row["semantic_peer_proven"] and not peer.get("known_bindings")
                and peer.get("payload_sha256")):
            target_groups[peer["payload_sha256"]].append(row)
        for historical in row.get("legacy_peers", []):
            if "payload_sha256" in historical:
                legacy_choices[historical["payload_sha256"]].update(
                    item["png_sha256"] for items in row["installed_candidates"].values()
                    for item in items if item["size"] == historical["size"])

    output.mkdir(exist_ok=False)
    new_headers = output / "generated"
    shutil.copytree(generated, new_headers)
    headers = {p.name: p.read_text(encoding="utf-8") for p in new_headers.glob("*.h")}
    ordinary = {
        (item["payload_bytes"], item["payload_fnv1a64"]): item
        for item in table_rows(headers[f"photon_v6_{game}_exact_rgba_table.generated.h"], game)
    }
    authority_dir = output / "authority"
    authority_dir.mkdir()
    registrations, remaining = [], []
    input_proof = specification(census_path)
    for sha, rows in sorted(target_groups.items()):
        peer = rows[0]["live_peer"]
        images = {
            item["png_sha256"]: item for row in rows for group in row["installed_candidates"].values()
            for item in group if item["size"] == peer["size"]
        }
        if (len(images) != 1 or legacy_choices[sha] - images.keys() or sha in original_fingerprints
                or peer["codec"] not in ("Cr6Ti", "CRip008")):
            remaining.append({"peers": [row["peer"] for row in rows], "compiled": False,
                              "eligible_donors": len(images), "payload_sha256": sha})
            continue
        donor = next(iter(images.values()))
        donor_game = donor.get("game", game)
        donor_root = root if donor_game == game else Path(census["installed_roots"][donor_game])
        path = donor_root / safe_target(donor["path"])
        selected = specification(path)
        size, rgba = png_info(path.read_bytes())
        if selected["sha256"] != donor["png_sha256"] or size != peer["size"]:
            raise ValueError(f"Approved donor changed after scanning: {path}")
        with Path(peer["record_path"]).open("rb") as stream:
            stream.seek(peer["record_offset"])
            record = stream.read(peer["record_bytes"])
        payload_offset, payload_bytes = peer["payload_offset"], peer["payload_bytes"]
        payload = record[payload_offset:payload_offset + payload_bytes]
        if digest(record) != peer["record_sha256"] or digest(payload) != sha:
            raise ValueError(f"Archive record changed after scanning: {peer['asset']}")
        fnv = fnv1a64(payload)
        existing = ordinary.get((payload_bytes, fnv))
        if existing:
            existing_png = root / safe_target(existing["path"])
            if (existing["size"] != size or existing["rgba_sha256"] != rgba
                    or digest(existing_png.read_bytes()) != existing["png_sha256"]):
                remaining.append({"peers": [row["peer"] for row in rows], "compiled": False,
                                  "existing_binding_conflict": existing["path"], "payload_sha256": sha})
                continue
            for row in rows:
                row["live_peer"]["known_bindings"] = [[row["approved_ids"][0], existing["path"]]]
            continue
        identity = {
            "source_asset_id": peer["asset"], "archive": peer["archive"], "codec": peer["codec"],
            "record": {"path": peer["record_path"], "offset": peer["record_offset"],
                       "archive_offset": peer["archive_offset"],
                       "bytes": peer["record_bytes"], "sha256": peer["record_sha256"]},
            "payload": {"offset": payload_offset, "bytes": payload_bytes, "fnv1a64": fnv, "sha256": sha},
        }
        installed = f"PhotonR2Assets/v6/sidecars/{game.upper()}/{payload_bytes:010d}_{fnv}.png"
        proof = dict(schema="photon-static-binding-authority/v1", game=game,
                     source_asset_id=peer["asset"], codec=peer["codec"],
                     payload_bytes=payload_bytes, payload_fnv1a64=fnv, payload_sha256=sha,
                     size=size, transport="ordinary", language_mode="translation", context="",
                     admission="exclusive-translation-endpoint", evidence=[input_proof],
                     locale_peers=sorted({row["peer"] for row in rows}), donor_rgba_sha256=rgba)
        authority = authority_dir / (sha + ".json")
        write_json(authority, proof)
        registrations.append({
            "id": peer["asset"],
            "selected": {**selected, "size": size},
            "target": {"game": game, "transport": "ordinary", "integration": "new",
                       "path": installed, "identity": identity,
                       "language": {"mode": "translation", "context": ""},
                       "placement": {"size": size, "clip": None, "alpha": "straight-rgba"},
                       "registration": {"authority": specification(authority)}},
        })
        for row in rows:
            row["live_peer"]["known_bindings"] = [[row["approved_ids"][0], installed]]
    register_headers({game: headers}, registrations, output)
    for name, header in headers.items():
        (new_headers / name).write_text(header, encoding="utf-8", newline="\n")
    entries, saved_coverage = build_routes(census, game)
    if saves is not None:
        saved_coverage["observed"] = verify_saved_references(census, game, entries, saves)
    write_header(new_headers / HEADER, entries, replace=True)
    assets = []
    for item in registrations:
        target = item["target"]["path"]
        copied = output / "files" / game / target
        copied.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(item["selected"]["path"], copied)
        if digest(copied.read_bytes()) != item["selected"]["sha256"]:
            raise ValueError(f"Copies of approved donor differ at {target}")
        assets.append(dict(game=game, path=target, sha256=item["selected"]["sha256"]))
    report = {"scope": "installed original/translation pairs with compatible save references",
              "census": input_proof, "files": assets, "remaining_peer_payloads": remaining,
              "saved_reference_coverage": saved_coverage}
    write_json(output / "peer-bindings.json", report)
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", choices=("pf", "pm"), required=True)
    for arg in ("census", "installed", "generated", "output"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    result = prepare(args.census.resolve(strict=True), args.game, args.installed.resolve(strict=True),
                     args.generated.resolve(strict=True), args.output.resolve())
    coverage = result["saved_reference_coverage"]
    print(json.dumps(dict(game=args.game, new_pngs=len(result["files"]),
                          remaining_peer_payloads=len(result["remaining_peer_payloads"]),
                          saved_reference_directions=coverage["saved_reference_directions"])))


if __name__ == "__main__":
    main()
