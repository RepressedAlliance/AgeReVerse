"""Select the empty save-slot label on each native save/load page draw."""

import argparse
import json
from hashlib import sha256
from pathlib import Path
from struct import pack

from pm_information_return_r52 import SENTINEL, cached, check, parse, replace_fields
from rUGP.formats.rio.crsa import encode_crsa_encrypted, read_crsa_record
from rUGP.formats.rio.crypto import decode_extent_offset
from rUGP.formats.rio.crsa_vm_stream import NativeVmSchema
from rUGP.formats.rio.ruo import build_ruo, read_footer


BASE = {
    "pf": (0xA9951133, 0x1A669988, "4b5c7b744938efcc79e85511628ae7875aa34f7406cc57fe680ac8c1643b7970",
           0xA2FCD883, 0xA9D56421),
    "pm": (0xBC230FE2, 0x649E9444, "20d1d20b0fc5cf9bd5572cf05ad085e20999306a9075ea7249593902a780f097",
           0xA2FDD997, 0xD1577BD9),
}
ZH = "无数据"
JA = "NO DATA"
FLAG = "CVmFlagOp"
NATIVE_FLAG_SIZE = 32


def is_empty_draw(command, helper, label):
    fields = command["fields"]
    if command["name"] == "CVmGenericMsg":
        return (fields["operation"]["name"] == "OM_HighLevelRequestUuc2"
                and any(binding["value"].get("key") == label for binding in fields["bindings"]))
    return (command["name"] == "CVmCall" and fields["script"]["key"] == helper
            and len(fields["arguments"]) >= 2 and fields["arguments"][1].get("key") == label)


def build_script(game, plain):
    _, _, _, language, helper = BASE[game]
    schema = NativeVmSchema(game)
    stream, original = parse(plain, schema)
    commands = original["commands"]
    check(commands[-1]["target"] == SENTINEL,
          "Unexpected native command layout")
    label_template = commands[31]
    fields = label_template["fields"]
    literal = fields["a"]
    label = fields["b"]["key"]
    check(label_template["name"] == FLAG and fields["operation"] == 0 and fields["mode"] == 1
          and literal["text"] == ZH and literal["width"] == 2 and fields["jump"]["name"] == "null",
          "Unexpected empty-label assignment")
    guard, = [c for c in commands[:130] if c["name"] == FLAG and c["fields"]["operation"] == 67
              and c["fields"]["b"].get("key") == language and c["fields"]["a"].get("integer") == 0
              and c["fields"]["jump"]["name"] == "null" and c["fields"]["mode"] == 1]
    class_index, = [i for i, entry in enumerate(stream.cache) if entry["name"] == FLAG]
    label_index, = [i for i, entry in enumerate(stream.cache) if entry.get("key") == label]
    language_index, = [i for i, entry in enumerate(stream.cache) if entry.get("key") == language]
    starts = [0] + [cmd["target"] for cmd in commands[:-1]]
    ends = starts[1:] + [original["allocation"]]
    check(ends[31] - starts[31] == NATIVE_FLAG_SIZE, "Unexpected native flag size")
    empty = [i for i, c in enumerate(commands) if is_empty_draw(c, helper, label)]
    draw_counts = {name: sum(commands[i]["name"] == name for i in empty)
                   for name in ("CVmCall", "CVmGenericMsg")}
    check(draw_counts == {"CVmCall": 36, "CVmGenericMsg": 36} and guard["order"] <= empty[0],
          "Unexpected empty-slot draw table")
    positions = {}
    offset = 0
    for i, (start, end) in enumerate(zip(starts, ends)):
        positions[start] = offset
        offset += end - start + (3 * NATIVE_FLAG_SIZE if i in empty else 0)
    positions.update({original["allocation"]: offset, SENTINEL: SENTINEL})
    output = bytearray(plain[:12] + pack("<II", offset, len(commands) + 3 * len(empty)) + plain[20:24])

    def set_label(text, successor):
        return (cached(class_index, True) + pack("<II", successor, label_template["flags"])
                + plain[label_template["body"] + 8:literal["start"]]
                + b"\xff\xfe\xff" + bytes([len(text)]) + text.encode("utf-16-le")
                + plain[literal["end"]:fields["b"]["offset"]] + cached(label_index)
                + pack("<HHBI", 0, 0, 1, successor))

    for i, cmd in enumerate(commands):
        start = positions[starts[i]]
        if i in empty:
            first, second, draw = (start + n * NATIVE_FLAG_SIZE for n in (1, 2, 3))
            output.extend(set_label(JA, first))
            output.extend(cached(class_index, True) + pack("<II", second, guard["flags"])
                          + pack("<II", 2, 0) + cached(language_index) + cached(0) + pack("<HBI", 67, 1, draw))
            output.extend(set_label(ZH, draw))
        edits = [(cmd["body"], cmd["body"] + 4, pack("<I", positions[cmd["target"]]))]
        if cmd["name"] == FLAG:
            edits.append((cmd["end"] - 4, cmd["end"], pack("<I", positions[cmd["fields"]["target"]])))
        output.extend(replace_fields(plain, cmd["offset"], cmd["end"], edits))
    output.extend(plain[commands[-1]["end"]:])

    new_plain = bytes(output)
    _, result = parse(new_plain, schema)
    check(result["cache_entries"] == original["cache_entries"] and result["allocation"] == offset,
          "Archive identities or allocation differ")
    rebuilt = result["commands"]
    added = 0
    replayed = 0
    for i, old in enumerate(commands):
        if i in empty:
            jp, branch, zh, draw = rebuilt[i + added:i + added + 4]
            check([c["name"] for c in (jp, branch, zh)] == [FLAG] * 3, "Unexpected inserted operations")
            draw_pc = zh["target"]
            expected_draw = positions[starts[i]] + 3 * NATIVE_FLAG_SIZE
            check(draw_pc == expected_draw and is_empty_draw(draw, helper, label), "Wrong empty draw")
            for assignment, expected in ((jp, JA), (zh, ZH)):
                f = assignment["fields"]
                check(f["a"]["text"] == expected and f["b"]["key"] == label and f["operation"] == 0
                      and f["mode"] == 1 and f["target"] == assignment["target"], "Wrong label assignment")
            f = branch["fields"]
            check(f["a"]["integer"] == 0 and f["b"]["key"] == language and f["operation"] == 67
                  and f["mode"] == 1 and f["target"] == draw_pc and branch["target"] == jp["target"] + NATIVE_FLAG_SIZE,
                  "Wrong language branch")
            # Each redraw runs the same block, including both switch directions.
            for image_language in ("zh", "ja"):
                observed = []
                for text_language in (0, 1, 0, 1):
                    value = jp["fields"]["a"]["text"]
                    if text_language != f["a"]["integer"]:
                        value = zh["fields"]["a"]["text"]
                    observed.append(value)
                check(observed == [JA, ZH, JA, ZH], f"Language replay failed with {image_language} images")
                replayed += len(observed)
            added += 3
        new = rebuilt[i + added]
        check(new["name"] == old["name"] and new["target"] == positions[old["target"]],
              f"Original opcode or routing changed at {i}")
        back = [(new["body"], new["body"] + 4, pack("<I", old["target"]))]
        if old["name"] == FLAG:
            check(new["fields"]["target"] == positions[old["fields"]["target"]],
                  f"Original branch routing changed at {i}")
            back.append((new["end"] - 4, new["end"], pack("<I", old["fields"]["target"])))
        check(replace_fields(new_plain, new["offset"], new["end"], back) == plain[old["offset"]:old["end"]],
              f"Original command changed beyond relocation at {i}")
    return new_plain, {"empty_draws": draw_counts, "label_redraws_replayed": replayed,
                       "original_commands_unchanged_except_relocation": len(commands),
                       "empty_draw_orders": [commands[i]["order"] for i in empty],
                       "actual_display": "label is selected when an empty save/load slot is drawn"}


def build(game, source_volume, base_ruo, output):
    key, offset, fingerprint, _, _ = BASE[game]
    _, inherited = read_footer(base_ruo, 4)
    check(all(r.source_raw_offset != key for r in inherited), "Save/load resource already redirected")
    record = read_crsa_record(source_volume, offset)
    check(sha256(record.record).hexdigest() == fingerprint, "Unexpected source save/load script")
    plain, evidence = build_script(game, record.plaintext)
    updated = record.header + encode_crsa_encrypted(plain, template_header=record.encrypted_header)
    build_ruo(output, 4, [(key, updated)], base_ruo=base_ruo)
    _, redirects = read_footer(output, 4)
    actual = {r.source_raw_offset: r for r in redirects}
    check(len(actual) == len(inherited) + 1 and all(actual[r.source_raw_offset] == r for r in inherited),
          "Existing resource redirects changed")
    result = read_crsa_record(output, decode_extent_offset(actual[key].ruo_raw_offset, 4))
    check(result.record == updated and result.plaintext == plain, "Empty-label resource readback differs")
    return dict(evidence, script=f"0x{key:08X}", record_sha256=sha256(updated).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", choices=BASE)
    parser.add_argument("source_volume", type=Path)
    parser.add_argument("base_ruo", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    print(json.dumps(build(args.game, args.source_volume, args.base_ruo, args.output), ensure_ascii=False))
