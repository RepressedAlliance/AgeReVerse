"""Synthetic package inheritance and explicit resource replacement only."""
from copy import deepcopy
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from rUGP.packaging.build_photon_cn_beta01 import artifact, make_patch
from rUGP.packaging.rebuild_photon_resources import MANIFEST, SEAL, STATUS, SCHEMA, INSTALLER, prepare


class RebuildResourcePackageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.base = self.root / "baseline"
        self.bundle = self.root / "bundle"
        self.base.mkdir()
        self.bundle.mkdir()
        clean, final = self.root / "clean.rio", self.root / "final.rio"
        clean.write_bytes(bytes(8192))
        final.write_bytes(b"text" + bytes(8188))
        delta = make_patch(clean, final, self.base / "patches/text.bin", "synthetic text")
        delta["patch"]["path"] = "patches/text.bin"
        archive = dict(target="photonmelodies11.rio", before=artifact(clean, self.root),
                       after=artifact(final, self.root), accepted_bases=[], **delta)
        self.old = {"Ages3ResT.dll": b"old-runtime", "photonmelodies11.rio.ruo1": b"old-overlay",
                    "PhotonR2Assets/v6/one.png": b"old-png", "font.ttf": b"inherited-font"}
        files = []
        for target, data in self.old.items():
            path = self.put(self.base / "files" / target, data)
            files.append(dict(target=target, category="asset" if target.startswith("PhotonR2Assets/") else "fixed",
                before=dict(exists=False), accepted_bases=[dict(exists=False)], payload=artifact(path, self.base)))
        manifest = dict(schema="photon-player-package/v1", status=STATUS, package_id="synthetic-old",
            game="PM", version="old", game_title="Synthetic PM", process_name="SyntheticOnly",
            install_directory="Synthetic PM", exe="synthetic.exe", appid="889710", asset_root="PhotonR2Assets",
            archives=[archive], files=files, counts=dict(package_payload_files=5, final_files=4,
            patch_bytes=delta["patch"]["bytes"], asset_files=1))
        self.doc(self.base / MANIFEST, manifest)
        shutil.copyfile(INSTALLER, self.base / "Install-PhotonCN.ps1")
        self.reseal()
        self.new = {"Ages3ResT.dll": b"new-runtime", "photonmelodies11.rio.ruo1": b"new-overlay",
                    "PhotonR2Assets/v6/one.png": b"new-png", "PhotonR2Assets/v6/new.png": b"new-asset"}
        resource_files = []
        for target, data in self.new.items():
            path = self.put(self.bundle / "files/pm" / target, data)
            identity = artifact(path, self.bundle)
            resource_files.append(dict(game="pm", path=target, sha256=identity["sha256"].lower()))
        self.resource = dict(schema="photon-resource-integration/v1", status="isolated_resource_test_bundle",
                             files=resource_files, installed=False, player_patch=False)
        self.save_resource()
        self.spec = dict(schema=SCHEMA, game="pm", version="TEST ONLY", package_id="synthetic-new", build_id="fixture-1",
            baseline=dict(root="baseline", manifest=artifact(self.base / MANIFEST, self.base),
                          seal=artifact(self.base / SEAL, self.base)),
            resources=dict(root="bundle", manifest=artifact(self.bundle / "resource-manifest.json", self.bundle)))
        self.output = self.root / "prepared"
        self.receipt = self.root / "receipts/result.json"

    @staticmethod
    def doc(path, value):
        path.write_text(json.dumps(value, indent=2), encoding="utf-8")

    @staticmethod
    def put(path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def reseal(self):
        self.doc(self.base / SEAL, dict(package_id="synthetic-old", status="PASS",
            manifest=artifact(self.base / MANIFEST, self.base), installer=artifact(self.base / "Install-PhotonCN.ps1", self.base)))

    def save_resource(self):
        self.doc(self.bundle / "resource-manifest.json", self.resource)
        if hasattr(self, "spec"):
            self.spec["resources"]["manifest"] = artifact(self.bundle / "resource-manifest.json", self.bundle)

    def run_prepare(self):
        return prepare(self.spec, self.root, self.output, self.receipt)

    def test_inherits_text_and_files_replaces_runtime_overlay_assets_and_reseals(self):
        original = json.loads((self.base / MANIFEST).read_text())
        self.put(self.base / "files/unlisted.txt", b"must never be imported")
        self.put(self.bundle / "files/pm/PhotonR2Assets/unlisted.png", b"must never be imported")
        report = self.run_prepare()
        actual = json.loads((self.output / MANIFEST).read_text())
        self.assertEqual(actual["archives"], original["archives"])
        self.assertEqual((self.output / "patches/text.bin").read_bytes(), (self.base / "patches/text.bin").read_bytes())
        self.assertEqual((self.output / "files/font.ttf").read_bytes(), self.old["font.ttf"])
        rows = {r["target"]: r for r in actual["files"]}
        for target, data in self.new.items():
            self.assertEqual((self.output / rows[target]["payload"]["path"]).read_bytes(), data)
            if target in self.old:
                previous = dict(exists=True, **{k: v for k, v in next(r for r in original["files"] if r["target"] == target)["payload"].items() if k != "path"})
                self.assertIn(previous, rows[target]["accepted_bases"])
                self.assertEqual(rows[target]["before"], dict(exists=False))
        self.assertFalse((self.output / "files/unlisted.txt").exists())
        self.assertFalse((self.output / "files/PhotonR2Assets/unlisted.png").exists())
        self.assertEqual(actual["status"], STATUS)
        self.assertEqual(actual["game_acceptance"], "AWAITING_USER_GAME_ACCEPTANCE")
        self.assertNotIn(str(self.root), (self.output / MANIFEST).read_text())
        self.assertEqual(Path(json.loads(self.receipt.read_text(encoding="utf-8"))["baseline_root"]), self.base.resolve())
        self.assertEqual((self.output / "Install-PhotonCN.ps1").read_bytes(), INSTALLER.read_bytes())
        seal = json.loads((self.output / SEAL).read_text())
        self.assertEqual(seal["manifest"], artifact(self.output / MANIFEST, self.output))
        self.assertEqual(report["resource_files"], 4)
        self.assertEqual(actual["counts"]["package_payload_files"], 6)
        # Exercise the current installer protocol without installing anything.
        # The installer is Windows-only (it checks paths with backslashes).
        powershell = shutil.which("pwsh")
        if powershell and os.name == "nt" and os.environ.get("RUGP_SKIP_PLAYER_INSTALLER") != "1":
            result = subprocess.run([powershell, "-NoProfile", "-NonInteractive", "-File",
                str(self.output / "Install-PhotonCN.ps1"), "-Action", "VerifyPackage"],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_missing_or_drifted_inputs_fail_before_output(self):
        for field in ("baseline-payload", "resource-payload", "resource-manifest", "baseline-seal"):
            with self.subTest(field=field):
                path = {"baseline-payload": self.base / "files/font.ttf",
                        "resource-payload": self.bundle / "files/pm/Ages3ResT.dll",
                        "resource-manifest": self.bundle / "resource-manifest.json",
                        "baseline-seal": self.base / SEAL}[field]
                old = path.read_bytes()
                path.write_bytes(old + b"drift")
                with self.assertRaises((ValueError, RuntimeError)):
                    self.run_prepare()
                self.assertFalse(self.output.exists())
                path.write_bytes(old)
        self.resource["files"].append(dict(game="pm", path="PhotonR2Assets/missing.png", sha256="00" * 32))
        self.save_resource()
        with self.assertRaises((ValueError, RuntimeError)):
            self.run_prepare()
        self.assertFalse(self.output.exists())
        self.spec["resources"]["manifest"]["path"] = "missing.json"
        with self.assertRaises((ValueError, RuntimeError)):
            self.run_prepare()

    def test_superseded_payload_can_remain_archived(self):
        before = self.base / "files/Ages3ResT.dll"
        original = artifact(before, self.base)
        before.rename(before.with_suffix(".archived"))
        self.run_prepare()
        prepared = json.loads((self.output / MANIFEST).read_text())
        old_shape = dict(exists=True, bytes=original["bytes"], sha256=original["sha256"])
        runtime = next(row for row in prepared["files"] if row["target"] == "Ages3ResT.dll")
        self.assertIn(old_shape, runtime["accepted_bases"])
        self.assertEqual((self.output / runtime["payload"]["path"]).read_bytes(),
                         (self.bundle / "files/pm/Ages3ResT.dll").read_bytes())

    def test_windows_aliases_traversal_and_unauthorized_new_files_rejected(self):
        originals = deepcopy(self.resource["files"])
        for bad in ("ages3rest.dll", "PhotonR2Assets/v6/ONE.png", "photonr2assets/v6/other.png",
                    "PhotonR2Assets/v6/one.png/child", "../escape", "PhotonR2Assets/CON.png",
                    "PhotonR2Assets/v6/one.png.", "PhotonR2Assets/ads:stream", "new.dll", "new.rio.ruo1"):
            with self.subTest(path=bad):
                self.resource["files"] = originals + [dict(game="pm", path=bad, sha256="00" * 32)]
                self.save_resource()
                with self.assertRaises((ValueError, RuntimeError)):
                    self.run_prepare()
                self.assertFalse(self.output.exists())

    def test_seal_game_status_output_and_receipt_contracts(self):
        for update in (dict(game="pf"), dict(build_id="")):
            with self.subTest(update=update):
                spec = deepcopy(self.spec)
                spec.update(update)
                with self.assertRaises(ValueError):
                    prepare(spec, self.root, self.output, self.receipt)
        self.resource["status"] = "incomplete"
        self.save_resource()
        with self.assertRaises(ValueError):
            self.run_prepare()
        self.resource["status"] = "isolated_resource_test_bundle"
        self.save_resource()
        with self.assertRaises(ValueError):
            prepare(self.spec, self.root, self.output, self.output / "receipt.json")
        self.output.mkdir()
        with self.assertRaises(ValueError):
            self.run_prepare()

    def test_pf_uses_its_own_existing_overlay(self):
        base = json.loads((self.base / MANIFEST).read_text())
        base["game"] = "PF"
        base["archives"][0]["target"] = "photonflowers11.rio"
        for row in base["files"]:
            if row["target"] == "photonmelodies11.rio.ruo1":
                row["target"] = "photonflowers11.rio.ruo1"
        self.doc(self.base / MANIFEST, base)
        self.reseal()
        self.spec["game"] = "pf"
        self.spec["baseline"].update(manifest=artifact(self.base / MANIFEST, self.base), seal=artifact(self.base / SEAL, self.base))
        for row in self.resource["files"]:
            old = row["path"]
            row["game"] = "pf"
            row["path"] = old.replace("photonmelodies11", "photonflowers11")
            self.put(self.bundle / "files/pf" / row["path"], (self.bundle / "files/pm" / old).read_bytes())
        self.save_resource()
        self.assertEqual(self.run_prepare()["game"], "pf")


if __name__ == "__main__":
    unittest.main()
