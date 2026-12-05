from __future__ import annotations

import csv
import hashlib
import io
from pathlib import Path
import unittest
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from PIL import Image

from test_verify_repository import MODULE


POLICY = MODULE.IMAGE_POLICY
SCOPE = POLICY["IMAGE_ROOTS"]["tda00"]
MEMBER = "assets/role/card.png"
IMAGE = f"{SCOPE}/{MEMBER}"
INDEX = f"{SCOPE}/images-index.csv"


class LocalizedImagePolicyTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        output = io.BytesIO()
        Image.new("RGBA", (12, 8), "#aabbcc").save(output, format="PNG")
        self.data = output.getvalue()
        self.sha = hashlib.sha256(self.data).hexdigest()

    def index_data(self, path, sha=None, width=12):
        output = io.StringIO()
        writer = csv.writer(output, lineterminator="\n")
        writer.writerow(POLICY["FIELDS"])
        writer.writerow([path, sha or self.sha, width, 8, "界面", ""])
        return output.getvalue().encode()

    def put(self, name, data):
        target = self.root / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        return target

    def errors(self, *files):
        errors = []
        POLICY["check_indexed_images"](self.root, set(files), errors)
        return errors

    def archive(self, member=MEMBER, sha=None, extra=False):
        path = self.root / "source.zip"
        with ZipFile(path, "w") as package:
            package.writestr(member, self.data)
            package.writestr("README.txt", "TDA00（TDA00）简体中文图片包\n对应补丁版本：BETA 0.3.0\n")
            package.writestr("images-index.csv", self.index_data(member, sha))
            if extra:
                package.writestr("assets/unindexed.png", self.data)
        return path

    def test_image_public_scope_and_types(self):
        self.assertTrue(MODULE.is_allowed_public_path(Path(IMAGE)))
        self.assertTrue(MODULE.is_allowed_public_path(
            Path("AGE2/games/imperial-capital-burns/images/zh-Hans/assets/hud_ck.avif")
        ))
        for relative in (
            "AGE2/games/tda00/images/copy/assets/role/card.png",
            "AGE2/games/kiminozo/images/zh-Hans/assets/card.png",
            "AGE2/games/tda00/images/ja/assets/card.png",
            f"{SCOPE}/assets/card.gif",
            "rUGP/games/photonmelodies/images/zh-hans/PhotonR2Assets/card.png",
        ):
            with self.subTest(relative=relative):
                self.assertFalse(MODULE.is_allowed_public_path(Path(relative)))

    def test_index_checks_coverage_bytes_dimensions_and_format(self):
        self.put(IMAGE, self.data)
        self.assertIn("missing index", self.errors(IMAGE)[0])
        self.put(INDEX, self.index_data(IMAGE))
        self.assertEqual(self.errors(IMAGE, INDEX), [])
        self.assertIn("indexed image missing", self.errors(INDEX)[0])
        self.assertIn("missing from", self.errors(IMAGE, INDEX, f"{SCOPE}/assets/extra.png")[0])
        for overrides, error in (({"sha": "0" * 64}, "SHA-256 mismatch"), ({"width": 11}, "dimensions")):
            with self.subTest(overrides=overrides):
                self.put(INDEX, self.index_data(IMAGE, **overrides))
                self.assertIn(error, self.errors(IMAGE, INDEX)[0])
        disguised = IMAGE.replace(".png", ".webp")
        self.put(disguised, self.data)
        self.put(INDEX, self.index_data(disguised))
        self.assertIn("expected WEBP data", self.errors(disguised, INDEX)[0])
        self.put(IMAGE, b"0" * (POLICY["MAX_FILE_BYTES"] + 1))
        self.put(INDEX, self.index_data(IMAGE))
        self.assertIn("exceeds 10 MiB", self.errors(IMAGE, INDEX)[0])

    def test_other_games_and_duplicate_case_cannot_be_indexed(self):
        self.put(INDEX, self.index_data(IMAGE.replace("/tda00/", "/tda01/")))
        self.assertIn("invalid image path", self.errors(IMAGE, INDEX)[0])
        duplicate = self.index_data(IMAGE) + self.index_data(IMAGE.replace("card.png", "CARD.png")).split(b"\n", 1)[1]
        self.put(INDEX, duplicate)
        self.assertIn("duplicate image path", self.errors(IMAGE, INDEX)[0])

    def test_import_is_read_only_by_default_and_idempotent_after_apply(self):
        archive = self.archive()
        expected = hashlib.sha256(archive.read_bytes()).hexdigest()
        sync = POLICY["sync"]
        with self.assertRaisesRegex(ValueError, "differ"):
            sync(self.root, "tda00", archive, expected, False)
        self.assertFalse((self.root / SCOPE).exists())
        self.assertEqual(sync(self.root, "tda00", archive, expected, True), (1, 3))
        self.assertEqual((self.root / IMAGE).read_bytes(), self.data)
        self.assertEqual((self.root / INDEX).read_bytes(), self.index_data(IMAGE))
        self.assertEqual(sync(self.root, "tda00", archive, expected, False), (1, 0))
        self.assertEqual(sync(self.root, "tda00", archive, expected, True), (1, 0))
        self.put(f"{SCOPE}/assets/stale.png", self.data)
        with self.assertRaisesRegex(ValueError, "require review"):
            sync(self.root, "tda00", archive, expected, True)
        self.assertTrue((self.root / f"{SCOPE}/assets/stale.png").is_file())

    def test_bad_packages_cannot_write_a_partial_import(self):
        for setup, expected, error in (
            ({}, "0" * 64, "source ZIP SHA-256"),
            ({"extra": True}, None, "ZIP members differ"),
            ({"member": "assets/../escape.png"}, None, "invalid image path"),
            ({"sha": "0" * 64}, None, "SHA-256 mismatch"),
        ):
            with self.subTest(setup=setup, expected=expected):
                with self.assertRaisesRegex(ValueError, error):
                    POLICY["sync"](self.root, "tda00", self.archive(**setup), expected, True)
                self.assertFalse((self.root / SCOPE).exists())
