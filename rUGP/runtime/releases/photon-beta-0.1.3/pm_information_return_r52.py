"""Rebuild the PM r52 text-language return controls from the PM r51 overlay."""

import argparse
from hashlib import file_digest, sha256
import json
from pathlib import Path
from struct import pack, unpack_from

from rUGP.formats.images.cr6ti_decode import LsbBitReader, decode_standard_cr6ti_record
from rUGP.formats.images.cr6ti_encode import LsbBitWriter, assemble_record
from rUGP.formats.rio.crsa import encode_crsa_encrypted, read_crsa_record
from rUGP.formats.rio.crsa_vm_stream import CrsaVmStream, NativeVmSchema
from rUGP.formats.rio.crypto import decode_extent_offset, encode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tools.images.replay_shared_surfaces import fnv1a64


BASE_SHA = "b8aba308a5953f894e3fe04493221ea6be1c5bfe625e7f777be714af2e842c0e"
INFO = 0xD1964C4D
STORY = 0xD14EE119
TEXT = 0xA2FDD997
CONTROL = 0xA2FD950E
NORMAL = 0xD1560C9A
ACTIVE = 0xBC252424
SENTINEL = 0xFFFFFFFF
SCRIPTS = {
    INFO: (0x485D24C8, "9aa0fa0728049c8b42f32743977b60d27f9af38df9b0777dfc2772e1b7c7c774",
           ((56, NORMAL, 0xD1A9395D, 0xD1A93CA0), (112, ACTIVE, 0xD1AE9BE5, 0xD1AE98C5))),
    STORY: (0x473F77F8, "cd77df691e763651bd39a891b34d491befd52dcabdc371380a92e039f6d6ea43",
            ((41, NORMAL, 0xD1912D5C, 0xD19130D0), (57, ACTIVE, 0xD1920406, 0xD1920752))),
}
JAPANESE_IMAGES = {
    0xD1A9395D: (1219025160, "51D22D8C0DC6D6D8"),
    0xD1912D5C: (1212721412, "FE0844B7B22D7187"),
    0xD1920406: (1212941228, "1E304DD30B2D4E80"),
}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def cached(index, class_tag=False):
    check(0 <= index < 0x7FFF, "Expected a short archive cache index")
    return pack("<H", index | (0x8000 if class_tag else 0))


def replace_fields(data, start, end, edits):
    out = bytearray()
    cursor = start
    for left, right, replacement in sorted(edits):
        check(cursor <= left < right <= end, "Overlapping native archive fields")
        out.extend(data[cursor:left])
        out.extend(replacement)
        cursor = right
    out.extend(data[cursor:end])
    return bytes(out)


def isolate_japanese(source, fingerprint):
    check(fnv1a64(source[44:-2]).upper() == fingerprint, "Unexpected Japanese source image")
    original = decode_standard_cr6ti_record(source)
    reader = LsbBitReader(source[44:-2])
    check(reader.signed() == 0, "Expected an initial transparent run")
    count = reader.unsigned() + 1
    check(count >= 2, "Expected a splittable transparent run")
    writer = LsbBitWriter()
    for length in (count // 2, count - count // 2):
        writer.signed(0)
        writer.unsigned(length - 1)
    while reader.bit_position < original.stats.consumed_bits:
        writer.bit(reader.bit())
    updated = assemble_record(source, writer.finish())
    verified = decode_standard_cr6ti_record(updated)
    check(verified.rgba == original.rgba and (verified.header.width, verified.header.height) ==
          (original.header.width, original.header.height), "Changing the run layout altered Japanese pixels")
    check(fnv1a64(updated[44:-2]).upper() != fingerprint, "Fingerprint did not change")
    return updated


def parse(plain, schema):
    stream = CrsaVmStream(plain, schema)
    return stream, stream.parse()


def text_declaration(prefix, info_stream, text_object):
    """Reuse the Information page's external CInt and parent identities."""
    entries = list(prefix.cache)

    def emit(obj):
        for index, entry in enumerate(entries):
            if entry.get("key") == obj.get("key") and entry["name"] == obj["name"]:
                return cached(index)
        check(obj["flags"] == 0xC108 and obj["ordinal"] == 0,
              f"Unexpected text-language object descriptor {obj['name']}")
        for index, entry in enumerate(entries):
            if entry.get("kind") == "class" and entry["name"] == obj["name"]:
                label = cached(index, True)
                break
        else:
            declared, = [event for event in info_stream.events
                         if event["event"] == "declare" and event["name"] == obj["name"]]
            label = info_stream.data[declared["offset"]:declared["end"]]
            entries.append({k: declared[k] for k in ("kind", "name", "schema")})
        parent = emit(obj["parent"])
        entries.append(obj)
        return label + pack("<HII", obj["flags"], obj["key"], obj["size"]) + parent + b"\0"

    data = emit(text_object)
    return data, len(entries) - 1, len(entries) - len(prefix.cache)


def patch_script(plain, schema, pairs, images, info_stream, info_commands):
    stream, doc = parse(plain, schema)
    commands = doc["commands"]
    check(not any(c["name"] == "CVmGenericMsg" for c in commands),
          "VM stream uses a binding cache beyond this patch's relocation rules")
    check(commands[-1]["target"] == SENTINEL, "Missing terminal command")
    starts = [0] + [cmd["target"] for cmd in commands[:-1]]
    sizes = [right - left for left, right in zip(starts, starts[1:] + [doc["allocation"]])]
    check(all(size > 0 for size in sizes), "Unexpected native command layout")
    guard_templates = [info_commands[i - 1] for i in (18, 21)]
    language = guard_templates[0]["fields"]["b"]
    check(language["key"] == TEXT, "Unexpected Information text language selector")
    class_index, = [i for i, entry in enumerate(stream.cache) if entry["name"] == "CVmFlagOp"]
    old_text = [i for i, entry in enumerate(stream.cache) if entry.get("key") == TEXT]
    cutoff = 0
    added = 0
    declaration = None
    if old_text:
        text_index, = old_text
    else:
        prefix = CrsaVmStream(plain, schema)
        prefix.pos = 24
        for command in commands[:pairs[0][0] - 1]:
            prefix.command(command["order"])
        cutoff = len(prefix.cache)
        check(class_index < cutoff, "Language instruction class is not yet registered")
        declaration, text_index, added = text_declaration(prefix, info_stream, language)

    def index_after_insertion(index):
        return index + (added if index >= cutoff else 0)

    by_offset = {entry["offset"]: index for index, entry in enumerate(stream.cache) if "offset" in entry}
    plan = []
    for i, cmd in enumerate(commands):
        match = next(((order, helper, jp, cn) for order, helper, jp, cn in pairs if i + 1 in (order, order + 1)), None)
        if match is None:
            plan.append(("original", i, None, None, sizes[i]))
            continue
        order, helper, jp, cn = match
        slot = i + 1 - order
        fields = cmd["fields"]
        args = fields["arguments"]
        key = (jp, cn)[slot]
        check(cmd["name"] == "CVmCall" and fields["script"]["key"] == helper and
              args[0]["key"] == CONTROL and args[3]["key"] == key and
              args[-1]["integer"] == slot and not fields["bindings"] and sizes[i] == 92 and
              plain[cmd["end"] - 5:cmd["end"]] == pack("<IB", 2 + 4 * slot, 0),
              f"Unexpected return registration at {i+1}")
        if helper == ACTIVE:
            check(args[2]["key"] == key, "The active states no longer share one image")
        plan.extend((("guard", i, slot, None, 32),
                     ("original", i, slot, args[3], sizes[i]),
                     ("duplicate", i, 1-slot, None, sizes[i])))

    new_starts, reloc = [], {}
    next_offset = 0
    for kind, i, slot, image, size in plan:
        reloc.setdefault(starts[i], next_offset)
        new_starts.append(next_offset)
        next_offset += size
    reloc[doc["allocation"]] = next_offset
    reloc[SENTINEL] = SENTINEL
    output = bytearray(plain[:12] + pack("<II", next_offset, len(plan)) + plain[20:24])
    used_declaration = False
    for j, (kind, i, slot, image, size) in enumerate(plan):
        cmd = commands[i]
        begin, body, end = cmd["offset"], cmd["body"], cmd["end"]
        successor = new_starts[j+1] if j+1 < len(plan) else SENTINEL
        if kind == "guard":
            template = guard_templates[slot]
            fields = template["fields"]
            check(fields["mode"] == 1 and fields["operation"] == 66 + slot and fields["a"]["integer"] == 0
                  and fields["jump"]["name"] == "null", "Unexpected native language gate")
            encoded_text = cached(text_index)
            if declaration is not None and not used_declaration:
                encoded_text = declaration
                used_declaration = True
            output.extend(cached(class_index, True) + pack("<II", successor, template["flags"]) +
                          pack("<II", 2, 0) + encoded_text + cached(0) +
                          pack("<HBI", fields["operation"], 1, new_starts[j+3]))
            continue
        edits = [(body, body+4, pack("<I", successor))]
        if cmd["name"] == "CVmFlagOp":
            edits.append((end-4, end, pack("<I", reloc[cmd["fields"]["target"]])))
        replacements = []
        if kind == "duplicate":
            fields = cmd["fields"]
            for obj in (fields["script"], *fields["arguments"]):
                if obj.get("kind") == "object" and not obj.get("cached") and begin <= obj["offset"] < end:
                    left, right = obj["offset"], obj["end"]
                    replacements.append((left, right, cached(index_after_insertion(by_offset[left]))))
            edits.append((end-5,end,pack("<IB",2+4*slot,0)))
        if image is not None and image["key"] in images:
            key = image["key"]
            actual = image.get("reference_offset", end) if image.get("cached") else image["end"]
            left = plain.index(pack("<II", key, image["size"]), begin, actual)
            edits.append((left+4,left+8,pack("<I",encode_extent_size(len(images[key])))))
        edits.extend(replacements)
        for event in stream.events:
            left, right = event["offset"], event["end"]
            if event["event"] != "cache" or event["index"] < cutoff or not added or not begin <= left < end:
                continue
            if any(lo <= left < hi for lo, hi, _ in replacements):
                continue
            edits.append((left, right, cached(index_after_insertion(event["index"]), event["mode"] != "object")))
        output.extend(replace_fields(plain, begin, end, edits))
    output.extend(plain[commands[-1]["end"]:])
    _, rebuilt = parse(bytes(output), schema)
    check(rebuilt["command_count"] == len(commands) + 8 and rebuilt["cache_entries"] == doc["cache_entries"] + added,
          "Rebuilt stream has an unexpected command or cache count")
    for j, (kind, i, slot, image, size) in enumerate(plan):
        result = rebuilt["commands"][j]
        check(result["name"] == ("CVmFlagOp" if kind == "guard" else commands[i]["name"]),
              "Rebuilt command sequence differs")
        if kind == "guard":
            check(result["fields"]["b"]["key"] == TEXT and result["fields"]["target"] == new_starts[j+3],
                  "Rebuilt language gate does not target the next pair")
        if kind in ("original","duplicate") and slot is not None:
            args = result["fields"]["arguments"]
            expected = commands[i]["fields"]["arguments"]
            check([arg.get("key") for arg in args] == [arg.get("key") for arg in expected] and
                  args[-1]["integer"] == slot, "Rebuilt return control arguments differ")
    return bytes(output)


def build(original_volume, base_ruo, output):
    check(output.resolve() != base_ruo.resolve(), "Output must differ from the source overlay")
    with base_ruo.open("rb") as base:
        check(file_digest(base, "sha256").hexdigest() == BASE_SHA, "Source overlay must be PM r51")
    redirects = {r.source_raw_offset:r for r in read_footer(base_ruo, 4)[1]}
    images = {}
    with original_volume.open("rb") as stock:
        for key, (offset, fingerprint) in JAPANESE_IMAGES.items():
            check(key not in redirects, "Japanese source is already redirected")
            stock.seek(offset)
            header = stock.read(44)
            images[key] = isolate_japanese(header + stock.read(unpack_from("<I",header,32)[0] + 2), fingerprint)
    schema = NativeVmSchema("pm")
    sources = {}
    for key, (offset, digest, _) in SCRIPTS.items():
        original = (read_crsa_record(base_ruo, decode_extent_offset(redirects[key].ruo_raw_offset, 4)) if key in redirects
                    else read_crsa_record(original_volume, offset))
        check(sha256(original.record).hexdigest() == digest, f"Unexpected baseline script {key:08X}")
        sources[key] = original
    info_stream, info = parse(sources[INFO].plaintext, schema)
    edits = []
    for key, script in sources.items():
        result = patch_script(script.plaintext, schema, SCRIPTS[key][2], images, info_stream, info["commands"])
        edits.append((key, script.header + encode_crsa_encrypted(result, template_header=script.encrypted_header)))
    return build_ruo(output, 4, [*edits, *images.items()], base_ruo=base_ruo)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("original-volume", "base-ruo", "output", "report"):
        parser.add_argument("--"+name, required=True, type=Path)
    args = parser.parse_args()
    report = build(args.original_volume, args.base_ruo, args.output)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
