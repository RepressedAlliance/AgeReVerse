"""Merge already authenticated native records without cross-format overwrites."""
from __future__ import annotations

from pathlib import Path

from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tools.images.integrate_bundle import digest, locked_file


OVERLAYS = {"pm": "photonmelodies11.rio.ruo1", "pf": "photonflowers11.rio.ruo1"}


def read_baseline(spec: dict, root: Path) -> tuple[bytes, dict]:
    data = locked_file(spec, root)
    end, redirects = read_footer(root / spec["path"], 4)
    keys = [r.source_raw_offset for r in redirects]
    if len(set(keys)) != len(keys):
        raise ValueError("baseline RUO has duplicate physical keys")
    records = {}
    for redirect in redirects:
        start = decode_extent_offset(redirect.ruo_raw_offset, 4)
        size = decode_extent_size(redirect.replacement_raw_size)
        records[redirect.source_raw_offset] = dict(redirect=redirect, record=data[start:start+size])
    return data, dict(data_end=end, records=records)


def validate_merge(baseline: dict, rows: list[dict], root: Path) -> dict:
    if baseline["game"] not in OVERLAYS or baseline["target"] != OVERLAYS[baseline["game"]]:
        raise ValueError("overlay is outside the declared game loader contract")
    data, snapshot = read_baseline(baseline, root)
    used = set()
    for row in rows:
        key = row["raw_key"]
        if type(key) is not int or not 0 <= key <= 0xFFFFFFFF or key in used:
            raise ValueError("duplicate/conflicting native resource key across resource families")
        used.add(key)
        if row["game"] != baseline["game"] or row["target"] != baseline["target"]:
            raise ValueError("native replacement belongs to a different game/overlay")
        if not isinstance(row["record"], bytes) or not row["record"]:
            raise ValueError("native replacement must be a complete nonempty record")
        previous = row["expected_previous"]
        old = snapshot["records"].get(key)
        if type(previous.get("exists")) is not bool or bool(old) != previous["exists"]:
            raise ValueError("native resource baseline presence changed")
        if old and digest(old["record"]) != previous.get("record_sha256", "").lower():
            raise ValueError("native resource baseline record changed")
    return dict(data=data, snapshot=snapshot)


def merge_records(baseline: dict, rows: list[dict], root: Path, output: Path) -> dict:
    if output.exists():
        raise ValueError("native overlay output must be new")
    prepared = validate_merge(baseline, rows, root)
    if not rows:
        raise ValueError("an empty update must explicitly inherit the baseline instead")
    report = build_ruo(output, 4, [(r["raw_key"], r["record"]) for r in rows], base_ruo=root / baseline["path"])
    if report["base_ruo_sha256"].lower() != baseline["sha256"].lower():
        raise ValueError("native overlay baseline changed while the writer read it")
    locked_file(baseline, root)
    # Check every inherited entry and byte prefix, not only the changed records.
    final = output.read_bytes()
    _, actual = read_footer(output, 4)
    actual = {r.source_raw_offset: r for r in actual}
    changed = {r["raw_key"]: r for r in rows}
    old = prepared["snapshot"]["records"]
    if set(actual) != set(old) | set(changed):
        raise ValueError("merged overlay lost or introduced an undeclared redirect")
    end = prepared["snapshot"]["data_end"]
    if final[:end] != prepared["data"][:end]:
        raise ValueError("inherited native data prefix changed")
    for key, redirect in actual.items():
        start, size = decode_extent_offset(redirect.ruo_raw_offset, 4), decode_extent_size(redirect.replacement_raw_size)
        expected = changed[key]["record"] if key in changed else old[key]["record"]
        if final[start:start+size] != expected or (key not in changed and redirect != old[key]["redirect"]):
            raise ValueError("native overlay record/readback differs")
    report.update(game=baseline["game"], target=baseline["target"],
                  final_sha256=digest(final), changed_records=len(rows),
                  all_inherited_redirects_and_records_exact=True, inherited_data_prefix_exact=True,
                  native_display_verified=False)
    return report
