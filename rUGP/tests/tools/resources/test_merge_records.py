from __future__ import annotations

from copy import deepcopy
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from rUGP.formats.rio.crypto import encode_extent_offset, decode_extent_offset, decode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tools.images.integrate_bundle import digest
from rUGP.tools.resources.merge_records import merge_records, validate_merge


class MergeRecordsTests(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.image_key = encode_extent_offset(0x1000, 4)
        self.video_key = encode_extent_offset(0x2000, 4)
        self.retained_key = encode_extent_offset(0x3000, 4)
        self.original = {self.image_key: b'old-complete-image-record', self.video_key: b'old-complete-video-record',
                         self.retained_key: b'untouched-other-family'}
        self.baseline_path = self.root / 'baseline.ruo'
        build_ruo(self.baseline_path, 4, list(self.original.items()), data_offset=12)
        self.before = self.baseline_path.read_bytes()
        self.baseline = dict(path='baseline.ruo', sha256=digest(self.before), game='pm', target='photonmelodies11.rio.ruo1')
        self.output = self.root / 'merged.ruo'
        self.rows = [self.row(self.image_key, 'image', b'new-complete-image-record'),
                     self.row(self.video_key, 'video', b'new-complete-video-record')]

    def row(self, key, family, record):
        return dict(id=family, game='pm', target='photonmelodies11.rio.ruo1', family=family, raw_key=key,
                    record=record, expected_previous=dict(exists=True, record_sha256=digest(self.original[key])))

    def test_image_video_merge_preserves_inherited_redirects_records_and_data_prefix(self):
        report = merge_records(self.baseline, self.rows, self.root, self.output)
        end, original_refs = read_footer(self.baseline_path, 4)
        _, refs = read_footer(self.output, 4)
        data = self.output.read_bytes()
        actual = {r.source_raw_offset: r for r in refs}
        self.assertEqual(data[:end], self.before[:end])
        for row in self.rows:
            ref = actual[row['raw_key']]
            start, size = decode_extent_offset(ref.ruo_raw_offset, 4), decode_extent_size(ref.replacement_raw_size)
            self.assertEqual(data[start:start+size], row['record'])
        old_ref, = [r for r in original_refs if r.source_raw_offset == self.retained_key]
        self.assertEqual(actual[self.retained_key], old_ref)
        start, size = decode_extent_offset(old_ref.ruo_raw_offset, 4), decode_extent_size(old_ref.replacement_raw_size)
        self.assertEqual(data[start:start+size], self.original[self.retained_key])
        self.assertEqual(self.baseline_path.read_bytes(), self.before)
        self.assertTrue(report['all_inherited_redirects_and_records_exact'])
        self.assertTrue(report['inherited_data_prefix_exact'])
        self.assertFalse(report['native_display_verified'])

    def test_cross_family_same_raw_key_collision_is_rejected_before_output(self):
        self.rows[1]['raw_key'] = self.image_key
        self.rows[1]['expected_previous']['record_sha256'] = digest(self.original[self.image_key])
        with self.assertRaisesRegex(ValueError, 'conflicting native resource key'):
            merge_records(self.baseline, self.rows, self.root, self.output)
        self.assertFalse(self.output.exists())

    def test_wrong_or_missing_old_record_expectations_are_rejected(self):
        for previous in (dict(exists=True, record_sha256='0' * 64), dict(exists=True), dict(exists=False), {}):
            rows = deepcopy(self.rows)
            rows[0]['expected_previous'] = previous
            with self.subTest(previous=previous), self.assertRaises(ValueError):
                merge_records(self.baseline, rows, self.root, self.output)
            self.assertFalse(self.output.exists())

    def test_missing_expected_record_and_unexpected_existing_record_are_rejected(self):
        missing_key = encode_extent_offset(0x4000, 4)
        row = deepcopy(self.rows[0])
        row['raw_key'] = missing_key
        with self.assertRaisesRegex(ValueError, 'baseline presence changed'):
            merge_records(self.baseline, [row], self.root, self.output)
        row['expected_previous'] = dict(exists=False)
        report = merge_records(self.baseline, [row], self.root, self.output)
        self.assertEqual(report['redirect_count'], 4)
        self.assertEqual(self.baseline_path.read_bytes(), self.before)

    def test_baseline_file_drift_and_duplicate_footer_keys_are_rejected(self):
        self.baseline_path.write_bytes(self.before + b'DRIFT')
        with self.assertRaisesRegex(ValueError, 'content changed'):
            validate_merge(self.baseline, self.rows, self.root)
        # Forge two identical footer entries, then update the overall hash so
        # this specifically checks physical identity duplication.
        end, refs = read_footer_bytes_fixture(self.root, self.before)
        duplicate = self.before[:end] + refs[0].pack() * 2 + struct.pack('<I', 2)
        self.baseline_path.write_bytes(duplicate)
        self.baseline['sha256'] = digest(duplicate)
        with self.assertRaisesRegex(ValueError, 'duplicate physical keys'):
            validate_merge(self.baseline, self.rows, self.root)

    def test_wrong_game_overlay_and_non_bytes_records_are_rejected(self):
        for mutate in (lambda baseline, rows: baseline.update(target='arbitrary.rio.ruo1'),
                       lambda baseline, rows: rows[0].update(game='pf'),
                       lambda baseline, rows: rows[0].update(record=b''),
                       lambda baseline, rows: rows[0].update(record=bytearray(b'not immutable bytes'))):
            baseline, rows = deepcopy(self.baseline), deepcopy(self.rows)
            mutate(baseline, rows)
            with self.assertRaises(ValueError):
                merge_records(baseline, rows, self.root, self.output)
            self.assertFalse(self.output.exists())

    def test_existing_output_and_empty_update_are_rejected(self):
        with self.assertRaisesRegex(ValueError, 'empty update'):
            merge_records(self.baseline, [], self.root, self.output)
        self.assertFalse(self.output.exists())
        self.output.write_bytes(b'existing artifact')
        with self.assertRaisesRegex(ValueError, 'must be new'):
            merge_records(self.baseline, self.rows, self.root, self.output)
        self.assertEqual(self.output.read_bytes(), b'existing artifact')

    def test_baseline_footer_change_between_validation_and_native_writer_is_rejected(self):
        writer_completed = []

        def mutate_footer_then_use_real_writer(*args, **kwargs):
            end, refs = read_footer(self.baseline_path, 4)
            # Only reorder valid footer entries. The existing native RUO
            # writer can still finish, and all inherited data/records match.
            changed = self.before[:end] + b''.join(ref.pack() for ref in reversed(refs)) + struct.pack('<I', len(refs))
            self.assertNotEqual(digest(changed), self.baseline['sha256'])
            self.baseline_path.write_bytes(changed)
            report = build_ruo(*args, **kwargs)
            writer_completed.append(True)
            return report

        with patch('rUGP.tools.resources.merge_records.build_ruo', side_effect=mutate_footer_then_use_real_writer):
            with self.assertRaisesRegex(ValueError, 'baseline'):
                merge_records(self.baseline, self.rows, self.root, self.output)
        self.assertEqual(writer_completed, [True])


def read_footer_bytes_fixture(root, data):
    path = root / 'original-footer-fixture.ruo'
    path.write_bytes(data)
    return read_footer(path, 4)


if __name__ == '__main__':
    unittest.main()
