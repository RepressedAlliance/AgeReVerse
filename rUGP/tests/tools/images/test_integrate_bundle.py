from copy import deepcopy
from io import BytesIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

from rUGP.tools.images.integrate_bundle import (
    SCHEMA, assemble, c_array, digest, png_info, resolve, safe_target, table_rows, authenticate_selector, authenticate_identity,
)
from rUGP.tools.images.freeze_image_baseline import freeze


class IntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.old = self.png((10, 20, 30, 255))
        self.new = self.png((30, 20, 10, 255))
        self.payload = b"exact native payload"
        self.fnv = 14695981039346656037
        for byte in self.payload:
            self.fnv = ((self.fnv ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
        self.target = f"PhotonR2Assets/v6/sidecars/PM/{len(self.payload):010d}_{self.fnv:016X}.png"
        size, rgba = png_info(self.old)
        row = ("    {\n" + f"        UINT32_C({len(self.payload)}), UINT64_C(0x{self.fnv:016X}),\n"
               + f"        UINT32_C(2), UINT32_C(2),\n        {c_array(digest(self.old))},\n"
               + f"        {c_array(rgba)},\n    }},")
        headers = []
        for game in ("pm", "pf"):
            text = (f"static const PhotonV6ExactRgbaEntry photon_v6_{game}_exact_rgba[] = {{\n{row}\n}};\n"
                    f"static const uint32_t photon_v6_{game}_exact_rgba_count = UINT32_C(1);\n")
            headers.append(dict(**self.lock(f"{game}.h", text.encode()),
                                target=f"photon_v6_{game}_exact_rgba_table.generated.h"))
        self.spec = dict(schema=SCHEMA, scope_ids=["G1"], unresolved=[],
            baseline=dict(id="actual-test-package", generated={"pm": headers},
                          files=[dict(**self.lock("baseline.png", self.old), game="pm", target=self.target)]),
            rows=[dict(id="G1", decision=dict(action="adopt", evidence="existing human adoption; old content hash unavailable"),
                       selected=dict(**self.lock("selected.png", self.new), size=[2, 2]),
                       required_targets=["pm:" + self.target],
                       targets=[dict(game="pm", path=self.target, transport="ordinary", integration="existing",
                           binding_evidence="exact original record and established runtime route",
                           previous=dict(sha256=digest(self.old)),
                           identity=dict(source_asset_id="pm:rio000:0x0", archive="original.rio",
                               record=dict(path="native.record", offset=0, bytes=len(self.payload), sha256=digest(self.payload)),
                               payload=dict(offset=0, bytes=len(self.payload), sha256=digest(self.payload), fnv1a64=f"{self.fnv:016X}")),
                           language=dict(mode="translation", context=""),
                           placement=dict(size=[2, 2], clip=None, alpha="straight-rgba"))])])
        (self.root / "native.record").write_bytes(self.payload)

    def png(self, color):
        stream = BytesIO()
        Image.new("RGBA", (2, 2), color).save(stream, format="PNG")
        return stream.getvalue()

    def lock(self, name, data):
        (self.root / name).write_bytes(data)
        return dict(path=name, sha256=digest(data))

    def test_selected_bytes_and_effective_hash_table_come_from_same_row(self):
        report = assemble(self.spec, self.root, self.root / "out")
        final = self.root / "out/files/pm" / self.target
        self.assertEqual(final.read_bytes(), self.new)
        table = (self.root / "out/generated/pm/photon_v6_pm_exact_rgba_table.generated.h").read_text()
        entry, = table_rows(table, "pm")
        self.assertEqual(entry["png_sha256"], digest(self.new))
        self.assertEqual(entry["rgba_sha256"], png_info(self.new)[1])
        self.assertFalse(report["native_display_verified"])
        self.assertFalse(report["player_patch"])

    def test_missing_physical_target_and_unresolved_decision_fail_before_output(self):
        for mutate in (lambda s: s["rows"][0]["required_targets"].append("pm:missing.png"),
                       lambda s: s.update(unresolved=["G1"])):
            spec = deepcopy(self.spec)
            mutate(spec)
            with self.assertRaises(ValueError):
                assemble(spec, self.root, self.root / "out")
            self.assertFalse((self.root / "out").exists())

    def test_changed_adoption_record_and_old_target_are_rejected(self):
        for name in ("selected.png", "native.record", "baseline.png"):
            before = (self.root / name).read_bytes()
            (self.root / name).write_bytes(b"changed" + before[7:])
            with self.assertRaises(ValueError):
                resolve(self.spec, self.root)
            (self.root / name).write_bytes(before)

    def test_conflicting_shared_target_does_not_fall_back_to_old_art(self):
        spec = deepcopy(self.spec)
        second = deepcopy(spec["rows"][0])
        second["id"] = "G2"
        second["selected"] = dict(**self.lock("other.png", self.old), size=[2, 2])
        spec["rows"].append(second)
        spec["scope_ids"].append("G2")
        with self.assertRaisesRegex(ValueError, "conflicting"):
            resolve(spec, self.root)

    def test_pm_tutorial_requires_both_registered_routes_for_one_png(self):
        path = "PhotonR2Assets/v6/payload/PM/tutorial.png"
        self.spec["baseline"]["files"].append(
            dict(**self.lock("tutorial.png", self.old), game="pm", target=path))
        generated = self.spec["baseline"]["generated"]["pm"]
        table_rows_text = []
        selectors = []
        source = "pm:rio000:0x0"
        for number, index in enumerate((40, 99)):
            selectors.extend('    {\n        1U, UINT64_C(0x1)\n    },\n'
                             for _ in range(index - len(selectors) - 1))
            row = deepcopy(self.spec["rows"][0])
            row["id"] = f"tutorial-{index}"
            row["required_targets"] = ["pm:" + path]
            target, = row["targets"]
            context = f"tutorial-route-{index}"
            data = self.payload + bytes(number)
            fnv = 14695981039346656037
            for byte in data:
                fnv = ((fnv ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
            target.update(path=path, transport="special", stable_identity=index,
                          language=dict(mode="translation" if index == 40 else "shared",
                                        context=context, translation_witness=index == 40))
            target["identity"].update(codec="Cr6Ti",
                                      record=dict(**self.lock(f"native-{index}.record", data),
                                                  offset=0, bytes=len(data)),
                                      payload=dict(offset=0, bytes=len(data), sha256=digest(data),
                                                   fnv1a64=f"{fnv:016X}"))
            self.spec["scope_ids"].append(row["id"])
            self.spec["rows"].append(row)
            table_rows_text.append(
                f'    {{\n        "{source}", "{context}", L"payload\\\\PM\\\\tutorial.png",\n'
                f'        2U, {len(data)}U, UINT64_C(0x{fnv:016X}), 2U, 2U,\n'
                f'        {c_array(digest(self.old))},\n        {c_array(png_info(self.old)[1])},\n'
                '        1U, 1U, 0U\n    },\n')
            selectors.append(
                f'    {{\n        {len(data)}U, UINT64_C(0x{fnv:016X}),\n'
                f'        {c_array(digest(data))},\n        "{source}", "{context}", {index}U\n    }},\n')
        for name, entries in (("special57", table_rows_text), ("pm_special40", selectors)):
            filename = f"photon_v6_{name}_table.generated.h"
            generated.append(dict(**self.lock(filename, "".join(entries).encode()), target=filename))

        result = resolve(self.spec, self.root)
        self.assertEqual(result["files"]["pm", path], self.new)
        effective = table_rows(result["generated"]["pm"]["photon_v6_special57_table.generated.h"], "special")
        self.assertEqual([entry["png_sha256"] for entry in effective], [digest(self.new)] * 2)
        replay_payloads = {value for (key, _), value in result["payloads"].items() if key == ("pm", path)}
        self.assertEqual(replay_payloads, {self.payload, self.payload + b"\0"})

        incomplete = deepcopy(self.spec)
        incomplete["scope_ids"].pop()
        incomplete["rows"].pop()
        with self.assertRaisesRegex(ValueError, "target/table physical identity mismatch"):
            resolve(incomplete, self.root)
        displaced = deepcopy(self.spec)
        header = displaced["baseline"]["generated"]["pm"][-1]
        header.update(self.lock("displaced.h", "".join(selectors[1:]).encode()))
        with self.assertRaisesRegex(ValueError, "runtime table position"):
            resolve(displaced, self.root)
        self.spec["rows"][-1]["selected"] = dict(**self.lock("wrong.png", self.old), size=[2, 2])
        with self.assertRaisesRegex(ValueError, "conflicting bindings"):
            resolve(self.spec, self.root)
        self.spec["rows"][-1]["selected"] = self.spec["rows"][-2]["selected"]
        self.spec["rows"][-1]["targets"][0]["language"]["context"] = "tutorial-route-40"
        for header in generated[-2:]:
            data = (self.root / header["path"]).read_bytes()
            header.update(self.lock(header["path"], data.replace(b"tutorial-route-99", b"tutorial-route-40")))
        with self.assertRaisesRegex(ValueError, "conflicting bindings"):
            resolve(self.spec, self.root)

    def test_defer_explicitly_retains_baseline_without_claiming_new_art(self):
        self.spec["rows"][0]["decision"]["action"] = "defer"
        result = resolve(self.spec, self.root)
        self.assertEqual(result["files"]["pm", self.target], self.old)
        self.assertFalse(result["rows"][0]["adoption_applied"])

    def test_unlisted_effective_table_target_is_an_error(self):
        self.spec["baseline"]["files"].clear()
        self.spec["rows"].clear()
        self.spec["scope_ids"].clear()
        with self.assertRaisesRegex(ValueError, "effective table target missing"):
            resolve(self.spec, self.root)

    def test_existing_output_cannot_reintroduce_residual_files(self):
        output = self.root / "out"
        output.mkdir()
        (output / "stale.png").write_bytes(self.old)
        with self.assertRaisesRegex(ValueError, "new directory"):
            assemble(self.spec, self.root, output)

    def test_target_paths_cannot_escape_or_alias_windows_output(self):
        for value in ("../outside.png", "C:/outside.png", "a\\b.png", "/root.png", "a//b.png", "a/./b.png", "a./b.png", "CON.png"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                safe_target(value)

    def test_case_changed_target_cannot_overwrite_a_baseline_windows_file(self):
        target = self.spec['rows'][0]['targets'][0]
        target['path'] = target['path'].replace('/sidecars/', '/Sidecars/')
        self.spec['rows'][0]['required_targets'] = ['pm:' + target['path']]
        with self.assertRaisesRegex(ValueError, 'Windows file'):
            resolve(self.spec, self.root)

    def test_pm_shared_ordinary_target_requires_new_special_integration(self):
        self.spec["rows"][0]["targets"][0]["language"]["mode"] = "shared"
        with self.assertRaisesRegex(ValueError, "PM shared"):
            resolve(self.spec, self.root)

    def test_pf_shared_target_requires_exact_lease_authority(self):
        target = deepcopy(self.spec["rows"][0]["targets"][0])
        target["game"] = "pf"
        target["language"]["mode"] = "shared"
        target["identity"]["codec"] = "Cr6Ti"
        with self.assertRaisesRegex(ValueError, "lease table"):
            authenticate_selector(target, {})
        payload = target["identity"]["payload"]
        text = ("#define PHOTON_V6_PF_SHARED_IMAGE_COUNT 1\n"
                + f"{{ 1U, {payload['bytes']}U, UINT64_C(0x{payload['fnv1a64']}), {c_array(payload['sha256'])} }}")
        headers = {"photon_v6_pf_shared_image_table.h": text}
        authenticate_selector(target, headers)
        target["identity"]["payload"]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "lease table"):
            authenticate_selector(target, headers)

    def test_baseline_dll_or_table_evidence_drift_is_rejected(self):
        anchor = self.lock("baseline-audit.json", b"actual package audit")
        self.spec["baseline"]["anchors"] = [anchor]
        (self.root / anchor["path"]).write_bytes(b"different audit")
        with self.assertRaisesRegex(ValueError, "content changed"):
            resolve(self.spec, self.root)

    def test_legacy_pm_crip008_requires_current_source_and_active_counterpart(self):
        ordinary = deepcopy(self.spec['rows'][0]['targets'][0])
        ordinary['identity']['codec'] = 'CRip008'
        legacy = deepcopy(ordinary)
        legacy.update(transport='special', path='PhotonR2Assets/v6/payload/PM/legacy.png')
        payload = legacy['identity']['payload']
        legacy['language'] = dict(mode='shared', context=f"PM_CRIP008:{payload['bytes']}:{payload['fnv1a64']}:{payload['sha256'].upper()}")
        source = '\n'.join([
            '#define PHOTON_NATIVE_HAS_CRIP008_EXACT_OVERLAY 1',
            '#define PHOTON_NATIVE_CRIP008_ORDINARY_TABLE 1',
            f"#define PHOTON_NATIVE_CRIP008_PAYLOAD_BYTES UINT32_C({payload['bytes']})",
            f"#define PHOTON_NATIVE_CRIP008_PAYLOAD_FNV1A64 UINT64_C(0x{payload['fnv1a64']})",
            '#define PHOTON_NATIVE_CRIP008_WIDTH UINT32_C(2)',
            '#define PHOTON_NATIVE_CRIP008_HEIGHT UINT32_C(2)',
        ])
        path = self.root / 'photon_v6_pm_native_runtime.c'
        path.write_text(source, encoding='utf-8')
        route = authenticate_selector(legacy, {}, source_root=self.root, siblings=[legacy, ordinary])
        self.assertEqual(route['status'], 'dormant-legacy-special')
        self.assertEqual(route['active_path'], ordinary['path'])
        with self.assertRaisesRegex(ValueError, 'counterpart'):
            authenticate_selector(legacy, {}, source_root=self.root, siblings=[legacy])
        path.write_text(source.replace('CRIP008_ORDINARY_TABLE 1', 'CRIP008_ORDINARY_TABLE 0'), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'source configuration'):
            authenticate_selector(legacy, {}, source_root=self.root, siblings=[legacy, ordinary])

    def test_logical_provider_and_physical_endpoint_require_exact_historical_relationship(self):
        identity = deepcopy(self.spec["rows"][0]["targets"][0]["identity"])
        identity.update(source_asset_id="pm:rio000:0x100", physical_source_asset_id="pm:rio000:0x0",
                        context_identity_key="exact-context", codec="Cr6Ti")
        payload, record = identity["payload"], identity["record"]
        history = dict(source_asset_id=identity["source_asset_id"], target_asset_id=identity["physical_source_asset_id"],
            game="PM", context_identity_key="exact-context", selected_codec="Cr6Ti",
            physical_translation_endpoint=dict(archive_basename=identity["archive"], local_offset=0,
                record_bytes=record["bytes"], record_sha256=record["sha256"], payload_bytes=payload["bytes"],
                payload_sha256=payload["sha256"], payload_fnv1a64=payload["fnv1a64"]))
        evidence = self.lock("historical-route.json", json.dumps(dict(rows=[history])).encode())
        identity["physical_binding_evidence"] = dict(**evidence, pointer="/rows/0")
        self.assertEqual(authenticate_identity(identity, self.root), self.payload)
        identity["context_identity_key"] = "another-context"
        with self.assertRaisesRegex(ValueError, "historical relationship"):
            authenticate_identity(identity, self.root)
        identity.pop("physical_binding_evidence")
        with self.assertRaisesRegex(ValueError, "historical evidence"):
            authenticate_identity(identity, self.root)

    def test_tutorial_translation_field_uses_typed_historical_route(self):
        identity = deepcopy(self.spec['rows'][0]['targets'][0]['identity'])
        identity.update(source_asset_id='pm:rio000:0x100', physical_source_asset_id='pm:rio000:0x0',
                        context_identity_key='tutorial-context', codec='Cr6Ti')
        payload = identity['payload']
        row = dict(kind='embedded_tutorial_frame', source_asset_id=identity['source_asset_id'],
                   target_asset_id=identity['physical_source_asset_id'],
                   route_authority='official_pm_raw_locale_table_source_then_translation_field',
                   semantic_peer_proven=True, selected_transport='special57_context_gated',
                   appended_special_target_stable_id=40, context_identity_key='tutorial-context',
                   payload_bytes=payload['bytes'], payload_fnv1a64=payload['fnv1a64'],
                   payload_sha256=payload['sha256'])
        document = dict(schema='photon-pm-watermelon-timer-runtime-routes/v2', game='PM', routes=[row])
        def bind():
            proof = self.lock('tutorial-route.json', json.dumps(document).encode())
            identity['physical_binding_evidence'] = dict(**proof, pointer='/routes/0', kind='pm-tutorial-translation-field')
        bind()
        self.assertEqual(authenticate_identity(identity, self.root), self.payload)
        for key, value in [('semantic_peer_proven', False), ('target_asset_id', 'pm:rio000:0x4'),
                           ('appended_special_target_stable_id', 51)]:
            before = row[key]
            row[key] = value
            bind()
            with self.assertRaisesRegex(ValueError, 'tutorial logical/physical'):
                authenticate_identity(identity, self.root)
            row[key] = before

    def test_freezer_uses_exact_actual_artifacts_and_rejects_equal_size_wrong_art(self):
        generated, assets = self.root / "headers", self.root / "assets"
        generated.mkdir()
        for header in self.spec["baseline"]["generated"]["pm"]:
            (generated / header["target"]).write_bytes((self.root / header["path"]).read_bytes())
        special = ('    {\n        "pm:rio000:0x0", "context", L"payload\\\\PM\\\\s.png",\n'
                   + f'        2U, {len(self.payload)}U, UINT64_C(0x{self.fnv:016X}), 2U, 2U,\n'
                   + f'        {c_array(digest(self.old))},\n        {c_array(png_info(self.old)[1])},\n'
                   + '        1U, 1U, 0U\n    },\n')
        (generated / "photon_v6_special57_table.generated.h").write_text(special, encoding="utf-8")
        ordinary = assets / self.target
        ordinary.parent.mkdir(parents=True)
        ordinary.write_bytes(self.old)
        other = assets / "PhotonR2Assets/v6/payload/PM/s.png"
        other.parent.mkdir(parents=True)
        other.write_bytes(self.old)
        baseline = freeze("actual snapshot", {"pm": generated}, {"pm": [assets]})
        self.assertEqual(len(baseline["files"]), 2)
        ordinary.write_bytes(self.new)
        with self.assertRaisesRegex(ValueError, "no exact actual package PNG"):
            freeze("actual snapshot", {"pm": generated}, {"pm": [assets]})


if __name__ == "__main__":
    unittest.main()
