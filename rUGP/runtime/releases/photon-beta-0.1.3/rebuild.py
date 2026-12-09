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


def finalize_candidate_runtime(linked, release, previous):
    """Apply pinned digest replacements after the candidate changes PE layout."""
    if sha256(previous) != release["sha256"]:
        raise ValueError("Previous release DLL must match the pinned hash")
    baseline = bytearray(previous)
    for record in release["image_digests"]:
        offset = record["offset"]
        baseline[offset:offset + DIGEST_PAIR_SIZE] = bytes.fromhex(record["before"])
    if sha256(baseline) != release["linked_sha256"]:
        raise ValueError("Cannot recover the original linked digest table")

    start, end = read_only_data_range(linked)
    image = bytearray(linked)
    replacements = {}
    for record in release["image_digests"]:
        before, after = (bytes.fromhex(record[field]) for field in ("before", "after"))
        if len(before) != DIGEST_PAIR_SIZE or len(after) != DIGEST_PAIR_SIZE:
            raise ValueError("Invalid image digest pair")
        replacements.setdefault(before, []).append((record["offset"], after))
    claimed = set()
    for before, values in replacements.items():
        offsets = []
        offset = linked.find(before, start, end)
        while offset != -1:
            offsets.append(offset)
            offset = linked.find(before, offset + 1, end)
        if len(offsets) == len(values) and len({after for _, after in values}) == 1:
            relocated = zip(offsets, (after for _, after in values))
        else:
            relocated = []
            for old_offset, after in values:
                matches = []
                for offset in offsets:
                    left = baseline[old_offset - 12:old_offset] == linked[offset - 12:offset]
                    a, b = old_offset + DIGEST_PAIR_SIZE, offset + DIGEST_PAIR_SIZE
                    right = baseline[a:a + 12] == linked[b:b + 12]
                    if left or right:
                        matches.append(offset)
                if len(matches) != 1:
                    raise ValueError(
                        f"Ambiguous image digest relocation at {old_offset}: {offsets} / {matches}")
                relocated.append((matches[0], after))
        for offset, after in relocated:
            span = set(range(offset, offset + DIGEST_PAIR_SIZE))
            if claimed & span:
                raise ValueError(f"Overlapping relocated image digest at {offset}")
            claimed.update(span)
            image[offset:offset + DIGEST_PAIR_SIZE] = after
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", choices=("pf", "pm"), required=True)
    parser.add_argument("--zig", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--save-dialogue", type=Path, metavar="THREE_SLOT_JSON")
    parser.add_argument("--save-dialogue-from-020", type=Path, metavar="PUBLISHED_DLL",
                        help="Reuse the saved-dialogue table in the pinned BETA 0.2.0 DLL")
    parser.add_argument("--slot-chapter-names", action="store_true")
    parser.add_argument("--speaker-color-candidate", action="store_true")
    parser.add_argument("--previous-dll", "--baseline-runtime", type=Path,
                        help="Exact baseline DLL for a candidate build")
    args = parser.parse_args()
    if args.save_dialogue and args.save_dialogue_from_020:
        parser.error("Choose one saved-dialogue input")
    is_candidate = bool(args.save_dialogue or args.save_dialogue_from_020 or
                        args.slot_chapter_names or args.speaker_color_candidate)
    if is_candidate != bool(args.previous_dll):
        parser.error("Supply --previous-dll with candidate features")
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
        if args.speaker_color_candidate:
            inputs.append("src/photon_speaker_policy.c")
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
        candidate = None
        if args.save_dialogue or args.save_dialogue_from_020:
            from save_dialogue import enable, make_table, read_published_table

            if args.save_dialogue:
                rows = json.loads(args.save_dialogue.read_text(encoding="utf-8"))
                selected, stats = make_table(rows)
            else:
                published = args.save_dialogue_from_020.read_bytes()
                table = release["beta_020_save_dialogue"]
                if sha256(published) != table["runtime_sha256"]:
                    raise ValueError("BETA 0.2.0 runtime SHA-256 mismatch")
                selected, stats = read_published_table(published, table, read_only_data_range(published))
            candidate = enable(source, args.game, selected, stats)
        linked = source / "build-output" / "Ages3ResT.dll"
        subprocess.run(
            [
                sys.executable, str(source / "build.py"), "--game", args.game,
                "--zig", str(zig), "--output", str(linked), "--authorize-pinned-build",
                *(["--slot-chapter-names"] if args.slot_chapter_names else []),
                *(["--speaker-color-candidate"] if args.speaker_color_candidate else []),
            ],
            cwd=source,
            check=True,
        )
        linked_bytes = linked.read_bytes()
        if is_candidate:
            image = finalize_candidate_runtime(linked_bytes, release, args.previous_dll.read_bytes())
        else:
            image = finalize_runtime(linked_bytes, release)
        output = args.output.resolve()
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=output.parent, delete_on_close=False) as staged:
            staged.write(image)
            staged.close()
            Path(staged.name).replace(output)
        shutil.copyfile(linked.with_suffix(".build.json"), output.with_suffix(".linked.build.json"))
        if candidate is not None:
            candidate.update(linked_sha256=sha256(linked_bytes), sha256=sha256(image))
            output.with_suffix(".save-dialogue.json").write_text(
                json.dumps(candidate, indent=2) + "\n", encoding="utf-8")

    label = release["revision"]
    if args.save_dialogue or args.save_dialogue_from_020:
        label += " + saved dialogue"
    if args.slot_chapter_names:
        label += " + slot chapter names"
    if args.speaker_color_candidate:
        label += " + speaker colours"
    print(f"{label} linked SHA-256 {sha256(linked_bytes)}")
    print(f"{label} release SHA-256 {sha256(image)}")


if __name__ == "__main__":
    main()
