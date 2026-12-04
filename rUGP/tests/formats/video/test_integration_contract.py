"""Contract checks use synthetic complete records; no codec or game runs."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

from rUGP.formats.rio.crypto import encode_extent_offset
from rUGP.formats.rio.ruo import build_ruo
from rUGP.formats.video.crsi import Frame, Sequence, parse, rebuild
from rUGP.tools.video.integration_contract import (
    PROFILES, SOURCE_FIELDS, STEMS, VideoIntegrationError,
    prepare_video_target, prepare_video_targets,
)
from rUGP.tools.video.native_crsi import PM_EXE_SHA256


def sha(data):
    return hashlib.sha256(data).hexdigest()


def record(count, rate, pixel=b"abcd"):
    header = bytes.fromhex('00010100000000000000') + struct.pack('<HHIHIH', 1024, 600, 0, rate, 0, count)
    frames = tuple(Frame(1, 0, 0, 0x575, 8, pixel) for _ in range(count))
    return rebuild(Sequence(header, 1024, 600, rate, frames), {})


class VideoIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.rows = [self.row(index, game, offset, count, rate)
                     for index, ((game, offset), (count, rate)) in enumerate(PROFILES.items())]

    def file(self, name, data):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return dict(path=name, sha256=sha(data))

    def json(self, name, value):
        return self.file(name, json.dumps(value).encode())

    def binding(self, row):
        return dict(schema='photon-video-integration-binding/1', evidence_scope='current-input-contract',
                    id=row['id'], game=row['game'], source={key: row['source'][key] for key in SOURCE_FIELDS},
                    candidate_sha256=row['candidate']['sha256'], clock=row['clock'],
                    route=dict(row['route'], callers=[{key: item[key] for key in SOURCE_FIELDS}
                                                     for item in row['route']['callers']]),
                    audio=dict(row['audio'], resources=[{key: item[key] for key in SOURCE_FIELDS}
                                                       for item in row['audio']['resources']]))

    def bind(self, row):
        row['binding_evidence'] = self.json(row['id']+'/binding.json', self.binding(row))

    def row(self, index, game, offset, count, rate):
        name = f'target{index}'
        source, candidate = record(count, rate), record(count, rate, b'efgh')
        archive_name = STEMS[game]+'.rio'
        archive_path = f'{name}/{archive_name}'
        padding = (-len(source)) % 4
        self.file(archive_path, b'head'+source+bytes(padding)+b'audio')
        base = offset - 4
        physical = dict(path=archive_path, archive=archive_name, offset=4, extent=len(source), volume_base=base,
                        global_offset=offset, raw_key=encode_extent_offset(offset, 4), unit_size=4, sha256=sha(source))
        audio_offset = 4 + len(source) + padding
        # External audio only needs a bounded exact record here; it is never decoded or replaced.
        audio = dict(physical, offset=audio_offset, extent=5, global_offset=base+audio_offset,
                     raw_key=encode_extent_offset(base+audio_offset, 4), sha256=sha(b'audio'))
        selected = self.file(f'{name}/selected.crsi', candidate)
        clock = dict(width=1024, height=600, rate=rate, frame_count=count)
        build = self.json(f'{name}/build.json', dict(schema='photon-crsi-replacement/1',
                          original_sha256=sha(source), output_sha256=sha(candidate), **clock))
        native = self.json(f'{name}/native.json', dict(schema='photon-crsi-replacement-native/1',
                          validation='all native RGB frames and frame-table rows match; offline only',
                          candidate_sha256=sha(candidate), build_report_sha256=build['sha256'],
                          executable_sha256=PM_EXE_SHA256, frame_count=count,
                          tables=dict(validation='offline parent and row deserialization; no game process',
                            native_entry='0x5830f0', native_row_entry='0x582c70',
                            records=[dict(sha256=sha(candidate), frames=count, rate=rate,
                                          dimensions=[1024, 600], all_native_rows_match=True)])))
        baseline = self.root/f'{name}/baseline.ruo1'
        build_ruo(baseline, 4, [(physical['raw_key'], source)])
        route_evidence = self.file(f'{name}/route.txt', b'synthetic caller relationship')
        row = dict(id=name, game=game, kind='crsi', source=physical, candidate=selected, clock=clock,
                   adoption=dict(decision='explicit synthetic selection', candidate_sha256=sha(candidate)),
                   baseline=dict(path=str(baseline.relative_to(self.root)), sha256=sha(baseline.read_bytes())),
                   expected_previous=dict(exists=True, record_sha256=sha(source)),
                   proof=dict(native=native, build=build),
                   route=dict(language='translation', natural_entry_verified=index != 2,
                              description='synthetic static route; alternate natural playback remains unproven',
                              callers=[physical], evidence=route_evidence),
                   audio=dict(mode='external-unchanged', resources=[audio], evidence=route_evidence))
        self.bind(row)
        return row

    def test_five_records_and_no_native_display_claim(self):
        prepared = prepare_video_targets(self.rows, self.root)
        self.assertEqual(len(prepared), 5)
        for key, data, report in prepared:
            self.assertEqual(key, report['source']['raw_key'])
            self.assertEqual(sha(data), report['candidate_sha256'])
            self.assertEqual(report['overlay_target'], STEMS[report['game']]+'.rio.ruo1')
            self.assertFalse(report['native_display_verified'])
            self.assertFalse(report['audio_verified_by_native_proof'])
            self.assertFalse(report['game_started'])
            self.assertEqual(report['expected_previous']['record_sha256'], report['source']['sha256'])
        self.assertEqual(prepare_video_targets([], self.root), [])

    def test_alternate_omission_and_duplicate_rejected(self):
        for rows in (self.rows[:2]+self.rows[3:], self.rows+[self.rows[0]]):
            with self.assertRaisesRegex(VideoIntegrationError, 'all five'):
                prepare_video_targets(rows, self.root)

    def test_exact_source_coordinates_and_game(self):
        for field, value in [('raw_key', 0), ('global_offset', 4), ('sha256', '0'*64),
                             ('archive', 'photonflowers11.rio'), ('offset', 0), ('extent', 1)]:
            row = deepcopy(self.rows[0])
            row['source'][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                prepare_video_target(row, self.root)

    def test_caller_can_use_exact_bytes_from_relocated_package_delta(self):
        row = deepcopy(self.rows[0])
        caller = row['route']['callers'][0]
        archive = (self.root / caller['path']).read_bytes()
        start, end = caller['offset'], caller['offset'] + caller['extent']
        data = archive[start:end]
        midpoint = len(data) // 2
        delta = self.file('held/retained.bin', data)
        segments = [
            dict(offset=start, length=midpoint, patch_offset=0, sha256=sha(data[:midpoint])),
            dict(offset=start + midpoint, length=len(data) - midpoint, patch_offset=midpoint,
                 sha256=sha(data[midpoint:])),
        ]
        manifest = self.json('package/manifest.json', dict(schema='photon-player-package/v1', archives=[
            dict(target=caller['archive'], after=dict(bytes=len(archive)), segments=segments,
                 patch=dict(path='patches/original.bin', bytes=len(data), sha256=sha(data))),
        ]))
        caller['path'] = 'moved/' + caller['archive']
        caller['package'] = dict(manifest=manifest, patch_path=delta['path'])
        self.assertEqual(prepare_video_target(row, self.root)[2]['source']['sha256'], row['source']['sha256'])
        (self.root / delta['path']).write_bytes(bytes([data[0] ^ 1]) + data[1:])
        with self.assertRaisesRegex(ValueError, 'player package archive bytes differ'):
            prepare_video_target(row, self.root)

    def test_current_candidate_adoption_receipt_and_proxy_rejected(self):
        for change in ('candidate', 'adoption', 'binding', 'proxy'):
            row = deepcopy(self.rows[0])
            if change == 'candidate': row['candidate']['sha256'] = '0'*64
            if change == 'adoption': row['adoption']['candidate_sha256'] = '0'*64
            if change == 'binding': row['binding_evidence']['sha256'] = '0'*64
            if change == 'proxy': row['candidate']['path'] = 'preview.mp4'
            with self.subTest(change=change), self.assertRaises(ValueError):
                prepare_video_target(row, self.root)

    def test_native_proof_cannot_be_reassigned_or_laundered(self):
        row = deepcopy(self.rows[0])
        native = json.loads((self.root/row['proof']['native']['path']).read_bytes())
        for field, value in [('candidate_sha256', '0'*64), ('build_report_sha256', '0'*64),
                             ('frame_count', 1), ('executable_sha256', '0'*64),
                             ('schema', 'photon-crsi-replacement-native-reuse/1')]:
            bad = dict(native, **{field: value})
            row['proof']['native'] = self.json('bad-native.json', bad)
            with self.subTest(field=field), self.assertRaises(VideoIntegrationError):
                prepare_video_target(row, self.root)

    def test_audio_extent_and_binding_relationship_are_locked(self):
        for change in ('audio-record', 'audio-mode', 'route', 'audio-missing', 'caller-record', 'caller-missing'):
            row = deepcopy(self.rows[0])
            if change == 'audio-record': row['audio']['resources'][0]['sha256'] = '0'*64
            if change == 'audio-mode': row['audio']['mode'] = 'replace'
            if change == 'route': row['route']['natural_entry_verified'] = False
            if change == 'audio-missing': row['audio']['resources'] = []
            if change == 'caller-record': row['route']['callers'][0]['sha256'] = '0'*64
            if change == 'caller-missing': row['route']['callers'] = []
            with self.subTest(change=change), self.assertRaises(ValueError):
                prepare_video_target(row, self.root)

    def test_expected_previous_requires_the_explicit_baseline(self):
        for changes in (dict(exists=False), dict(exists=True, record_sha256='0'*64)):
            row = deepcopy(self.rows[0]); row['expected_previous'] = changes
            with self.assertRaises(VideoIntegrationError):
                prepare_video_target(row, self.root)
        row = deepcopy(self.rows[0]); row['baseline']['sha256'] = '0'*64
        with self.assertRaises(VideoIntegrationError): prepare_video_target(row, self.root)

    def test_parent_clock_changes_rejected_even_when_candidate_sha_updated(self):
        row = deepcopy(self.rows[0])
        altered = bytearray((self.root/row['candidate']['path']).read_bytes())
        struct.pack_into('<H', altered, 18, 2500)
        row['candidate'] = self.file('wrong-clock.crsi', altered)
        row['adoption']['candidate_sha256'] = sha(altered)
        self.bind(row)
        with self.assertRaisesRegex(VideoIntegrationError, 'parent'):
            prepare_video_target(row, self.root)

    def test_pf_rejects_the_dependent_03ff_encoding_that_played_black(self):
        row = deepcopy(next(row for row in self.rows if row['game'] == 'pf'))
        candidate = parse((self.root / row['candidate']['path']).read_bytes())
        frames = list(candidate.frames)
        frames[1] = Frame(0, 0, 0, 0x03FF, None, b'bad!')
        data = rebuild(Sequence(candidate.header, candidate.width, candidate.height, candidate.rate, tuple(frames)), {})
        row['candidate'] = self.file('dependent-03ff.crsi', data)
        row['adoption']['candidate_sha256'] = sha(data)
        with self.assertRaisesRegex(VideoIntegrationError, 'dependent 0x03FF frames'):
            prepare_video_target(row, self.root)

    def test_legacy_native_receipt_keeps_historical_binding_limit(self):
        row = deepcopy(self.rows[0])
        standard = json.loads((self.root/row['proof']['native']['path']).read_bytes())
        legacy = dict(all_native_rgb_exact=True, frames=row['clock']['frame_count'],
                      sha256=row['candidate']['sha256'], native_tables=standard['tables'],
                      game_playback_tested=False)
        row['proof']['native'] = self.json('legacy-native.json', legacy)
        row['proof']['build'] = self.json('legacy-build.json',
            dict(sha256=row['candidate']['sha256'], frames=row['clock']['frame_count']))
        report = prepare_video_target(row, self.root)[2]
        self.assertFalse(report['historical_build_report_bound'])
        self.assertFalse(report['historical_original_bound'])
        self.assertEqual(report['binding_evidence_scope'],
                         'current-input-contract; not historical native certification')

    def test_explicit_absent_baseline_target_is_valid(self):
        row = deepcopy(self.rows[0])
        row['baseline'] = self.file('empty.ruo1', b'\0\0\0\0')
        row['expected_previous'] = dict(exists=False)
        report = prepare_video_target(row, self.root)[2]
        self.assertEqual(report['expected_previous'], dict(exists=False))

    def test_provider_route_locks_its_original_extent_and_japanese_bank(self):
        row = deepcopy(self.rows[0])
        row['route'].update(language='japanese', relationship_status='static-provider',
                            providers=[deepcopy(row['source'])])
        binding = self.binding(row)
        binding['route']['providers'] = [{key: row['source'][key] for key in SOURCE_FIELDS}]
        row['binding_evidence'] = self.json('provider-binding.json', binding)
        report = prepare_video_target(row, self.root)[2]
        self.assertEqual(report['route']['language'], 'japanese')
        self.assertEqual(report['route']['providers'][0]['sha256'], row['source']['sha256'])
        row['route']['providers'][0]['sha256'] = '0'*64
        with self.assertRaisesRegex(VideoIntegrationError, 'source extent SHA'):
            prepare_video_target(row, self.root)

    def test_unresolved_route_and_audio_are_blocked_even_with_rebound_receipt(self):
        for field in ('route', 'audio'):
            row = deepcopy(self.rows[0])
            row[field]['relationship_status'] = 'unresolved-no-natural-caller'
            self.bind(row)
            with self.subTest(field=field), self.assertRaisesRegex(VideoIntegrationError, 'unresolved'):
                prepare_video_target(row, self.root)
        row = deepcopy(self.rows[0])
        row['route'].update(callers=[], natural_entry_verified=False)
        self.bind(row)
        with self.assertRaisesRegex(VideoIntegrationError, 'unresolved routes'):
            prepare_video_target(row, self.root)


if __name__ == '__main__':
    unittest.main()
