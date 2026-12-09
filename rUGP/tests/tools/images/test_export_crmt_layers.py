"""rugp-tools export-crmt-layers (the C port of the former export_crmt_layers.py).

Needs rUGP/native/build/rugp-tools(.exe) or RUGP_TOOLS; byte-level parity with
the old Python tool is covered by rUGP/native/tests/test_export_crmt_layers.c.
"""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from rUGP.tests.formats.images.test_crmti_codec import template
from rUGP.formats.images.crmti_encode import encode_crmt
from rUGP.tools import native_tools


def export(source: Path, offset: int, extent: int, digest: str, output: Path):
    return native_tools.run("export-crmt-layers", "--source", source, "--offset", offset, "--extent", extent,
                            "--sha256", digest, "--output-dir", output)


class ExportLayersTests(unittest.TestCase):
    def test_exact_pixels_and_create_only(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "sample.rio"
            first = template(5, 3, 0x0707070F)
            second = template(3, 2, 0x0707070F)
            parent = bytearray(first[:0x41]); parent[0x40] = 2
            two_layers = bytes(parent) + first[0x41:-6] + second[0x41:]
            raw, expected, _ = encode_crmt(two_layers, [bytes((10, 50, 80, 255)) * 15, bytes((20, 40, 60, 255)) * 6])
            source.write_bytes(b"prefix" + raw + b"tail")
            digest = hashlib.sha256(raw).hexdigest().upper()
            completed = export(source, 6, len(raw), digest, root / "layers")
            self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
            result = json.loads(completed.stdout)
            self.assertEqual(json.loads((root / "layers" / "manifest.json").read_text(encoding="utf-8")), result)
            self.assertEqual([(p["width"], p["height"]) for p in result["levels"]], [(5, 3), (3, 2)])
            self.assertEqual(len(list((root / "layers").glob("*.png"))), 2)
            self.assertEqual(result["levels"][0]["rgba_sha256"], hashlib.sha256(expected[0]).hexdigest().upper())
            self.assertFalse(result["external_image_fetched"])
            self.assertEqual(source.read_bytes(), b"prefix" + raw + b"tail")
            self.assertNotIn(temp, completed.stdout)
            again = export(source, 6, len(raw), digest, root / "layers")
            self.assertEqual((again.returncode, json.loads(again.stdout)["error"]), (1, "output directory must be new"))
            bad = export(source, 6, len(raw), "0" * 64, root / "bad")
            self.assertEqual((bad.returncode, json.loads(bad.stdout)["error"]), (1, "source record SHA-256 mismatch"))
            self.assertFalse((root / "bad").exists())

    def test_cli_unknown_record_does_not_create_output(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp); source = root / "sample.rio"; source.write_bytes(b"bad")
            completed = export(source, 0, 3, hashlib.sha256(b"bad").hexdigest(), root / "out")
            self.assertEqual(completed.returncode, 1)
            self.assertFalse((root / "out").exists())


if __name__ == "__main__":
    unittest.main()
