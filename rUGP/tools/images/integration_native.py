"""Authenticate exact native Cr6Ti/CRip007/CRip008 image replacements."""
from __future__ import annotations

from io import BytesIO
import json
from pathlib import Path

from PIL import Image

from rUGP.formats.rio.crypto import encode_extent_offset
from rUGP.tools.images.decode_record import decode_record, read_exact_extent
from rUGP.tools.images.integrate_bundle import digest, locked_file


CODECS = {"Cr6Ti": "cr6ti", "CRip007": "crip007", "CRip008": "crip008"}


def prepare_native_image(row: dict, *, root: Path = Path(".")) -> tuple[int, bytes, dict]:
    source, codec = row["source"], row["codec"]
    if codec not in CODECS or row["game"] not in ("pf", "pm"):
        raise ValueError("unsupported native image game/codec")
    offset = source.get("archive_offset", source["offset"])
    if (any(type(source[k]) is not int or source[k] < 0 for k in ("offset", "volume_base", "global_offset", "raw_key"))
            or type(offset) is not int or offset < 0
            or source["global_offset"] != source["volume_base"] + offset or source["global_offset"] % 4):
        raise ValueError("native image archive coordinates differ")
    key = encode_extent_offset(source["global_offset"], 4)
    if key != source["raw_key"] or not row.get("branch") or not source.get("archive"):
        raise ValueError("native image physical key/branch is missing or changed")
    old = read_exact_extent(root / source["path"], source["offset"], source["extent"])
    if digest(old) != source["sha256"].lower():
        raise ValueError("native image source record changed")
    candidate = locked_file(row["candidate"], root)
    selected = locked_file(row["selected_png"], root)
    with Image.open(BytesIO(selected)) as image:
        if image.format != "PNG":
            raise ValueError("native image adoption must be a PNG")
        size, rgba = image.size, image.convert("RGBA").tobytes()
    ow, oh, _, original_header = decode_record(old, CODECS[codec])
    width, height, decoded, header = decode_record(candidate, CODECS[codec])
    if size != (ow, oh) or size != (width, height) or list(size) != row["selected_png"]["size"]:
        raise ValueError("native image dimensions changed; a new geometry integration is required")
    if row.get("pixel_policy") != "exact" or decoded != rgba:
        raise ValueError("native image is not pixel-exact to the current adopted PNG")
    if codec == "Cr6Ti":
        immutable = [(0, 32), (36, 44)]
    elif codec == "CRip008":
        # Channel precision may increase for an exact 8-bit adoption. Preserve
        # class, flags, dimensions, placement and every other serialized field.
        immutable = [(0, 0x17), (0x1A, 0x1D), (0x21, 0x29)]
    else:
        # The existing lossless CRip007 writer changes coding precision and
        # payload length. All other source metadata must remain exact.
        mutable = {0x1A, 0x1B, 0x1C, 0x20, 0x21, 0x22, 0x23}
        immutable = [(i, i+1) for i in range(0x28) if i not in mutable]
    if any(old[a:b] != candidate[a:b] for a, b in immutable):
        raise ValueError("native image source metadata/placement changed")
    if not row.get("binding_evidence") or not row.get("language"):
        raise ValueError("native image requires explicit source/language binding evidence")
    if row["language"].get("mode") not in ("translation", "japanese", "shared"):
        raise ValueError("native image language admission is unresolved or unsupported")
    evidence = json.loads(locked_file(row["binding_evidence"], root))
    expected = dict(schema="photon-native-image-binding/v1", evidence_scope="current-input-contract",
                    id=row["id"], game=row["game"], codec=codec, branch=row["branch"],
                    source_global_offset=source["global_offset"], raw_key=key,
                    source_record_sha256=digest(old), candidate_record_sha256=digest(candidate),
                    selected_png_sha256=digest(selected), language=row["language"])
    if evidence != expected:
        raise ValueError("native image binding evidence differs from current source/adoption/language")
    return key, candidate, dict(id=row["id"], game=row["game"], kind=codec,
        raw_key=key, source_record_sha256=digest(old), candidate_record_sha256=digest(candidate),
        selected_png_sha256=digest(selected), size=list(size), branch=row["branch"],
        source_metadata_preserved=True, selected_pixels_exact=True, native_display_verified=False)


def prepare_native_images(rows: list[dict], *, root: Path = Path(".")) -> list[tuple[int, bytes, dict]]:
    prepared = [prepare_native_image(row, root=root) for row in rows]
    keys = [(r[2]["game"], r[0]) for r in prepared]
    if len(set(keys)) != len(keys):
        raise ValueError("duplicate native image physical key")
    return prepared
