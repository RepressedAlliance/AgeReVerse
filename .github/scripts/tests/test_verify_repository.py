from __future__ import annotations

import importlib.util
import hashlib
import json
from pathlib import Path
import unittest
from tempfile import TemporaryDirectory


SCRIPT = Path(__file__).resolve().parents[1] / "verify_repository.py"
SPEC = importlib.util.spec_from_file_location("verify_repository", SCRIPT)
if SPEC is None or SPEC.loader is None:  # pragma: no cover - import machinery failure
    raise RuntimeError("could not load repository verifier")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class RepositoryPolicyHelperTests(unittest.TestCase):
    def test_private_review_and_quarantine_cannot_be_published(self):
        self.assertTrue(MODULE.is_private_review_csv('binding_id,jp_text,en_text,base_edit_sha256\n'))
        self.assertTrue(MODULE.is_private_review_csv('"en_text","jp_text","base_edit_sha256"\n'))
        self.assertFalse(MODULE.is_private_review_csv('binding_id,translated_text,jp_utf8_sha256,en_utf8_sha256\n'))
        self.assertTrue(MODULE.is_forbidden_public_path('.codex-trash/example/receipt.json'))

    def test_html_language_button_targets_are_visible_to_link_checks(self) -> None:
        text = '<a href="docs/en/README.md"><img src="https://example.invalid/badge.svg"></a>'
        self.assertEqual(MODULE.HTML_HREF.findall(text), ["docs/en/README.md"])

    def test_only_visible_markdown_links_count_as_release_links(self) -> None:
        visible = "[download](https://example.invalid/patch.zip)"
        hidden = (
            "<!-- [hidden](https://example.invalid/comment.zip) -->\n"
            "```markdown\n[code](https://example.invalid/code.zip)\n```\n"
            "`[inline](https://example.invalid/inline.zip)`"
        )
        self.assertEqual(
            MODULE.markdown_link_targets(visible + "\n" + hidden),
            {"https://example.invalid/patch.zip"},
        )

    def test_release_components_cannot_escape_the_expected_url(self) -> None:
        for value in ("../other", "owner/release", ".", "tag with spaces"):
            with self.subTest(value=value):
                self.assertIsNone(MODULE.SAFE_RELEASE_TAG.fullmatch(value))
        self.assertIsNotNone(MODULE.SAFE_RELEASE_TAG.fullmatch("tda01-beta0.2.2"))
        self.assertIsNotNone(
            MODULE.SAFE_RELEASE_COMPONENT.fullmatch("MuvLuv_TDA01_Patch.zip")
        )

    def test_public_tree_is_text_allowlisted_not_binary_blacklisted(self) -> None:
        for name in (
            "payload.bin",
            "runtime.so",
            "video.mp4",
            "font.woff2",
            "database.sqlite",
            ".env",
            "id_rsa",
        ):
            with self.subTest(name=name):
                self.assertFalse(MODULE.is_allowed_public_path(Path(name)))
        for name in ("tool.py", "hook.js", "test_hook.cjs", "table.csv", "README.md", ".gitignore", "LICENSE"):
            with self.subTest(name=name):
                self.assertTrue(MODULE.is_allowed_public_path(Path(name)))

    def test_only_photon_runtime_reproduction_patches_are_allowed(self) -> None:
        for relative in MODULE.PHOTON_SOURCE_PATCHES:
            self.assertTrue(MODULE.is_allowed_public_path(MODULE.ROOT / relative))
        self.assertFalse(MODULE.is_allowed_public_path(Path("rUGP/runtime/releases/unknown.patch")))

    def test_photon_build_images_require_listed_replacement_bytes(self) -> None:
        from unittest.mock import patch

        base = MODULE.PHOTON_BUILD_IMAGES
        source = b"\x89PNG\r\n\x1a\nold"
        localized = b"\x89PNG\r\n\x1a\nnew"
        expected = hashlib.sha256(localized).hexdigest().upper()
        manifest = {
            "game": "PF",
            "images": [{
                "file": "pf/G10.png",
                "before_sha256": hashlib.sha256(source).hexdigest().upper(),
                "after_sha256": expected,
            }],
        }
        present = {base + name for name in ("PF.json", "pf/G10.png", "photon-beta-0.2.0-disclaimer.png")}
        with TemporaryDirectory() as directory, patch.multiple(
            MODULE, PHOTON_BUILD_IMAGE_MANIFESTS=("PF.json",), PHOTON_BOOT_NOTICE_SHA256=expected,
        ):
            root = Path(directory)
            (root / base / "pf").mkdir(parents=True)
            for relative in present:
                (root / relative).write_bytes(
                    json.dumps(manifest).encode("utf-8") if relative.endswith(".json") else localized
                )
            errors: list[str] = []
            images = MODULE.check_photon_build_images(root, present, errors)
            self.assertEqual(errors, [])
            self.assertEqual(images, present - {base + "PF.json"})
            self.assertNotIn(base + "pf/G11.png", images)

            (root / base / "pf/G10.png").write_bytes(source)
            MODULE.check_photon_build_images(root, present, errors)
            self.assertTrue(any("differs from approved PNG" in error for error in errors))

            errors.clear()
            manifest["images"][0]["after_sha256"] = manifest["images"][0]["before_sha256"]
            (root / (base + "PF.json")).write_text(json.dumps(manifest), encoding="utf-8")
            images = MODULE.check_photon_build_images(root, present, errors)
            self.assertTrue(any("invalid Photon image replacement" in error for error in errors))
            self.assertNotIn(base + "pf/G10.png", images)

    def test_generated_and_private_roots_stay_forbidden_when_force_added(self) -> None:
        for relative in (
            "outputs/leak.json",
            "output/report.txt",
            "archive/source.csv",
            "local-internal/handoff.md",
            "release_v9/package.txt",
            "workspace_full_copy_1/data.json",
        ):
            with self.subTest(relative=relative):
                self.assertTrue(MODULE.is_forbidden_public_path(relative))
        self.assertFalse(MODULE.is_forbidden_public_path("rUGP/tools/README.md"))

    def test_only_selected_player_screenshots_are_allowed(self) -> None:
        for relative in MODULE.APPROVED_PLAYER_SCREENSHOTS:
            self.assertTrue(MODULE.is_allowed_public_path(Path(relative)))
            self.assertTrue(MODULE.is_allowed_public_path(MODULE.ROOT / relative))
        for relative in (
            "docs/player/screenshots/tda00/unreviewed.jpg",
            "docs/player/screenshots/tda00/title.png",
            "rUGP/games/photonflowers/images/dialogue.jpg",
            "screenshots/tda00/title.jpg",
            "docs/player/screenshots/tda00/../tda00/title.jpg",
        ):
            with self.subTest(relative=relative):
                self.assertFalse(MODULE.is_allowed_public_path(Path(relative)))

    def test_screenshot_exception_rejects_other_formats_and_invalid_bytes(self) -> None:
        from PIL import Image

        with TemporaryDirectory() as directory:
            path = Path(directory) / "title.jpg"
            for format_name in ("JPEG", "PNG"):
                Image.new("RGB", (640, 360)).save(path, format=format_name)
                errors = []
                MODULE.check_player_screenshot(path, "title.jpg", errors)
                self.assertEqual(bool(errors), format_name != "JPEG")
            path.write_bytes(b"not an image")
            errors = []
            MODULE.check_player_screenshot(path, "title.jpg", errors)
            self.assertTrue(errors)

    def test_screenshot_exception_rejects_oversized_files_and_dimensions(self) -> None:
        from PIL import Image

        with TemporaryDirectory() as directory:
            path = Path(directory) / "title.jpg"
            Image.new("RGB", (1, 1)).save(path, format="JPEG")
            errors = []
            MODULE.check_player_screenshot(path, "title.jpg", errors)
            self.assertTrue(errors)
            path.write_bytes(b"x" * (1024 * 1024 + 1))
            errors = []
            MODULE.check_player_screenshot(path, "title.jpg", errors)
            self.assertTrue(errors)

    def test_high_confidence_secret_markers_are_detected(self) -> None:
        samples = {
            "private-key material": "-----BEGIN " + "PRIVATE KEY-----",
            "GitHub token": "gh" + "p_" + "A" * 40,
            "GitHub fine-grained token": "github_" + "pat_" + "A" * 50,
            "AWS access key": "AK" + "IA" + "A" * 16,
            "OpenAI-style API key": "s" + "k-" + "A" * 30,
        }
        for expected, sample in samples.items():
            with self.subTest(expected=expected):
                self.assertIn(expected, MODULE.secret_marker_labels(sample))
        self.assertEqual(MODULE.secret_marker_labels("ordinary documentation"), [])


if __name__ == "__main__":
    unittest.main()
