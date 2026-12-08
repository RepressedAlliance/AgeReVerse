from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from rUGP.tools.images import pf_ui_reclass_core as core
from rUGP.tools.images import pf_ui_reclass_render as render
from rUGP.tools.images import pf_ui_reclassification as workflow


def sample_item(
    *,
    volume_label: str = "rio000",
    offset: int = 0x12345678,
    bucket: str = "buttons_labels",
    width: int = 340,
    height: int = 128,
) -> dict:
    return {
        "ok": True,
        "volume_label": volume_label,
        "local_offset": offset,
        "local_offset_hex": f"0x{offset:08X}",
        "class": "Cr6Ti",
        "bucket": bucket,
        "width": width,
        "height": height,
        "payload_length": 12345,
        "kind": 3,
        "depth": 3,
        "flags": 7,
        "export_path": "sample.png",
    }


class PfUiReclassificationCoreTests(unittest.TestCase):
    def test_asset_id_uses_volume_and_eight_digit_offset(self) -> None:
        self.assertEqual(core.asset_id(sample_item()), "rio000:0x12345678")

    def test_fullscreen_without_annotation_is_uncertain_not_pass(self) -> None:
        row = core.merge_annotation(sample_item(bucket="fullscreen_large"), None)

        self.assertEqual(row["japanese_presence"], "uncertain")
        self.assertEqual(row["localization_decision"], "uncertain_review")
        self.assertEqual(row["production_route"], "manual_decision_first")
        self.assertIn("requires visual review", row["classification_evidence"])

    def test_functional_japanese_is_must_translate(self) -> None:
        row = core.merge_annotation(
            sample_item(),
            {
                "japanese_presence": "yes",
                "content_role": "functional_ui",
                "recognized_japanese": "セーブ",
            },
        )

        self.assertEqual(row["localization_decision"], "must_translate")
        self.assertEqual(row["production_route"], "imagegen_whole_image")

    def test_japanese_logo_is_user_review_logo(self) -> None:
        row = core.merge_annotation(
            sample_item(),
            {"japanese_presence": "yes", "content_role": "logo_title"},
        )

        self.assertEqual(row["localization_decision"], "user_review_logo")
        self.assertEqual(row["production_route"], "manual_decision_first")

    def test_small_transparent_text_can_select_deterministic_route(self) -> None:
        row = core.merge_annotation(
            sample_item(width=224, height=24),
            {
                "japanese_presence": "yes",
                "content_role": "functional_ui",
                "production_route": "deterministic_small_text",
            },
        )

        self.assertEqual(row["production_route"], "deterministic_small_text")
        self.assertEqual(row["payload_risk"], "high")

    def test_validate_records_rejects_duplicate_ids(self) -> None:
        first = core.merge_annotation(sample_item(), None)
        second = core.merge_annotation(sample_item(), None)

        with self.assertRaisesRegex(ValueError, "duplicate asset_id"):
            core.validate_records([first, second], expected_count=2)

    def test_matching_nearby_images_share_visual_family(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            first_path = root / "first.png"
            second_path = root / "second.png"
            third_path = root / "third.png"
            Image.new("RGBA", (32, 16), (220, 40, 120, 255)).save(first_path)
            Image.new("RGBA", (32, 16), (220, 40, 120, 255)).save(second_path)
            third = Image.new("RGBA", (32, 16), (10, 10, 10, 255))
            for x in range(0, 32, 2):
                for y in range(16):
                    third.putpixel((x, y), (250, 250, 250, 255))
            third.save(third_path)
            rows = []
            for offset, path in ((0x1000, first_path), (0x1080, second_path), (0x1100, third_path)):
                item = sample_item(offset=offset, width=32, height=16)
                item["export_path"] = path.name
                rows.append(core.merge_annotation(item, None))

            grouped = core.assign_visual_families(rows, root)

            self.assertEqual(grouped[0]["visual_family_id"], grouped[1]["visual_family_id"])
            self.assertNotEqual(grouped[0]["visual_family_id"], grouped[2]["visual_family_id"])

    def test_old_pass_recovery_lists_new_japanese_decision(self) -> None:
        row = core.merge_annotation(
            sample_item(),
            {"japanese_presence": "yes", "content_role": "story_information"},
            {"classification_action": "pass", "ui_category": "pass_english_or_visual"},
        )

        recovered = core.old_pass_recovered([row])

        self.assertEqual([item["asset_id"] for item in recovered], [row["asset_id"]])


class PfUiReclassificationRenderTests(unittest.TestCase):
    def test_transparent_small_asset_gets_three_backgrounds_and_nearest_zoom(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            source = root / "source.png"
            image = Image.new("RGBA", (24, 12), (0, 0, 0, 0))
            for y in range(3, 9):
                for x in range(4, 20):
                    image.putpixel((x, y), (255, 64, 160, 255))
            image.save(source)

            review = render.render_review_asset(source, root / "review", "rio000:0x12345678")

            self.assertEqual(set(review), {"checker", "light", "dark", "zoom"})
            for value in review.values():
                self.assertTrue((root / "review" / value).exists())
            with Image.open(root / "review" / review["zoom"]) as zoomed:
                self.assertGreaterEqual(zoomed.width, source.stat().st_size // source.stat().st_size * 96)
                self.assertEqual(zoomed.width % 24, 0)

    def test_html_contains_required_filters_and_offset_search_data(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            out_dir = Path(temp_dir)
            row = core.merge_annotation(
                sample_item(),
                {"japanese_presence": "yes", "content_role": "functional_ui"},
            )
            row["review_assets"] = {
                "checker": "review_assets/a_checker.png",
                "light": "review_assets/a_light.png",
                "dark": "review_assets/a_dark.png",
                "zoom": "review_assets/a_zoom.png",
            }

            render.write_html([row], out_dir, {"decoded_images": 1})

            index = (out_dir / "index.html").read_text(encoding="utf-8")
            all_images = (out_dir / "all_images.html").read_text(encoding="utf-8")
            for field in ("localization_decision", "content_role", "visual_family_id", "production_route", "payload_risk"):
                self.assertIn(field, index)
            self.assertIn("0x12345678", index)
            self.assertIn("data-asset-id=", all_images)


class PfUiReclassificationWorkflowTests(unittest.TestCase):
    def test_page_review_defaults_expand_with_asset_overrides(self) -> None:
        manifest = [sample_item(offset=0x1000), sample_item(offset=0x2000), sample_item(offset=0x3000)]
        review = {
            "page_size": 2,
            "pages": {
                "0001": {
                    "default": {
                        "japanese_presence": "no",
                        "content_role": "story_information",
                        "classification_evidence": "visual review sheet 0001",
                    },
                    "overrides": {
                        "rio000:0x00002000": {
                            "japanese_presence": "yes",
                            "content_role": "hud_tactical",
                        }
                    },
                }
            },
            "assets": {
                "rio000:0x00003000": {
                    "japanese_presence": "no",
                    "content_role": "no_text_visual",
                }
            },
        }

        expanded = workflow.expand_review_annotations(manifest, review)

        self.assertEqual(expanded["rio000:0x00001000"]["content_role"], "story_information")
        self.assertEqual(expanded["rio000:0x00002000"]["japanese_presence"], "yes")
        self.assertEqual(expanded["rio000:0x00002000"]["classification_evidence"], "visual review sheet 0001")
        self.assertEqual(expanded["rio000:0x00003000"]["content_role"], "no_text_visual")

    def test_page_review_can_apply_default_only_to_old_pass_items(self) -> None:
        manifest = [sample_item(offset=0x1000), sample_item(offset=0x2000)]
        old = {
            "rio000:0x00001000": {"classification_action": "pass"},
            "rio000:0x00002000": {"classification_action": "translate"},
        }
        review = {
            "page_size": 24,
            "pages": {
                "0001": {
                    "apply_to_old_action": "pass",
                    "default": {"japanese_presence": "no", "content_role": "no_text_visual"},
                    "overrides": {},
                }
            },
            "assets": {},
        }

        expanded = workflow.expand_review_annotations(manifest, review, old)

        self.assertIn("rio000:0x00001000", expanded)
        self.assertNotIn("rio000:0x00002000", expanded)

    def test_page_review_can_confirm_preserved_legacy_candidates(self) -> None:
        manifest = [sample_item(offset=0x1000), sample_item(offset=0x2000)]
        old = {
            "rio000:0x00001000": {"classification_action": "pass"},
            "rio000:0x00002000": {"classification_action": "translate"},
        }
        review = {
            "page_size": 24,
            "confirm_legacy_candidates": True,
            "pages": {
                "0001": {
                    "apply_to_old_action": "pass",
                    "default": {"japanese_presence": "no", "content_role": "no_text_visual"},
                    "overrides": {},
                }
            },
            "assets": {},
        }

        expanded = workflow.expand_review_annotations(manifest, review, old)

        self.assertEqual(expanded["rio000:0x00001000"]["japanese_presence"], "no")
        self.assertNotIn("japanese_presence", expanded["rio000:0x00002000"])
        self.assertEqual(expanded["rio000:0x00002000"]["classification_confidence"], "high")
        self.assertIn("sheet 0001", expanded["rio000:0x00002000"]["classification_evidence"])

    def test_page_review_can_assign_roles_by_dimensions(self) -> None:
        manifest = [sample_item(offset=0x1000, width=148, height=228), sample_item(offset=0x2000, width=446, height=36)]
        review = {
            "page_size": 24,
            "pages": {
                "0001": {
                    "default": {"japanese_presence": "no", "content_role": "decorative_or_reference"},
                    "roles_by_dimensions": {"148x228": "character_identity", "446x36": "no_text_visual"},
                    "overrides": {},
                }
            },
            "assets": {},
        }

        expanded = workflow.expand_review_annotations(manifest, review)

        self.assertEqual(expanded["rio000:0x00001000"]["content_role"], "character_identity")
        self.assertEqual(expanded["rio000:0x00002000"]["content_role"], "no_text_visual")

    def test_cli_file_entrypoint_can_import_repo_modules(self) -> None:
        script = Path(workflow.__file__).resolve()

        completed = subprocess.run(
            [sys.executable, str(script), "--help"],
            cwd=script.parents[2],
            capture_output=True,
            text=True,
            check=False,
        )

        self.assertEqual(completed.returncode, 0, completed.stderr)

    def test_full_run_writes_count_conserving_outputs_and_unknown_appendix(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            decode_dir = root / "decode"
            out_dir = root / "out"
            assets = root / "assets"
            decode_dir.mkdir()
            assets.mkdir()
            first = sample_item(offset=0x1000, width=64, height=32)
            second = sample_item(offset=0x2000, width=64, height=32)
            first["export_path"] = "assets/first.png"
            second["export_path"] = "assets/second.png"
            Image.new("RGBA", (64, 32), (255, 0, 96, 255)).save(root / first["export_path"])
            Image.new("RGBA", (64, 32), (0, 0, 0, 0)).save(root / second["export_path"])
            (decode_dir / "manifest.json").write_text(json.dumps([first, second]), encoding="utf-8")
            (decode_dir / "unknown_candidates.json").write_text(
                json.dumps([{"volume_label": "rio000", "local_offset_hex": "0x3000"}]),
                encoding="utf-8",
            )
            old_path = root / "old.json"
            old_path.write_text(
                json.dumps(
                    [
                        {**first, "classification_action": "pass", "ui_category": "pass_english_or_visual"},
                        {**second, "classification_action": "pass", "ui_category": "pass_symbols_frames_numbers"},
                    ]
                ),
                encoding="utf-8",
            )
            annotations_path = root / "annotations.json"
            annotations_path.write_text(
                json.dumps(
                    {
                        "rio000:0x00001000": {
                            "japanese_presence": "yes",
                            "content_role": "functional_ui",
                            "recognized_japanese": "セーブ",
                        },
                        "rio000:0x00002000": {
                            "japanese_presence": "no",
                            "content_role": "no_text_visual",
                        },
                    }
                ),
                encoding="utf-8",
            )

            workflow.run_reclassification(
                root=root,
                decode_dir=decode_dir,
                old_classification=old_path,
                annotations_path=annotations_path,
                out_dir=out_dir,
            )

            manifest = json.loads((out_dir / "classification_manifest_v2.json").read_text(encoding="utf-8"))
            recovered = json.loads((out_dir / "old_pass_recovered.json").read_text(encoding="utf-8"))
            unknowns = json.loads((out_dir / "unknown_candidates_appendix.json").read_text(encoding="utf-8"))
            self.assertEqual(len(manifest), 2)
            self.assertEqual(len({row["asset_id"] for row in manifest}), 2)
            self.assertEqual([row["asset_id"] for row in recovered], ["rio000:0x00001000"])
            self.assertEqual(len(unknowns), 1)
            for name in (
                "must_translate.json",
                "user_review_logo.json",
                "user_review_context.json",
                "uncertain_review.json",
                "pass_audit.json",
                "visual_families.json",
                "production_routes.json",
                "classification_statistics_v2.json",
                "classification_report.md",
                "production_method_report.md",
                "index.html",
                "all_images.html",
            ):
                self.assertTrue((out_dir / name).exists(), name)
            report = (out_dir / "classification_report.md").read_text(encoding="utf-8")
            self.assertIn("No decoded image remains in `uncertain_review`", report)
            production_report = (out_dir / "production_method_report.md").read_text(encoding="utf-8")
            self.assertIn("Raw approval gate", production_report)
            self.assertIn("isotropic", production_report)
            self.assertIn("native roundtrip", production_report)

    def test_full_run_merges_visual_confirmation_with_legacy_candidate_seed(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            decode_dir = root / "decode"
            out_dir = root / "out"
            assets = root / "assets"
            decode_dir.mkdir()
            assets.mkdir()
            item = sample_item(offset=0x1000, width=64, height=32)
            item["export_path"] = "assets/item.png"
            Image.new("RGBA", (64, 32), (255, 0, 96, 255)).save(root / item["export_path"])
            (decode_dir / "manifest.json").write_text(json.dumps([item]), encoding="utf-8")
            (decode_dir / "unknown_candidates.json").write_text("[]", encoding="utf-8")
            old_path = root / "old.json"
            old_path.write_text(
                json.dumps(
                    [
                        {
                            **item,
                            "classification_action": "translate",
                            "ui_category": "needs_translation_ui_text",
                        }
                    ]
                ),
                encoding="utf-8",
            )
            annotations_path = root / "annotations.json"
            annotations_path.write_text(
                json.dumps(
                    {
                        "page_size": 24,
                        "confirm_legacy_candidates": True,
                        "pages": {
                            "0001": {
                                "apply_to_old_action": "pass",
                                "default": {"japanese_presence": "no", "content_role": "no_text_visual"},
                                "overrides": {},
                            }
                        },
                        "assets": {},
                    }
                ),
                encoding="utf-8",
            )

            workflow.run_reclassification(
                root=root,
                decode_dir=decode_dir,
                old_classification=old_path,
                annotations_path=annotations_path,
                out_dir=out_dir,
            )

            [record] = json.loads((out_dir / "classification_manifest_v2.json").read_text(encoding="utf-8"))
            self.assertEqual(record["japanese_presence"], "yes")
            self.assertEqual(record["content_role"], "functional_ui")
            self.assertEqual(record["localization_decision"], "must_translate")
            self.assertEqual(record["classification_confidence"], "high")
            self.assertIn("visually confirmed", record["classification_evidence"])


if __name__ == "__main__":
    unittest.main()
