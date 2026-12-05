"""Build the runtime DLL shipped in Photon BETA 0.1.3."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
RUNTIME = HERE.parent.parent
DIGEST_PAIR_SIZE = 64


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_only_data_range(image):
    if image[:2] != b"MZ":
        raise ValueError("Missing DOS header")
    pe_header, = struct.unpack_from("<I", image, 0x3C)
    if image[pe_header:pe_header + 4] != b"PE\0\0":
        raise ValueError("Missing PE header")
    sections, = struct.unpack_from("<H", image, pe_header + 6)
    optional_size, = struct.unpack_from("<H", image, pe_header + 20)
    section_table = pe_header + 24 + optional_size
    for header in range(section_table, section_table + sections * 40, 40):
        name = image[header:header + 8].rstrip(b"\0")
        if name != b".rdata":
            continue
        raw_size, raw_offset = struct.unpack_from("<II", image, header + 16)
        flags, = struct.unpack_from("<I", image, header + 36)
        end = raw_offset + raw_size
        if flags & 0xE0000000 == 0x40000000 and end <= len(image):
            return raw_offset, end
    raise ValueError("Missing read-only .rdata section")


def finalize_runtime(linked, release):
    linked_sha = sha256(linked)
    if linked_sha != release["linked_sha256"]:
        raise ValueError(f"Linked DLL SHA-256 mismatch: {linked_sha}")

    start, end = read_only_data_range(linked)
    image = bytearray(linked)
    last_end = start
    for record in release["image_digests"]:
        offset = record["offset"]
        before = bytes.fromhex(record["before"])
        after = bytes.fromhex(record["after"])
        stop = offset + DIGEST_PAIR_SIZE
        if not (last_end <= offset < stop <= end):
            raise ValueError(f"Invalid or overlapping digest offset: {offset}")
        if len(before) != DIGEST_PAIR_SIZE or len(after) != DIGEST_PAIR_SIZE:
            raise ValueError(f"Invalid digest pair length at {offset}")
        if image[offset:stop] != before:
            raise ValueError(f"Unexpected linked digest pair at {offset}")
        image[offset:stop] = after
        last_end = stop

    digest = sha256(image)
    if digest != release["sha256"]:
        raise ValueError(f"Release DLL SHA-256 mismatch: {digest}")
    return image


def finalize_slot_runtime(linked, baseline, release):
    """Carry the approved image digests forward when the new code moves .rdata."""
    if sha256(baseline) != release["sha256"]:
        raise ValueError("Baseline runtime SHA-256 mismatch")
    baseline_start, baseline_end = read_only_data_range(baseline)
    start, end = read_only_data_range(linked)
    records = release["image_digests"]
    reference = bytearray(baseline)
    for record in records:
        offset = record["offset"]
        stop = offset + DIGEST_PAIR_SIZE
        before = bytes.fromhex(record["before"])
        after = bytes.fromhex(record["after"])
        if not (baseline_start <= offset < stop <= baseline_end) or baseline[offset:stop] != after:
            raise ValueError(f"Unexpected baseline image digest pair at {offset}")
        if len(before) != DIGEST_PAIR_SIZE or len(after) != DIGEST_PAIR_SIZE:
            raise ValueError("Invalid image digest pair length")
        reference[offset:stop] = before

    # All approved tables move by the same distance in these builds. Anchor
    # the first digest by its full surroundings, then check every relocation.
    context = 32
    anchor = records[0]["offset"] - context
    window = reference[anchor:anchor + DIGEST_PAIR_SIZE + 2 * context]
    match = linked.find(window, start, end)
    if match == -1 or linked.find(window, match + 1, end) != -1:
        raise ValueError("Cannot uniquely locate the linked image digest anchor")
    delta = match - anchor
    image = bytearray(linked)
    last_end = start
    for record in records:
        offset = record["offset"] + delta
        stop = offset + DIGEST_PAIR_SIZE
        if not (last_end <= offset < stop <= end):
            raise ValueError(f"Invalid relocated digest offset: {offset}")
        if linked[offset:stop] != bytes.fromhex(record["before"]):
            raise ValueError(f"Unexpected relocated digest pair at {offset}")
        last_end = stop
        image[offset:stop] = bytes.fromhex(record["after"])
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", choices=("pf", "pm"), required=True)
    parser.add_argument("--zig", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--slot-chapter-names", action="store_true",
                        help="Build the slot title fix with the baseline's approved image routes")
    parser.add_argument("--baseline-runtime", type=Path,
                        help="Exact baseline DLL for the slot title build")
    args = parser.parse_args()
    if args.slot_chapter_names != bool(args.baseline_runtime):
        parser.error("--slot-chapter-names and --baseline-runtime must be supplied together")
    pins = json.loads((HERE / "pins.json").read_text(encoding="utf-8"))
    release = pins[args.game]
    zig = args.zig.resolve(strict=True)
    with zig.open("rb") as stream:
        zig_sha = hashlib.file_digest(stream, "sha256").hexdigest()
    if zig_sha != pins["zig_sha256"]:
        parser.error("Zig must match the pinned Windows x86_64 0.16.0 binary")

    with tempfile.TemporaryDirectory(prefix=f"photon-{args.game}-") as temp:
        source = Path(temp)
        inputs = list(release["inputs"])
        if args.slot_chapter_names:
            inputs.extend(("include/photon_slot_chapter_names.h", "include/photon_slot_chapter_hook.h"))
        for filename in inputs:
            target = source / filename
            original = RUNTIME / filename
            if original.is_file():
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(original.read_bytes().replace(b"\r\n", b"\n"))
        subprocess.run(
            ["git", "apply", str(HERE / f"{args.game}.sources.patch")],
            cwd=source,
            check=True,
        )
        linked = source / "build-output" / "Ages3ResT.dll"
        subprocess.run(
            [
                sys.executable, str(source / "build.py"), "--game", args.game,
                "--zig", str(zig), "--output", str(linked), "--authorize-pinned-build",
                *(["--slot-chapter-names"] if args.slot_chapter_names else []),
            ],
            cwd=source,
            check=True,
        )
        if args.slot_chapter_names:
            image = finalize_slot_runtime(linked.read_bytes(), args.baseline_runtime.read_bytes(), release)
        else:
            image = finalize_runtime(linked.read_bytes(), release)
        output = args.output.resolve()
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=output.parent, delete_on_close=False) as staged:
            staged.write(image)
            staged.close()
            Path(staged.name).replace(output)
        shutil.copyfile(linked.with_suffix(".build.json"), output.with_suffix(".linked.build.json"))

    if args.slot_chapter_names:
        print(f"{release['revision']} slot names SHA-256 {sha256(image)}")
    else:
        print(f"{release['revision']} linked SHA-256 {release['linked_sha256']}")
        print(f"{release['revision']} release SHA-256 {release['sha256']}")


if __name__ == "__main__":
    main()
