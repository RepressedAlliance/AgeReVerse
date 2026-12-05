"""Prepare the five reviewed Photon video records without encoding or writing.

This validates current input identities and reuses the stated scope of an
existing native proof. A new binding receipt is a current contract declaration,
not a retroactive claim about the scope of historical native verification.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
from typing import Any, Mapping, Sequence

from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size, encode_extent_offset
from rUGP.formats.rio.ruo import read_footer
from rUGP.formats.video.crsi import parse
from rUGP.tools.resources.package_extent import read_package_extent
from rUGP.tools.video.native_crsi import PM_EXE_SHA256


PROFILES = {
    ("pm", 117665112): (1875, 3000),
    ("pm", 27493704): (1905, 3000),
    ("pm", 217595660): (351, 3000),
    ("pm", 1911342516): (351, 3000),
    ("pf", 3724567232): (51, 2500),
}
STEMS = {"pm": "photonmelodies11", "pf": "photonflowers11"}
SOURCE_FIELDS = ("archive", "offset", "extent", "volume_base", "global_offset", "raw_key", "unit_size", "sha256")


class VideoIntegrationError(ValueError):
    """A selected video, target, external relationship or proof differs."""


def _require(value: bool, message: str) -> None:
    if not value:
        raise VideoIntegrationError(message)


def _number(value: Any) -> int:
    _require(type(value) is int or isinstance(value, str), "invalid integer field")
    return int(value, 0) if isinstance(value, str) else value


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _digest(value: Any) -> str:
    _require(isinstance(value, str) and re.fullmatch(r"[0-9a-fA-F]{64}", value) is not None,
             "invalid SHA-256 field")
    return value.lower()


def _read(path: Path, offset: int, count: int) -> bytes:
    _require(offset >= 0 and 0 < count <= 1024**3 and offset + count <= path.stat().st_size,
             "declared extent is outside file or exceeds 1 GiB")
    with path.open("rb") as stream:
        stream.seek(offset)
        data = stream.read(count)
    _require(len(data) == count, "declared extent was truncated")
    return data


def _file(spec: Mapping[str, Any], root: Path, label: str) -> bytes:
    path = root / spec["path"]
    data = _read(path, 0, path.stat().st_size)
    _require(_sha(data) == _digest(spec["sha256"]), f"{label} SHA-256 differs")
    return data


def _identity(spec: Mapping[str, Any]) -> dict[str, Any]:
    return {key: _digest(spec[key]) if key == "sha256" else
            spec[key] if key == "archive" else _number(spec[key]) for key in SOURCE_FIELDS}


def _source(spec: Mapping[str, Any], root: Path, game: str) -> tuple[bytes, dict[str, Any]]:
    identity = _identity(spec)
    path = root / spec["path"]
    _require(re.fullmatch(re.escape(STEMS[game]) + r"\.rio(?:\.00[2-4])?", identity["archive"]) is not None,
             "archive identity does not belong to the declared game")
    _require(path.name == identity["archive"], "source path basename differs from archive identity")
    _require(identity["unit_size"] == 4 and identity["volume_base"] >= 0 and
             identity["global_offset"] == identity["volume_base"] + identity["offset"],
             "global offset differs from declared volume base + archive offset")
    _require(encode_extent_offset(identity["global_offset"], 4) == identity["raw_key"],
             "raw source key differs from global offset")
    package = spec.get("package")
    if package is None:
        data = _read(path, identity["offset"], identity["extent"])
    else:
        _require(0 < identity["extent"] <= 1024**3, "declared extent exceeds supported size")
        data = read_package_extent(root, package["manifest"], identity["archive"], identity["offset"],
                                   identity["extent"], identity["sha256"], patch_path=package.get("patch_path"))
    _require(_sha(data) == identity["sha256"], "source extent SHA-256 differs")
    return data, identity


def _native_proof(proof: Mapping[str, Any], root: Path, candidate_sha: str,
                  source_sha: str, clock: Mapping[str, int]) -> dict[str, Any]:
    raw = _file(proof["native"], root, "native proof")
    native = json.loads(raw)
    schema = native.get("schema")
    build = json.loads(_file(proof["build"], root, "build proof"))
    historical_build_bound = False
    if schema == "photon-crsi-replacement-native/1":
        _require(native.get("validation") == "all native RGB frames and frame-table rows match; offline only" and
                 _digest(native.get("executable_sha256")) == PM_EXE_SHA256,
                 "unsupported native verification scope or executable")
        _require(_digest(native.get("candidate_sha256")) == candidate_sha and
                 _digest(native.get("build_report_sha256")) == _digest(proof["build"]["sha256"]),
                 "native proof does not bind this candidate and build report")
        _require(build.get("schema") == "photon-crsi-replacement/1" and
                 _digest(build.get("original_sha256")) == source_sha and
                 _digest(build.get("output_sha256")) == candidate_sha,
                 "encoding proof does not bind this original and candidate")
        _require(native.get("frame_count") == clock["frame_count"], "native proof frame count differs")
        tables = native.get("tables", {})
        historical_build_bound = True
    elif schema is None and native.get("all_native_rgb_exact") is True:
        # The existing temporal/lossy receipts directly bind the candidate but
        # do not hash their build JSON or bind it to an original archive record.
        # Preserve that exact limitation; the new binding receipt is separate.
        _require(_digest(native.get("sha256")) == candidate_sha and
                 native.get("frames") == clock["frame_count"] and
                 native.get("game_playback_tested") is False,
                 "legacy native proof belongs to another candidate or scope")
        _require(_digest(build.get("output_sha256", build.get("sha256"))) == candidate_sha and
                 build.get("frame_count", build.get("frames")) == clock["frame_count"],
                 "legacy build proof does not bind the candidate")
        tables = native.get("native_tables", {})
    else:
        raise VideoIntegrationError("unsupported native proof schema; partial/reuse proofs need their complete chain")
    _require(tables.get("validation") == "offline parent and row deserialization; no game process" and
             tables.get("native_entry") == "0x5830f0" and tables.get("native_row_entry") == "0x582c70",
             "native table proof scope differs")
    records = tables.get("records", [])
    _require(len(records) == 1, "native table proof must identify exactly one candidate")
    record = records[0]
    _require(_digest(record.get("sha256")) == candidate_sha and record.get("all_native_rows_match") is True and
             record.get("frames") == clock["frame_count"] and record.get("rate") == clock["rate"] and
             record.get("dimensions") == [clock["width"], clock["height"]],
             "native table proof does not bind candidate identity and clock")
    return {"native_proof_sha256": _sha(raw), "native_scope": "offline PM native RGB/table verification",
            "oracle_game": "pm", "historical_build_report_bound": historical_build_bound,
            "historical_original_bound": historical_build_bound,
            "native_display_verified": False, "audio_verified_by_native_proof": False}


def _previous(row: Mapping[str, Any], root: Path,
              cache: dict[tuple[str, str], tuple[Path, dict]]) -> dict[str, Any]:
    baseline, expected = row["baseline"], row["expected_previous"]
    path, digest = root / baseline["path"], _digest(baseline["sha256"])
    token = str(path.resolve()), digest
    if token not in cache:
        with path.open("rb") as stream:
            actual = hashlib.file_digest(stream, "sha256").hexdigest()
        _require(actual == digest, "baseline RUO SHA-256 differs")
        _, redirects = read_footer(path, 4)
        mapping = {item.source_raw_offset: item for item in redirects}
        _require(len(mapping) == len(redirects), "baseline has duplicate source keys")
        cache[token] = path, mapping
    path, mapping = cache[token]
    key = _number(row["source"]["raw_key"])
    _require(type(expected["exists"]) is bool, "expected_previous.exists must be explicit")
    _require((key in mapping) == expected["exists"], "baseline target presence differs from expected_previous")
    result = {"exists": expected["exists"]}
    if expected["exists"]:
        item = mapping[key]
        data = _read(path, decode_extent_offset(item.ruo_raw_offset, 4), decode_extent_size(item.replacement_raw_size))
        _require(_sha(data) == _digest(expected["record_sha256"]), "previous record SHA-256 differs")
        result["record_sha256"] = _sha(data)
    else:
        _require("record_sha256" not in expected, "absent previous target must not carry a record SHA")
    return {"baseline": {"path": str(path), "sha256": digest},
            "baseline_sha256": digest, "expected_previous": result}


def prepare_video_target(row: Mapping[str, Any], root: Path = Path("."), *,
                         _baseline_cache: dict | None = None) -> tuple[int, bytes, dict[str, Any]]:
    """Validate one explicitly selected complete record; no output is written."""
    root = Path(root)
    game = row["game"]
    _require(game in STEMS and row["kind"] == "crsi" and bool(row["id"]), "invalid video game, kind or ID")
    original, identity = _source(row["source"], root, game)
    profile = game, identity["global_offset"]
    _require(profile in PROFILES, "video target is outside the reviewed five-resource scope")
    candidate_path = root / row["candidate"]["path"]
    _require(candidate_path.suffix.lower() == ".crsi", "candidate must be a complete .crsi record, not a proxy video")
    candidate = _file(row["candidate"], root, "candidate")
    candidate_sha = _sha(candidate)
    adoption = row["adoption"]
    _require(bool(adoption["decision"]) and _digest(adoption["candidate_sha256"]) == candidate_sha,
             "current adoption does not select this candidate")
    before, after = parse(original), parse(candidate)
    clock = {key: _number(row["clock"][key]) for key in ("width", "height", "rate", "frame_count")}
    expected_frames, expected_rate = PROFILES[profile]
    _require(clock == dict(width=1024, height=600, rate=expected_rate, frame_count=expected_frames),
             "clock differs from the reviewed resource profile")
    _require(before.header == after.header and len(before.frames) == len(after.frames) == clock["frame_count"] and
             (before.width, before.height, before.rate) == (clock["width"], clock["height"], clock["rate"]),
             "candidate changes original parent dimensions, timing or frame count")
    if game == "pf":
        # A dependent 0x03FF encoding passed the offline decoder with injected
        # reference frames, but played as black in PF's actual countdown scene.
        _require(not any(frame.mode == 0x03FF and not frame.independent for frame in after.frames),
                 "PF playback does not accept a candidate with dependent 0x03FF frames")
    route = row["route"]
    _require(route["language"] in ("japanese", "translation", "shared") and
             type(route["natural_entry_verified"]) is bool and bool(route["description"]),
             "language route and natural-entry coverage must be explicit")
    _file(route["evidence"], root, "route relationship evidence")
    _require(isinstance(route["callers"], list), "route caller extents must be explicit")
    callers = [_source(item, root, game)[1] for item in route["callers"]]
    _require(len({(item["archive"], item["global_offset"]) for item in callers}) == len(callers),
             "duplicate route caller identity")
    _require(bool(callers), "an established route needs an original caller extent; unresolved routes are blocked")
    _require(route.get("relationship_status", "established") in ("established", "static-direct", "static-provider"),
             "unresolved route relationship is blocked")
    providers = [_source(item, root, game)[1] for item in route.get("providers", [])]
    _require(len({(item["archive"], item["global_offset"]) for item in providers}) == len(providers),
             "duplicate provider identity")
    _require(route.get("relationship_status") != "static-provider" or bool(providers),
             "a provider route needs the exact original provider extent")
    route_identity = dict(route, callers=callers)
    if "providers" in route:
        route_identity["providers"] = providers
    audio = row["audio"]
    _require(audio["mode"] == "external-unchanged" and isinstance(audio["resources"], list),
             "CRsi replacement must retain explicit original external audio relationships")
    _require(audio.get("relationship_status", "established") in ("established", "static-script-provider-bound"),
             "unresolved audio relationship is blocked")
    _file(audio["evidence"], root, "audio relationship evidence")
    audio_identities = [_source(item, root, game)[1] for item in audio["resources"]]
    _require(len({(item["archive"], item["global_offset"]) for item in audio_identities}) == len(audio_identities),
             "duplicate external audio identity")
    _require(audio_identities or audio.get("silent") is True, "empty audio relationship needs explicit silent evidence")
    receipt_bytes = _file(row["binding_evidence"], root, "current binding receipt")
    receipt = json.loads(receipt_bytes)
    expected_binding = dict(schema="photon-video-integration-binding/1", evidence_scope="current-input-contract",
                            id=row["id"], game=game, source=identity, candidate_sha256=candidate_sha,
                            clock=clock, route=route_identity, audio=dict(audio, resources=audio_identities))
    _require(receipt == expected_binding, "current binding receipt differs from source/candidate/clock/route/audio")
    proof = _native_proof(row["proof"], root, candidate_sha, identity["sha256"], clock)
    report = dict(id=row["id"], game=game, kind="crsi", source=identity, candidate_sha256=candidate_sha,
                  candidate_bytes=len(candidate), clock=clock, overlay_target=STEMS[game]+".rio.ruo1",
                  adoption_decision=adoption["decision"], binding_evidence_sha256=_sha(receipt_bytes),
                  binding_evidence_scope="current-input-contract; not historical native certification",
                  route=route_identity, audio=dict(audio, resources=audio_identities),
                  audio_records_replaced=False, route_evidence_semantics_revalidated=False,
                  game_started=False, video_redecoded=False, **proof,
                  **_previous(row, root, {} if _baseline_cache is None else _baseline_cache))
    return identity["raw_key"], candidate, report


def prepare_video_targets(rows: Sequence[Mapping[str, Any]], root: Path = Path(".")) -> list[tuple[int, bytes, dict[str, Any]]]:
    """Prepare all five reviewed targets, retaining the alternate recap explicitly.

    An empty list is useful for image-only builds. A nonempty partial selection
    is rejected; the singular helper exists for an isolated target diagnosis.
    """
    if not rows:
        return []
    profiles = [(row["game"], _number(row["source"]["global_offset"])) for row in rows]
    _require(len(set(profiles)) == len(profiles) and set(profiles) == set(PROFILES),
             "video rows must declare all five unique targets, including the alternate recap")
    _require(len({row["id"] for row in rows}) == len(rows), "duplicate video stable ID")
    cache: dict = {}
    return [prepare_video_target(row, root, _baseline_cache=cache) for row in rows]
