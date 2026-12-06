"""Exercise the real isolated resource entry with all five synthetic videos."""
from __future__ import annotations

from copy import deepcopy
import json
from pathlib import Path
import unittest

from rUGP.formats.rio.crypto import encode_extent_offset, decode_extent_offset, decode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tests.tools.images.test_integration_native import native_fixture
from rUGP.tools.images.integrate_bundle import digest
from rUGP.tools.resources.integrate import SCHEMA, assemble_resources
from rUGP.tools.resources.merge_records import OVERLAYS


class ResourceIntegrationTests(unittest.TestCase):
    def setUp(self):
        from rUGP.tests.formats.video.test_integration_contract import VideoIntegrationTests
        from rUGP.tests.tools.images.test_integrate_bundle import IntegrationTests
        from rUGP.tests.tools.images.test_integration_crmt import IntegrationCrmtTests

        video = VideoIntegrationTests('test_five_records_and_no_native_display_claim')
        image = IntegrationTests('test_selected_bytes_and_effective_hash_table_come_from_same_row')
        crmt = IntegrationCrmtTests('test_current_png_and_all_mips_checked_without_native_claim')
        for fixture in (video, image, crmt):
            fixture.setUp()
            self.addCleanup(fixture.doCleanups)
        self.root = video.root
        self.image_root = image.root
        self.images = deepcopy(image.spec)
        self.videos = deepcopy(video.rows)

        # Both actual generated configurations have a real ordinary target.
        self.images['baseline']['generated']['pf'] = deepcopy(self.images['baseline']['generated']['pm'])
        pf_image = deepcopy(self.images['rows'][0])
        pf_image['id'] = 'G2-PF'
        pf_target = pf_image['targets'][0]
        pf_target['game'] = 'pf'
        pf_target['path'] = pf_target['path'].replace('/PM/', '/PF/')
        pf_target['identity']['source_asset_id'] = 'pf:rio000:0x0'
        pf_image['required_targets'] = ['pf:' + pf_target['path']]
        self.images['scope_ids'].append(pf_image['id'])
        self.images['rows'].append(pf_image)
        pf_baseline = deepcopy(self.images['baseline']['files'][0])
        pf_baseline.update(game='pf', target=pf_target['path'])
        self.images['baseline']['files'].append(pf_baseline)

        native, old_native, candidate_native, _ = native_fixture(self.root)
        native['expected_previous'] = dict(exists=True, record_sha256=digest(old_native))
        self.native = [native]
        self.old_native = old_native

        self.crmt = crmt.row()
        self.crmt.update(id='CRMT-ADOPT', object_id='CRmt:V1:00000C00')
        self.crmt['source'].update(archive_offset=0xC00, global_offset=0x10C00,
                                   raw_key=encode_extent_offset(0x10C00, 4))
        for field in ('source', 'candidate', 'selected_png'):
            self.crmt[field]['path'] = str(crmt.root / self.crmt[field]['path'])
        crmt_target = dict(game='pm', path=OVERLAYS['pm'], transport='crmt', integration='existing',
            binding_evidence='Explicit synthetic full parent record / archive key', crmt=self.crmt)
        self.images['scope_ids'].append(self.crmt['id'])
        self.images['rows'].append(dict(id=self.crmt['id'], decision=dict(action='adopt', evidence='Synthetic current selection'),
            selected=dict(path=self.crmt['selected_png']['path'], sha256=self.crmt['selected_png']['sha256'], size=[8, 4]),
            required_targets=['pm:' + OVERLAYS['pm'] + '#' + self.crmt['object_id']], targets=[crmt_target]))

        self.baselines, self.expected = {}, {}
        for game in ('pm', 'pf'):
            originals, expected = {}, {}
            for row in self.videos:
                if row['game'] != game:
                    continue
                source = row['source']
                with (self.root / source['path']).open('rb') as stream:
                    stream.seek(source['offset'])
                    originals[source['raw_key']] = stream.read(source['extent'])
                expected[source['raw_key']] = (self.root / row['candidate']['path']).read_bytes()
            retained_key = encode_extent_offset(0x5000, 4)
            originals[retained_key] = b'unchanged-native-' + game.encode()
            if game == 'pm':
                originals[native['source']['raw_key']] = old_native
                originals[self.crmt['source']['raw_key']] = Path(self.crmt['source']['path']).read_bytes()
                expected[native['source']['raw_key']] = candidate_native
                expected[self.crmt['source']['raw_key']] = Path(self.crmt['candidate']['path']).read_bytes()
            baseline_path = self.root / (game + '-combined-baseline.ruo')
            build_ruo(baseline_path, 4, list(originals.items()), data_offset=8)
            data = baseline_path.read_bytes()
            self.baselines[game] = dict(path=baseline_path, data=data, original=originals,
                                        retained_key=retained_key)
            self.expected[game] = expected
            baseline = dict(path=baseline_path.name, sha256=digest(data))
            for row in self.videos:
                if row['game'] == game:
                    row['baseline'] = dict(baseline)
            self.images['baseline']['files'].append(dict(path=str(baseline_path), sha256=digest(data),
                                                          game=game, target=OVERLAYS[game]))
        self.spec = dict(schema=SCHEMA, unresolved=[], images={}, videos=self.videos, native_images=self.native,
            required_resources=['image:' + row['id'] for row in self.images['rows']] +
                               ['video:' + row['id'] for row in self.videos] +
                               ['native-image:' + row['id'] for row in self.native])
        self.lock_images()

    def lock_images(self):
        path = self.image_root / 'image-contract.json'
        data = json.dumps(self.images).encode()
        path.write_bytes(data)
        self.spec['images'] = dict(path=str(path), sha256=digest(data))

    def test_all_five_videos_native_image_and_crmt_share_final_ruos_without_overwrite(self):
        output = self.root / 'integrated'
        report = assemble_resources(self.spec, self.root, output)
        self.assertEqual(report['status'], 'isolated_resource_test_bundle')
        self.assertEqual(len(report['required_resources']), 9)
        self.assertEqual(len(report['resources']), 6)  # Five videos and the standalone CRip007.
        self.assertEqual(len(report['ruo']), 2)
        self.assertEqual(report['runtime_builds'], [])
        for flag in ('installed', 'player_patch', 'native_display_verified'):
            self.assertFalse(report[flag])
        for resource in report['resources']:
            self.assertFalse(resource['native_display_verified'])
            if resource['kind'] == 'crsi':
                self.assertFalse(resource['video_redecoded'])
                self.assertFalse(resource['game_started'])
                self.assertFalse(resource['audio_records_replaced'])
        for game in ('pm', 'pf'):
            with self.subTest(game=game):
                baseline = self.baselines[game]
                final = output / 'files' / game / OVERLAYS[game]
                data = final.read_bytes()
                old_end, old_refs = read_footer(baseline['path'], 4)
                _, refs = read_footer(final, 4)
                actual = {ref.source_raw_offset: ref for ref in refs}
                self.assertEqual(data[:old_end], baseline['data'][:old_end])
                self.assertEqual(set(actual), set(baseline['original']))
                for key, payload in self.expected[game].items():
                    ref = actual[key]
                    start = decode_extent_offset(ref.ruo_raw_offset, 4)
                    self.assertEqual(data[start:start + decode_extent_size(ref.replacement_raw_size)], payload)
                old_ref, = [r for r in old_refs if r.source_raw_offset == baseline['retained_key']]
                self.assertEqual(actual[baseline['retained_key']], old_ref)
                start = decode_extent_offset(old_ref.ruo_raw_offset, 4)
                self.assertEqual(data[start:start + decode_extent_size(old_ref.replacement_raw_size)],
                                 baseline['original'][baseline['retained_key']])
                self.assertEqual(baseline['path'].read_bytes(), baseline['data'])
        image_report = json.loads((output / 'manifest.json').read_text())
        self.assertEqual(len(image_report['crmt']), 1)
        self.assertTrue((output / 'resource-manifest.json').is_file())
        # The outer root differs from the embedded image contract's directory.
        for row in self.images['rows'][:2]:
            target = row['targets'][0]
            self.assertEqual((output / 'files' / target['game'] / target['path']).read_bytes(),
                             (self.image_root / row['selected']['path']).read_bytes())

    def test_missing_required_resource_is_rejected_before_any_success_manifest(self):
        self.spec['required_resources'].append('video:MISSING')
        self.assert_rejected('required resources')

    def test_alternate_video_omission_is_rejected_even_when_required_list_is_updated(self):
        alternate, = [r for r in self.videos if r['source']['global_offset'] == 217595660]
        self.spec['videos'] = [r for r in self.videos if r is not alternate]
        self.spec['required_resources'].remove('video:' + alternate['id'])
        self.assert_rejected('all five')

    def test_cross_family_video_native_image_key_collision_is_rejected(self):
        video = self.videos[0]
        native = self.native[0]
        native['source'].update(global_offset=video['source']['global_offset'], raw_key=video['source']['raw_key'],
            archive_offset=video['source']['global_offset'] - native['source']['volume_base'])
        native['expected_previous'] = dict(video['expected_previous'])
        evidence_path = self.root / native['binding_evidence']['path']
        evidence = json.loads(evidence_path.read_text())
        evidence.update(source_global_offset=native['source']['global_offset'], raw_key=native['source']['raw_key'])
        data = json.dumps(evidence).encode()
        evidence_path.write_bytes(data)
        native['binding_evidence']['sha256'] = digest(data)
        self.assert_rejected('conflicting native resource key')

    def test_missing_game_overlay_baseline_is_rejected(self):
        self.images['baseline']['files'] = [f for f in self.images['baseline']['files']
            if not (f['game'] == 'pf' and f['target'] == OVERLAYS['pf'])]
        self.lock_images()
        self.assert_rejected('baseline overlays')

    def test_deferred_crmt_cannot_be_overwritten_by_an_additional_native_image(self):
        image_row, = [row for row in self.images['rows'] if row['id'] == self.crmt['id']]
        image_row['decision']['action'] = 'defer'
        native = self.native[0]
        native['source'].update(global_offset=self.crmt['source']['global_offset'],
            raw_key=self.crmt['source']['raw_key'], archive_offset=self.crmt['source']['global_offset'] - native['source']['volume_base'])
        native['expected_previous'] = dict(exists=True,
            record_sha256=digest(Path(self.crmt['source']['path']).read_bytes()))
        evidence_path = self.root / native['binding_evidence']['path']
        evidence = json.loads(evidence_path.read_text())
        evidence.update(source_global_offset=native['source']['global_offset'], raw_key=native['source']['raw_key'])
        data = json.dumps(evidence).encode()
        evidence_path.write_bytes(data)
        native['binding_evidence']['sha256'] = digest(data)
        self.lock_images()
        self.assert_rejected('conflict')

    def assert_rejected(self, message):
        output = self.root / 'rejected'
        with self.assertRaisesRegex(ValueError, message):
            assemble_resources(self.spec, self.root, output)
        self.assertFalse((output / 'resource-manifest.json').exists())
        self.assertFalse(output.exists())


if __name__ == '__main__':
    unittest.main()
