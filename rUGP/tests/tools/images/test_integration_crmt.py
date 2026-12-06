from __future__ import annotations

from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

from PIL import Image

from rUGP.formats.images.crmti_decode import parse_crmt
from rUGP.formats.images.crmti_encode import encode_crmt, encode_level
from rUGP.formats.rio.crypto import encode_extent_offset, encode_extent_size
from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tests.formats.images.test_crimp import example_record
from rUGP.tools.images.integrate_bundle import assemble
from rUGP.tools.images.integration_crmt import CrmtIntegrationError, prepare_crmt_target, prepare_crmt_targets
from rUGP.tools.images.integration_crmt_pixels import derive_localized_levels
from rUGP.tools.images.replace_crmt import _premultiplied_resize


def sha(payload):
    return hashlib.sha256(payload).hexdigest()


def parent(*, imp=None, auxiliary=None, base=(0, 0), sizes=((8, 4), (4, 2))):
    parts, slots, image_index = [b"\x80\x04\x02\x05"], 9, 0
    for entry, name, schema in ((imp, bytes.fromhex("3c a1 e5"), 4),
                                 (auxiliary, bytes.fromhex("3c 35 e4"), 1)):
        if entry:
            offset, extent = entry
            parts.append(struct.pack("<HHB", 0xFFFF, schema, len(name)) + name)
            parts.append(struct.pack("<HIIHB", 0xC108, encode_extent_offset(offset, 4),
                                     encode_extent_size(extent), 4, 0))
            slots += 2
            if schema == 4:
                image_index = slots - 1
        else:
            parts.append(b"\0\0")
    slots += 1
    parts.append(struct.pack("<HHHHHHiiiiBHIHB", 1, 4, 4, 10, *sizes[0],
                             65536, 65536, *base, 0, 85, 0xFFFFFFFF, image_index, len(sizes)))
    for index, (width, height) in enumerate(sizes):
        wrapper = struct.pack("<HH", 0x8000 | slots, 0xC040)
        parts.extend((wrapper, struct.pack("<HHIIIH", width, height, 0x0707070F, 2, 1024, 0), b"\0\0"))
    return b"".join(parts) + b"\0\0"


class IntegrationCrmtTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def file(self, name, data):
        (self.root / name).write_bytes(data)
        return {"path": name, "sha256": sha(data)}

    def source(self, name, data, *, offset=0x400, archive="synthetic.rio.001"):
        result = self.file(name, data)
        return dict(result, offset=0, archive_offset=offset, extent=len(data), archive=archive,
                    volume_base=0x10000, global_offset=0x10000 + offset,
                    raw_key=encode_extent_offset(0x10000 + offset, 4))

    def png(self, name, size=(8, 4), colour=(224, 128, 64, 255)):
        image = Image.new("RGBA", size, colour)
        image.save(self.root / name)
        return dict(path=name, sha256=sha((self.root / name).read_bytes()), width=size[0], height=size[1])

    def row(self, *, original=None, candidate=None, links=(), placement=None):
        original = original or parent()
        png = self.png("selected.png")
        levels, _ = parse_crmt(original)
        top = Image.open(self.root / png["path"]).convert("RGBA").tobytes()
        rgba = [top] + [_premultiplied_resize(top, (8, 4), (level.width, level.height)) for level in levels[1:]]
        candidate = candidate or encode_crmt(original, rgba)[0]
        return {"id": "SYNTHETIC", "game": "pm", "branch": "shared", "object_id": "CRmt:V1:00000400",
                "kind": "crmt", "source": self.source("source.crmt", original),
                "candidate": self.file("candidate.crmt", candidate), "selected_png": png,
                "mip_strategy": "premultiplied-lanczos", "links": list(links),
                "placement": placement or {"base_offset_before": [0, 0], "base_offset_after": [0, 0]}}

    def test_current_png_and_all_mips_checked_without_native_claim(self):
        row = self.row()
        result = prepare_crmt_target(row, root=self.root)
        self.assertEqual(result[0], row["source"]["raw_key"])
        self.assertEqual(result[1], (self.root / "candidate.crmt").read_bytes())
        self.assertEqual(len(result[2]["levels"]), 2)
        self.assertFalse(result[2]["native_display_verified"])
        self.assertTrue(result[2]["current_png_all_mips_checked"])

    def test_wrong_physical_identity_rejected_without_dimension_search(self):
        for field, value, message in (("global_offset", 0x10800, "global offset"),
                                      ("raw_key", 0, "raw key"), ("sha256", "0" * 64, "SHA-256")):
            row = self.row()
            row["source"][field] = value
            with self.subTest(field=field), self.assertRaisesRegex(CrmtIntegrationError, message):
                prepare_crmt_target(row, root=self.root)

    def test_old_filename_and_proof_cannot_hide_current_png_drift(self):
        row = self.row()
        row["selected_png"] = self.png("selected.png", colour=(32, 64, 96, 255))
        with self.assertRaisesRegex(CrmtIntegrationError, "current PNG encoding"):
            prepare_crmt_target(row, root=self.root)

    def test_png_file_hash_drift_rejected(self):
        row = self.row()
        self.png("selected.png", colour=(32, 64, 96, 255))
        with self.assertRaisesRegex(CrmtIntegrationError, "current PNG SHA-256"):
            prepare_crmt_target(row, root=self.root)

    def localized_row(self, strategy):
        row = self.row(original=parent() + bytes(range(134)))
        image = Image.new('RGBA', (8, 4), (0, 0, 0, 0))
        image.putpixel((3, 2), (224, 128, 64, 255))
        image.save(self.root / 'localized.png')
        row['selected_png'] = dict(self.file('localized.png', (self.root / 'localized.png').read_bytes()), width=8, height=4)
        row['mip_strategy'] = strategy
        mask = None
        box = None
        if strategy == 'masked-native-lanczos':
            mask_image = Image.new('L', (8, 4), 0)
            mask_image.putpixel((3, 2), 255)
            mask_image.save(self.root / 'mask.png')
            mask = (self.root / 'mask.png').read_bytes()
            row['mask'] = self.file('mask.png', mask)
        elif strategy == 'boxed-lanczos':
            box = [2, 1, 5, 4]
            row['edit_box'] = box
        source = (self.root / 'source.crmt').read_bytes()
        inputs, mode, _ = derive_localized_levels(source_levels=parse_crmt(source)[0],
            top_rgba=image.tobytes(), top_size=image.size, strategy=strategy, mask_png=mask, box=box)
        candidate = encode_crmt(source, inputs, assume_decoded_rgba=mode)[0]
        row['candidate'] = self.file('localized.crmt', candidate)
        return row

    def test_local_recipes_preserve_outside_pixels_and_entire_source_tail(self):
        for strategy in ('masked-native-lanczos', 'boxed-lanczos', 'native-lanczos'):
            with self.subTest(strategy=strategy):
                row = self.localized_row(strategy)
                _, record, report = prepare_crmt_target(row, root=self.root)
                tail = parse_crmt(record)[1]
                self.assertEqual(tail, b'\0\0' + bytes(range(134)))
                if strategy != 'native-lanczos':
                    self.assertTrue(all(level['outside_edit_region_exact'] for level in report['levels']))
                truncated = record[:-134]
                row['candidate'] = self.file('truncated.crmt', truncated)
                with self.assertRaisesRegex(CrmtIntegrationError, 'trailer changed'):
                    prepare_crmt_target(row, root=self.root)

    def test_local_recipe_rejects_current_png_changes_outside_edit_region(self):
        row = self.localized_row('masked-native-lanczos')
        image = Image.open(self.root / 'localized.png').convert('RGBA')
        image.putpixel((0, 0), (128, 128, 128, 255))
        image.save(self.root / 'localized.png')
        row['selected_png']['sha256'] = sha((self.root / 'localized.png').read_bytes())
        with self.assertRaisesRegex(ValueError, 'outside its declared edit region'):
            prepare_crmt_target(row, root=self.root)

    def test_local_recipe_mask_content_drift_is_rejected(self):
        row = self.localized_row('masked-native-lanczos')
        Image.new('L', (8, 4), 255).save(self.root / 'mask.png')
        with self.assertRaisesRegex(CrmtIntegrationError, 'current edit mask SHA-256'):
            prepare_crmt_target(row, root=self.root)

    def test_old_lower_mip_rejected_even_when_l0_matches(self):
        row = self.row()
        source = (self.root / "source.crmt").read_bytes()
        top = Image.open(self.root / "selected.png").convert("RGBA").tobytes()
        candidate, _, _ = encode_crmt(source, [top, bytes((32, 64, 96, 255)) * (4 * 2)])
        row["candidate"] = self.file("candidate.crmt", candidate)
        with self.assertRaisesRegex(CrmtIntegrationError, "mip 1"):
            prepare_crmt_target(row, root=self.root)

    def test_explicit_mips_require_current_l0_and_complete_order(self):
        row = self.row()
        row["mip_strategy"] = "explicit"
        row["levels"] = [dict(row["selected_png"], level=0), dict(self.png("mip1.png", (4, 2)), level=1)]
        prepare_crmt_target(row, root=self.root)
        row["levels"][1]["level"] = 0
        with self.assertRaisesRegex(CrmtIntegrationError, "indices"):
            prepare_crmt_target(row, root=self.root)
        row["levels"] = row["levels"][:1]
        with self.assertRaisesRegex(CrmtIntegrationError, "every mip"):
            prepare_crmt_target(row, root=self.root)

    def test_placement_y48_requires_exact_candidate_and_source_evidence(self):
        original = parent()
        shifted = parent(base=(0, 48 * 65536))
        top = bytes((224, 128, 64, 255)) * 32
        candidate = encode_crmt(shifted, [top, _premultiplied_resize(top, (8, 4), (4, 2))])[0]
        evidence = {"id": "SYNTHETIC", "source_record_sha256": sha(original),
                    "candidate_record_sha256": sha(candidate), "metadata_change": {
                        "old_base_offset_i32": [0, 0], "new_base_offset_i32": [0, 48 * 65536]}}
        placement = {"base_offset_before": [0, 0], "base_offset_after": [0, 48 * 65536],
                     "evidence": self.file("placement.json", json.dumps(evidence).encode())}
        row = self.row(original=original, candidate=candidate, placement=placement)
        result = prepare_crmt_target(row, root=self.root)
        self.assertTrue(result[2]["placement"]["changed"])
        evidence["candidate_record_sha256"] = "0" * 64
        row["placement"]["evidence"] = self.file("placement.json", json.dumps(evidence).encode())
        with self.assertRaisesRegex(CrmtIntegrationError, "another candidate"):
            prepare_crmt_target(row, root=self.root)

    def test_parent_other_metadata_change_rejected(self):
        row = self.row()
        candidate = bytearray((self.root / "candidate.crmt").read_bytes())
        candidate[22] ^= 1  # Scale field, outside the declared base offset.
        row["candidate"] = self.file("candidate.crmt", bytes(candidate))
        with self.assertRaisesRegex(CrmtIntegrationError, "outside declared"):
            prepare_crmt_target(row, root=self.root)

    def test_all_external_alias_slots_need_exact_linked_record(self):
        imp = example_record().to_bytes()
        source = self.source("image.crimp", imp, offset=0x1000)
        original = parent(imp=(source["global_offset"], len(imp)))
        row = self.row(original=original, links=[{"slot": slot, "source": source}
                                               for slot in ("dependency_0", "image_mp")])
        result = prepare_crmt_target(row, root=self.root)
        self.assertEqual(len(result[2]["links"]), 2)
        row["links"].pop()
        with self.assertRaisesRegex(CrmtIntegrationError, "all non-null"):
            prepare_crmt_target(row, root=self.root)
        wrong = deepcopy(source)
        wrong["global_offset"] += 4
        wrong["archive_offset"] += 4
        wrong["raw_key"] = encode_extent_offset(wrong["global_offset"], 4)
        row["links"] = [{"slot": slot, "source": wrong} for slot in ("dependency_0", "image_mp")]
        with self.assertRaisesRegex(CrmtIntegrationError, "exact parent reference"):
            prepare_crmt_target(row, root=self.root)

    def test_batch_rejects_duplicate_physical_target(self):
        row = self.row()
        with self.assertRaisesRegex(CrmtIntegrationError, "duplicate"):
            prepare_crmt_targets([row, deepcopy(row)], root=self.root)

    def test_same_adoption_can_have_multiple_explicit_physical_branches(self):
        row = self.row()
        other = deepcopy(row)
        other["object_id"] = "CRmt:V1:00000800"
        other["branch"] = "english"
        other["source"]["archive_offset"] = 0x800
        other["source"]["global_offset"] = 0x10800
        other["source"]["raw_key"] = encode_extent_offset(0x10800, 4)
        self.assertEqual(len(prepare_crmt_targets([row, other], root=self.root)), 2)

    def test_batch_resolves_external_crmti_and_rejects_missing_target(self):
        old_blob = b"\0\0"
        external = b"\0\1" + struct.pack("<HHIIIH", 8, 4, 0x0707070F, 2, 1024, 0) + old_blob
        ext_source = self.source("external.crmti", external, offset=0x2000)
        imp = example_record().to_bytes()
        imp_source = self.source("image.crimp", imp, offset=0x1000)
        original = parent(imp=(imp_source["global_offset"], len(imp)),
                          auxiliary=(ext_source["global_offset"], len(external)))
        links = [{"slot": slot, "source": imp_source} for slot in ("dependency_0", "image_mp")]
        links.append({"slot": "dependency_1", "source": ext_source, "target_id": "EXTERNAL"})
        row = self.row(original=original, links=links)
        top = Image.open(self.root / "selected.png").convert("RGBA").tobytes()
        blob, active, _, _ = encode_level(width=8, height=4, meta=0x0707070F, rgba=top)
        candidate = b"\0\1" + struct.pack("<HHIIIH", 8, 4, 0x0707070F, len(blob), 1024, active) + blob
        external_row = {"id": "EXTERNAL", "game": "pm", "branch": "shared", "object_id": "CRmti:V1:00002000",
                        "kind": "crmti", "source": ext_source, "candidate": self.file("new.crmti", candidate),
                        "selected_png": row["selected_png"], "mip_strategy": "premultiplied-lanczos",
                        "parent": {"source": row["source"], "slot": "dependency_1", "target_id": row["id"]}}
        result = prepare_crmt_targets([row, external_row], root=self.root)
        self.assertEqual(len(result), 2)
        with self.assertRaisesRegex(CrmtIntegrationError, "target_id is absent"):
            prepare_crmt_targets([row], root=self.root)
        external_row["parent"]["slot"] = "dependency_0"
        with self.assertRaisesRegex(CrmtIntegrationError, "exact parent reference"):
            prepare_crmt_targets([row, external_row], root=self.root)

    def bundle_fixture(self):
        """Real ordinary/header baseline plus two CRmt branches in one RUO."""
        from rUGP.tests.tools.images.test_integrate_bundle import IntegrationTests
        fixture = IntegrationTests("test_selected_bytes_and_effective_hash_table_come_from_same_row")
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        first = self.row()
        second = deepcopy(first)
        second["object_id"] = "CRmt:V1:00000800"
        second["branch"] = "english"
        second_source = parent(base=(65536, 0))
        second["source"] = self.source("second-source.crmt", second_source, offset=0x800)
        top = Image.open(self.root / first["selected_png"]["path"]).convert("RGBA").tobytes()
        second_candidate = encode_crmt(second_source, [top, _premultiplied_resize(top, (8, 4), (4, 2))])[0]
        second["candidate"] = self.file("second-candidate.crmt", second_candidate)
        second["placement"] = {"base_offset_before": [65536, 0], "base_offset_after": [65536, 0]}
        for row in (first, second):
            for field in ("source", "candidate", "selected_png"):
                row[field]["path"] = str(self.root / row[field]["path"])
        ruo_name = "photonmelodies11.rio.ruo1"
        baseline = fixture.root / "baseline.ruo"
        build_ruo(baseline, 4, [(row["source"]["raw_key"], Path(row["source"]["path"]).read_bytes())
                               for row in (first, second)])
        fixture.spec["baseline"]["files"].append(dict(path=baseline.name, sha256=sha(baseline.read_bytes()),
                                                        game="pm", target=ruo_name))
        targets = [dict(game="pm", path=ruo_name, transport="crmt", integration="existing",
                        binding_evidence="Explicit synthetic original parent and archive key", crmt=row)
                   for row in (first, second)]
        fixture.spec["scope_ids"].append(first["id"])
        fixture.spec["rows"].append(dict(id=first["id"], decision=dict(action="adopt", evidence="Synthetic adoption"),
            selected={"path": first["selected_png"]["path"], "sha256": first["selected_png"]["sha256"], "size": [8, 4]},
            required_targets=["pm:" + ruo_name + "#" + row["object_id"] for row in (first, second)], targets=targets))
        return fixture, baseline, (first, second)

    def test_assemble_two_physical_objects_for_one_adoption_into_one_ruo(self):
        fixture, baseline, rows = self.bundle_fixture()
        before = baseline.read_bytes()
        output = fixture.root / "assembled"
        report = assemble(fixture.spec, fixture.root, output)
        final = output / "files/pm/photonmelodies11.rio.ruo1"
        data = final.read_bytes()
        _, refs = read_footer(final, 4)
        actual = {ref.source_raw_offset: data[decode_extent_offset(ref.ruo_raw_offset, 4):
                  decode_extent_offset(ref.ruo_raw_offset, 4) + decode_extent_size(ref.replacement_raw_size)]
                  for ref in refs}
        expected = {row["source"]["raw_key"]: Path(row["candidate"]["path"]).read_bytes() for row in rows}
        self.assertEqual(actual, expected)
        self.assertNotEqual(*expected.values())  # Each branch has its own parent geometry.
        self.assertEqual(baseline.read_bytes(), before)
        self.assertEqual(len(report["crmt"]), 2)
        self.assertEqual(len(report["ruo"]), 1)
        self.assertFalse(report["native_display_verified"])
        self.assertFalse(report["player_patch"])

    def test_assemble_rejects_adopt_defer_conflict_on_same_physical_crmt(self):
        fixture, _, _ = self.bundle_fixture()
        deferred = deepcopy(fixture.spec["rows"][-1])
        deferred["id"] = "DEFERRED-SAME-PHYSICAL"
        deferred["decision"]["action"] = "defer"
        deferred["targets"] = deferred["targets"][:1]
        deferred["targets"][0]["crmt"]["id"] = deferred["id"]
        deferred["required_targets"] = deferred["required_targets"][:1]
        fixture.spec["rows"].append(deferred)
        fixture.spec["scope_ids"].append(deferred["id"])
        output = fixture.root / "conflicting"
        with self.assertRaisesRegex(ValueError, "conflicting"):
            assemble(fixture.spec, fixture.root, output)
        self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
