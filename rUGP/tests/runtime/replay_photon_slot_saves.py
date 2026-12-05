"""Replay copied real saves through the x86 production UUC hooks without the game."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import struct
import subprocess

from rUGP.formats.rio.crsa import (
    decode_crsa_encrypted,
    encode_crsa_encrypted,
    find_unicode_string,
    parse_unicode_string_at,
    rebuild_unicode_string,
)


KEY = 0x0732CE9A
UUC = struct.pack("<I", 0x79D21E34)
UUX = struct.pack("<I", 0x2A89E5BC)
MARKER = b"\xff\xfe\xff"


def parts(raw):
    offset = 80 if raw.startswith(UUX) else 0
    if raw[offset:offset + len(UUC)] != UUC:
        raise ValueError("Missing UUC in sample")
    start = offset + len(UUC)
    snapshot, consumed, _ = decode_crsa_encrypted(raw[start:], KEY)
    header_offset = start + consumed
    header, consumed, _ = decode_crsa_encrypted(raw[header_offset:], KEY)
    return snapshot, header, raw[offset:header_offset], raw[header_offset:header_offset + 8], consumed


def chapter(header):
    matches = []
    for index in range(len(header)):
        if header.startswith(MARKER, index):
            try:
                record = parse_unicode_string_at(header, index)
            except ValueError:
                continue
            if "\\|" in record.text and record.text.endswith("\x02"):
                matches.append(record.text)
    title, = matches
    return title


def labels(title):
    ja, localized = title.rstrip("\u2060\x02").split("\\|")
    return {"图中/字中": localized, "图日/字中": localized, "图中/字日": ja, "图日/字日": ja}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--samples", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("sample", nargs="+", help="PROFILE/FILE=expected Chinese title")
    args = parser.parse_args()

    samples = []
    serialized = bytearray()
    for entry in args.sample:
        filename, expected = entry.split("=", 1)
        raw = (args.samples / filename).read_bytes()
        snapshot, header, prefix, wire_header, consumed = parts(raw)
        title = chapter(header)
        text = title.encode("utf-16le")
        serialized.extend(struct.pack("<H", len(text) // 2) + text)
        samples.append((filename, expected, raw, snapshot, header, prefix, wire_header, consumed, title))

    result = subprocess.run([str(args.probe.resolve())], check=True, input=serialized,
                            capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
    returned = result.stdout.decode("utf-16le").split("\0")
    if returned.pop() != "" or len(returned) != 2 * len(samples):
        raise ValueError("x86 read/write bridge did not return the expected number of labels")
    report = []
    for index, (filename, expected, raw, snapshot, header, prefix, wire_header, consumed, title) in enumerate(samples):
        read, written = returned[index * 2:index * 2 + 2]
        before = labels(title)
        after = labels(read)
        if before["图中/字日"] != after["图中/字日"] or after["图中/字中"] != expected or written != read:
            raise ValueError(f"Wrong language or inconsistent bridge results: {filename}")
        source = find_unicode_string(header, title)
        if title == written:
            updated_header = header
        else:
            updated_header, _, replacement = rebuild_unicode_string(header, title, written)
            if updated_header[replacement.end_offset:] != header[source.end_offset:]:
                raise ValueError("Trailing serialized fields changed")
        # Replay the next UUC written from the loaded snapshot. For a real
        # UUX input we extract the embedded UUC and leave the UUX envelope out.
        offset = 80 if raw.startswith(UUX) else 0
        tail = raw[offset + len(prefix) + consumed:]
        recreated = prefix + encode_crsa_encrypted(updated_header, KEY, wire_header) + tail
        readback, header_back, _, _, _ = parts(recreated)
        old_write = prefix + encode_crsa_encrypted(header, KEY, wire_header) + tail
        if readback != snapshot or chapter(header_back) != written or chapter(parts(old_write)[1]) != title:
            raise ValueError(f"Resave simulation changed non-title data: {filename}")
        report.append(dict(
            sample=filename, input_kind="quick UUX" if offset else "UUC",
            input_sha256=sha256(raw).hexdigest().upper(), string_marker=source.marker_offset,
            before_title=title, after_read_title=read, after_write_title=written,
            original_display=before, candidate_display=after,
            original_writer_resave_title=chapter(parts(old_write)[1]),
            simulated_resave_sha256=sha256(recreated).hexdigest().upper(),
            original_vm_snapshot_sha256=sha256(snapshot).hexdigest().upper(),
            snapshot_and_non_title_fields_equal=True,
        ))

    with args.report.open("x", encoding="utf-8") as stream:
        json.dump({"method": "x86 production read/write bridges with fake archive; real UUC bytes",
                   "game_started": False, "samples": report}, stream, ensure_ascii=False, indent=2)
        stream.write("\n")


if __name__ == "__main__":
    main()
