"""Rebuild and verify a Photon 0.2.2 candidate from verified player packages."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from io import BytesIO
import json
import mmap
from pathlib import Path
from shutil import copyfileobj
import subprocess
import sys
from zipfile import ZIP_DEFLATED, ZipFile

from prepare import build, digest, root, zig

repo = root / "repo"
historical = repo / "rUGP/runtime/releases/photon-beta-0.1.3"
sys.path[:0] = [str(historical), str(repo / "rUGP/evidence/photon/images/menu-r54")]
from rebuild import finalize_candidate_runtime, read_only_data_range, sha256
from save_dialogue import enable, read_published_table
from build_menu_candidate import (
    CHUNK, DLL, MANIFEST, SEAL, INSTALLER, compile_installer, describe, executable_parts,
    json_bytes, png_bytes, sha, verify,
)

csc = Path("C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe")
# Previously installed 0.2.2 candidates can be upgraded in place.
previous_022 = {
    "pf": (1700864, "EC54D1F04750A33DE5760E5521DCEED5DFB76E95EE1AA2F6FAD4AA3303E8D4D9"),
    "pm": (3891712, "657787EE1F03F8FFD941071624159FBBC10C9C7471D96C1FDF83311EC131DA0A"),
}

def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))

def image_digests(installer, published, control, game):
    start, end = read_only_data_range(control)
    assert len(published) == len(control) and (start, end) == read_only_data_range(published)
    entries = {}
    with ZipFile(installer) as package:
        manifest = json.loads(package.read(MANIFEST))
        for row in manifest["files"]:
            item = row["payload"]
            member = item["path"]
            if not member.endswith(".png"):
                continue
            data = package.read(member)
            assert sha(data) == item["sha256"].upper()
            _, pixels = png_bytes(data)
            after = bytes.fromhex(sha(data) + sha(pixels))
            offset = published.find(after, start, end)
            while offset != -1:
                before = control[offset:offset + 64]
                if before != after:
                    entries[offset] = dict(offset=offset, before=before.hex(),
                                           after=after.hex(), member=member)
                offset = published.find(after, offset + 64, end)
    assert len(entries) == {"pf": 340, "pm": 385}[game], len(entries)
    snapshot = dict(sha256=sha256(published), linked_sha256=sha256(control),
                    image_digests=[entries[k] for k in sorted(entries)])
    assert finalize_candidate_runtime(control, snapshot, published) == published
    return snapshot

def build_runtime(game, stage, control, previous, snapshot, current_runtime):
    current_release = current_runtime / "releases/photon-beta-0.1.3"
    pins = read_json(current_release / "pins.json")
    assert digest(zig) == pins["zig_sha256"].upper()
    pin = pins[game]
    source = stage / "source"
    original = build / "source-021/rUGP/runtime"
    files = pin["inputs"] + [
        "include/photon_slot_chapter_names.h", "include/photon_slot_chapter_hook.h",
        "src/photon_speaker_policy.c",
    ]
    for name in files:
        old = original / name
        if old.is_file():
            new = source / name
            new.parent.mkdir(parents=True, exist_ok=True)
            new.write_bytes(old.read_bytes().replace(b"\r\n", b"\n"))
    subprocess.run(["git", "apply", str(current_release / f"{game}.sources.patch")],
                   cwd=source, check=True)
    for name in files:
        old, current, staged = original / name, current_runtime / name, source / name
        if not old.is_file() or not current.is_file():
            continue
        old_data = old.read_bytes().replace(b"\r\n", b"\n")
        new_data = current.read_bytes().replace(b"\r\n", b"\n")
        if old_data == new_data:
            continue
        git_merge = stage / "merge-inputs"
        git_merge.mkdir(exist_ok=True)
        old_file = git_merge / "base"
        new_file = git_merge / "current"
        old_file.write_bytes(old_data)
        new_file.write_bytes(new_data)
        staged.write_bytes(staged.read_bytes().replace(b"\r\n", b"\n"))
        merged = subprocess.run(["git", "merge-file", "-p", str(staged), str(old_file), str(new_file)],
                                capture_output=True, check=True)
        staged.write_bytes(merged.stdout)
    for name in ("photon_image_language_preference.h", "photon_japanese_menu_routes.h",
                 "photon_cr6ti_menu_decode.h", "photon_empty_slot_label.h"):
        header = current_runtime / "include" / name
        if header.is_file():
            (source / "include" / name).write_bytes(header.read_bytes().replace(b"\r\n", b"\n"))
    table = pin["beta_020_save_dialogue"]
    assert sha256(previous) == table["runtime_sha256"]
    rows, stats = read_published_table(previous, table, read_only_data_range(previous))
    enable(source, game, rows, stats)
    linked = stage / "linked/Ages3ResT.dll"
    subprocess.run([sys.executable, str(source / "build.py"), "--game", game, "--zig", str(zig),
                    "--output", str(linked), "--authorize-pinned-build", "--slot-chapter-names",
                    "--speaker-color-candidate", "--empty-slot-label"], cwd=repo, check=True)
    raw = linked.read_bytes()
    baseline = (build / "controls" / game / "013/Ages3ResT.dll").read_bytes()
    raw = finalize_candidate_runtime(raw, pin, baseline)
    result = stage / "Ages3ResT.dll"
    result.write_bytes(finalize_candidate_runtime(raw, snapshot, previous))
    print(game, "runtime", digest(result), flush=True)
    return result

def seal_payload(base, payload, dll, game):
    with ZipFile(base) as old:
        manifest = json.loads(old.read(MANIFEST))
        seal = json.loads(old.read(SEAL))
        assert seal["manifest"] == describe(MANIFEST, old.read(MANIFEST))
        assert seal["installer"] == describe(INSTALLER, old.read(INSTALLER))
        row, = (row for row in manifest["files"] if row["payload"]["path"] == DLL)
        assert row["payload"] == describe(DLL, old.read(DLL))
        prior = {"exists": True, "bytes": row["payload"]["bytes"], "sha256": row["payload"]["sha256"]}
        if prior not in row["accepted_bases"]:
            row["accepted_bases"].append(prior)
        size, prior_hash = previous_022[game]
        previous = {"exists": True, "bytes": size, "sha256": prior_hash}
        if previous not in row["accepted_bases"]:
            row["accepted_bases"].append(previous)
        new_dll = dll.read_bytes()
        row["payload"] = describe(DLL, new_dll)
        manifest.update(version="BETA 0.2.2", build_id="beta-0.2.2-empty-slot-label",
                        package_id=f"Photon-{manifest['game']}-BETA-0.2.2")
        manifest_data = json_bytes(manifest)
        seal.update(package_id=manifest["package_id"], manifest=describe(MANIFEST, manifest_data))
        replacements = {DLL: new_dll, MANIFEST: manifest_data, SEAL: json_bytes(seal)}
        with ZipFile(payload, "x", compression=ZIP_DEFLATED, compresslevel=3) as new:
            for info in old.infolist():
                name = info.filename
                if name in replacements:
                    new.writestr(info, replacements[name], compresslevel=3)
                else:
                    with old.open(name) as stream, new.open(info, "w") as target:
                        copyfileobj(stream, target, CHUNK)
        return replacements, manifest

def stage_runtime(game, stage, current_runtime):
    previous = build / "baseline" / (game + "020")
    m020 = read_json(previous / f"{game}-release-manifest.json")
    installer020 = previous / m020["installer"]
    release020 = (previous / "Ages3ResT.dll").read_bytes()
    control020 = (build / "controls" / game / "020/Ages3ResT.dll").read_bytes()
    stage.mkdir(parents=True)
    snapshot = image_digests(installer020, release020, control020, game)
    (stage / "image-digests.json").write_bytes(json_bytes(snapshot))
    return build_runtime(game, stage, control020, release020, snapshot, current_runtime)


def candidate(game, destination, source_commit, current_runtime):
    stage = destination / game
    dll = stage_runtime(game, stage, current_runtime)
    base = build / "baseline" / game
    m021 = read_json(base / f"{game}-release-manifest.json")
    original_installer = base / m021["installer"]
    payload = stage / "payload.zip"
    replacements, manifest = seal_payload(original_installer, payload, dll, game)
    with original_installer.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        strings = executable_parts(mapped)[3][b"#Strings"]
    module, = (item.decode("utf-8") for item in strings.split(b"\0") if item.endswith(b".exe"))
    assert Path(module).name == module
    compiled = stage / module
    compile_installer(csc, repo / "rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs",
                      stage, payload, compiled)
    unchanged = verify(original_installer, compiled, replacements, stage)
    assert unchanged == m021["unchanged_payload_members"]
    installer = stage / m021["installer"].replace("0.2.1", "0.2.2")
    compiled.rename(installer)
    asset = stage / m021["asset"].replace("0.2.1", "0.2.2")
    with ZipFile(base / m021["asset"]) as old, ZipFile(asset, "x", compression=ZIP_DEFLATED, compresslevel=3) as new:
        instructions = old.read("使用说明.txt")
        assert instructions.count(b"BETA 0.2.1") == 1
        new.writestr("使用说明.txt", instructions.replace(b"BETA 0.2.1", b"BETA 0.2.2"))
        new.write(installer, installer.name)
    with ZipFile(asset) as archive, archive.open(installer.name) as stream:
        from build_menu_candidate import digest_stream
        assert digest_stream(stream) == digest(installer)
    release = dict(game=game, title=m021["title"], version="BETA 0.2.2", source_commit=source_commit,
                   base_release_commit="9f2fe6e158f82fcadf4b57db0be026ec36acfae3",
                   asset=asset.name, sha256=digest(asset), bytes=asset.stat().st_size,
                   installer=installer.name, installer_sha256=digest(installer),
                   installer_bytes=installer.stat().st_size, runtime_dll_sha256=digest(dll),
                   base_runtime_dll_sha256=m021["runtime_dll_sha256"], base_zip_sha256=m021["sha256"],
                   managed_installer_code_equal_to_021=True, verify_passed=True,
                   changed_payload_members=list(replacements), unchanged_payload_members=unchanged,
                   build_id=manifest["build_id"], package_id=manifest["package_id"])
    m = stage / f"{game}-release-manifest.json"
    m.write_bytes(json_bytes(release))
    (stage / "SHA256SUMS").write_text(f"{release['sha256']}  {asset.name}\n{digest(m)}  {m.name}\n",
                                    encoding="utf-8", newline="\n")
    print(game, "verified", asset.name, release["sha256"], flush=True)

def release_source(ref, destination):
    commit = subprocess.check_output(
        ["git", "rev-parse", "--verify", f"{ref}^{{commit}}"], cwd=repo, text=True).strip()
    archive = subprocess.check_output(
        ["git", "archive", "--format=zip", commit, "rUGP/runtime"], cwd=repo)
    with ZipFile(BytesIO(archive)) as source:
        source.extractall(destination / "checkout")
    return commit, destination / "checkout/rUGP/runtime"


def repro_check(game, destination, commit, current_runtime):
    candidate_dir = build / "out" / game
    manifest = read_json(candidate_dir / f"{game}-release-manifest.json")
    expected = candidate_dir / "Ages3ResT.dll"
    if manifest["source_commit"] != commit or digest(expected) != manifest["runtime_dll_sha256"]:
        raise ValueError(f"{game}: candidate DLL does not match the requested commit and manifest")
    actual = stage_runtime(game, destination / game, current_runtime)
    if actual.read_bytes() != expected.read_bytes():
        raise ValueError(f"{game}: rebuilt runtime differs from the candidate")
    print(game, "reproduced", digest(actual), flush=True)


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("output", help="Output directory, or repro-check to compare with build/out")
    parser.add_argument("source_commit")
    parser.add_argument("game", nargs="+", choices=("pf", "pm"))
    args = parser.parse_args()
    reproduce = args.output == "repro-check"
    destination = (build / args.output).resolve()
    commit, current_runtime = release_source(args.source_commit, destination)
    action = repro_check if reproduce else candidate
    with ThreadPoolExecutor(max_workers=len(args.game)) as workers:
        list(workers.map(lambda game: action(game, destination, commit, current_runtime), args.game))
