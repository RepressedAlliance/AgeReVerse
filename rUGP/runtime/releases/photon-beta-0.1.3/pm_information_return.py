"""Rebuild the PM r51 Information return-button redirect from the r50 overlay."""

import argparse
from hashlib import file_digest, sha256
import json
from pathlib import Path
from struct import pack, unpack_from

from rUGP.formats.images.cr6ti_decode import LsbBitReader, decode_standard_cr6ti_record
from rUGP.formats.images.cr6ti_encode import LsbBitWriter, assemble_record
from rUGP.formats.rio.crsa import encode_crsa_encrypted, read_crsa_record
from rUGP.formats.rio.crsa_vm_stream import parse_crsa_vm_stream
from rUGP.formats.rio.crypto import decode_extent_offset, encode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tools.images.replay_shared_surfaces import fnv1a64

SCRIPT_KEY = 0xD1964C4D
JAPANESE_KEY = 0xD1AE98C5
RETIRED_ENGLISH_KEY = 0xD1AE9BE5
SCRIPT_SHA = "2054def3b47482f60ef9cb6be46448a39d05e13469427b8a165c3c8800c405e0"
JAPANESE_SHA = "da8c339f0a4190e3c5812d60b75d09fe6f8148a53ed29dfcba809c9e52c616ad"
BASE_SHA = "fc4b56aaf12b1981e0e9724670bd17652a214b83488c15027dfab838c5715b60"


def button_slots(plain):
    commands = parse_crsa_vm_stream(plain, "pm")["commands"]
    slots = {}
    for index, language in ((111, 0), (112, 1)):
        command = commands[index]
        fields = command["fields"]
        if command["name"] != "CVmCall" or fields["script"]["key"] != 0xBC252424:
            raise ValueError("Information return registration has moved")
        args = fields["arguments"]
        if args[-1]["integer"] != language or args[0]["key"] != 0xA2FD950E:
            raise ValueError("Information return registration has different arguments")
        normal, hover = args[2:4]
        if normal["name"] != "Cr6Ti" or hover["key"] != normal["key"] or not hover["cached"]:
            raise ValueError("Normal and hover must share the native image object")
        slots[language] = normal
    return slots


def build(original_volume, base_ruo, output):
    with base_ruo.open("rb") as stream:
        if file_digest(stream, "sha256").hexdigest() != BASE_SHA:
            raise ValueError("The source overlay does not match PM r50")
    if output.resolve() == base_ruo.resolve():
        raise ValueError("The output path must differ from the source overlay")
    _, redirects = read_footer(base_ruo, 4)
    source = {redirect.source_raw_offset: redirect for redirect in redirects}
    if RETIRED_ENGLISH_KEY in source:
        raise ValueError("The retired English slot is already assigned")
    original_overlay = source[SCRIPT_KEY]
    script = read_crsa_record(base_ruo, decode_extent_offset(original_overlay.ruo_raw_offset, 4))
    if sha256(script.record).hexdigest() != SCRIPT_SHA:
        raise ValueError("Unexpected PM r50 Information script")

    with original_volume.open("rb") as stream:
        stream.seek(0x48BE56A8)
        header = stream.read(44)
        stock = header + stream.read(unpack_from("<I", header, 32)[0] + 2)
    if sha256(stock).hexdigest() != JAPANESE_SHA:
        raise ValueError("Unexpected Japanese Information return image")
    original = decode_standard_cr6ti_record(stock)
    # Split the first transparent scanline into two transparent runs. Preserve
    # the rest of the native stream so that the Japanese pixels stay identical.
    reader = LsbBitReader(stock[44:-2])
    if reader.signed() != 0 or reader.unsigned() + 1 != 1280:
        raise ValueError("Expected a full-width transparent run on the first row")
    writer = LsbBitWriter()
    for _ in range(2):
        writer.signed(0)
        writer.unsigned(639)
    while reader.bit_position < original.stats.consumed_bits:
        writer.bit(reader.bit())
    japanese = assemble_record(stock, writer.finish())
    verified = decode_standard_cr6ti_record(japanese)
    image_key = fnv1a64(japanese[44:-2])
    if verified.rgba != original.rgba or image_key == fnv1a64(stock[44:-2]):
        raise ValueError("Expected identical Japanese pixels with a distinct payload fingerprint")

    slots = button_slots(script.plaintext)
    if any(item["key"] != JAPANESE_KEY or item["size"] != 0xE945E678 for item in slots.values()):
        raise ValueError("The baseline must register the same translated image in both slots")
    # Redirect the now-unused native English address. Its Japanese image
    # has a distinct fingerprint, so the existing exact-image Chinese overlay misses it.
    old_binding = pack("<II", JAPANESE_KEY, 0xE945E678)
    start = script.plaintext.index(old_binding, slots[0]["offset"], slots[0]["end"])
    new_binding = pack("<II", RETIRED_ENGLISH_KEY, encode_extent_size(len(japanese)))
    plain = script.plaintext[:start] + new_binding + script.plaintext[start + len(old_binding):]
    updated = button_slots(plain)
    if updated[0]["key"] != RETIRED_ENGLISH_KEY or updated[1] != slots[1]:
        raise ValueError("Only the Japanese normal/hover image registration may change")
    changed = script.header + encode_crsa_encrypted(plain, template_header=script.encrypted_header)
    return build_ruo(output, 4, [(SCRIPT_KEY, changed), (RETIRED_ENGLISH_KEY, japanese)], base_ruo=base_ruo)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original-volume", required=True, type=Path)
    parser.add_argument("--base-ruo", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    report = build(args.original_volume, args.base_ruo, args.output)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
