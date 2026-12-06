from copy import deepcopy
from io import BytesIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

from rUGP.tools.images.integrate_bundle import (
    BLOCK, authenticate_selector, digest, effective_header, table_rows,
)
from rUGP.tools.images.register_bindings import register_headers


class RegisterBindingsTests(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        generated = Path(__file__).resolve().parents[3] / "runtime/generated"
        self.headers = {"pm": {p.name: effective_header(p.read_text(encoding="utf-8-sig"), "pm")
                               for p in generated.glob("*.h")}}
        payload = b"synthetic new physical payload"
        (self.root / "record.bin").write_bytes(payload)
        fnv = 14695981039346656037
        for byte in payload:
            fnv = ((fnv ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
        stream = BytesIO()
        Image.new("RGBA", (2, 2), (12, 34, 56, 255)).save(stream, format="PNG")
        (self.root / "selected.png").write_bytes(stream.getvalue())
        (self.root / "source-evidence.json").write_bytes(b'{"synthetic_source_mapping":true}')
        selected = dict(path="selected.png", sha256=digest(stream.getvalue()), size=[2, 2])
        identity = dict(source_asset_id="pm:rio003:0x0", archive="synthetic.rio.003", codec="Cr6Ti",
                        record=dict(path="record.bin", offset=0, bytes=len(payload), sha256=digest(payload)),
                        payload=dict(offset=0, bytes=len(payload), sha256=digest(payload), fnv1a64=f"{fnv:016X}"))
        count = len(list(BLOCK.finditer(self.headers["pm"]["photon_v6_pm_special40_table.generated.h"])))
        context = f"PM_SHARED_CR6:{len(payload)}:{fnv:016X}:{digest(payload).upper()}"
        target = dict(game="pm", transport="special", integration="new", stable_identity=count + 1,
                      path="PhotonR2Assets/v6/payload/PM/registered/synthetic.png", identity=identity,
                      language=dict(mode="shared", context=context, translation_witness=False),
                      placement=dict(size=[2, 2], clip=None, alpha="straight-rgba"))
        self.authority = dict(schema="photon-static-binding-authority/v1", game="pm",
            source_asset_id=identity["source_asset_id"], payload_bytes=len(payload),
            payload_fnv1a64=f"{fnv:016X}", payload_sha256=digest(payload), codec="Cr6Ti", size=[2, 2],
            transport="special", language_mode="shared", context=context,
            admission="translation-state-required", evidence=[dict(path="source-evidence.json",
                sha256=digest((self.root / "source-evidence.json").read_bytes()))])
        self.item = dict(id="synthetic-new", target=target, selected=selected)
        self.write_authority()

    def write_authority(self):
        data = json.dumps(self.authority).encode()
        (self.root / "authority.json").write_bytes(data)
        self.item["target"]["registration"] = dict(authority=dict(path="authority.json", sha256=digest(data)))

    def test_new_special_updates_both_tables_without_expanding_witnesses(self):
        before = self.item["target"]["stable_identity"] - 1
        result = register_headers(self.headers, [self.item], self.root)
        selector = self.headers["pm"]["photon_v6_pm_special40_table.generated.h"]
        self.assertEqual(len(list(BLOCK.finditer(selector))), before + 1)
        self.assertIn("PHOTON_V6_PM_TRANSLATION_WITNESS_FIRST_INDEX UINT32_C(39)", selector)
        self.assertIn("PHOTON_V6_PM_TRANSLATION_WITNESS_COUNT UINT32_C(11)", selector)
        authenticate_selector(self.item["target"], self.headers["pm"])
        self.assertEqual(table_rows(self.headers["pm"]["photon_v6_special57_table.generated.h"], "special")[-1]["path"],
                         self.item["target"]["path"])
        self.assertFalse(result[0]["native_display_verified"])

    def test_wrong_route_authority_and_missing_provenance_fail(self):
        for mutate in (lambda a: a.update(source_asset_id="pm:rio003:0x4"),
                       lambda a: a.update(evidence=[]),
                       lambda a: a.update(admission="ordinary-allowed")):
            old = deepcopy(self.authority)
            mutate(self.authority)
            self.write_authority()
            with self.assertRaises(ValueError):
                register_headers(deepcopy(self.headers), [self.item], self.root)
            self.authority = old

    def test_new_special_cannot_bootstrap_translation_or_reuse_stable_id(self):
        for key, value in (("stable_identity", 1),):
            item = deepcopy(self.item)
            item["target"][key] = value
            with self.assertRaises(ValueError):
                register_headers(deepcopy(self.headers), [item], self.root)
        item = deepcopy(self.item)
        item["target"]["language"]["translation_witness"] = True
        with self.assertRaises(ValueError):
            register_headers(deepcopy(self.headers), [item], self.root)

    def test_changed_source_evidence_cannot_be_reused(self):
        (self.root / "source-evidence.json").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "content changed"):
            register_headers(self.headers, [self.item], self.root)

    def test_new_special_cannot_alias_existing_windows_path(self):
        existing = next(r for r in table_rows(self.headers['pm']['photon_v6_special57_table.generated.h'], 'special')
                        if r['game'] == 'pm')
        self.item['target']['path'] = existing['path'].replace('/pm_', '/Pm_')
        with self.assertRaisesRegex(ValueError, 'already exists'):
            register_headers(self.headers, [self.item], self.root)

    def prepare_shared_registration(self, game='pf', codec='Cr6Ti'):
        headers = {game: deepcopy(self.headers['pm'])}
        fallback = Path(__file__).resolve().parents[3] / f'runtime/include/photon_v6_{game}_shared_image_table.h'
        headers[game][fallback.name] = fallback.read_text(encoding='utf-8')
        item = self.item
        target = item['target']
        payload = target['identity']['payload']
        target.update(game=game, transport='ordinary', path=f"PhotonR2Assets/v6/sidecars/{game.upper()}/{payload['bytes']:010d}_{payload['fnv1a64']}.png",
                      language=dict(mode='shared', context=''))
        target['identity'].update(source_asset_id=f'{game}:rio003:0x0', codec=codec)
        self.authority.update(game=game, source_asset_id=target['identity']['source_asset_id'], codec=codec, transport='ordinary', context='',
                              admission='translation-state-required', **{f'requires_{game}_language_lease': True})
        self.write_authority()
        return headers, fallback.name

    def test_pf_shared_registration_adds_both_png_identity_and_language_lease(self):
        headers, _ = self.prepare_shared_registration()
        item = self.item
        target = item['target']
        register_headers(headers, [item], self.root)
        authenticate_selector(target, headers['pf'])
        entries = table_rows(headers['pf']['photon_v6_pf_exact_rgba_table.generated.h'], 'pf')
        self.assertEqual(sum(r['path'] == target['path'] for r in entries), 1)
        self.authority['requires_pf_language_lease'] = False
        self.write_authority()
        with self.assertRaisesRegex(ValueError, 'Translation language lease'):
            register_headers(deepcopy(headers), [item], self.root)

    def test_pm_shared_crip008_requires_matching_ordinary_and_lease_rows(self):
        headers, name = self.prepare_shared_registration('pm', 'CRip008')
        target = self.item['target']
        register_headers(headers, [self.item], self.root)
        authenticate_selector(target, headers['pm'])
        entries = table_rows(headers['pm']['photon_v6_pm_exact_rgba_table.generated.h'], 'pm')
        self.assertEqual(sum(r['path'] == target['path'] for r in entries), 1)
        corrupt = deepcopy(target)
        corrupt['identity']['payload']['sha256'] = '0' * 64
        with self.assertRaisesRegex(ValueError, 'lease table'):
            authenticate_selector(corrupt, headers['pm'])
        with self.assertRaisesRegex(ValueError, 'lease table'):
            authenticate_selector(target, {k: v for k, v in headers['pm'].items() if k != name})
        target['identity']['codec'] = 'Cr6Ti'
        with self.assertRaisesRegex(ValueError, 'only supports CRip008'):
            register_headers(headers, [self.item], self.root)

    def test_existing_pf_ordinary_route_can_require_a_translation_lease(self):
        headers, lease_name = self.prepare_shared_registration()
        original_lease = headers['pf'][lease_name]
        register_headers(headers, [self.item], self.root)
        headers['pf'][lease_name] = original_lease
        target = self.item['target']
        ordinary_name = 'photon_v6_pf_exact_rgba_table.generated.h'
        ordinary_before = headers['pf'][ordinary_name]
        target.update(integration='existing', previous={'sha256': self.item['selected']['sha256']})
        self.authority['existing_sidecar_requires_lease'] = True
        self.write_authority()
        invalid = deepcopy(self.item)
        invalid['target']['previous']['sha256'] = '0' * 64
        with self.assertRaisesRegex(ValueError, 'authorized baseline'):
            register_headers(deepcopy(headers), [invalid], self.root)
        register_headers(headers, [self.item], self.root)
        self.assertEqual(headers['pf'][ordinary_name], ordinary_before)
        authenticate_selector(target, headers['pf'])

    def test_pf_rebinds_one_existing_special_row_in_place(self):
        name = 'photon_v6_special57_table.generated.h'
        headers = {'pf': {name: self.headers['pm'][name]}}
        before = table_rows(headers['pf'][name], 'special')
        old = next(r for r in before if r['asset'] == 'pf:rio000:0x1cc1685c')
        target, selected = self.item['target'], self.item['selected']
        target.update(game='pf', path=old['path'], language=dict(mode='shared', context=old['context']))
        target['placement']['size'] = old['size']
        identity = target['identity']
        identity.update(source_asset_id=old['asset'], archive='synthetic.rio')
        identity['record']['archive_offset'] = int(old['asset'].split(':')[-1], 16)
        png = self.root / selected['path']
        Image.new('RGBA', tuple(old['size'])).save(png)
        selected.update(size=old['size'], sha256=digest(png.read_bytes()))
        self.authority.update(game='pf', source_asset_id=old['asset'], context=old['context'], size=old['size'],
                              admission='active-native-special-replacement',
                              replaces_payload=dict(bytes=old['payload_bytes'], fnv1a64=old['payload_fnv1a64']))
        self.write_authority()
        register_headers(headers, [self.item], self.root)
        after = table_rows(headers['pf'][name], 'special')
        self.assertEqual(len(after), len(before))
        self.assertEqual([r['block'] for r in after if r['asset'] != old['asset']],
                         [r['block'] for r in before if r['asset'] != old['asset']])
        current, = (r for r in after if r['asset'] == old['asset'])
        self.assertEqual((current['payload_bytes'], current['payload_fnv1a64']),
                         (identity['payload']['bytes'], identity['payload']['fnv1a64']))
        self.assertEqual((current['path'], current['context']), (old['path'], old['context']))
        with self.assertRaisesRegex(ValueError, 'baseline differs'):
            register_headers(headers, [self.item], self.root)


if __name__ == "__main__":
    unittest.main()
