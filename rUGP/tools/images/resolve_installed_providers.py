"""Reconcile historical image pairs with the language providers installed by the patch."""

from __future__ import annotations

import argparse
from collections import defaultdict
from contextlib import ExitStack
import json
from pathlib import Path

from rUGP.formats.rio.crsa import CRSA_HEADER_SIZE, CRSA_PREFIX, decode_crsa_encrypted, read_crsa_record
from rUGP.formats.rio.crsa_vm_stream import parse_crsa_vm_stream
from rUGP.formats.rio.crypto import decode_extent_offset, encode_extent_offset
from rUGP.tools.images.audit_installed_routes import InstalledImages, read_json
from rUGP.tools.images.integrate_bundle import digest, effective_header, safe_target, table_rows
from rUGP.tools.images.provider_binding import provider_pairs
from rUGP.tools.images.replay_shared_surfaces import fnv1a64


# Exact CRefMappingSingle, extent, reader script and image language CInt.
PROVIDERS = {
    "pf": (440489948, 6377, 14925060, 305556),
    "pm": (1685850512, 11890, 1339182176, 568804),
}
CLASSES = {"Cr6Ti", "CRip007", "CRip008"}


def location(archive: InstalledImages, position: int) -> tuple[str, int, str]:
    for name, volume in archive.arcs.items():
        local = position - volume.rio_offset * 4
        if 0 <= local < volume.rio_size:
            suffix = name.rsplit(".", 1)[-1]
            part = suffix if suffix.isdecimal() else "000"
            return name, local, f"{archive.game}:rio{part}:0x{local:08x}"
    raise ValueError(f"Provider reference outside {archive.game.upper()} ICI volumes: {position:#x}")


def native_provider(archive: InstalledImages) -> tuple[list[dict], dict]:
    position, extent, reader, language = PROVIDERS[archive.game]
    name, offset, _ = location(archive, position)
    key = encode_extent_offset(position, 4)
    if key in archive.redirects:
        _, raw = archive.replacement(key)
        if len(raw) - extent not in range(4) or any(raw[extent:]):
            raise ValueError("Unexpected padded language provider extent")
        raw = raw[:extent]
    else:
        stream = archive.files[name]
        stream.seek(offset)
        raw = stream.read(extent)
    if len(raw) != extent:
        raise ValueError("Truncated language provider")
    pairs = provider_pairs(raw, archive.game)
    name, offset, _ = location(archive, reader)
    key = encode_extent_offset(reader, 4)
    if key in archive.redirects:
        _, command_record = archive.replacement(key)
        if not command_record.startswith(CRSA_PREFIX):
            raise ValueError("Provider reader replacement is not a CRsa record")
        plain, consumed, _ = decode_crsa_encrypted(command_record[CRSA_HEADER_SIZE:])
        command_record = command_record[:CRSA_HEADER_SIZE + consumed]
    else:
        loaded = read_crsa_record(archive.root / name, offset)
        command_record, plain = loaded.record, loaded.plaintext
    guard, apply = parse_crsa_vm_stream(plain, archive.game)["commands"][:2]
    field = guard["fields"]
    if (guard["name"] != "CVmFlagOp" or (field["operation"], field["mode"]) != (66, 1)
            or field["a"] != {"integer": 1}
            or decode_extent_offset(field["b"]["key"], 4) != language
            or apply["fields"]["operation"]["name"] != "OM_RefMapping"
            or decode_extent_offset(apply["fields"]["receiver"]["key"], 4) != position):
        raise ValueError("The installed script no longer selects this provider in Translation mode")
    return pairs, {"provider_sha256": digest(raw), "reader_sha256": digest(command_record)}


def runtime_images(game: str, generated: Path) -> dict:
    ordinary = (generated / f"photon_v6_{game}_exact_rgba_table.generated.h").read_text("utf-8")
    special = (generated / "photon_v6_special57_table.generated.h").read_text("utf-8")
    by_payload = defaultdict(dict)
    for row in table_rows(effective_header(ordinary, game), game) + table_rows(special, "special"):
        if row["game"] == game:
            key = row["payload_bytes"], row["payload_fnv1a64"]
            by_payload[key][row["path"]] = row
    return by_payload


def read_pair(archive: InstalledImages, pair: dict) -> tuple[dict, dict, dict]:
    source, target = pair["source"], pair["target"]
    stock = [
        archive.image(location(archive, item["global_offset"])[2], item["class_name"], effective=False)
        for item in (source, target)
    ]
    for item, record in zip((source, target), stock, strict=True):
        if item["raw_key"] != record["raw_key"] or abs(item["extent"] - record["record_bytes"]) > 3:
            raise ValueError(f"Provider locator disagrees with the stored image: {record['asset']}")
    peer = stock[1]
    live = (archive.image(peer["asset"], peer["codec"], effective=True)
            if peer["raw_key"] in archive.redirects else peer.copy())
    return stock[0], peer, live


def image_identity(original: dict, live_peer: dict) -> tuple:
    return tuple((record["codec"], tuple(record["size"]), tuple(record["draw"]), record["payload_sha256"])
                 for record in (original, live_peer))


def path_matches(original: dict, candidate: dict) -> bool:
    return all(original.get(field) == candidate.get(field)
               for field in ("asset", "raw_key", "record_bytes", "record_sha256"))


def resolve(census: dict, installed: dict[str, Path], generated: dict[str, Path],
            ledger: dict | None = None) -> dict:
    if census["schema"] != "photon-installed-image-routes/v1":
        raise ValueError("Expected an installed image route audit")
    candidates = census["paired_routes"]
    indexed = {(row["game"], row["source"]): row for row in candidates}
    images = {game: runtime_images(game, generated[game]) for game in installed}
    historically_approved = defaultdict(set)
    if ledger:
        for row in ledger["records"]:
            if row["decision"] == "inherit":
                for target in row["targets"]:
                    if target.get("png_sha256"):
                        historically_approved[target["game"], target["path"], target["png_sha256"].lower()].add(row["id"])
    by_original_and_peer = defaultdict(list)
    for row in candidates:
        original, live = row["original"], row["live_peer"]
        if row["semantic_peer_proven"] and "error" not in original and live.get("known_bindings"):
            by_original_and_peer[image_identity(original, live)].append(row)
    proven = defaultdict(list)
    extra = []
    providers = {}
    fingerprints = {}
    png_hashes = {}
    with ExitStack() as stack:
        archives = {game: InstalledImages(root, game, stack) for game, root in installed.items()}
        for game, archive in archives.items():
            pairs, receipt = native_provider(archive)
            providers[game] = dict(receipt, pairs=len(pairs), resolved_image_pairs=0,
                                   historically_approved_extra_pairs=0, approved_drift=[])
            for pair in pairs:
                if set((pair["source"]["class_name"], pair["target"]["class_name"])) - CLASSES:
                    continue
                original, peer, live = read_pair(archive, pair)
                physical = image_identity(original, live)
                if live["payload_sha256"] not in fingerprints:
                    with Path(live["record_path"]).open("rb") as stream:
                        stream.seek(live["record_offset"] + live["payload_offset"])
                        payload = stream.read(live["payload_bytes"])
                    if digest(payload) != live["payload_sha256"]:
                        raise ValueError(f"Installed provider image changed: {live['asset']}")
                    fingerprints[live["payload_sha256"]] = fnv1a64(payload)
                key = live["payload_bytes"], fingerprints[live["payload_sha256"]]
                attached = images[game].get(key, {})
                known = indexed.get((game, original["asset"]))
                if known is None:
                    approved = defaultdict(list)
                    names = []
                    for path, binding in attached.items():
                        png = binding["png_sha256"]
                        labels = historically_approved.get((game, path, png), ())
                        if not labels or binding["size"] != live["size"]:
                            continue
                        png_path = archive.root / safe_target(path)
                        if png_path not in png_hashes:
                            png_hashes[png_path] = digest(png_path.read_bytes())
                        if png_hashes[png_path] != png:
                            raise ValueError(f"Historical pair artwork differs from the installed lookup: {path}")
                        for label in sorted(labels):
                            names.append([label, path])
                            approved[label].append({"game": game, "path": path, "png_sha256": png,
                                                    "size": binding["size"]})
                            proven[physical].append((game, label, binding))
                    if names:
                        live["known_bindings"] = names
                        candidates.append({
                            "game": game, "source": original["asset"], "peer": peer["asset"],
                            "route": "historical_package_approval_at_installed_provider",
                            "semantic_peer_proven": True, "approved_ids": sorted(approved),
                            "original": original, "live_original": original, "stock_peer": peer,
                            "live_peer": live, "provider_pair": pair["index"], "installed_candidates": dict(approved),
                        })
                        providers[game]["historically_approved_extra_pairs"] += 1
                        continue
                    extra.append((game, original, peer, live, physical, attached, pair["index"]))
                    continue
                if not known["semantic_peer_proven"] or not path_matches(known["original"], original):
                    raise ValueError(f"Installed provider disagrees with the original image: {original['asset']}")
                wanted = {item["png_sha256"]: name
                          for name, files in known["installed_candidates"].items() for item in files}
                names = []
                for path, binding in attached.items():
                    png = binding["png_sha256"]
                    if png not in wanted or binding["size"] != live["size"]:
                        continue
                    png_path = archive.root / safe_target(path)
                    if png_path not in png_hashes:
                        png_hashes[png_path] = digest(png_path.read_bytes())
                    if png_hashes[png_path] != png:
                        raise ValueError(f"Provider artwork differs from the installed lookup: {path}")
                    names.append([wanted[png], path])
                if not names:
                    providers[game]["approved_drift"].append(original["asset"])
                    continue
                live["known_bindings"] = names
                if not path_matches(known["stock_peer"], peer):
                    known.setdefault("legacy_peers", []).append(known["stock_peer"])
                known.update(peer=peer["asset"], stock_peer=peer, live_peer=live, provider_pair=pair["index"])
                providers[game]["resolved_image_pairs"] += 1
                for group, path in names:
                    binding = attached[path]
                    proven[physical].append((game, group, binding))

        for game, original, peer, live, physical, attached, pair_index in extra:
            if attached:
                continue
            donors = [(label, row) for owner, label, row in proven.get(physical, ()) if owner != game]
            for row in by_original_and_peer.get(physical, ()):
                owner = row["game"]
                if owner == game:
                    continue
                archive = archives[owner]
                source, prior = row["original"], row["live_peer"]
                current_original = archive.image(source["asset"], source["codec"], effective=False)
                current_peer = archive.image(prior["asset"], prior["codec"], effective=True)
                if image_identity(current_original, current_peer) != physical:
                    continue
                key = live["payload_bytes"], fingerprints[live["payload_sha256"]]
                matched = images[owner].get(key, {})
                allowed = {item["path"]: item["png_sha256"]
                           for group in row["installed_candidates"].values() for item in group}
                for label, path in prior["known_bindings"]:
                    binding = matched.get(path)
                    if (binding and binding["png_sha256"] == allowed.get(path)
                            and digest((archive.root / safe_target(path)).read_bytes()) == allowed[path]):
                        donors.append((label, binding))
            if len({row["rgba_sha256"] for _, row in donors}) != 1:
                continue
            group, donor = sorted(donors, key=lambda row: (row[0], row[1]["path"]))[0]
            candidates.append({
                "game": game, "source": original["asset"], "peer": peer["asset"],
                "route": "same_original_and_translation_payload_in_other_game", "semantic_peer_proven": True,
                "approved_ids": sorted({label for label, _ in donors}), "original": original,
                "live_original": original, "stock_peer": peer, "live_peer": live, "provider_pair": pair_index,
                "installed_candidates": {group: [{"game": donor["game"], "path": donor["path"],
                                                  "png_sha256": donor["png_sha256"], "size": donor["size"]}]},
            })
    census["installed_roots"] = {game: str(path) for game, path in installed.items()}
    census["installed_providers"] = providers
    return census


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("census", "pm", "pf", "pm-generated", "pf-generated", "output"):
        parser.add_argument("--" + field, type=Path, required=True)
    parser.add_argument("--ledger", type=Path)
    args = parser.parse_args()
    roots = {game: getattr(args, game).resolve(strict=True) for game in PROVIDERS}
    generated = {game: getattr(args, game + "_generated").resolve(strict=True) for game in PROVIDERS}
    report = resolve(read_json(args.census), roots, generated,
                     read_json(args.ledger) if args.ledger else None)
    with args.output.open("x", encoding="utf-8") as output:
        json.dump(report, output, ensure_ascii=False, indent=2)
        output.write("\n")
    print(json.dumps(report["installed_providers"]))


if __name__ == "__main__":
    main()
