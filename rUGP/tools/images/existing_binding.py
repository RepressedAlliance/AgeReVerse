"""Authenticate established exclusive Translation bindings without old payloads.

An alias is a provenance link, never a substitute compressed stream. This
exception is limited to the actual BETA012 ordinary rows and locked historical
runtime/selection declarations; it does not authorize a new or shared route.
"""
from __future__ import annotations

from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re
import struct
from typing import Any, Mapping


# Confirmed against release-runtime-table-locations and actual BETA012 bytes.
# x86 static table: u32, 4-byte alignment gap, u64, width, height, PNG, RGBA.
ROW = struct.Struct("<I4xQII32s32s")
BETA012 = {
    "pf": dict(sha256="e7f3b5d1d3e6b63cbd2e69ca408c820fbbe5644de4a371b49626f6ef1a06a9ec",
               table_offset=313152, count=1197),
    "pm": dict(sha256="f3eeea147cfc746eb57db51b9370e8051aaffeae5044237342f5035a780217b3",
               table_offset=388296, count=1596),
}
ROW_FIELDS = ("payload_bytes", "payload_fnv1a64", "size", "png_sha256", "rgba_sha256")


class ExistingBindingError(ValueError):
    """The declared established route does not match its actual baseline/evidence."""


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise ExistingBindingError(message)


def _sha(value: Any) -> str:
    _require(isinstance(value, str) and re.fullmatch(r"[0-9a-fA-F]{64}", value) is not None,
             "invalid SHA-256 field")
    return value.lower()


def _fnv(value: Any) -> str:
    _require(isinstance(value, str) and re.fullmatch(r"[0-9a-fA-F]{16}", value) is not None,
             "invalid FNV-1a64 field")
    return value.upper()


def _stat_identity(stat: Any) -> tuple[int, ...]:
    return stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns


@lru_cache(maxsize=24)
def _read_locked(path: str, file_identity: tuple[int, ...], expected: str) -> bytes:
    source = Path(path)
    data = source.read_bytes()
    _require(_stat_identity(source.stat()) == file_identity, "evidence changed while reading")
    _require(hashlib.sha256(data).hexdigest() == expected, "locked evidence/DLL SHA-256 differs")
    return data


def _file(spec: Mapping[str, Any], root: Path) -> bytes:
    path = (root / spec["path"]).resolve(strict=True)
    return _read_locked(str(path), _stat_identity(path.stat()), _sha(spec["sha256"]))


@lru_cache(maxsize=24)
def _json_bytes(data: bytes) -> Any:
    return json.loads(data)


def _pointer(document: Any, pointer: Any) -> Any:
    _require(isinstance(pointer, str) and (pointer == "" or pointer.startswith("/")),
             "invalid exact JSON evidence pointer")
    if not pointer:
        return document
    try:
        for part in pointer[1:].split("/"):
            key = part.replace("~1", "/").replace("~0", "~")
            if isinstance(document, list):
                _require(key.isdecimal(), "evidence array pointer is invalid")
                document = document[int(key)]
            else:
                document = document[key]
    except (KeyError, IndexError, TypeError) as error:
        raise ExistingBindingError("exact evidence pointer is absent") from error
    return document


def _evidence(spec: Mapping[str, Any], root: Path) -> Any:
    return _pointer(_json_bytes(_file(spec, root)), spec["pointer"])


def _row(value: Mapping[str, Any]) -> dict[str, Any]:
    _require(type(value["payload_bytes"]) is int and 0 < value["payload_bytes"] <= 0xFFFFFFFF,
             "invalid baseline payload size")
    size = value["size"]
    _require(isinstance(size, list) and len(size) == 2 and all(type(x) is int and 0 < x <= 0xFFFFFFFF for x in size),
             "invalid baseline geometry")
    return dict(payload_bytes=value["payload_bytes"], payload_fnv1a64=_fnv(value["payload_fnv1a64"]),
                size=size, png_sha256=_sha(value["png_sha256"]), rgba_sha256=_sha(value["rgba_sha256"]))


def _runtime(row: Mapping[str, Any], identity: Mapping[str, Any]) -> None:
    game, payload = identity["game"], identity["payload"]
    _require(row["game"].lower() == game, "runtime evidence belongs to another game")
    roles = {"CUSTOM_TRANSLATION_RECORD": "primary for rewritten/custom archive paths",
             "OFFICIAL_TRANSLATION_TARGET": "direct recovery when the game reaches the immutable official Translation target"}
    _require(row.get("identity_source") in roles and row.get("fallback_role") == roles[row["identity_source"]],
             "runtime evidence is not an established exclusive Translation identity")
    runtime = row["runtime_identity"]
    codec = runtime.get("codec", row.get("codec", row.get("source", {}).get("native_record_codec")))
    if codec is None:
        _require(identity["codec"] == "historical-native-runtime-payload",
                 "historical evidence has no typed runtime codec; review format is not a payload codec")
    else:
        _require(identity["codec"] == codec, "runtime codec differs from typed historical evidence")
    _require(runtime["payload_bytes"] == payload["bytes"] and
             _fnv(runtime["payload_fnv1a64"]) == _fnv(payload["fnv1a64"]) and
             _sha(runtime["payload_sha256"]) == _sha(payload["sha256"]),
             "declared runtime payload SHA/size/FNV differs from historical identity")
    _require(identity["source_asset_id"] in row["aliases"], "source alias is not declared by runtime evidence")
    _require(row["geometry"] == dict(width=identity["target"]["size"][0], height=identity["target"]["size"][1]),
             "runtime geometry differs from the established target")
    sidecar = row["sidecar"]["path"].replace("\\", "/")
    if not sidecar.startswith("PhotonR2Assets/v6/"):
        sidecar = "PhotonR2Assets/v6/" + sidecar
    _require(sidecar == identity["target"]["path"], "runtime evidence identifies another sidecar target")


def _selection(spec: Mapping[str, Any], root: Path, identity: Mapping[str, Any]) -> None:
    selected, game, target, payload = identity["selected_id"], identity["game"], identity["target"]["path"], identity["payload"]
    item = _evidence(spec, root)
    kind = spec["kind"]
    if kind == "followup-binding":
        match = re.fullmatch(r"G(\d+)", selected)
        _require(match is not None and item.get("selected_group_id", item.get("group_id")) == int(match[1]),
                 "followup evidence selects another stable ID")
        key = item["key"]
        _require(len(key) == 3 and key[0].lower() == game and key[1] == payload["bytes"] and
                 _fnv(key[2]) == _fnv(payload["fnv1a64"]), "followup evidence identifies another target")
        _require(not any(word in item.get("route", "").lower() for word in ("shared", "special")),
                 "followup route cannot use an ordinary exclusive binding exception")
    elif kind == "existing-route-update":
        match = re.fullmatch(r"G(\d+)", selected)
        _require(match is not None and int(match[1]) in item["group_ids"],
                 "existing route evidence does not select this stable ID")
        _runtime(item["row"], identity)
    elif kind == "static-plan-route":
        _require((item["selected_id"], item["game"].lower(), item["target"]) == (selected, game, target),
                 "static plan selects another stable ID/target")
    elif kind == "v8-file":
        _require(selected in item["ids"] and (item["game"].lower(), item["path"]) == (game, target),
                 "v8 manifest selects another stable ID/target")
    else:
        raise ExistingBindingError("unsupported historical selection evidence kind")


def authenticate_existing_binding(identity: Mapping[str, Any], root: Path = Path(".")) -> dict[str, Any]:
    """Return authenticated binding scope, with ``payload=None`` explicitly.

    Full historical payload SHA is authenticated as a locked declaration, not
    rehashed from unavailable bytes. Caller must preserve this distinction.
    """
    root = Path(root)
    _require(identity.get("origin") == "existing-runtime-binding" and identity.get("integration") == "existing" and
             identity.get("transport") == "ordinary" and identity.get("language") == dict(mode="translation", exclusive=True),
             "existing binding reuse is only for existing ordinary exclusive Translation targets")
    game = identity["game"]
    _require(game in BETA012 and bool(identity["selected_id"]), "invalid game or selected stable ID")
    _require(identity["codec"] in ("Cr6Ti", "CRip008", "CBg2d/Cr6Ti", "historical-native-runtime-payload"),
             "unsupported established payload codec")
    _require(isinstance(identity["source_asset_id"], str) and identity["source_asset_id"].startswith(game+":"),
             "source alias belongs to another game")
    payload, target, baseline = identity["payload"], identity["target"], identity["baseline"]
    wanted_path = f'PhotonR2Assets/v6/sidecars/{game.upper()}/{payload["bytes"]:010d}_{_fnv(payload["fnv1a64"])}.png'
    _require(target["path"] == wanted_path, "target path differs from declared runtime identity")
    _sha(payload["sha256"])
    _require(baseline["build"] == baseline["game_table"] == game, "baseline must be the game's own ordinary table")
    pinned = BETA012[game]
    _require(_sha(baseline["dll"]["sha256"]) == pinned["sha256"], "DLL is not the pinned actual BETA012 baseline")
    dll = _file(baseline["dll"], root)
    tables = _json_bytes(_file(baseline["table_locations"], root))["tables"]
    tables = [table for table in tables if table["build"] == table["game_table"] == game]
    _require(len(tables) == 1, "baseline table location is absent or ambiguous")
    table = tables[0]
    _require(_sha(table["dll_sha256"]) == pinned["sha256"] and table["table_offset"] == pinned["table_offset"] and
             table["count"] == pinned["count"] == len(table["rows"]), "baseline location profile differs")
    _require([row["offset"] for row in table["rows"]] ==
             [pinned["table_offset"] + index * ROW.size for index in range(pinned["count"])],
             "baseline table row layout is not the confirmed 88-byte layout")
    offset = baseline["row_offset"]
    matches = [row for row in table["rows"] if row["offset"] == offset]
    _require(len(matches) == 1, "declared baseline row offset is absent or misaligned")
    expected = _row(baseline["row"])
    _require(_row(matches[0]) == expected, "baseline row declaration differs from locked location evidence")
    _require(0 <= offset and offset + ROW.size <= len(dll), "baseline row is outside DLL")
    n, fnv, width, height, png, rgba = ROW.unpack_from(dll, offset)
    actual = dict(payload_bytes=n, payload_fnv1a64=f"{fnv:016X}", size=[width, height],
                  png_sha256=png.hex(), rgba_sha256=rgba.hex())
    _require(actual == expected, "actual DLL ordinary row differs from declared size/FNV/geometry/old hashes")
    _require(n == payload["bytes"] and actual["payload_fnv1a64"] == _fnv(payload["fnv1a64"]) and
             actual["size"] == target["size"], "runtime identity differs from actual BETA012 table row")
    runtime = _evidence(identity["runtime_evidence"], root)
    _runtime(runtime, identity)
    _selection(identity["selection_evidence"], root, identity)
    return dict(origin="existing-runtime-binding", game=game, selected_id=identity["selected_id"],
                source_asset_id=identity["source_asset_id"], target=target, payload=None,
                payload_bytes_available=False, runtime_payload_rehashed=False,
                runtime_codec_verified=identity["codec"] != "historical-native-runtime-payload",
                declared_review_format=identity.get("declared_review_format"),
                declared_runtime_payload_sha256=_sha(payload["sha256"]), baseline_dll_sha256=pinned["sha256"],
                baseline_row_offset=offset, baseline_row=actual,
                runtime_evidence_sha256=_sha(identity["runtime_evidence"]["sha256"]),
                selection_evidence_sha256=_sha(identity["selection_evidence"]["sha256"]),
                verified_scope="actual BETA012 ordinary row and declared established runtime/selection binding",
                source_alias_payload_equivalence_asserted=False, historical_approval_content_hash_claim=False,
                native_display_verified=False)
