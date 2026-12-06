"""Prepare one player package from sealed baseline and explicit resource rows.

This copies existing text deltas; it does not select resources, build an EXE,
install a game, or grant game acceptance. Input roots remain in an outside receipt.
"""
from __future__ import annotations

import argparse
from copy import deepcopy
import json
from pathlib import Path
import shutil

from rUGP.packaging.build_photon_cn_beta01 import artifact, assert_no_absolute_paths, verify_file
from rUGP.tools.images.integrate_bundle import safe_target

SCHEMA = "photon-resource-package-rebuild/v1"
MANIFEST = "package_manifest.20260910.json"
SEAL = "package_seal.20260910.json"
STATUS = "PASS_FULL_CLEAN_20260910_PACKAGE_SEALED"
INSTALLER = Path(__file__).parent / "windows/Install-PhotonCN.ps1"
OVERLAYS = {"pf": "photonflowers11.rio.ruo1", "pm": "photonmelodies11.rio.ruo1"}


def _inside(root: Path, relative: str) -> Path:
    path = root / safe_target(relative)
    if not path.resolve().is_relative_to(root.resolve()):
        raise ValueError("input path escapes its declared root")
    return path


def _checked(root: Path, spec: dict, label: str) -> Path:
    path = _inside(root, spec["path"])
    verify_file(path, spec["bytes"], spec["sha256"].upper(), label)
    return path


def _json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8-sig"))


def _write(path: Path, value: dict) -> None:
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def _unique(paths: list[str]) -> None:
    """Reject duplicate, differently cased and file/directory Windows aliases."""
    names, prefixes = set(), {}
    for value in paths:
        safe_target(value)
        folded = value.casefold()
        if folded in names:
            raise ValueError("duplicate or Windows case alias: " + value)
        names.add(folded)
        parts = value.split("/")
        for length in range(1, len(parts) + 1):
            prefix = "/".join(parts[:length])
            key = prefix.casefold()
            if key in prefixes and prefixes[key] != prefix:
                raise ValueError("Windows directory case alias: " + value)
            prefixes[key] = prefix
    for value in paths:
        parts = value.casefold().split("/")
        if any("/".join(parts[:n]) in names for n in range(1, len(parts))):
            raise ValueError("file/directory target alias: " + value)


def prepare(spec: dict, root: Path, output: Path, receipt: Path) -> dict:
    """Copy and reseal one explicit package; never discover files by traversal."""
    if spec.get("schema") != SCHEMA or spec.get("game") not in OVERLAYS:
        raise ValueError("unsupported rebuild contract/game")
    for field in ("version", "package_id", "build_id"):
        if not isinstance(spec.get(field), str) or not spec[field].strip():
            raise ValueError("explicit " + field + " is required")
    root, output, receipt = root.resolve(), output.resolve(), receipt.resolve()
    baseline_root = (root / spec["baseline"]["root"]).resolve()
    bundle_root = (root / spec["resources"]["root"]).resolve()
    if output.exists() or receipt.exists():
        raise ValueError("output directory and outside receipt must be new")
    if receipt.is_relative_to(output) or output.is_relative_to(receipt):
        raise ValueError("receipt must stay outside the public package")
    if any(output.is_relative_to(p) or p.is_relative_to(output) for p in (baseline_root, bundle_root)):
        raise ValueError("output must be separate from both input roots")
    if any(receipt.is_relative_to(p) for p in (baseline_root, bundle_root)):
        raise ValueError("receipt must not modify either input root")
    baseline_path = _checked(baseline_root, spec["baseline"]["manifest"], "baseline manifest")
    seal_path = _checked(baseline_root, spec["baseline"]["seal"], "baseline seal")
    base, seal = _json(baseline_path), _json(seal_path)
    if (base.get("schema") != "photon-player-package/v1" or base.get("status") != STATUS
            or base["game"].lower() != spec["game"] or seal.get("status") != "PASS"
            or seal["package_id"] != base["package_id"]):
        raise ValueError("baseline package/seal/game protocol differs")
    if _checked(baseline_root, seal["manifest"], "sealed manifest").resolve() != baseline_path.resolve():
        raise ValueError("seal addresses a different manifest")
    _checked(baseline_root, seal["installer"], "baseline installer")
    resource_path = _checked(bundle_root, spec["resources"]["manifest"], "resource manifest")
    resource = _json(resource_path)
    if (resource.get("schema") != "photon-resource-integration/v1"
            or resource.get("status") != "isolated_resource_test_bundle"
            or resource.get("unresolved")):
        raise ValueError("resource integration did not finish with the required protocol")
    _unique([r["target"] for r in base["archives"] + base["files"]])
    counts = base["counts"]
    if (counts["package_payload_files"] != len(base["archives"]) + len(base["files"])
            or counts["final_files"] != len(base["files"])
            or counts["patch_bytes"] != sum(r["patch"]["bytes"] for r in base["archives"])):
        raise ValueError("baseline payload inventory/counts differ")
    package_paths = [r["patch"]["path"] for r in base["archives"]]
    package_paths += [r["payload"]["path"] for r in base["files"]]
    _unique(package_paths)
    source_rows = [r for r in resource["files"] if r["game"] == spec["game"]]
    if not source_rows:
        raise ValueError("resource manifest has no rows for selected game")
    _unique([r["path"] for r in source_rows])
    incoming = {r["path"]: r for r in source_rows}
    if set(incoming) & {r["target"] for r in base["archives"]}:
        raise ValueError("resource file conflicts with an inherited text archive")
    copies = {}
    for rows, field, prefix in ((base["archives"], "patch", "patches/"), (base["files"], "payload", "files/")):
        for row in rows:
            payload = row[field]
            if not payload["path"].startswith(prefix):
                raise ValueError("baseline payload is outside " + prefix)
            if field == "payload" and row["target"] in incoming:
                # Its sealed identity remains an allowed upgrade base. Only the
                # replacement will be copied into this package.
                continue
            copies[payload["path"]] = _checked(baseline_root, payload, "baseline payload")
    manifest = deepcopy(base)
    files = {r["target"]: r for r in manifest["files"]}
    # Include archive targets so even a differently cased collision is rejected.
    combined = {r["target"] for r in base["archives"] + base["files"]} | set(incoming)
    _unique(sorted(combined))
    for target, row in incoming.items():
        existing = files.get(target)
        asset = target.startswith("PhotonR2Assets/")
        if not asset and not (existing and target in ("Ages3ResT.dll", OVERLAYS[spec["game"]])):
            raise ValueError("resource target is not an asset or existing runtime/overlay: " + target)
        source = _inside(bundle_root, "files/" + spec["game"] + "/" + target)
        verify_file(source, row.get("bytes", source.stat().st_size) if source.is_file() else 0,
                    row["sha256"].upper(), "resource payload")
        if existing:
            previous = dict(exists=True, bytes=existing["payload"]["bytes"], sha256=existing["payload"]["sha256"])
            accepted = existing.setdefault("accepted_bases", [])
            if not any(a.get("exists") is True and a.get("bytes") == previous["bytes"]
                       and a.get("sha256", "").upper() == previous["sha256"].upper() for a in accepted):
                accepted.append(previous)
            relative = existing["payload"]["path"]
        else:
            relative = "files/" + target
            existing = dict(target=target, category="asset", before=dict(exists=False),
                            accepted_bases=[dict(exists=False)])
            manifest["files"].append(existing)
            files[target] = existing
        copies[relative] = source
        existing["payload"] = dict(path=relative, bytes=source.stat().st_size, sha256=row["sha256"].upper())
    _unique(list(copies))
    manifest.update(version=spec["version"], package_id=spec["package_id"], build_id=spec["build_id"],
                    status=STATUS, game_acceptance="AWAITING_USER_GAME_ACCEPTANCE",
                    resource_manifest_sha256=spec["resources"]["manifest"]["sha256"].upper())
    manifest["counts"] = dict(package_payload_files=len(manifest["archives"]) + len(manifest["files"]),
        final_files=len(manifest["files"]), patch_bytes=sum(r["patch"]["bytes"] for r in manifest["archives"]),
        asset_files=sum(r["category"] == "asset" for r in manifest["files"]))
    assert_no_absolute_paths(manifest)
    output.mkdir(parents=True, exist_ok=False)
    for relative, source in copies.items():
        destination = output / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
    for rows, field in ((manifest["archives"], "patch"), (manifest["files"], "payload")):
        for row in rows:
            _checked(output, row[field], "prepared payload")
    for target, row in incoming.items():
        if files[target]["payload"]["sha256"].upper() != row["sha256"].upper():
            raise ValueError("resource row was not included in package")
    _write(output / MANIFEST, manifest)
    shutil.copyfile(INSTALLER, output / "Install-PhotonCN.ps1")
    _write(output / SEAL, dict(package_id=manifest["package_id"], status="PASS",
        manifest=artifact(output / MANIFEST, output), installer=artifact(output / "Install-PhotonCN.ps1", output)))
    report = dict(schema=SCHEMA, status="prepared-package-bytes-exact", game=spec["game"],
        package_id=spec["package_id"], build_id=spec["build_id"], baseline_root=str(baseline_root),
        bundle_root=str(bundle_root), output=str(output), baseline_manifest=spec["baseline"]["manifest"],
        resource_manifest=spec["resources"]["manifest"], resource_files=len(incoming),
        manifest=artifact(output / MANIFEST, output), seal=artifact(output / SEAL, output),
        game_acceptance=manifest["game_acceptance"], exe_built=False, game_installed=False)
    receipt.parent.mkdir(parents=True, exist_ok=True)
    _write(receipt, report)
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("manifest", "output", "receipt"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    report = prepare(_json(args.manifest), args.manifest.resolve().parent, args.output, args.receipt)
    print(json.dumps(dict(status=report["status"], resource_files=report["resource_files"],
                          game_acceptance=report["game_acceptance"])))


if __name__ == "__main__":
    main()
