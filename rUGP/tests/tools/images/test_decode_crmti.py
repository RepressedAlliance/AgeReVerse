"""rugp-tools decode-crmti (the C port of the former decode_crmti.py).

Needs rUGP/native/build/rugp-tools(.exe) or RUGP_TOOLS; byte-level parity with
the old Python tool is covered by rUGP/native/tests/test_decode_crmti.c.
"""
import hashlib
from io import BytesIO
import json
from pathlib import Path
import tempfile
import unittest

from PIL import Image

from rUGP.tests.formats.images.test_crmti_record import fixture
from rUGP.tools import native_tools


def decode(source: Path, offset: int, extent: int, output: Path):
    return native_tools.run("decode-crmti", "--source", source, "--offset", offset, "--extent", extent,
                            "--output", output)


class DecodeStandaloneToolTests(unittest.TestCase):
    def test_full_dimensions_alpha_and_portable_hash_report(self):
        raw, expected = fixture()
        with tempfile.TemporaryDirectory() as temporary:
            source, output = Path(temporary) / "test.rio", Path(temporary) / "review.png"
            source.write_bytes(b"prefix" + raw + b"tail")
            result = decode(source, 6, len(raw), output)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads(result.stdout)
            png = output.read_bytes()
            self.assertEqual(json.loads(output.with_suffix(".png.json").read_text(encoding="utf-8")), report)
            self.assertNotIn(temporary, result.stdout)
        with Image.open(BytesIO(png)) as image:
            self.assertEqual((image.mode, image.size), ("RGBA", (5, 3)))
            self.assertEqual(image.tobytes(), expected)
        self.assertEqual(report["record_sha256"], hashlib.sha256(raw).hexdigest().upper())
        self.assertEqual(report["rgba_sha256"], hashlib.sha256(expected).hexdigest().upper())
        self.assertEqual(report["png_sha256"], hashlib.sha256(png).hexdigest().upper())
        self.assertTrue(report["standalone_not_inline_child"])
        self.assertFalse(report["runtime_acceptance"])
        self.assertFalse(report["language_pair_inferred"])
        self.assertFalse(report["input_modified"])

    def test_cli_create_only_and_source_unchanged(self):
        raw, _ = fixture()
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source, output = root / "test.rio", root / "review.png"
            source.write_bytes(raw)
            self.assertEqual(decode(source, 0, len(raw), output).returncode, 0)
            png_before = output.read_bytes()
            report_path = output.with_suffix(".png.json")
            report_before = report_path.read_bytes()
            self.assertEqual(decode(source, 0, len(raw), output).returncode, 1)
            self.assertEqual(output.read_bytes(), png_before)
            self.assertEqual(report_path.read_bytes(), report_before)
            self.assertEqual(source.read_bytes(), raw)

    def test_cli_input_alias_refused(self):
        raw, _ = fixture()
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary) / "test.rio"
            source.write_bytes(raw)
            result = decode(source, 0, len(raw), source)
            self.assertEqual(result.returncode, 1)
            self.assertIn("alias", json.loads(result.stdout)["error"])
            self.assertEqual(source.read_bytes(), raw)
            self.assertFalse(source.with_suffix(".rio.json").exists())

    def test_unsupported_frame_has_no_outputs(self):
        raw, _ = fixture()
        for data in (b"\0\4" + raw[2:], raw[:-1], raw + b"\0"):
            with tempfile.TemporaryDirectory() as temporary:
                source, output = Path(temporary) / "test.rio", Path(temporary) / "out.png"
                source.write_bytes(data)
                self.assertEqual(decode(source, 0, len(data), output).returncode, 1)
                self.assertFalse(output.exists())
                self.assertFalse(output.with_suffix(".png.json").exists())

    def test_outside_extent_refused(self):
        raw, _ = fixture()
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary) / "test.rio"
            source.write_bytes(raw)
            for offset, extent in ((-1, len(raw)), (0, 0), (1, len(raw))):
                with self.subTest(offset=offset, extent=extent):
                    result = decode(source, offset, extent, Path(temporary) / "x.png")
                    self.assertEqual(result.returncode, 1)
                    self.assertEqual(json.loads(result.stdout)["status"], "FAIL")


if __name__ == "__main__":
    unittest.main()
