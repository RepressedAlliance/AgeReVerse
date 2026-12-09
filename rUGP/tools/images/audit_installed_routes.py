"""Compare the image routes in the shipped bundle with the installed RIO banks."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from contextlib import ExitStack
from pathlib import Path
import json
import re

from rUGP.formats.images.cr6ti_decode import HEADER_SIZE, parse_standard_cr6ti_record
from rUGP.formats.images.crip007_encode import HEADER_SIZE as CRIP007_HEADER_SIZE
from rUGP.formats.images.crip007_encode import PAYLOAD_LENGTH_OFFSET, parse_legacy_record
from rUGP.formats.images.crip008_decode import parse_crip008_header
from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size, encode_extent_offset
from rUGP.formats.rio.ruo import read_footer
from rUGP.tools.catalog.rio_inventory import parse_ici
from rUGP.tools.images.integrate_bundle import digest, safe_target
from rUGP.tools.images.replay_shared_surfaces import fnv1a64
from rUGP.tools import native_tools


ASSET = re.compile(r"(pf|pm):rio(000|00[2-9]):0x([0-9a-f]+)")
RIO = {"pf": "photonflowers11.rio", "pm": "photonmelodies11.rio"}
TRANSLATION = "translation_peer_native_range"


def read_json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8-sig"))


class InstalledImages:
    def __init__(self, root: Path, game: str, stack: ExitStack) -> None:
        self.root = root
        self.game = game
        main = RIO[game]
        self.arcs = {arc.rio_name.casefold(): arc for arc in parse_ici(root / (main + ".ici")).arcs}
        self.files = {name: stack.enter_context((root / arc.rio_name).open("rb"))
                      for name, arc in self.arcs.items()}
        self.ruo_path = root / (main + ".ruo1")
        self.ruo = stack.enter_context(self.ruo_path.open("rb"))
        _, redirects = read_footer(self.ruo_path, 4)
        self.redirects = {row.source_raw_offset: row for row in redirects}
        if len(self.redirects) != len(redirects):
            raise ValueError("duplicate installed RIO overlay key")

    def coordinates(self, asset: str) -> tuple[str, int, int]:
        match = ASSET.fullmatch(asset)
        if not match or match[1] != self.game:
            raise ValueError(f"invalid {self.game} archive asset {asset!r}")
        volume = RIO[self.game] + ("" if match[2] == "000" else "." + match[2])
        arc = self.arcs[volume]
        offset = int(match[3], 16)
        if offset >= arc.rio_size or offset % 4:
            raise ValueError(f"unaligned or out-of-range asset {asset!r}")
        return volume, offset, encode_extent_offset(arc.rio_offset * 4 + offset, 4)

    def replacement(self, key: int) -> tuple[int, bytes]:
        redirect = self.redirects[key]
        offset = decode_extent_offset(redirect.ruo_raw_offset, 4)
        extent = decode_extent_size(redirect.replacement_raw_size)
        self.ruo.seek(offset)
        record = self.ruo.read(extent)
        if len(record) != extent:
            raise ValueError(f"RIO overlay extent for {key:#x} is truncated")
        return offset, record

    def image(self, asset: str, codec: str, *, effective: bool) -> dict:
        archive, offset, key = self.coordinates(asset)
        redirected = effective and key in self.redirects
        if redirected:
            read_offset, data = self.replacement(key)
            read_path = self.ruo_path
            header = data[:HEADER_SIZE]
        else:
            read_offset = offset
            read_path = self.root / archive
            stream = self.files[archive]
            stream.seek(offset)
            header = stream.read(HEADER_SIZE)
        if codec == "Cr6Ti":
            payload_start = HEADER_SIZE
            payload_bytes = int.from_bytes(header[0x20:0x24], "little")
            trailer = 2
        elif codec == "CRip008":
            parsed = parse_crip008_header(header)
            payload_start, payload_bytes = parsed.payload_start, parsed.payload_length
            trailer = 0
        elif codec == "CRip007":
            payload_start = CRIP007_HEADER_SIZE
            payload_bytes = int.from_bytes(header[PAYLOAD_LENGTH_OFFSET:PAYLOAD_LENGTH_OFFSET + 4], "little")
            trailer = 0
        else:
            raise ValueError(f"unsupported direct image codec: {codec}")
        extent = payload_start + payload_bytes + trailer
        if not 0 < payload_bytes < 128 * 1024 * 1024:
            raise ValueError("invalid compressed image payload extent")
        if not redirected:
            if offset + extent > self.arcs[archive].rio_size:
                raise ValueError("image crosses its archive volume boundary")
            stream.seek(offset)
            data = stream.read(extent)
        if len(data) < extent or (redirected and len(data) - extent > 3):
            raise ValueError(f"image record extent differs from its header ({len(data)} / {extent})")
        data = data[:extent]
        if codec == "Cr6Ti":
            parsed = parse_standard_cr6ti_record(data)
        elif codec == "CRip007":
            parsed = parse_legacy_record(data)
        payload = data[payload_start:payload_start + payload_bytes]
        return dict(asset=asset, codec=codec, archive=archive, raw_key=key,
                    archive_offset=offset, redirected=redirected, record_sha256=digest(data),
                    record_path=str(read_path), record_offset=read_offset, record_bytes=extent,
                    payload_offset=payload_start, payload_bytes=payload_bytes,
                    payload_sha256=digest(payload), size=[parsed.width, parsed.height],
                    draw=[getattr(parsed, "x_offset", 0), getattr(parsed, "y_offset", 0),
                          parsed.draw_width, parsed.draw_height])


def address(row: dict) -> str | None:
    candidate = row.get("asset") or row.get("source_asset")
    return candidate if isinstance(candidate, str) and ASSET.fullmatch(candidate) else None


def declared_stock_assets(target: dict) -> set[str]:
    result = set()
    if asset := address(target):
        result.add(asset)
    for evidence in target.get("identity_metadata", []):
        row = evidence.get("row", {})
        result.update(asset for asset in row.get("aliases", []) if ASSET.fullmatch(asset))
    return result


def audit(roots: dict[str, Path], manifest: dict, ledger: dict,
          catalog: dict, image_catalog: dict) -> dict:
    installed_png = {}
    stock_groups = defaultdict(set)
    group_rows = defaultdict(dict)
    known_payloads = defaultdict(set)
    known_lookup_keys = defaultdict(set)
    native_rows = []
    files = {(row["game"], row["path"]): row["sha256"].lower() for row in manifest["files"]}
    adopted_ids = set(manifest["scope_ids"])
    ledger_ids = {row["id"] for row in ledger["records"]}
    if not adopted_ids <= ledger_ids:
        raise ValueError("installation manifest and approved image ledger name different images")

    def index(group: str, game: str, path: str, expected: str,
              size: list[int], identity: dict, transport: str) -> None:
        path = safe_target(path)
        key = game, path
        if key not in installed_png:
            installed_png[key] = digest((roots[game] / path).read_bytes())
        actual = installed_png[key]
        if actual != expected.lower() or files.get(key) != actual:
            raise ValueError(f"{group} installed PNG differs from the bundle: {path}")
        group_rows[game, group][path] = dict(path=path, png_sha256=actual,
                                            size=size, transport=transport)
        if identity.get("sha256"):
            fingerprint = game, identity["bytes"], identity["sha256"].lower()
            known_payloads[fingerprint].add((group, path))
        if identity.get("fnv1a64"):
            extent = game, identity["bytes"]
            known_lookup_keys[extent].add((identity["fnv1a64"].upper(), group, path))

    for row in ledger["records"]:
        if row["decision"] != "inherit":
            continue
        for target in row["targets"]:
            game, path = target["game"], target["path"]
            if target.get("png_sha256") and (game, path) in files:
                identity = {"bytes": target["payload_bytes"], "fnv1a64": target["payload_fnv1a64"]}
                index(row["id"], game, path, target["png_sha256"], target["size"], identity, target["transport"])
                for asset in declared_stock_assets(target):
                    stock_groups[asset].add(row["id"])
    for row in manifest["rows"]:
        target = row["target"]
        game, path, transport = (target[k] for k in ("game", "path", "transport"))
        if transport == "crmt":
            native_rows.append(row)
            continue
        identity = target["identity"]
        index(row["id"], game, path, row["png_sha256"], row["size"], identity["payload"], transport)
        for candidate in (identity.get("source_asset_id"), identity.get("physical_source_asset_id")):
            if candidate and ASSET.fullmatch(candidate):
                stock_groups[candidate].add(row["id"])
    for row in ledger["records"]:
        if row["decision"] != "adopt":
            continue
        for target in row["targets"]:
            for asset in declared_stock_assets(target):
                stock_groups[asset].add(row["id"])

    with ExitStack() as stack:
        archives = {g: InstalledImages(p, g, stack) for g, p in roots.items()}
        results = []
        lookup_cache = {}
        for route in catalog["rows"]:
            source, peer = route["source_asset_id"], route["target_asset_id"]
            game = source.split(":")[0]
            rows = dict(game=game, source=source, peer=peer, route=route["route_kind"],
                        semantic_peer_proven=route["route_kind"] == TRANSLATION,
                        approved_ids=sorted(stock_groups[source] | stock_groups[peer]))
            source_codec, peer_codec = route["source_codec"], route["target_codec"]
            sources = {}
            for name, asset, codec, effective in (
                ("original", source, source_codec, False),
                ("live_original", source, source_codec, True),
                ("stock_peer", peer, peer_codec, False),
                ("live_peer", peer, peer_codec, True),
            ):
                try:
                    if name == "live_original" and "original" in sources and (
                            sources["original"]["raw_key"] not in archives[game].redirects):
                        record = sources["original"]
                    elif name == "live_peer" and "stock_peer" in sources and (
                            sources["stock_peer"]["raw_key"] not in archives[game].redirects):
                        record = sources["stock_peer"]
                    else:
                        record = archives[game].image(asset, codec, effective=effective)
                    sources[name] = record
                    actual = record["payload_bytes"], record["payload_sha256"]
                    bound = known_payloads[game, *actual]
                    candidates = known_lookup_keys[game, actual[0]]
                    if not bound and any(group in rows["approved_ids"] for _, group, _ in candidates):
                        if actual not in lookup_cache:
                            with Path(record["record_path"]).open("rb") as stream:
                                stream.seek(record["record_offset"] + record["payload_offset"])
                                payload = stream.read(actual[0])
                            if digest(payload) != actual[1]:
                                raise ValueError("installed payload changed during audit")
                            lookup_cache[actual] = fnv1a64(payload)
                        bound = {(group, path) for fnv, group, path in candidates
                                 if fnv == lookup_cache[actual] and group in rows["approved_ids"]}
                    rows[name] = {**record, "known_bindings": sorted(bound)}
                except (KeyError, ValueError) as exc:
                    rows[name] = {"error": str(exc)}
            rows["installed_candidates"] = {
                group: list(group_rows[game, group].values()) for group in rows["approved_ids"]
            }
            if "error" in rows["live_peer"] or "error" in rows["live_original"]:
                rows["status"] = "archive-or-codec-needs-authority"
            elif rows["live_original"]["known_bindings"]:
                rows["status"] = "original-payload-already-bound"
            elif rows["live_peer"]["known_bindings"]:
                rows["status"] = "live-translated-payload-already-bound"
            elif rows["approved_ids"]:
                rows["status"] = "approved-group-needs-effective-peer-proof"
            else:
                rows["status"] = "route-needs-ledger-link"
            results.append(rows)

        native = []
        by_id = {row["id"]: row for row in manifest["crmt"]}
        for row in native_rows:
            target = row["target"]["crmt"]
            key = target["source"]["raw_key"]
            key = int(key, 0) if isinstance(key, str) else key
            proof = by_id[row["id"]]
            offset, record = archives[target["game"]].replacement(key)
            if digest(record) != proof["candidate_record_sha256"].lower():
                raise ValueError(f"{row['id']} installed texture differs from the approved mip chain")
            native.append(dict(id=row["id"], game=target["game"], codec=proof["kind"],
                               raw_key=key, offset=offset, record_bytes=len(record),
                               record_sha256=digest(record), mip_levels=len(proof["levels"]),
                               links=proof["links"]))
    return dict(schema="photon-installed-image-routes/v1", audited_pngs=len(installed_png),
                counts=dict(Counter(row["status"] for row in results)),
                paired_routes=results, native_textures=native)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("pm", "pf", "manifest", "ledger", "catalog", "image-catalog", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    closure = native_tools.run("verify-route-closure", args.catalog, args.image_catalog)
    if closure.returncode:
        raise SystemExit(closure.stdout + closure.stderr)
    report = audit({"pm": args.pm, "pf": args.pf}, read_json(args.manifest),
                   read_json(args.ledger), read_json(args.catalog), read_json(args.image_catalog))
    with args.output.open("x", encoding="utf-8") as output:
        json.dump(report, output, ensure_ascii=False, indent=2)
        output.write("\n")
    print(json.dumps({**report["counts"], "installed_pngs": report["audited_pngs"],
                      "native_textures": len(report["native_textures"])}, ensure_ascii=False))


if __name__ == "__main__":
    main()
