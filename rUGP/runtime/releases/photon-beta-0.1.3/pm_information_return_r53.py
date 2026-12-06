"""Build PM's Information and story selector return buttons in their native text slots."""

import argparse
from hashlib import file_digest, sha256
import json
from pathlib import Path
import re
from struct import pack, unpack_from
from zipfile import ZipFile

from rUGP.formats.images.cr6ti_decode import decode_standard_cr6ti_record
from rUGP.formats.rio.crsa import encode_crsa_encrypted, read_crsa_record
from rUGP.formats.rio.crsa_vm_stream import NativeVmSchema
from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size, encode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tools.images.replay_shared_surfaces import fnv1a64
from pm_information_return_r52 import SCRIPTS, STORY, check, parse, replace_fields

BASE_SHA = "be385724a17b8a45f6532c0a865f6ffdf4286a7b94897ad8720160c217fc3060"
SLOTS_SHA = "b8aba308a5953f894e3fe04493221ea6be1c5bfe625e7f777be714af2e842c0e"
PREVIOUS = "files/photonmelodies11.rio.ruo1"
CN_FINGERPRINTS = {
    0xD1A93CA0: "ECEC6F4F7C903A39",
    0xD1AE98C5: "D94038448CACBCCA",
    0xD19130D0: "0A4A060DA46540AC",
    0xD1920752: "5E7408D0CB85C88F",
}


def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def native_record(stock, key):
    origin = decode_extent_offset(STORY, 4) - SCRIPTS[STORY][0]
    stock.seek(decode_extent_offset(key, 4) - origin)
    header = stock.read(44)
    return header + stock.read(unpack_from("<I", header, 32)[0] + 2)


def read_redirected_image(overlay, redirect):
    with overlay.open("rb") as stream:
        stream.seek(decode_extent_offset(redirect.ruo_raw_offset, 4))
        return stream.read(decode_extent_size(redirect.replacement_raw_size))


def source_signature(record):
    size = unpack_from("<I", record, 32)[0]
    return f"{size:010d}_{fnv1a64(record[44:44 + size]).upper()}"


def read_slot_script(stock_path, slot_ruo, slot_redirects, key):
    offset, expected, _ = SCRIPTS[key]
    if key in slot_redirects:
        record = read_crsa_record(slot_ruo, decode_extent_offset(slot_redirects[key].ruo_raw_offset, 4))
    else:
        record = read_crsa_record(stock_path, offset)
    check(sha256(record.record).hexdigest() == expected, f"Unexpected native slot script {key:08X}")
    return record


def update_refs(record, script_key, schema, images):
    plain = record.plaintext
    _, original = parse(plain, schema)
    edits = []
    selected = {}
    for order, helper, jp, cn in SCRIPTS[script_key][2]:
        for slot, key in enumerate((jp, cn)):
            cmd = original["commands"][order + slot - 1]
            args = cmd["fields"]["arguments"]
            check(cmd["name"] == "CVmCall" and cmd["fields"]["script"]["key"] == helper
                  and args[-1]["integer"] == slot and args[3]["key"] == key,
                  f"Unexpected language registration at {script_key:08X}/{order + slot}")
            fields = pack("<II", key, args[3]["size"])
            first = plain.index(fields, cmd["offset"], cmd["end"])
            check(plain.find(fields, first + 1, cmd["end"]) == -1, "Ambiguous image extent")
            extent = encode_extent_size(len(images[key]))
            edits.append((first + 4, first + 8, pack("<I", extent)))
            selected[order + slot] = (key, extent)
    updated = replace_fields(plain, 0, len(plain), edits)
    _, new = parse(updated, schema)
    check(len(original["commands"]) == len(new["commands"]), "Script command count changed")
    for old_cmd, new_cmd in zip(original["commands"], new["commands"], strict=True):
        if old_cmd["order"] in selected:
            key, extent = selected[old_cmd["order"]]
            refs = [a for a in new_cmd["fields"]["arguments"] if a.get("name") == "Cr6Ti"]
            check(refs and all((ref["key"], ref["size"]) == (key, extent) for ref in refs),
                  "Active or normal image reference was not rewritten")
        else:
            check(plain[old_cmd["offset"]:old_cmd["end"]] ==
                  updated[new_cmd["offset"]:new_cmd["end"]], "An unrelated instruction changed")
    return record.header + encode_crsa_encrypted(updated, template_header=record.encrypted_header)


def build(stock_path, base, slot_ruo, baseline_installer, output):
    check(digest(base) == BASE_SHA and digest(slot_ruo) == SLOTS_SHA, "Expected PM r52 and r51 overlays")
    _, previous = read_footer(base, 4)
    previous = {r.source_raw_offset: r for r in previous}
    _, slot_redirects = read_footer(slot_ruo, 4)
    slot_redirects = {r.source_raw_offset: r for r in slot_redirects}
    patch = Path(__file__).with_name("pm.sources.patch").read_text(encoding="utf-8")
    save_routes = {(int(key, 16), int(extent, 16)) for key, extent in re.findall(
        r"^\+\s+\{ [01]U, UINT32_C\(0x([0-9A-F]+)\), UINT32_C\(0x([0-9A-F]+)\), UINT32_C",
        patch, re.M)}
    check(len(save_routes) > 1500, "Could not read PM saved image routes")

    images, evidence = {}, {}
    with ZipFile(baseline_installer) as installer, stock_path.open("rb") as stock:
        signatures = {name.rsplit("/",1)[-1][:-4] for name in installer.namelist()
                      if "/sidecars/PM/" in name and name.endswith(".png")}
        with installer.open(PREVIOUS) as stream:
            check(file_digest(stream, "sha256").hexdigest() == BASE_SHA, "Installer is not PM r52")
        for script_key, (_, _, pairs) in SCRIPTS.items():
            for order, helper, jp, cn in pairs:
                jp_original = native_record(stock, cn if jp == 0xD1AE9BE5 else jp)
                for slot, key in enumerate((jp, cn)):
                    if key in previous:
                        image = read_redirected_image(base, previous[key])
                    else:
                        image = native_record(stock, key)
                    signature = source_signature(image)
                    if slot == 0:
                        check(signature not in signatures and
                              (key, encode_extent_size(len(image))) not in save_routes,
                              f"Japanese key can still trigger a picture-language route: {key:08X}")
                        original_pixels = decode_standard_cr6ti_record(jp_original).rgba
                        check(decode_standard_cr6ti_record(image).rgba == original_pixels,
                              f"Japanese pixels changed: {key:08X}")
                        stats = {"jp_rgba_sha256": sha256(original_pixels).hexdigest()}
                    else:
                        fingerprint = CN_FINGERPRINTS[key]
                        check(signature in signatures and signature.endswith("_" + fingerprint),
                              f"Missing approved Chinese image: {key:08X} {signature}")
                        name, = [n for n in installer.namelist() if n.endswith("/" + signature + ".png")]
                        stats = {"source_png": name, "source_png_sha256": sha256(installer.read(name)).hexdigest()}
                    images[key] = image
                    evidence[f"{key:08X}"] = {
                        "script": f"{script_key:08X}", "instruction": order + slot,
                        "slot": slot, "helper": f"{helper:08X}", "record_sha256": sha256(image).hexdigest(),
                        "source_signature": signature, "encoded_extent": f"{encode_extent_size(len(image)):08X}",
                        **stats,
                    }
    schema = NativeVmSchema("pm")
    edits = [(key, update_refs(read_slot_script(stock_path, slot_ruo, slot_redirects, key), key, schema, images))
             for key in SCRIPTS]
    report = build_ruo(output, 4, edits, base_ruo=base)
    _, redirects = read_footer(output, 4)
    updated = {r.source_raw_offset: r for r in redirects}
    check({key for key in updated.keys() | previous.keys() if updated.get(key) != previous.get(key)}
          == set(SCRIPTS), "An unrelated overlay redirect changed")
    base_end = report["inherited_data_size"]
    with output.open("rb") as new, base.open("rb") as old:
        for position in range(0, base_end, 1024 * 1024):
            size = min(base_end - position, 1024 * 1024)
            check(new.read(size) == old.read(size), "An unrelated overlay payload changed")
    report["image_records"] = evidence
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("original-volume", "base-ruo", "native-slots-ruo", "baseline-installer", "output", "report"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    report = build(args.original_volume, args.base_ruo, args.native_slots_ruo, args.baseline_installer, args.output)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
