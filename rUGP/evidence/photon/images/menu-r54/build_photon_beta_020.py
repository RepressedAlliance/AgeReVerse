"""Rebuild the Photon BETA 0.2.0 installers from the approved candidate payloads."""

import argparse
import json
import mmap
from io import BytesIO
from pathlib import Path
from shutil import copyfile
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from PIL import Image

from build_menu_candidate import (
    CHUNK, DLL, MANIFEST, TITLES, compile_installer, describe, digest_file,
    digest_stream, executable_parts, fail, json_bytes, sha, verify,
)
from build_menu_merge import prepare_payload

BASELINES = {
    "PF": ("r59", "37D98CB8940FD7ABACF5E97B5A71262A4CB0C3E9612A74C41E76B4D3F0BBB578"),
    "PM": ("r56", "C3FA738C8B3770A869EF300159171CB1C9B74A56B57AEDA56FE471388446EACB"),
}
TARGET = "0000101980_CA269F5FA246F17A.png"
APPROVED_SHA = "7A3E5CD6F01D9EE751E3575CAA5DFD7902FEFB6EFDBC223098AEB1F9F25E56B9"
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[4]


def disclaimer_delta(package, game, approved):
    target = f"files/PhotonR2Assets/v6/sidecars/{game}/{TARGET}"
    with ZipFile(package) as archive:
        manifest = json.loads(archive.read(MANIFEST))
        original = archive.read(target)
        original_sha = sha(original)
        aliases = set()
        embedded = []
        volumes = []
        rows = {row["payload"]["path"] for row in manifest["files"]}
        for info in archive.infolist():
            name = info.filename
            if info.file_size == len(original):
                with archive.open(info) as stream:
                    if digest_stream(stream).upper() == original_sha:
                        aliases.add(name)
            if not name.lower().endswith((".ruo1", ".rio", ".rio.001", ".rio.002", ".bin")):
                continue
            volumes.append(name)
            with archive.open(info) as stream:
                overlap = b""
                while chunk := stream.read(CHUNK):
                    window = overlap + chunk
                    if original in window:
                        embedded.append(name)
                        break
                    overlap = window[1 - len(original):]
        fail(target in aliases and aliases <= rows and not embedded,
             ("Unexpected disclaimer storage", sorted(aliases), embedded))
        fail(all(name.endswith(".png") for name in aliases), ("Non-PNG copy", sorted(aliases)))
    return (
        {name: {"before_sha256": original_sha, "data": approved} for name in sorted(aliases)},
        {"standalone_members": sorted(aliases), "native_members_scanned": volumes,
         "embedded_bytewise_copies": embedded, "old_sha256": original_sha},
    )


def build(game, accepted_root, output):
    revision, expected = BASELINES[game]
    name = f"{TITLES[game]}_汉化补丁_BETA_0.2.0"
    base = accepted_root / "C线/候选安装包" / f"{game}-{revision}" / f"{name}_候选_{revision}.exe"
    fail(digest_file(base) == expected, ("Wrong accepted candidate", base))
    approved = HERE.joinpath("photon-beta-0.2.0-disclaimer.png").read_bytes()
    fail(sha(approved) == APPROVED_SHA, "Approved disclaimer hash mismatch")
    original_dir = accepted_root / "指挥/开机声明v3/定稿"
    for approved_game in BASELINES:
        fail(original_dir.joinpath(f"{approved_game}-{TARGET}").read_bytes() == approved,
             ("Approved local source differs", approved_game))
    with Image.open(BytesIO(approved)) as image:
        fail((image.format, image.size, image.mode) == ("PNG", (1280, 750), "RGBA"),
             "Unexpected disclaimer format")

    evidence = output / "C线证据" / game
    evidence.mkdir(parents=True, exist_ok=True)
    destination = evidence / f"{name}.exe"
    fail(not destination.exists(), ("Output exists", destination))
    images, aliases = disclaimer_delta(base, game, approved)
    print(game, "disclaimer copies", aliases["standalone_members"], flush=True)
    with base.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        strings = executable_parts(mapped)[3][b"#Strings"]
    modules = [part.decode("utf-8") for part in strings.split(b"\0") if part.endswith(b".exe")]
    fail(len(modules) == 1 and Path(modules[0]).name == modules[0], "Unexpected installer module")
    with TemporaryDirectory(prefix="build-", dir=evidence) as scratch:
        work = Path(scratch)
        payload, exe = work / "payload.zip", work / modules[0]
        replacements, fields, old_dll, index = prepare_payload(
            base, game, images, payload, baseline_revision=revision, formal=True,
        )
        source = REPO / "rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs"
        csc = Path("C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe")
        compile_installer(csc, source, work, payload, exe)
        unchanged = verify(base, exe, replacements, work)
        manifest = json.loads(replacements[MANIFEST])
        with ZipFile(exe) as archive:
            readback = [describe(target, archive.read(target)) for target in images]
            fail(all(item["sha256"] == APPROVED_SHA for item in readback), "Approved image readback differs")
            raw_dll = archive.read(DLL)
        restored = bytearray(raw_dll)
        for field in fields:
            before, after = bytes.fromhex(field["before"]), bytes.fromhex(field["after"])
            for start in field["offsets"]:
                stop = start + len(after)
                fail(restored[start:stop] == after, ("Unexpected DLL hash pair", game, start))
                restored[start:stop] = before
        fail(restored == old_dll, "Non-integrity DLL bytes changed")
        receipt = {
            "game": game, "version": manifest["version"], "installer": destination.name,
            "installer_sha256": digest_file(exe), "baseline": base.name, "baseline_sha256": expected,
            "disclaimer": readback, "alias_audit": aliases, "resource_index": index,
            "changed_members": [describe(target, raw) for target, raw in sorted(replacements.items())],
            "unchanged_members": unchanged, "managed_installer_methods_unchanged": True,
            "dll_sha256": sha(raw_dll), "dll_reconstructed_baseline_sha256": sha(restored),
            "runtime_image_checksum_fields": fields, "offline_verify": True,
        }
        copyfile(work / "安装器离线验证.json", evidence / "安装器离线验证.json")
        (evidence / "封包核验.json").write_bytes(json_bytes(receipt))
        exe.rename(destination)
    print(game, "PASS", receipt["installer_sha256"], unchanged, "unchanged members", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("acceptance_root", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("games", nargs="*", choices=tuple(BASELINES))
    args = parser.parse_args()
    for title in args.games or BASELINES:
        build(title, args.acceptance_root, args.output)
