from __future__ import annotations

from collections.abc import Iterable, Mapping
from pathlib import Path
from typing import Any

from PIL import Image, ImageStat


JAPANESE_PRESENCE = {"yes", "no", "uncertain"}
CONTENT_ROLES = {
    "functional_ui",
    "story_information",
    "character_identity",
    "logo_title",
    "embedded_art",
    "hud_tactical",
    "credits_brand",
    "decorative_or_reference",
    "no_text_visual",
    "unknown",
}
LOCALIZATION_DECISIONS = {
    "must_translate",
    "user_review_logo",
    "user_review_context",
    "pass_english",
    "pass_no_target_text",
    "uncertain_review",
}
PRODUCTION_ROUTES = {
    "imagegen_whole_image",
    "template_series",
    "deterministic_small_text",
    "manual_decision_first",
    "no_edit",
}
PAYLOAD_RISKS = {"low", "medium", "high", "unknown"}
CONFIDENCE_LEVELS = {"high", "medium", "low"}

REQUIRED_RECLASS_FIELDS = {
    "asset_id",
    "japanese_presence",
    "recognized_japanese",
    "content_role",
    "localization_decision",
    "visual_family_id",
    "visual_theme",
    "visual_state",
    "production_route",
    "payload_risk",
    "classification_confidence",
    "classification_evidence",
}


def asset_id(item: Mapping[str, Any]) -> str:
    volume = str(item.get("volume_label") or "unknown")
    offset = int(item.get("local_offset") or 0)
    return f"{volume}:0x{offset:08X}"


def decision_for(japanese_presence: str, content_role: str) -> str:
    if japanese_presence == "uncertain" or content_role == "unknown":
        return "uncertain_review"
    if japanese_presence == "yes":
        if content_role in {"functional_ui", "story_information", "character_identity"}:
            return "must_translate"
        if content_role == "logo_title":
            return "user_review_logo"
        return "user_review_context"
    if content_role == "no_text_visual":
        return "pass_no_target_text"
    return "pass_english"


def default_production_route(decision: str, content_role: str, width: int, height: int) -> str:
    if decision.startswith("pass_"):
        return "no_edit"
    if decision in {"user_review_logo", "user_review_context", "uncertain_review"}:
        return "manual_decision_first"
    if content_role == "character_identity":
        return "template_series"
    if content_role == "functional_ui" and height <= 48:
        return "deterministic_small_text"
    return "imagegen_whole_image"


def estimate_payload_risk(item: Mapping[str, Any], decision: str, route: str) -> str:
    if decision.startswith("pass_"):
        return "low"
    width = int(item.get("width") or 0)
    height = int(item.get("height") or 0)
    payload_length = int(item.get("payload_length") or 0)
    pixels = max(1, width * height)
    bytes_per_pixel = payload_length / pixels
    if route == "deterministic_small_text" or height <= 48 or payload_length < 2048:
        return "high"
    if bytes_per_pixel < 0.35:
        return "high"
    if bytes_per_pixel < 0.9:
        return "medium"
    return "low"


def _validated(value: str, allowed: set[str], field: str) -> str:
    if value not in allowed:
        raise ValueError(f"invalid {field}: {value}")
    return value


def merge_annotation(
    item: Mapping[str, Any],
    annotation: Mapping[str, Any] | None,
    old_record: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    row = dict(item)
    explicit = dict(annotation or {})
    japanese_presence = _validated(
        str(explicit.get("japanese_presence") or "uncertain"),
        JAPANESE_PRESENCE,
        "japanese_presence",
    )
    content_role = _validated(
        str(explicit.get("content_role") or "unknown"),
        CONTENT_ROLES,
        "content_role",
    )
    decision = str(explicit.get("localization_decision") or decision_for(japanese_presence, content_role))
    _validated(decision, LOCALIZATION_DECISIONS, "localization_decision")
    width = int(item.get("width") or 0)
    height = int(item.get("height") or 0)
    route = str(explicit.get("production_route") or default_production_route(decision, content_role, width, height))
    _validated(route, PRODUCTION_ROUTES, "production_route")
    risk = str(explicit.get("payload_risk") or estimate_payload_risk(item, decision, route))
    _validated(risk, PAYLOAD_RISKS, "payload_risk")
    confidence = str(explicit.get("classification_confidence") or ("low" if not annotation else "medium"))
    _validated(confidence, CONFIDENCE_LEVELS, "classification_confidence")

    row.update(
        {
            "asset_id": asset_id(item),
            "japanese_presence": japanese_presence,
            "recognized_japanese": str(explicit.get("recognized_japanese") or ""),
            "content_role": content_role,
            "localization_decision": decision,
            "visual_family_id": str(explicit.get("visual_family_id") or asset_id(item)),
            "visual_theme": str(explicit.get("visual_theme") or "unknown"),
            "visual_state": str(explicit.get("visual_state") or "unknown"),
            "production_route": route,
            "payload_risk": risk,
            "classification_confidence": confidence,
            "classification_evidence": str(
                explicit.get("classification_evidence")
                or ("explicit visual annotation" if annotation else "requires visual review; no bucket-wide default applied")
            ),
        }
    )
    if old_record:
        row["old_ui_category"] = old_record.get("ui_category")
        row["old_classification_action"] = old_record.get("classification_action")
        row["old_classification_reason"] = old_record.get("classification_reason")
    return row


def validate_records(records: Iterable[Mapping[str, Any]], expected_count: int) -> None:
    materialized = list(records)
    if len(materialized) != expected_count:
        raise ValueError(f"record count mismatch: expected {expected_count}, got {len(materialized)}")
    seen: set[str] = set()
    for row in materialized:
        missing = sorted(REQUIRED_RECLASS_FIELDS - row.keys())
        if missing:
            raise ValueError(f"missing required fields for {row.get('asset_id')}: {', '.join(missing)}")
        current_id = str(row["asset_id"])
        if current_id in seen:
            raise ValueError(f"duplicate asset_id: {current_id}")
        seen.add(current_id)
        _validated(str(row["japanese_presence"]), JAPANESE_PRESENCE, "japanese_presence")
        _validated(str(row["content_role"]), CONTENT_ROLES, "content_role")
        _validated(str(row["localization_decision"]), LOCALIZATION_DECISIONS, "localization_decision")
        _validated(str(row["production_route"]), PRODUCTION_ROUTES, "production_route")
        _validated(str(row["payload_risk"]), PAYLOAD_RISKS, "payload_risk")


def old_pass_recovered(records: Iterable[Mapping[str, Any]]) -> list[dict[str, Any]]:
    return [
        dict(row)
        for row in records
        if row.get("old_classification_action") == "pass"
        and row.get("localization_decision")
        in {"must_translate", "user_review_logo", "user_review_context", "uncertain_review"}
    ]


def image_fingerprint(path: Path) -> dict[str, Any]:
    with Image.open(path) as opened:
        rgba = opened.convert("RGBA")
    alpha = rgba.getchannel("A")
    alpha_bbox = alpha.getbbox() or (0, 0, 0, 0)
    alpha_stat = ImageStat.Stat(alpha.resize((16, 16), Image.Resampling.BILINEAR))
    alpha_coverage = float(alpha_stat.mean[0]) / 255.0
    tiny = rgba.resize((16, 16), Image.Resampling.BILINEAR)
    rgb_stat = ImageStat.Stat(tiny.convert("RGB"))
    average_rgb = tuple(int(round(value)) for value in rgb_stat.mean)
    gray = rgba.convert("L").resize((9, 8), Image.Resampling.LANCZOS)
    pixels = list(gray.get_flattened_data())
    difference_hash = 0
    bit = 0
    for y in range(8):
        row_start = y * 9
        for x in range(8):
            if pixels[row_start + x] > pixels[row_start + x + 1]:
                difference_hash |= 1 << bit
            bit += 1
    return {
        "difference_hash": difference_hash,
        "average_rgb": average_rgb,
        "alpha_bbox": alpha_bbox,
        "alpha_coverage": alpha_coverage,
    }


def _hamming_distance(first: int, second: int) -> int:
    return (first ^ second).bit_count()


def _bbox_distance(first: tuple[int, ...], second: tuple[int, ...]) -> int:
    return max(abs(a - b) for a, b in zip(first, second, strict=True))


def _rgb_distance(first: tuple[int, ...], second: tuple[int, ...]) -> float:
    return sum((a - b) ** 2 for a, b in zip(first, second, strict=True)) ** 0.5


def _fingerprints_match(first: Mapping[str, Any], second: Mapping[str, Any]) -> bool:
    return (
        _hamming_distance(int(first["difference_hash"]), int(second["difference_hash"])) <= 7
        and _rgb_distance(tuple(first["average_rgb"]), tuple(second["average_rgb"])) <= 72.0
        and _bbox_distance(tuple(first["alpha_bbox"]), tuple(second["alpha_bbox"])) <= 4
        and abs(float(first["alpha_coverage"]) - float(second["alpha_coverage"])) <= 0.09
    )


def assign_visual_families(
    records: Iterable[Mapping[str, Any]],
    root: Path,
    max_offset_gap: int = 0x00400000,
) -> list[dict[str, Any]]:
    rows = [dict(row) for row in records]
    parents = list(range(len(rows)))
    fingerprints: list[dict[str, Any] | None] = []
    for row in rows:
        raw_path = row.get("thumbnail_path") or row.get("export_path")
        path = root / Path(str(raw_path)) if raw_path else None
        if path and path.exists():
            fingerprints.append(image_fingerprint(path))
        else:
            fingerprints.append(None)

    def find(index: int) -> int:
        while parents[index] != index:
            parents[index] = parents[parents[index]]
            index = parents[index]
        return index

    def union(first: int, second: int) -> None:
        first_root = find(first)
        second_root = find(second)
        if first_root != second_root:
            parents[second_root] = first_root

    groups: dict[tuple[str, int, int, str], list[int]] = {}
    for index, row in enumerate(rows):
        key = (
            str(row.get("volume_label") or ""),
            int(row.get("width") or 0),
            int(row.get("height") or 0),
            str(row.get("class") or ""),
        )
        candidates = groups.setdefault(key, [])
        current_offset = int(row.get("local_offset") or 0)
        for other_index in reversed(candidates[-16:]):
            other_offset = int(rows[other_index].get("local_offset") or 0)
            if abs(current_offset - other_offset) > max_offset_gap:
                continue
            first_fp = fingerprints[index]
            second_fp = fingerprints[other_index]
            if first_fp is not None and second_fp is not None and _fingerprints_match(first_fp, second_fp):
                union(other_index, index)
                break
        candidates.append(index)

    members: dict[int, list[int]] = {}
    for index in range(len(rows)):
        members.setdefault(find(index), []).append(index)
    for indices in members.values():
        representative = min(indices, key=lambda item_index: (str(rows[item_index].get("volume_label") or ""), int(rows[item_index].get("local_offset") or 0)))
        family_id = f"family:{rows[representative]['asset_id']}"
        for index in indices:
            rows[index]["visual_family_id"] = family_id
            rows[index]["visual_family_size"] = len(indices)
            if len(indices) > 1:
                rows[index]["family_evidence"] = "same volume/class/dimensions; nearby offset; matching perceptual hash, alpha bounds, and dominant color"
            else:
                rows[index]["family_evidence"] = "singleton; no conservative family match"
    return rows
