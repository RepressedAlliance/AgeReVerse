"""Validate explicitly bound CRmt/CRmti candidates for an image integration run.

No image search, historical-proof shortcut, output writes, or game-display claim
is made here. The returned records can be passed to the existing RUO builder.
"""
from __future__ import annotations

from io import BytesIO
import hashlib
from pathlib import Path
import struct
from typing import Any, Mapping, Sequence

from PIL import Image

from rUGP.formats.images.crimp import parse_crimp
from rUGP.formats.images.crmt_metadata import crmt_origin, parse_crmt_metadata
from rUGP.formats.images.crmti_capacity import capacity_for_ranges
from rUGP.formats.images.crmti_decode import decode_level, parse_crmt
from rUGP.formats.images.crmti_encode import encode_level
from rUGP.formats.images.crmti_record import parse_standalone_crmti
from rUGP.formats.rio.crypto import encode_extent_offset
from rUGP.tools.images.decode_record import read_exact_extent
from rUGP.tools.images.replace_crmt import _premultiplied_resize


class CrmtIntegrationError(ValueError):
    """An explicit binding, present adoption, or decoded record differs."""


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise CrmtIntegrationError(message)


def _number(value: Any) -> int:
    _require(type(value) is int or isinstance(value, str), "integer field is invalid")
    return int(value, 0) if isinstance(value, str) else value


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _checked_sha(data: bytes, expected: str, label: str) -> str:
    actual = _sha(data)
    _require(isinstance(expected, str) and len(expected) == 64 and actual == expected.lower(),
             f"{label} SHA-256 differs")
    return actual


def _file(spec: Mapping[str, Any], root: Path, label: str) -> bytes:
    path = root / spec["path"]
    data = read_exact_extent(path, 0, path.stat().st_size)
    _checked_sha(data, spec["sha256"], label)
    return data


def _source(spec: Mapping[str, Any], root: Path) -> tuple[bytes, int]:
    """Read only the declared record, checking archive coordinates and raw key."""
    _require(bool(spec.get("archive")), "source archive identity is required")
    offset, extent = _number(spec["offset"]), _number(spec["extent"])
    local = _number(spec.get("archive_offset", offset))
    base, global_offset = _number(spec["volume_base"]), _number(spec["global_offset"])
    _require(local >= 0 and base >= 0 and global_offset == base + local,
             "source global offset differs from volume base + archive offset")
    _require(global_offset % 4 == 0 and global_offset // 4 <= 0xFFFFFFFF,
             "source global offset is not representable at unit 4")
    key = encode_extent_offset(global_offset, 4)
    _require(key == _number(spec["raw_key"]), "source raw key differs from global offset")
    data = read_exact_extent(root / spec["path"], offset, extent)
    _checked_sha(data, spec["sha256"], "source record")
    return data, key


def _png(spec: Mapping[str, Any], root: Path) -> tuple[tuple[int, int], bytes]:
    data = _file(spec, root, "current PNG")
    with Image.open(BytesIO(data)) as image:
        _require(image.format == "PNG", "selected image must be a PNG")
        size, rgba = image.size, image.convert("RGBA").tobytes()
    _require(size == (_number(spec["width"]), _number(spec["height"])),
             "current PNG dimensions differ from adoption")
    return size, rgba


def _refs(meta: Any) -> dict[str, Any]:
    return {"dependency_0": meta.dependencies[0], "dependency_1": meta.dependencies[1],
            "image_mp": meta.image_mp}


def _link_matches(ref: Any, spec: Mapping[str, Any]) -> None:
    resource = ref.resource
    _require(resource is not None, "declared link addresses a null parent reference")
    _require((resource.raw_key, resource.global_offset, resource.extent) ==
             (_number(spec["raw_key"]), _number(spec["global_offset"]), _number(spec["extent"])),
             "linked record differs from exact parent reference")


def _parent_links(meta: Any, links: Sequence[Mapping[str, Any]], root: Path
                  ) -> tuple[list[dict[str, Any]], dict[str, bytes]]:
    expected = {slot: ref for slot, ref in _refs(meta).items() if ref.resource is not None}
    supplied = {link["slot"]: link for link in links}
    _require(len(supplied) == len(links) and set(supplied) == set(expected),
             "all non-null parent reference slots must be declared exactly once")
    report, payloads = [], {}
    for slot, ref in expected.items():
        link = supplied[slot]
        payload, key = _source(link["source"], root)
        _link_matches(ref, link["source"])
        if ref.resource.class_name == "CRmti":
            decode_level(parse_standalone_crmti(payload).as_level())
        else:
            parse_crimp(payload)
        payloads[slot] = payload
        report.append({"slot": slot, "raw_key": key, "source_record_sha256": _sha(payload),
                       "target_id": link.get("target_id")})
    return report, payloads


def _placement(before: bytes, after: bytes, old: Any, new: Any,
               row: Mapping[str, Any], root: Path, links: Mapping[str, bytes]) -> dict[str, Any]:
    spec = row["placement"]
    old_base, new_base = list(old.base_offset_i32), list(new.base_offset_i32)
    _require(old_base == list(spec["base_offset_before"]) and
             new_base == list(spec["base_offset_after"]), "parent base offset differs from placement")
    # Relative to the fixed fields before the ImageMP reference: B,H,I follow
    # the two base-offset i32 fields. This works across all five known layouts.
    base_position = old.image_mp.start - 7 - 8
    _require(base_position == new.image_mp.start - 7 - 8, "parent metadata layout changed")
    approved = bytearray(before[:old.count_offset + 1])
    approved[base_position:base_position + 8] = struct.pack("<ii", *new_base)
    _require(bytes(approved) == after[:new.count_offset + 1],
             "parent bytes changed outside declared base offset")
    result: dict[str, Any] = {"base_offset_before": old_base, "base_offset_after": new_base,
                              "changed": old_base != new_base}
    if old_base != new_base:
        import json
        evidence_bytes = _file(spec["evidence"], root, "placement evidence")
        evidence = json.loads(evidence_bytes)
        _require(evidence["id"] == row["id"] and
                 evidence["candidate_record_sha256"].lower() == _sha(after),
                 "placement evidence belongs to another candidate")
        source_hash = evidence.get("source_record_sha256", evidence.get("font_record_source_sha256"))
        _require(isinstance(source_hash, str) and source_hash.lower() == _sha(before),
                 "placement evidence belongs to another source record")
        change = evidence["metadata_change"]
        _require(change["old_base_offset_i32"] == old_base and change["new_base_offset_i32"] == new_base,
                 "placement evidence describes different geometry")
        result["evidence_sha256"] = _sha(evidence_bytes)
    if old.image_mp.resource is not None:
        image_mp = parse_crimp(links["image_mp"])
        result["origin_before"] = crmt_origin(old, image_mp)
        result["origin_after"] = crmt_origin(new, image_mp)
    else:
        result["origin_before"] = crmt_origin(old, None)
        result["origin_after"] = crmt_origin(new, None)
    return result


def prepare_crmt_target(row: Mapping[str, Any], *, root: Path = Path(".")) -> tuple[int, bytes, dict[str, Any]]:
    """Check one explicit target; return its unit-4 RUO key, bytes, and audit.

    For linked replacements use prepare_crmt_targets, which also closes all
    target_id references against the same batch's actual physical identities.
    """
    root = Path(root)
    _require(bool(row["id"]) and row["game"] in ("pm", "pf") and bool(row["branch"])
             and bool(row["object_id"]), "stable ID/game/branch/object identity is required")
    source, key = _source(row["source"], root)
    candidate = _file(row["candidate"], root, "candidate record")
    kind = row["kind"]
    if kind == "crmt":
        old_levels, old_tail = parse_crmt(source)
        levels, tail = parse_crmt(candidate)
        old, new = parse_crmt_metadata(source), parse_crmt_metadata(candidate)
        _require(tail == old_tail, "parent trailer changed")
        links, link_payloads = _parent_links(old, row.get("links", []), root)
        placement = _placement(source, candidate, old, new, row, root, link_payloads)
        _require(len(levels) == len(old_levels), "mip count changed")
        for old_level, level in zip(old_levels, levels, strict=True):
            _require(source[old_level.wrapper_offset:old_level.header_offset] ==
                     candidate[level.wrapper_offset:level.header_offset], "mip wrapper changed")
    elif kind == "crmti":
        old_levels = [parse_standalone_crmti(source).as_level()]
        levels = [parse_standalone_crmti(candidate).as_level()]
        parent = row["parent"]
        parent_source, _ = _source(parent["source"], root)
        parse_crmt(parent_source)
        parent_ref = _refs(parse_crmt_metadata(parent_source)).get(parent["slot"])
        _require(parent_ref is not None, "unknown standalone parent slot")
        _link_matches(parent_ref, row["source"])
        _require(parent_ref.resource.class_name == "CRmti", "parent does not reference a CRmti")
        links, placement = [], {"changed": False, "standalone_parent_slot": parent["slot"],
                                "parent_record_sha256": _sha(parent_source),
                                "parent_target_id": parent.get("target_id")}
    else:
        raise CrmtIntegrationError("kind must be crmt or crmti")

    top_size, top_rgba = _png(row["selected_png"], root)
    _require(top_size == (levels[0].width, levels[0].height), "selected PNG is not this target's L0")
    strategy = row["mip_strategy"]
    assume_decoded, protected_masks = False, None
    if strategy == "explicit":
        images = row["levels"]
        _require(len(images) == len(levels), "explicit PNG list must cover every mip")
        inputs = []
        for index, (image, level) in enumerate(zip(images, levels, strict=True)):
            _require(_number(image["level"]) == index, "explicit mip indices must be complete and ordered")
            size, rgba = _png(image, root)
            _require(size == (level.width, level.height), "explicit mip PNG dimensions differ")
            inputs.append(rgba)
        _require(inputs[0] == top_rgba, "explicit L0 differs from the current selected PNG")
    elif strategy == "premultiplied-lanczos":
        inputs = [top_rgba] + [_premultiplied_resize(top_rgba, top_size, (level.width, level.height))
                              for level in levels[1:]]
    elif strategy in ("masked-native-lanczos", "native-lanczos", "boxed-lanczos"):
        from rUGP.tools.images.integration_crmt_pixels import derive_localized_levels
        inputs, assume_decoded, protected_masks = derive_localized_levels(
            source_levels=old_levels, top_rgba=top_rgba, top_size=top_size, strategy=strategy,
            mask_png=_file(row["mask"], root, "current edit mask") if "mask" in row else None,
            box=row.get("edit_box"))
    else:
        raise CrmtIntegrationError("unsupported mip strategy")

    checks = []
    for old_level, level, rgba in zip(old_levels, levels, inputs, strict=True):
        _require((old_level.width, old_level.height, old_level.meta) ==
                 (level.width, level.height, level.meta), "mip geometry or channel profile changed")
        # Recompute from the selected files on this run. A historic font proof
        # cannot vouch for today's PNG, even if its path has stayed the same.
        _, _, expected, _ = encode_level(width=level.width, height=level.height, meta=level.meta,
                                         rgba=rgba, assume_decoded_rgba=assume_decoded)
        decoded = decode_level(level)
        _require(decoded.rgba == expected, f"candidate mip {level.index} differs from current PNG encoding")
        if protected_masks is not None:
            import numpy as np
            allowed = np.frombuffer(protected_masks[level.index], dtype=np.uint8).astype(bool)
            before = np.frombuffer(decode_level(old_level).rgba, dtype=np.uint8).reshape(-1, 4)
            after = np.frombuffer(decoded.rgba, dtype=np.uint8).reshape(-1, 4)
            _require(np.array_equal(before[~allowed], after[~allowed]),
                     f"candidate mip {level.index} changes pixels outside the edit region")
        capacity = capacity_for_ranges(level.width, level.height, level.active_row_count, decoded.active_ranges)
        _require(level.decoded_size_hint >= old_level.decoded_size_hint and
                 capacity.accepts(level.decoded_size_hint),
                 f"candidate mip {level.index} native capacity differs")
        checks.append({"level": level.index, "width": level.width, "height": level.height,
                       "rgba_sha256": _sha(decoded.rgba), "native_capacity_checked": True})
        if protected_masks is not None:
            checks[-1]["outside_edit_region_exact"] = True
    report = {"schema": "photon-crmt-integration/1", "id": row["id"], "game": row["game"],
              "object_id": row["object_id"], "branch": row["branch"], "kind": kind,
              "source_global_offset": _number(row["source"]["global_offset"]), "raw_key": key,
              "source_record_sha256": _sha(source), "candidate_record_sha256": _sha(candidate),
              "selected_png_sha256": row["selected_png"]["sha256"].lower(),
              "mip_strategy": strategy, "levels": checks, "links": links, "placement": placement,
              "current_png_all_mips_checked": True, "native_display_verified": False}
    if "mask" in row:
        report["mask_sha256"] = row["mask"]["sha256"].lower()
    if "edit_box" in row:
        report["edit_box"] = list(row["edit_box"])
    if kind == "crmt":
        report["parent_trailer_bytes"] = len(tail)
    return key, candidate, report


def prepare_crmt_targets(rows: Sequence[Mapping[str, Any]], *, root: Path = Path(".")) -> list[tuple[int, bytes, dict[str, Any]]]:
    """Validate a batch and its declared cross-record replacement links."""
    prepared = [prepare_crmt_target(row, root=root) for row in rows]
    by_id: dict[tuple[str, str], list[tuple[Mapping[str, Any], tuple[int, bytes, dict[str, Any]]]]] = {}
    keys = set()
    for row, result in zip(rows, prepared, strict=True):
        identity = (row["game"], row["id"])
        physical = (row["game"], result[0])
        _require(physical not in keys and not any(old[0]["object_id"] == row["object_id"]
                 for old in by_id.get(identity, [])), "duplicate CRmt logical or physical target")
        by_id.setdefault(identity, []).append((row, result))
        keys.add(physical)

    def resolve(game: str, link: Mapping[str, Any]):
        options = by_id.get((game, link["target_id"]), [])
        if link.get("target_object_id"):
            options = [item for item in options if item[0]["object_id"] == link["target_object_id"]]
        _require(len(options) == 1, "linked replacement target_id is absent or ambiguous")
        return options[0]

    for row, result in zip(rows, prepared, strict=True):
        for link in row.get("links", []):
            if not link.get("target_id"):
                # A changed link must never masquerade as inherited bytes.
                _require((row["game"], _number(link["source"]["raw_key"])) not in keys,
                         "linked replacement must declare target_id")
                continue
            _, target_result = resolve(row["game"], link)
            _require(target_result[0] == _number(link["source"]["raw_key"]) and
                     target_result[2]["source_record_sha256"] == link["source"]["sha256"].lower(),
                     "linked replacement target_id belongs to a different source")
            audit_link = next(item for item in result[2]["links"] if item["slot"] == link["slot"])
            audit_link["replacement_record_sha256"] = target_result[2]["candidate_record_sha256"]
            audit_link["target_object_id"] = target_result[2]["object_id"]
        if row["kind"] == "crmti" and row["parent"].get("target_id"):
            target = resolve(row["game"], row["parent"])
            _require(target[0]["kind"] == "crmt", "standalone parent target_id is not CRmt")
            _require(target[1][0] == _number(row["parent"]["source"]["raw_key"]) and
                     target[1][2]["source_record_sha256"] == row["parent"]["source"]["sha256"].lower(),
                     "standalone parent target_id belongs to another source")
            ref = _refs(parse_crmt_metadata(target[1][1])).get(row["parent"]["slot"])
            _require(ref is not None, "candidate parent slot is absent")
            _link_matches(ref, row["source"])
            result[2]["placement"]["parent_candidate_record_sha256"] = target[1][2]["candidate_record_sha256"]
        elif row["kind"] == "crmti":
            _require((row["game"], _number(row["parent"]["source"]["raw_key"])) not in keys,
                     "replaced standalone parent must declare target_id")
    return prepared
