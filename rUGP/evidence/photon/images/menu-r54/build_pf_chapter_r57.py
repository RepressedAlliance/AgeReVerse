"""Integrate an approved Photonflowers chapter-title delta."""

import argparse
import json
import mmap
from collections import defaultdict
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from build_menu_candidate import (
    DLL, TITLES, compile_installer, describe, digest_file, digest_stream,
    executable_parts, fail, json_bytes, sha, verify,
)
from build_menu_merge import prepare_payload


PF_R56_SHA = "43F0FF1A5C47CBEAFF57D224403C5AF9640B46C259B41D5987E6BD2FAADE2D6B"
PF_R57_SHA = "B6C19BB5452727B4D255C9E674113C17BE6609B2509ED58161DFC15C058FF712"
PF_R58_SHA = "24D35A57681A87ED23F5B86F9F25139E70D20866B6B3E9604A48CC9C896F1CA6"
PM_R56_SHA = "C3FA738C8B3770A869EF300159171CB1C9B74A56B57AEDA56FE471388446EACB"
MEMBER_PREFIX = "files/PhotonR2Assets/v6/sidecars/PF/"


def load_images(manifest, expected_ids, approved_dir):
    delta = Path(__file__).with_name(manifest)
    rows = json.loads(delta.read_bytes())
    fail(rows["game"] == "PF", "Expected PF delta")
    images = {}
    for row in rows["images"]:
        name = row["member"]
        fail(name.startswith(MEMBER_PREFIX) and name.endswith(".png") and name not in images,
             ("Unexpected or duplicate image member", name))
        path = delta.parent / row["file"]
        raw = path.read_bytes()
        fail(sha(raw) == row["after_sha256"], ("Reviewed PNG fingerprint differs", path))
        if approved_dir is not None:
            source_dir = approved_dir / "赎罪" if row["id"] in {"G1274", "G454"} else approved_dir
            fail((source_dir / path.name).read_bytes() == raw, ("B-line handoff differs", path.name))
        images[name] = dict(row, data=raw)
    fail({row["id"] for row in images.values()} == expected_ids,
         ("Unexpected image IDs", manifest))
    return images


def audit_aliases(package, old_images, images, *, expected):
    wanted = {row["after_sha256"] for row in images.values()}
    wanted.update(sha(raw) for raw in old_images.values())
    sizes = {len(raw) for raw in old_images.values()}
    sizes.update(len(row["data"]) for row in images.values())
    basenames = {Path(name).name for name in images}
    matches = defaultdict(list)
    named_matches = []
    with ZipFile(package) as payload:
        for member in payload.infolist():
            if Path(member.filename).name in basenames:
                named_matches.append(member.filename)
            if member.file_size in sizes:
                with payload.open(member) as entry:
                    fingerprint = digest_stream(entry)
                if fingerprint in wanted:
                    matches[fingerprint].append(member.filename)
    matched_paths = {name for names in matches.values() for name in names}
    fail(matched_paths == expected == set(named_matches),
         ("Unexpected image alias", str(package), matches, named_matches))
    return {
        "members_scanned": len(payload.infolist()),
        "matching_basenames": sorted(named_matches),
        "matching_image_bytes": {key: sorted(names) for key, names in sorted(matches.items())},
    }


def build(base, pm, source, output, evidence, csc, approved_dir, revision="r57"):
    chapter_titles = ("PF-chapter-r57.json", "unchanged_r57_chapter_title_members",
                      {"G1277", "G458", "G1274", "G454"})
    sakura_banners = ("PF-sakura-logo.json", "unchanged_sakura_banner_members", {"G449", "G452"})
    if revision == "r59":
        baseline_revision, baseline_sha = "r58", PF_R58_SHA
        manifest, expected_ids, expected_count = "PF-sakura-full-titles.json", {"G1272", "G1273"}, 4
        protected_groups = [chapter_titles, sakura_banners]
    elif revision == "r58":
        baseline_revision, baseline_sha = "r57", PF_R57_SHA
        manifest, expected_ids, expected_count = "PF-sakura-logo.json", {"G449", "G452"}, 2
        protected_groups = [chapter_titles]
    else:
        baseline_revision, baseline_sha = "r56", PF_R56_SHA
        manifest, expected_ids, expected_count = chapter_titles[0], chapter_titles[2], 8
        # r56 is protected against its own banner mappings, before the r58 art changes.
        protected_groups = [("PF.json", sakura_banners[1], sakura_banners[2])]
    fail(digest_file(base) == baseline_sha, f"Unexpected PF {baseline_revision} fingerprint")
    fail(digest_file(pm) == PM_R56_SHA, "Unexpected PM r56 fingerprint")
    images = load_images(manifest, expected_ids, approved_dir)
    fail(len(images) == expected_count, ("Unexpected member count", manifest, len(images)))
    with ZipFile(base) as prior:
        old_images = {name: prior.read(name) for name in images}
    aliases = {
        f"PF_{baseline_revision}": audit_aliases(base, old_images, images, expected=set(images)),
        "PM_r56": audit_aliases(pm, old_images, images, expected=set()),
    }
    with base.open("rb") as handle, mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ) as data:
        strings = executable_parts(data)[3][b"#Strings"]
    modules = [item.decode("utf-8") for item in strings.split(b"\0") if item.endswith(b".exe")]
    fail(len(modules) == 1 and Path(modules[0]).name == modules[0], "Unexpected installer module")
    destination = output / f"{TITLES['PF']}_汉化补丁_BETA_0.2.0_候选_{revision}.exe"
    fail(not destination.exists(), ("Output exists", str(destination)))
    evidence.mkdir(parents=True, exist_ok=False)
    with TemporaryDirectory(prefix="PF-", dir=evidence) as scratch:
        work = Path(scratch)
        payload, exe = work / "payload.zip", work / modules[0]
        replacements, fields, old_runtime, index = prepare_payload(
            base, "PF", images, payload, baseline_revision=baseline_revision, revision=revision,
        )
        checksum_pairs = {row["before_sha256"] for row in images.values()}
        fail(len(fields) == len(checksum_pairs) and len(replacements) == len(images) + 4,
             "Unexpected image/checksum change count")
        print(f"PF prepared: {len(images)} title members and {len(fields)} PNG/pixel hash pairs", flush=True)
        compile_installer(csc, source, work, payload, exe)
        unchanged = verify(base, exe, replacements, work)
        aliases[f"PF_{revision}"] = audit_aliases(exe, old_images, images, expected=set(images))

        with ZipFile(base) as prior, ZipFile(exe) as final:
            changed = []
            for name in sorted(replacements):
                previous, current = prior.read(name), final.read(name)
                fail(previous != current, ("Expected member changed", name))
                record = {"path": name, baseline_revision: describe(name, previous), revision: describe(name, current)}
                if name in images:
                    fail(current == images[name]["data"], ("Final PNG differs from approved art", name))
                    record["id"] = images[name]["id"]
                    record["approved_bytes_equal"] = True
                changed.append(record)

            runtime = final.read(DLL)
            recovered = bytearray(runtime)
            for field in fields:
                before, after = bytes.fromhex(field["before"]), bytes.fromhex(field["after"])
                for start in field["offsets"]:
                    end = start + len(after)
                    fail(recovered[start:end] == after, ("Wrong final checksum pair", start))
                    recovered[start:end] = before
            fail(recovered == old_runtime, "DLL differs outside PNG/decoded-pixel hash pairs")

            protected = {}
            for protected_manifest, protected_key, protected_ids in protected_groups:
                protected_delta = Path(__file__).with_name(protected_manifest)
                group = []
                for row in json.loads(protected_delta.read_bytes())["images"]:
                    if row["id"] not in protected_ids:
                        continue
                    name = row["member"]
                    raw = final.read(name)
                    fail(raw == prior.read(name), ("Unexpected protected title change", name))
                    group.append({"id": row["id"], **describe(name, raw)})
                fail({row["id"] for row in group} == protected_ids, "Missing protected title members")
                protected[protected_key] = group

        receipt = {
            "package": destination.name, "sha256": digest_file(exe),
            f"baseline_pf_{baseline_revision}_sha256": baseline_sha, "baseline_pm_r56_sha256": PM_R56_SHA,
            "changed_members": changed, "unchanged_member_count": unchanged,
            "approved_handoff_byte_comparison": approved_dir is not None,
            "image_alias_audit": aliases, **protected,
            "managed_installer_methods_unchanged": True,
            f"reversed_image_hash_pairs_recover_entire_{baseline_revision}_dll": True,
            "runtime_image_checksum_fields": fields, "offline_installer_verify": True,
        }
        (evidence / "候选回执.json").write_bytes(json_bytes(receipt))
        (evidence / "资源增量索引.json").write_bytes(json_bytes(index))
        (evidence / "安装器离线验证.json").write_bytes((work / "安装器离线验证.json").read_bytes())
        exe.rename(destination)
        print(f"PF PASS: {len(images)} approved PNG readbacks;", unchanged,
              "unchanged members; SHA-256", receipt["sha256"], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "pm", "source", "output", "evidence"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--revision", choices=("r57", "r58", "r59"), default="r57")
    parser.add_argument("--approved-dir", type=Path)
    parser.add_argument("--csc", type=Path,
                        default=Path("C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe"))
    args = parser.parse_args()
    build(args.baseline.resolve(strict=True), args.pm.resolve(strict=True), args.source.resolve(strict=True),
          args.output.resolve(strict=True), args.evidence.resolve(), args.csc, args.approved_dir, args.revision)


if __name__ == "__main__":
    main()
