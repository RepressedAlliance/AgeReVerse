"""Rebuild a Photon package with reviewed replacement PNGs and their runtime checksums."""

from collections import defaultdict
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from shutil import copyfileobj
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo
import argparse
import json
import mmap
import os
import struct
import subprocess

from PIL import Image

MANIFEST = "package_manifest.20260910.json"
SEAL = "package_seal.20260910.json"
INSTALLER = "Install-PhotonCN.ps1"
DLL = "files/Ages3ResT.dll"
CHUNK = 1024 * 1024
VERSION = "BETA 0.2.0 候选"
TITLES = {"PF": "光子之花", "PM": "光子旋律"}


def fail(condition, explanation):
    if not condition:
        raise ValueError(explanation)


def sha(data):
    return sha256(data).hexdigest().upper()


def digest_file(path):
    with path.open("rb") as handle:
        return digest_stream(handle)


def digest_stream(handle):
    hasher = sha256()
    for block in iter(lambda: handle.read(CHUNK), b""):
        hasher.update(block)
    return hasher.hexdigest().upper()


def json_bytes(value):
    return (json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def describe(name, data):
    return {"path": name, "bytes": len(data), "sha256": sha(data)}


def png_bytes(data):
    with Image.open(BytesIO(data)) as im:
        fail(im.format == "PNG", "Menu replacement must be a PNG")
        return im.size, im.convert("RGBA").tobytes()


def pe_sections(data):
    pe, = struct.unpack_from("<I", data, 0x3C)
    fail(data[pe:pe + 4] == b"PE\0\0", "Invalid PE file")
    count, = struct.unpack_from("<H", data, pe + 6)
    opt_len, = struct.unpack_from("<H", data, pe + 20)
    start = pe + 24 + opt_len
    sections = {}
    for index in range(count):
        name, vs, va, size, offset, *_unused, flags = struct.unpack_from(
            "<8s6I2HI", data, start + 40 * index,
        )
        sections[name.rstrip(b"\0")] = (vs, va, size, offset, flags)
    return pe + 24, sections


def executable_parts(data):
    """Extract the managed method bytes and metadata streams around the ZIP."""
    opt, sections = pe_sections(data)

    def rva_offset(address):
        for vs, va, size, off, _ in sections.values():
            if va <= address < va + min(vs, size):
                return off + address - va
        raise ValueError(f"RVA outside file sections: {address:#x}")

    word, = struct.unpack_from("<H", data, opt)
    directories = opt + (96 if word == 0x10B else 112)
    clr_addr, = struct.unpack_from("<I", data, directories + 14 * 8)
    clr = rva_offset(clr_addr)
    length, = struct.unpack_from("<I", data, clr)
    fail(length == 72, "Unexpected CLR header")
    meta_addr, meta_len, flags, entry, res_addr, res_len = struct.unpack_from("<6I", data, clr + 8)
    meta, resource = rva_offset(meta_addr), rva_offset(res_addr)
    zip_len, = struct.unpack_from("<I", data, resource)
    fail(zip_len + 4 == res_len and clr + length < resource < meta, "Unexpected ZIP placement")
    fail(data[meta:meta + 4] == b"BSJB", "Invalid CLR metadata")
    ver_len, = struct.unpack_from("<I", data, meta + 12)
    pos = meta + 16 + ver_len
    n, = struct.unpack_from("<H", data, pos + 2)
    pos += 4
    streams = {}
    for _ in range(n):
        fail(pos < meta + meta_len, "Invalid CLR stream offset")
        start, size = struct.unpack_from("<II", data, pos)
        end = data.find(b"\0", pos + 8, pos + 40)
        fail(end >= 0, "Invalid CLR stream name")
        name = data[pos + 8:end]
        if name != b"#GUID":
            streams[name] = data[meta + start:meta + start + size]
        pos = (end + 4) & ~3
    return flags, entry, data[clr + length:resource], streams


def patch_runtime(raw, original_package, images, indexed_payloads):
    pairs = {}
    changes_by_hash = defaultdict(set)
    for target, image in images.items():
        old = original_package.read(target)
        old_hash = sha(old)
        fail(old_hash == image["before_sha256"].upper(), (target, "Unexpected old PNG"))
        new = image["data"]
        old_size, old_pixels = png_bytes(old)
        new_size, new_pixels = png_bytes(new)
        fail(old_size == new_size, (target, "Canvas size changed", old_size, new_size))
        before, after = bytes.fromhex(old_hash + sha(old_pixels)), bytes.fromhex(sha(new) + sha(new_pixels))
        if before in pairs:
            fail(after == pairs[before], (target, "Identical inputs require different replacements"))
        pairs[before] = after
        changes_by_hash[old_hash].add(target)
    for old_hash, names in changes_by_hash.items():
        fail(names == indexed_payloads[old_hash], ("A PNG checksum is shared by another package member",
                                                    old_hash, sorted(indexed_payloads[old_hash] - names)))
    _, sections = pe_sections(raw)
    _, _, size, start, flags = sections[b".rdata"]
    fail(not (flags & 0x20000000), "Unexpected executable flags on checksum table")
    out = bytearray(raw)
    receipts = []
    for before, after in pairs.items():
        pos = raw.find(before)
        fail(pos >= 0, ("Runtime image checksum not found", before[:32].hex()))
        offsets = []
        while pos >= 0:
            fail(start <= pos <= start + size - len(before), ("Checksum outside .rdata", pos))
            fail(out[pos:pos + len(before)] == before, ("Overlapping checksum ranges", pos))
            out[pos:pos + len(before)] = after
            offsets.append(pos)
            pos = raw.find(before, pos + len(before))
        receipts.append({"before": before.hex(), "after": after.hex(), "offsets": offsets})
    return bytes(out), receipts


def prepare_zip(base, zip_path, manifest, delta_file, delta):
    images = {}
    for item in delta:
        name = item["member"]
        raw = (delta_file.parent / item["file"]).read_bytes()
        fail(sha(raw) == item["after_sha256"].upper(), (name, "Reviewed PNG changed"))
        fail(name not in images, ("Duplicate delta", name))
        images[name] = dict(item, data=raw)

    with ZipFile(base) as old:
        hash_index = defaultdict(set)
        for row in manifest["files"]:
            entry = row["payload"]
            if entry["path"].endswith(".png"):
                hash_index[entry["sha256"].upper()].add(entry["path"])
        prior_runtime = old.read(DLL)
        new_runtime, checksums = patch_runtime(prior_runtime, old, images, hash_index)
        substitutions = {name: row["data"] for name, row in images.items()} | {DLL: new_runtime}
        pending = set(substitutions)
        for row in manifest["files"]:
            entry = row["payload"]
            name = entry["path"]
            if name not in pending:
                continue
            if name == DLL:
                fail(sha(prior_runtime) == entry["sha256"].upper(), "Unexpected old runtime")
            else:
                fail(entry["sha256"].upper() == images[name]["before_sha256"].upper(),
                     ("Wrong baseline manifest SHA", name))
            prior = {"exists": True, "bytes": entry["bytes"], "sha256": entry["sha256"]}
            if prior not in row["accepted_bases"]:
                row["accepted_bases"].append(prior)
            row["payload"] = describe(name, substitutions[name])
            pending.remove(name)
        fail(not pending, ("Delta members not registered in player manifest", pending))
        change_index = [{k: v for k, v in item.items() if k != "file"} for item in delta]
        manifest.update(build_id="2026.12.05-r54-menu", version=VERSION,
                        package_id=f"Photon-{manifest['game']}-2026.12.05-r54-menu",
                        resource_manifest_sha256=sha(json_bytes(change_index)))
        prior_seal = json.loads(old.read(SEAL))
        prior_seal["package_id"] = manifest["package_id"]
        substitutions[MANIFEST] = json_bytes(manifest)
        prior_seal["manifest"] = describe(MANIFEST, substitutions[MANIFEST])
        fail(prior_seal["installer"] == describe(INSTALLER, old.read(INSTALLER)), "Old installer seal mismatch")
        substitutions[SEAL] = json_bytes(prior_seal)

        with ZipFile(zip_path, "x", compression=ZIP_DEFLATED, compresslevel=3) as new:
            for filename in sorted(old.namelist()):
                info = ZipInfo(filename, date_time=(2026, 12, 5, 0, 0, 0))
                info.compress_type = ZIP_DEFLATED
                if filename in substitutions:
                    new.writestr(info, substitutions[filename], compresslevel=3)
                else:
                    with old.open(filename) as src, new.open(info, "w") as dest:
                        copyfileobj(src, dest, CHUNK)
    return substitutions, checksums


def compile_installer(csc, source, work, payload, executable):
    response = work / "compile.rsp"
    response.write_text("\n".join([
        "/nologo", "/target:winexe", "/platform:anycpu", "/optimize+",
        "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll", "/r:System.Web.Extensions.dll",
        "/r:System.IO.Compression.dll", "/r:System.IO.Compression.FileSystem.dll",
        f'/out:"{executable}"', f'/resource:"{payload}",payload.zip', f'"{source.resolve()}"',
    ]), encoding="utf-8-sig")
    attempt = subprocess.run([str(csc), "@" + str(response)], cwd=work, capture_output=True, check=False)
    (work / "compiler.log").write_bytes(attempt.stdout + attempt.stderr)
    fail(attempt.returncode == 0, ("Compiler failed", attempt.stdout, attempt.stderr))


def verify(base, exe, substitutions, work):
    with base.open("rb") as origin, exe.open("rb") as output:
        with mmap.mmap(origin.fileno(), 0, access=mmap.ACCESS_READ) as p, mmap.mmap(
            output.fileno(), 0, access=mmap.ACCESS_READ,
        ) as q:
            fail(executable_parts(p) == executable_parts(q), "Unexpected managed installer changes")
    with ZipFile(base) as old, ZipFile(exe) as new:
        fail(set(old.namelist()) == set(new.namelist()), "Package member set changed")
        unchanged = 0
        for item in new.infolist():
            if item.filename in substitutions:
                fail(new.read(item) == substitutions[item.filename], (item.filename, "Readback drift"))
            else:
                with old.open(item.filename) as previous, new.open(item) as current:
                    fail(digest_stream(previous) == digest_stream(current), (item.filename, "Unexpected payload delta"))
                unchanged += 1
    receipt = work / "安装器离线验证.json"
    scratch = work / "verify-temp"
    scratch.mkdir()
    env = dict(os.environ, TEMP=str(scratch), TMP=str(scratch))
    result = subprocess.run([str(exe), "--verify", str(receipt)], cwd=work, env=env,
                            creationflags=subprocess.CREATE_NO_WINDOW, timeout=240, check=False)
    fail(result.returncode == 0 and receipt.is_file(), ("Headless verifier failed", result.returncode))
    report = json.loads(receipt.read_text(encoding="utf-8-sig"))
    fail(report["verified"] is True, report)
    return unchanged


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "delta", "output", "work", "source"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--csc", type=Path, default=Path("C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe"))
    args = parser.parse_args()
    base = args.baseline.resolve(strict=True)
    delta_file = args.delta.resolve(strict=True)
    delta = json.loads(delta_file.read_bytes())
    baseline_sha256 = digest_file(base)
    fail(baseline_sha256 == delta["baseline_sha256"].upper(), "Unexpected baseline installer SHA-256")
    with ZipFile(base) as source:
        manifest = json.loads(source.read(MANIFEST))
    game = manifest["game"]
    fail(game == delta["game"], "Delta is for another game")
    work = args.work.resolve()
    work.mkdir(parents=True)
    filename = f"{TITLES[game]}_汉化补丁_BETA_0.2.0_候选_r54-menu.exe"
    with base.open("rb") as handle, mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        strings = executable_parts(mapped)[3][b"#Strings"]
    modules = [item.decode("utf-8") for item in strings.split(b"\0") if item.endswith(b".exe")]
    fail(len(modules) == 1 and Path(modules[0]).name == modules[0], "Unexpected installer module")
    exe = work / modules[0]
    payload = work / "payload.zip"
    substitutions, checksums = prepare_zip(base, payload, manifest, delta_file, delta["images"])
    print("prepared", game, len(delta["images"]), "PNG targets", len(checksums), "unique checksum pairs", flush=True)
    compile_installer(args.csc, args.source, work, payload, exe)
    unchanged = verify(base, exe, substitutions, work)
    final = args.output.resolve() / filename
    fail(not final.exists(), ("Output exists", str(final)))
    exe.replace(final)
    (work / "候选回执.json").write_bytes(json_bytes({
        "game": game, "file": final.name, "sha256": digest_file(final),
        "version": VERSION, "baseline": base.name, "baseline_sha256": baseline_sha256,
        "embedded_manifest": describe(MANIFEST, substitutions[MANIFEST]),
        "unchanged_zip_members": unchanged, "changed_pngs": len(delta["images"]),
        "runtime_image_checksum_fields": checksums, "managed_installer_bytecode_unchanged": True,
        "offline_installer_verify": True, "gameplay_verified": False,
    }))
    print("READY", game, str(final), flush=True)


if __name__ == "__main__":
    main()
