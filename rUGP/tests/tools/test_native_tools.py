"""native_tools.run reaches the built rugp-tools (build it first, see rUGP/native/README.md)."""

from pathlib import Path
import unittest

from rUGP.tools import native_tools

EVIDENCE = Path(__file__).resolve().parents[2] / "evidence" / "photon"


class NativeToolsTests(unittest.TestCase):
    def test_route_closure_passes_on_public_evidence(self):
        done = native_tools.run("verify-route-closure", EVIDENCE / "routes" / "routes.json",
                                EVIDENCE / "images" / "manifest.json")
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        self.assertIn('"status": "PASS"', done.stdout)


if __name__ == "__main__":
    unittest.main()
