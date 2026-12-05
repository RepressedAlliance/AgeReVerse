"""Apply an approved Photon r54 menu delta to the matching r55 combined candidate."""

import argparse
import json
import mmap
from collections import defaultdict
from pathlib import Path
from shutil import copyfileobj
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile

from build_menu_candidate import (
    CHUNK, DLL, INSTALLER, MANIFEST, SEAL, TITLES, VERSION, compile_installer,
    describe, digest_file, executable_parts, fail, json_bytes, patch_runtime, sha, verify,
)

BASELINE_HASHES = {
    "PF": "3E86668ED0614DA8D55120FFDA1463CEE8F732091728A63B07D40FB383F1FA82",
    "PM": "364F47BA52FDB9E46EEB0806173E4BBAD1D87BBF30F5406F8009A36AC0C549C5",
}
APPROVED_HASHES = {
    "PF": "74BAA98EBA6C1B9D73265A92E0F4B03B1D7FF10F30FB6622CA01A8C68C13924B",
    "PM": "496FDC9EF5C29A5CC3C1AD142C2964210954CCA107F618646E68314C237F8BBB",
}


def read_delta(game):
    delta_path = Path(__file__).with_name(game + ".json")
    delta = json.loads(delta_path.read_bytes())
    fail(delta["game"] == game, "Menu delta for a different game")
    images = {}
    for row in delta["images"]:
        name = row["member"]
        raw = (delta_path.parent / row["file"]).read_bytes()
        fail(name.startswith("files/PhotonR2Assets/") and name.endswith(".png"),
             ("Unexpected menu target", name))
        fail(name not in images and sha(raw) == row["after_sha256"].upper(),
             ("Duplicate or modified reviewed image", name))
        images[name] = dict(row, data=raw)
    return images


def prepare_payload(base, game, images, payload, *, baseline_revision="r55", revision="r56", formal=False):
    with ZipFile(base) as old:
        names = old.namelist()
        fail(len(names) == len(set(names)), "Duplicate baseline package members")
        manifest_raw = old.read(MANIFEST)
        manifest = json.loads(manifest_raw)
        seal = json.loads(old.read(SEAL))
        fail(manifest["game"] == game and manifest["version"] == VERSION, "Wrong baseline manifest")
        fail(seal["package_id"] == manifest["package_id"]
             and seal["manifest"] == describe(MANIFEST, manifest_raw)
             and seal["installer"] == describe(INSTALLER, old.read(INSTALLER)), "Wrong baseline seal")

        ownership_name = manifest["patch_owned_files"]["path"]
        ownership_raw = old.read(ownership_name)
        fail(manifest["patch_owned_files"] == describe(ownership_name, ownership_raw),
             "Wrong baseline patch ownership")
        ownership = json.loads(ownership_raw)
        fail(ownership["game"] == game, "Wrong game in patch ownership")
        owned = {row["target"]: row for row in ownership["entries"]}
        fail(len(owned) == len(ownership["entries"]), "Duplicate ownership entries")
        rows = {row["payload"]["path"]: row for row in manifest["files"]}
        fail(len(rows) == len(manifest["files"]), "Duplicate manifest payload members")
        indexed = defaultdict(set)
        for name, row in rows.items():
            if name.endswith(".png"):
                indexed[row["payload"]["sha256"].upper()].add(name)
        old_runtime = old.read(DLL)
        fail(rows[DLL]["payload"] == describe(DLL, old_runtime), "Wrong baseline DLL")
        dll, fields = patch_runtime(old_runtime, old, images, indexed)
        replacements = {name: row["data"] for name, row in images.items()}
        replacements[DLL] = dll

        fail(replacements.keys() <= rows.keys(), "Missing payload row")
        for name, raw in replacements.items():
            row = rows[name]
            old_payload = row["payload"]
            if name in images:
                fail(old_payload["sha256"].upper() == images[name]["before_sha256"].upper(),
                     ("Wrong baseline manifest SHA", name))
            fingerprint = {"bytes": old_payload["bytes"], "sha256": old_payload["sha256"]}
            accepted = dict(exists=True, **fingerprint)
            if accepted not in row["accepted_bases"]:
                row["accepted_bases"].append(accepted)
            new_payload = describe(name, raw)
            row["payload"] = new_payload
            if name != DLL:
                entry = owned[row["target"]]
                fail(not entry["retired"] and fingerprint in entry["signatures"],
                     ("Missing active ownership signature for prior image", name))
                signature = {"bytes": new_payload["bytes"], "sha256": new_payload["sha256"]}
                if signature not in entry["signatures"]:
                    entry["signatures"].append(signature)

        replacements[ownership_name] = json_bytes(ownership)
        manifest["patch_owned_files"] = describe(ownership_name, replacements[ownership_name])
        resource_index = {
            "baseline_resource_manifest_sha256": manifest["resource_manifest_sha256"],
            "updated_members": [rows[name]["payload"] for name in sorted(images)],
        }
        manifest["resource_manifest_sha256"] = sha(json_bytes(resource_index))
        if formal:
            manifest["version"] = "BETA 0.2.0"
        for key in ("build_id", "package_id"):
            suffix = "-" + baseline_revision
            fail(manifest[key].endswith(suffix), ("Unexpected build suffix", key))
            manifest[key] = manifest[key].removesuffix(suffix) + ("" if formal else "-" + revision)
        replacements[MANIFEST] = json_bytes(manifest)
        seal["package_id"] = manifest["package_id"]
        seal["manifest"] = describe(MANIFEST, replacements[MANIFEST])
        replacements[SEAL] = json_bytes(seal)

        with ZipFile(payload, "x", ZIP_DEFLATED, compresslevel=3) as new:
            for info in old.infolist():
                name = info.filename
                if name in replacements:
                    new.writestr(info, replacements[name])
                else:
                    with old.open(info) as origin, new.open(info, "w") as target:
                        copyfileobj(origin, target, CHUNK)
    return replacements, fields, old_runtime, resource_index


def compare_approved(approved, output, images, old_runtime, fields):
    with ZipFile(approved) as reference, ZipFile(output) as actual:
        readback = []
        for name, row in sorted(images.items()):
            data = actual.read(name)
            fail(data == reference.read(name) == row["data"], ("Approved menu PNG differs", name))
            readback.append({
                "id": row["id"], "group": row["group"], **describe(name, data),
            })

        new_runtime = actual.read(DLL)
        approved_runtime = reference.read(DLL)
        recovered = bytearray(new_runtime)
        for field in fields:
            before = bytes.fromhex(field["before"])
            after = bytes.fromhex(field["after"])
            fail(after in approved_runtime, ("Approved DLL lacks PNG/pixel hash pair", field["after"]))
            for start in field["offsets"]:
                end = start + len(after)
                fail(recovered[start:end] == after, ("PNG/pixel hash pair differs on readback", start))
                recovered[start:end] = before
        fail(recovered == old_runtime, "Runtime bytes outside image integrity table differ from r55")
    return new_runtime, readback


def build(game, base, approved, source, output, evidence, csc):
    fail(digest_file(base) == BASELINE_HASHES[game], "Unexpected r55 baseline SHA-256")
    fail(digest_file(approved) == APPROVED_HASHES[game], "Unexpected approved B installer SHA-256")
    images = read_delta(game)
    with base.open("rb") as handle, mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        strings = executable_parts(mapped)[3][b"#Strings"]
    modules = [item.decode("utf-8") for item in strings.split(b"\0") if item.endswith(b".exe")]
    fail(len(modules) == 1 and Path(modules[0]).name == modules[0], "Unexpected installer module")
    destination = output / f"{TITLES[game]}_汉化补丁_BETA_0.2.0_候选_r56.exe"
    fail(not destination.exists(), ("Output exists", str(destination)))
    evidence.mkdir(parents=True, exist_ok=False)
    with TemporaryDirectory(prefix=game + "-", dir=evidence) as scratch:
        work = Path(scratch)
        payload = work / "payload.zip"
        result = work / modules[0]
        replacements, fields, old_runtime, index = prepare_payload(base, game, images, payload)
        print(game, len(images), "menu members;", len(fields), "distinct PNG/pixel hash pairs", flush=True)
        compile_installer(csc, source, work, payload, result)
        unchanged = verify(base, result, replacements, work)
        dll, readback = compare_approved(approved, result, images, old_runtime, fields)
        receipt = {
            "game": game, "package": destination.name, "sha256": digest_file(result),
            "baseline_r55_sha256": BASELINE_HASHES[game],
            "approved_r54_menu_sha256": APPROVED_HASHES[game],
            "baseline_dll_sha256": sha(old_runtime), "dll_sha256": sha(dll),
            "changed_members": [describe(name, raw) for name, raw in sorted(replacements.items())],
            "unchanged_member_count": unchanged, "managed_installer_methods_unchanged": True,
            "reversed_image_hash_pairs_recover_entire_r55_dll": True,
            "runtime_image_checksum_fields": fields, "approved_menu_readback": readback,
            "offline_installer_verify": True,
        }
        (evidence / "候选回执.json").write_bytes(json_bytes(receipt))
        (evidence / "资源增量索引.json").write_bytes(json_bytes(index))
        (evidence / "安装器离线验证.json").write_bytes((work / "安装器离线验证.json").read_bytes())
        result.rename(destination)
        print(game, "PASS", len(readback), "approved PNG readbacks;", unchanged,
              "unchanged members;", receipt["sha256"], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, choices=tuple(TITLES))
    for name in ("baseline", "approved", "source", "output", "evidence"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--csc", type=Path,
                        default=Path("C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe"))
    args = parser.parse_args()
    build(args.game, args.baseline.resolve(strict=True), args.approved.resolve(strict=True),
          args.source.resolve(strict=True), args.output.resolve(strict=True), args.evidence.resolve(),
          args.csc)


if __name__ == "__main__":
    main()
