from __future__ import annotations

import argparse
import json
import os
import sys
from collections import Counter, defaultdict
from pathlib import Path
from typing import Any, Mapping

REPO_ROOT = Path(__file__).resolve().parents[3]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from rUGP.tools.images.pf_ui_reclass_core import (
    asset_id,
    assign_visual_families,
    merge_annotation,
    old_pass_recovered,
    validate_records,
)
from rUGP.tools.images.pf_ui_reclass_render import render_review_asset, write_contact_sheets, write_html




LEGACY_SEEDS: dict[str, tuple[str, str]] = {
    "needs_translation_ui_text": ("yes", "functional_ui"),
    "needs_translation_story_cards": ("yes", "story_information"),
    "needs_translation_intertitle_date": ("yes", "story_information"),
    "review_character_name_cards": ("yes", "character_identity"),
    "review_title_logo_banners": ("yes", "logo_title"),
    "review_japanese_in_art": ("yes", "embedded_art"),
    "review_hud_tactical_text": ("yes", "hud_tactical"),
    "review_credits_brand": ("yes", "credits_brand"),
}


def _read_json(path: Path, default: Any) -> Any:
    if not path.exists():
        return default
    return json.loads(path.read_text(encoding="utf-8"))


def _write_json(path: Path, value: Any) -> None:
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding="utf-8")


def _old_map(records: list[Mapping[str, Any]]) -> dict[str, Mapping[str, Any]]:
    return {asset_id(row): row for row in records}


def expand_review_annotations(
    manifest: list[Mapping[str, Any]],
    review: Mapping[str, Any],
    old_by_id: Mapping[str, Mapping[str, Any]] | None = None,
) -> dict[str, dict[str, Any]]:
    if "pages" not in review and "assets" not in review:
        return {str(key): dict(value) for key, value in review.items()}
    page_size = int(review.get("page_size") or 24)
    confirm_legacy_candidates = bool(review.get("confirm_legacy_candidates"))
    expanded: dict[str, dict[str, Any]] = {}
    for page_key, page in dict(review.get("pages") or {}).items():
        page_number = int(str(page_key).replace("sheet_", ""))
        start = (page_number - 1) * page_size
        default = dict(page.get("default") or {})
        overrides = dict(page.get("overrides") or {})
        roles_by_dimensions = dict(page.get("roles_by_dimensions") or {})
        required_old_action = page.get("apply_to_old_action")
        for item in manifest[start : start + page_size]:
            current_id = asset_id(item)
            old = (old_by_id or {}).get(current_id) or {}
            old_action = old.get("classification_action")
            if required_old_action and current_id not in overrides:
                if old_action != required_old_action:
                    if not (confirm_legacy_candidates and old_action):
                        continue
                    annotation = {
                        "classification_confidence": "high",
                        "classification_evidence": (
                            f"5.6-sol visual review sheet {page_number:04d}: "
                            "existing Japanese candidate visually confirmed"
                        ),
                    }
                else:
                    annotation = dict(default)
            else:
                annotation = dict(default)
            dimension_key = f"{int(item.get('width') or 0)}x{int(item.get('height') or 0)}"
            if "content_role" in annotation and dimension_key in roles_by_dimensions:
                annotation["content_role"] = roles_by_dimensions[dimension_key]
            annotation.update(dict(overrides.get(current_id) or {}))
            if annotation:
                expanded[current_id] = annotation
    for current_id, annotation in dict(review.get("assets") or {}).items():
        merged = dict(expanded.get(str(current_id)) or {})
        merged.update(dict(annotation))
        expanded[str(current_id)] = merged
    return expanded


def _legacy_seed(old: Mapping[str, Any] | None) -> dict[str, Any] | None:
    if not old or old.get("classification_action") == "pass":
        return None
    category = str(old.get("ui_category") or "")
    values = LEGACY_SEEDS.get(category)
    if not values:
        return None
    japanese_presence, content_role = values
    return {
        "japanese_presence": japanese_presence,
        "content_role": content_role,
        "classification_confidence": "low",
        "classification_evidence": f"legacy candidate seed from {category}; requires 20260710 visual revalidation",
    }


def _relative_path(path: Path, base: Path) -> str:
    return Path(os.path.relpath(path, base)).as_posix()


def _queue(records: list[dict[str, Any]], decision: str) -> list[dict[str, Any]]:
    return [row for row in records if row["localization_decision"] == decision]


def _stats(records: list[dict[str, Any]], unknowns: list[dict[str, Any]]) -> dict[str, Any]:
    return {
        "decoded_images": len(records),
        "unique_asset_ids": len({row["asset_id"] for row in records}),
        "unknown_candidates_appendix": len(unknowns),
        "by_decision": dict(Counter(row["localization_decision"] for row in records)),
        "by_japanese_presence": dict(Counter(row["japanese_presence"] for row in records)),
        "by_content_role": dict(Counter(row["content_role"] for row in records)),
        "by_production_route": dict(Counter(row["production_route"] for row in records)),
        "by_payload_risk": dict(Counter(row["payload_risk"] for row in records)),
        "by_bucket": dict(Counter(str(row.get("bucket") or "unknown") for row in records)),
        "by_volume": dict(Counter(str(row.get("volume_label") or "unknown") for row in records)),
        "by_class": dict(Counter(str(row.get("class") or "unknown") for row in records)),
    }


def _family_rows(records: list[dict[str, Any]]) -> list[dict[str, Any]]:
    groups: dict[str, list[dict[str, Any]]] = defaultdict(list)
    for row in records:
        groups[row["visual_family_id"]].append(row)
    return [
        {
            "visual_family_id": family_id,
            "count": len(items),
            "members": [item["asset_id"] for item in items],
            "dimensions": sorted({f"{item.get('width')}x{item.get('height')}" for item in items}),
            "evidence": items[0].get("family_evidence"),
        }
        for family_id, items in sorted(groups.items())
    ]


def _production_rows(records: list[dict[str, Any]]) -> list[dict[str, Any]]:
    return [
        {
            "asset_id": row["asset_id"],
            "localization_decision": row["localization_decision"],
            "production_route": row["production_route"],
            "payload_risk": row["payload_risk"],
            "payload_length": row.get("payload_length"),
            "class": row.get("class"),
            "kind": row.get("kind"),
            "depth": row.get("depth"),
            "flags": row.get("flags"),
        }
        for row in records
        if not row["localization_decision"].startswith("pass_")
    ]


def _write_report(out_dir: Path, stats: Mapping[str, Any], recovered_count: int, unknown_count: int) -> None:
    lines = [
        "# PF UI image reclassification 20260710",
        "",
        "This run reads only the existing decoded manifest and PNG exports. It does not read or write PF live game files.",
        "",
        "## Conservation",
        "",
        f"- decoded images: {stats['decoded_images']}",
        f"- unique asset IDs: {stats['unique_asset_ids']}",
        f"- unknown/signature-scan appendix: {unknown_count}",
        f"- recovered from old pass into translation/review: {recovered_count}",
        "",
        "## Decisions",
        "",
    ]
    for name, count in sorted(stats["by_decision"].items()):
        lines.append(f"- `{name}`: {count}")
    uncertain_count = int(stats["by_decision"].get("uncertain_review", 0))
    if uncertain_count == 0:
        review_lines = [
            "- No decoded image remains in `uncertain_review`; every decoded asset has an explicit Japanese-presence and content-role decision.",
            "- The completed visual pass rechecked old pass records and visually confirmed preserved Japanese candidates.",
        ]
    else:
        review_lines = [
            "- `legacy candidate seed` records preserve known Japanese candidates but remain low confidence until the visual pass.",
            "- Old pass records are not inherited as pass. Until explicitly reviewed, they remain `uncertain_review` and visible in HTML.",
        ]
    lines.extend(
        [
            "",
            "## Interpretation",
            "",
            *review_lines,
            "- Japanese logos are separated into `user_review_logo` instead of being forced into the translation queue.",
            "- Payload risk is planning metadata. A resource becomes writable only after encode-budget and native roundtrip checks.",
        ]
    )
    (out_dir / "classification_report.md").write_text("\n".join(lines), encoding="utf-8")


def _write_production_method_report(out_dir: Path, stats: Mapping[str, Any]) -> None:
    route_counts = stats.get("by_production_route", {})
    lines = [
        "# PF UI localization production method 20260710",
        "",
        "This is the production gate for the classified PF image set. It does not authorize a live-file write.",
        "",
        "## Raw approval gate",
        "",
        "- Resolve Japanese text and official terminology before image generation.",
        "- For image-gen routes, approve the complete raw generated image before resizing, alpha work, payload fitting, or encoding.",
        "- The raw must preserve the source canvas, button silhouette, proportions, background pattern, fill, outlines, shadows, and state/theme identity.",
        "- Never combine only part of an image-gen result with the original image as a production shortcut.",
        "",
        "## Route allocation",
        "",
        f"- `imagegen_whole_image`: {int(route_counts.get('imagegen_whole_image', 0))} assets. Full buttons, panels, story information, and other complete compositions.",
        f"- `template_series`: {int(route_counts.get('template_series', 0))} assets. Character/name-card families that require one approved family geometry and consistent variants.",
        f"- `deterministic_small_text`: {int(route_counts.get('deterministic_small_text', 0))} assets. Deferred small labels rendered from a family-specific approved font/fill/outline/shadow recipe.",
        f"- `manual_decision_first`: {int(route_counts.get('manual_decision_first', 0))} assets. Logos, credits, embedded art, and tactical/context items requiring a user decision before production.",
        f"- `no_edit`: {int(route_counts.get('no_edit', 0))} English-only or no-target-text assets.",
        "",
        "## Geometry and alpha",
        "",
        "- Restore the exact source canvas dimensions.",
        "- Use isotropic scaling only; never stretch width and height independently.",
        "- Fit the newly generated Chinese subject from its own detected bounds, not the old Japanese glyph bounds.",
        "- Reuse source alpha only when it describes a stable frame or panel. Do not clip wider Chinese glyphs with the Japanese alpha silhouette.",
        "- When image-gen returns a black background, key only verified background-connected black pixels and preserve dark pixels inside the artwork.",
        "",
        "## Payload candidate ladder",
        "",
        "1. Keep the approved raw-at-source-size image as the visual reference.",
        "2. Try structurally conservative candidates first: palette reuse and color-neighbor remapping with alpha held stable.",
        "3. Search balanced pixel-and-color candidates, including the proven `kmeans_rgb_24`, `kmeans_lab_24`, `kmeans_rgb_20`, and `palette_fastoct_64_neighbor12` families.",
        "4. Rank candidates by whole-image error with extra penalties for glyph edges, gradients, button patterns, and alpha boundaries. Byte size alone cannot select a winner.",
        "5. If no acceptable candidate fits the original budget, mark that asset blocked for individual treatment; do not silently accept visible damage.",
        "",
        "## Encode and release gate",
        "",
        "- Encode to the original Cr6Ti/CRip008 resource shape and require payload length to fit the original slot unless a separately verified relocation format exists.",
        "- Immediately run a native roundtrip decode and compare dimensions, alpha, text legibility, color, gradients, and patterns against the approved target.",
        "- Package only approved roundtrips in one repository overlay/differential patch set.",
        "- Before any live test: game stopped, full-file backup present, restore command recorded, and one explicit apply command used.",
    ]
    (out_dir / "production_method_report.md").write_text("\n".join(lines), encoding="utf-8")


def run_reclassification(
    *,
    root: Path,
    decode_dir: Path,
    old_classification: Path,
    annotations_path: Path | None,
    out_dir: Path,
) -> dict[str, Any]:
    manifest = list(_read_json(decode_dir / "manifest.json", []))
    unknowns = list(_read_json(decode_dir / "unknown_candidates.json", []))
    old_records = list(_read_json(old_classification, []))
    old_by_id = _old_map(old_records)
    annotation_source = dict(_read_json(annotations_path, {})) if annotations_path else {}
    annotations = expand_review_annotations(manifest, annotation_source, old_by_id)
    out_dir.mkdir(parents=True, exist_ok=True)
    review_dir = out_dir / "review_assets"
    review_dir.mkdir(parents=True, exist_ok=True)

    records: list[dict[str, Any]] = []
    for item in manifest:
        current_id = asset_id(item)
        old = old_by_id.get(current_id)
        legacy = _legacy_seed(old)
        review_annotation = annotations.get(current_id)
        annotation = dict(legacy or {})
        annotation.update(dict(review_annotation or {}))
        if not annotation:
            annotation = None
        row = merge_annotation(item, annotation, old)
        records.append(row)

    records = assign_visual_families(records, root)
    records.sort(key=lambda row: (str(row.get("volume_label") or ""), int(row.get("local_offset") or 0)))
    validate_records(records, expected_count=len(manifest))

    for row in records:
        preview_raw = row.get("thumbnail_path") or row.get("export_path")
        preview_path = root / Path(str(preview_raw)) if preview_raw else None
        if preview_path and preview_path.exists():
            row["review_assets"] = render_review_asset(preview_path, review_dir, row["asset_id"])
        else:
            row["review_assets"] = {}
        original_raw = row.get("export_path")
        if original_raw:
            row["original_href"] = _relative_path(root / Path(str(original_raw)), out_dir)

    stats = _stats(records, unknowns)
    recovered = old_pass_recovered(records)
    sheets = write_contact_sheets(records, out_dir)
    stats["contact_sheet_count"] = len(sheets)
    stats["old_pass_recovered"] = len(recovered)

    outputs = {
        "classification_manifest_v2.json": records,
        "must_translate.json": _queue(records, "must_translate"),
        "user_review_logo.json": _queue(records, "user_review_logo"),
        "user_review_context.json": _queue(records, "user_review_context"),
        "uncertain_review.json": _queue(records, "uncertain_review"),
        "pass_audit.json": [row for row in records if row["localization_decision"].startswith("pass_")],
        "old_pass_recovered.json": recovered,
        "visual_families.json": _family_rows(records),
        "production_routes.json": _production_rows(records),
        "classification_statistics_v2.json": stats,
        "unknown_candidates_appendix.json": unknowns,
    }
    for name, value in outputs.items():
        _write_json(out_dir / name, value)
    _write_json(out_dir / "visual_annotations.json", annotations)
    _write_json(out_dir / "contact_sheet_index.json", sheets)
    _write_report(out_dir, stats, len(recovered), len(unknowns))
    _write_production_method_report(out_dir, stats)
    write_html(records, out_dir, stats)
    return stats


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--decode-dir", type=Path, required=True)
    parser.add_argument("--old-classification", type=Path, required=True)
    parser.add_argument("--annotations", type=Path)
    parser.add_argument("--out-dir", type=Path, required=True)
    args = parser.parse_args()
    root = Path.cwd()
    stats = run_reclassification(
        root=root,
        decode_dir=args.decode_dir,
        old_classification=args.old_classification,
        annotations_path=args.annotations,
        out_dir=args.out_dir,
    )
    print(json.dumps(stats, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
