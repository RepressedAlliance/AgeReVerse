from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from rUGP.tools.images import pf_must_translate_review as review


def sample(
    asset_id: str,
    *,
    role: str = "functional_ui",
    width: int = 340,
    height: int = 128,
    old_category: str = "needs_translation_ui_text",
    evidence: str = "visual review",
    family: str | None = None,
) -> dict:
    volume, offset_hex = asset_id.split(":")
    return {
        "asset_id": asset_id,
        "volume_label": volume,
        "local_offset": int(offset_hex, 16),
        "local_offset_hex": offset_hex,
        "class": "Cr6Ti",
        "width": width,
        "height": height,
        "payload_length": 1234,
        "content_role": role,
        "localization_decision": "must_translate",
        "old_ui_category": old_category,
        "classification_evidence": evidence,
        "visual_family_id": family or f"family:{asset_id}",
        "production_route": "imagegen_whole_image",
        "payload_risk": "medium",
        "review_assets": {"checker": f"{volume}_{offset_hex[2:]}_checker.png"},
        "original_href": f"../original/{volume}_{offset_hex[2:]}.png",
    }


class DetailedClassificationTests(unittest.TestCase):
    def test_translation_lookup_preserves_existing_text_without_using_text_as_group_key(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "translation.json"
            path.write_text(
                json.dumps(
                    {
                        "items": [
                            {
                                "volume_label": "rio000",
                                "local_offset": 0x1000,
                                "jp_text": "セーブ",
                                "zh_text": "保存",
                            },
                            {
                                "volume_label": "rio000",
                                "local_offset": 0x2000,
                                "jp_text": "セーブ",
                                "zh_text": "保存",
                            },
                        ]
                    },
                    ensure_ascii=False,
                ),
                encoding="utf-8",
            )

            lookup = review.load_translation_lookup(path)
            first = sample("rio000:0x00001000", width=302, height=72)
            second = sample("rio000:0x00002000", width=352, height=163)
            rows = review.enrich_records([first, second], lookup)

            self.assertEqual(rows[0]["jp_text"], "セーブ")
            self.assertEqual(rows[0]["zh_text"], "保存")
            self.assertEqual(rows[0]["detail_category"], "menu_action_buttons")
            self.assertNotEqual(rows[0]["review_group_id"], rows[1]["review_group_id"])

    def test_different_button_text_in_same_visual_suite_is_grouped_together(self) -> None:
        rows = review.enrich_records(
            [sample("rio000:0x00001000", width=302, height=72), sample("rio000:0x00002000", width=302, height=72)],
            {
                "rio000:0x00001000": {"jp_text": "セーブ", "zh_text": "保存"},
                "rio000:0x00002000": {"jp_text": "ロード", "zh_text": "读取"},
            },
            {
                "rio000:0x00001000": {"visual_group": "hex_302_medium_buttons"},
                "rio000:0x00002000": {"visual_group": "hex_302_medium_buttons"},
            },
        )

        self.assertEqual(rows[0]["review_group_id"], rows[1]["review_group_id"])
        self.assertNotIn("セーブ", rows[0]["review_group_label"])

    def test_primary_right_click_buttons_group_by_theme_not_text(self) -> None:
        records = [
            sample("rio000:0x00001000"),
            sample("rio000:0x00002000"),
            sample("rio000:0x00003000"),
        ]
        translations = {
            "rio000:0x00001000": {"jp_text": "セーブ", "zh_text": "保存"},
            "rio000:0x00002000": {"jp_text": "ロード", "zh_text": "读取"},
            "rio000:0x00003000": {"jp_text": "セーブ", "zh_text": "保存"},
        }
        button_lookup = {
            "rio000:0x00001000": {"button_suite_id": "right_click_340:warm", "button_theme": "warm", "button_state": "normal", "button_id": "save"},
            "rio000:0x00002000": {"button_suite_id": "right_click_340:warm", "button_theme": "warm", "button_state": "normal", "button_id": "load"},
            "rio000:0x00003000": {"button_suite_id": "right_click_340:cool", "button_theme": "cool", "button_state": "normal", "button_id": "save"},
        }

        rows = review.enrich_records(records, translations, button_lookup=button_lookup)
        by_id = {row["asset_id"]: row for row in rows}

        self.assertEqual(by_id["rio000:0x00001000"]["review_group_id"], by_id["rio000:0x00002000"]["review_group_id"])
        self.assertNotEqual(by_id["rio000:0x00001000"]["review_group_id"], by_id["rio000:0x00003000"]["review_group_id"])
        self.assertIn("暖色套", by_id["rio000:0x00001000"]["review_group_label"])

    def test_button_state_audit_only_assigns_primary_340x128_suite(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "buttons.json"
            path.write_text(
                json.dumps(
                    {
                        "groups": [
                            {
                                "button_id": "save",
                                "all_exact_variants": [
                                    {"volume_label": "rio000", "local_offset_hex": "0x00001000", "width": 340, "height": 128, "inferred_theme": "warm", "inferred_status": "normal"},
                                    {"volume_label": "rio000", "local_offset_hex": "0x00002000", "width": 302, "height": 72, "inferred_theme": "unknown", "inferred_status": "unknown"},
                                ],
                            }
                        ],
                        "nearby_overlay_candidates": [],
                    }
                ),
                encoding="utf-8",
            )

            lookup = review.load_button_state_lookup(path)

            self.assertIn("rio000:0x00001000", lookup)
            self.assertNotIn("rio000:0x00002000", lookup)

    def test_button_suite_membership_wins_over_stop_label_semantics(self) -> None:
        row = sample("rio000:0x00001000")
        detailed = review.enrich_records(
            [row],
            {"rio000:0x00001000": {"jp_text": "スキップ停止", "zh_text": "停止跳过"}},
            button_lookup={
                "rio000:0x00001000": {
                    "button_suite_id": "right_click_340:warm",
                    "button_theme": "warm",
                    "button_state": "normal",
                }
            },
        )[0]

        self.assertEqual(detailed["detail_category"], "menu_action_buttons")

    def test_story_and_character_assets_get_specific_review_categories(self) -> None:
        intertitle = sample(
            "rio000:0x00003000",
            role="story_information",
            width=800,
            height=600,
            old_category="needs_translation_intertitle_date",
        )
        newspaper = sample(
            "rio002:0x00004000",
            role="story_information",
            width=2170,
            height=1532,
            old_category="pass_english_or_visual",
            evidence="Japanese newspaper frame affecting story comprehension",
        )
        character = sample(
            "rio000:0x00005000",
            role="character_identity",
            width=148,
            height=228,
            old_category="review_character_name_cards",
            family="family:rio000:0x00005000",
        )

        rows = review.enrich_records([intertitle, newspaper, character], {})

        self.assertEqual(rows[0]["detail_category"], "intertitles_dates_locations")
        self.assertEqual(rows[1]["detail_category"], "story_newspaper_documents")
        self.assertEqual(rows[2]["detail_category"], "character_name_cards")
        self.assertEqual(rows[2]["review_group_id"], "character:family:rio000:0x00005000")

    def test_explicit_intertitle_category_wins_over_mixed_page_evidence(self) -> None:
        row = sample(
            "rio000:0x00006000",
            role="story_information",
            width=800,
            height=600,
            old_category="needs_translation_intertitle_date",
            evidence="Japanese intertitles, locations, caution text, and tactical material",
        )

        detailed = review.enrich_records([row], {})[0]

        self.assertEqual(detailed["detail_category"], "intertitles_dates_locations")

    def test_newspaper_thumbnail_is_grouped_with_newspaper_documents(self) -> None:
        row = sample(
            "rio002:0x00007000",
            role="story_information",
            width=210,
            height=123,
            old_category="review_japanese_in_art",
            evidence="Japanese newspaper thumbnail variant affecting story comprehension",
        )

        detailed = review.enrich_records([row], {})[0]

        self.assertEqual(detailed["detail_category"], "story_newspaper_documents")

    def test_validation_rejects_missing_or_duplicate_records(self) -> None:
        row = review.enrich_records([sample("rio000:0x00001000")], {})[0]
        with self.assertRaisesRegex(ValueError, "expected 2"):
            review.validate_detailed_records([row], expected_count=2)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            review.validate_detailed_records([row, row], expected_count=2)


class DetailedReviewHtmlTests(unittest.TestCase):
    def test_html_has_group_and_item_decisions_persistence_and_export(self) -> None:
        rows = review.enrich_records(
            [
                sample("rio000:0x00001000"),
                sample("rio000:0x00002000", role="character_identity", width=148, height=228),
            ],
            {"rio000:0x00001000": {"jp_text": "セーブ", "zh_text": "保存"}},
        )

        page = review.render_review_html(rows)

        for state in ("needed", "not_needed", "question", "undecided"):
            self.assertIn(state, page)
        self.assertIn("localStorage", page)
        self.assertIn("exportDecisions", page)
        self.assertIn("copyDecisions", page)
        self.assertIn("data-group-id=", page)
        self.assertIn("data-asset-id=", page)
        self.assertIn("0x00001000", page)
        self.assertIn("保存", page)

    def test_write_outputs_preserves_all_records_and_writes_decision_template(self) -> None:
        rows = review.enrich_records(
            [sample("rio000:0x00001000"), sample("rio000:0x00002000")],
            {},
        )
        with tempfile.TemporaryDirectory() as temp_dir:
            out_dir = Path(temp_dir)
            review.write_outputs(rows, out_dir, source_manifest="source.json")

            detailed = json.loads((out_dir / "must_translate_detailed.json").read_text(encoding="utf-8"))
            template = json.loads((out_dir / "must_translate_decision_template.json").read_text(encoding="utf-8"))
            self.assertEqual(len(detailed), 2)
            self.assertEqual(template["source_count"], 2)
            self.assertEqual(template["decisions"], {})
            self.assertTrue((out_dir / "must_translate_detailed.html").exists())
            self.assertTrue((out_dir / "must_translate_detailed_report.md").exists())

    def test_cross_category_ui_suite_is_rendered_once(self) -> None:
        records = [
            sample("rio000:0x00001000", width=268, height=38),
            sample("rio000:0x00002000", width=268, height=38),
        ]
        rows = review.enrich_records(
            records,
            {
                "rio000:0x00001000": {"jp_text": "フルスクリーン", "zh_text": "全屏"},
                "rio000:0x00002000": {"jp_text": "日本語", "zh_text": "中文"},
            },
        )

        page = review.render_review_html(rows)

        self.assertEqual(rows[0]["review_group_id"], rows[1]["review_group_id"])
        self.assertEqual(page.count("class='review-group'"), 1)
        self.assertIn("显示模式与画面设置", page)
        self.assertIn("语言选择与语言设置", page)


if __name__ == "__main__":
    unittest.main()
