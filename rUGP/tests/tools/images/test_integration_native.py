from __future__ import annotations

from copy import deepcopy
from io import BytesIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

from rUGP.formats.images.crip007_encode import encode_record_from_rgba
from rUGP.formats.rio.crypto import encode_extent_offset, decode_extent_offset, decode_extent_size
from rUGP.formats.rio.ruo import build_ruo, read_footer
from rUGP.tests.formats.images.test_crip007_encode import source_header
from rUGP.tools.images.decode_record import decode_record
from rUGP.tools.images.integrate_bundle import digest
from rUGP.tools.images.integration_native import prepare_native_image, prepare_native_images
from rUGP.tools.resources.merge_records import merge_records


def lock(root: Path, name: str, data: bytes) -> dict:
    (root / name).write_bytes(data)
    return dict(path=name, sha256=digest(data))


def native_fixture(root: Path, codec='CRip007', *, black=False):
    """Build genuine small codec records, without any external game assets."""
    width, height = 8, 4
    old_rgba = bytes((0, 0, 0, 255)) * (width * height)
    new_rgba = bytes((0, 0, 0, 255) if black else (64, 64, 64, 255)) * (width * height)
    if codec == 'CRip007':
        template = source_header(width, height)
        old = encode_record_from_rgba(template, old_rgba, width, height)
        candidate = encode_record_from_rgba(template, new_rgba, width, height)
        expected = new_rgba
    elif codec == 'Cr6Ti':
        from rUGP.formats.images.cr6ti_encode import encode_cr6ti
        from rUGP.tests.formats.images.test_cr6ti_encode import template
        old = encode_cr6ti(template(width, height, 3), old_rgba)[0]
        candidate, expected, _ = encode_cr6ti(old, new_rgba)
    elif codec == 'CRip008':
        from rUGP.formats.images.crip008_kind2_encode import encode_native_pixels
        from rUGP.tests.formats.images.test_crip008_encode import header
        old_payload = encode_native_pixels(bytes((0, 0, 0, 0x80)) * (width * height), width, height)[0]
        payload = encode_native_pixels(bytes((64, 64, 64, 0x80)) * (width * height), width, height)[0]
        old = header(kind=2, width=width, height=height, payload_length=len(old_payload)) + old_payload
        candidate = header(kind=2, width=width, height=height, payload_length=len(payload)) + payload
        expected = new_rgba
    else:
        raise ValueError(codec)
    source = lock(root, f'{codec}.source', b'PRE' + old + b'UNRELATED-SUFFIX')
    source.update(offset=3, extent=len(old), archive='synthetic.rio.002', archive_offset=0x400,
                  volume_base=0x10000, global_offset=0x10400, raw_key=encode_extent_offset(0x10400, 4),
                  sha256=digest(old))
    stream = BytesIO()
    Image.frombytes('RGBA', (width, height), expected).save(stream, format='PNG')
    row = dict(id='NATIVE-SYNTHETIC', game='pm', codec=codec, branch='english-target', source=source,
               candidate=lock(root, f'{codec}.candidate', candidate),
               selected_png=dict(lock(root, f'{codec}.selected.png', stream.getvalue()), size=[width, height]),
               pixel_policy='exact',
               language=dict(mode='translation', context='synthetic English target'))
    evidence = dict(schema='photon-native-image-binding/v1', evidence_scope='current-input-contract',
        id=row['id'], game=row['game'], codec=codec, branch=row['branch'], source_global_offset=source['global_offset'],
        raw_key=source['raw_key'], source_record_sha256=source['sha256'], candidate_record_sha256=row['candidate']['sha256'],
        selected_png_sha256=row['selected_png']['sha256'], language=row['language'])
    row['binding_evidence'] = lock(root, f'{codec}.current-input-contract.json', json.dumps(evidence).encode())
    return row, old, candidate, expected


class NativeImageIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def test_all_three_codec_records_match_current_adopted_pixels(self):
        for codec, decode_name in [('CRip007', 'crip007'), ('Cr6Ti', 'cr6ti'), ('CRip008', 'crip008')]:
            with self.subTest(codec=codec):
                row, _, candidate, expected = native_fixture(self.root, codec)
                key, actual, report = prepare_native_image(row, root=self.root)
                self.assertEqual(actual, candidate)
                self.assertEqual(decode_record(actual, decode_name)[2], expected)
                self.assertEqual(key, encode_extent_offset(0x10400, 4))
                self.assertTrue(report['source_metadata_preserved'])
                self.assertFalse(report['native_display_verified'])

    def test_crip007_adoption_through_native_validation_and_ruo_readback(self):
        row, old, candidate, expected = native_fixture(self.root)
        key, record, _ = prepare_native_image(row, root=self.root)
        baseline_path = self.root / 'baseline.ruo'
        untouched_key = encode_extent_offset(0x20800, 4)
        build_ruo(baseline_path, 4, [(key, old), (untouched_key, b'other-family-untouched-record')])
        before = baseline_path.read_bytes()
        baseline = dict(path=baseline_path.name, sha256=digest(before), game='pm', target='photonmelodies11.rio.ruo1')
        output = self.root / 'photonmelodies11.rio.ruo1'
        merge_records(baseline, [dict(id=row['id'], game='pm', target=baseline['target'], family='image',
            raw_key=key, record=record, expected_previous=dict(exists=True, record_sha256=digest(old)))], self.root, output)
        data = output.read_bytes()
        _, refs = read_footer(output, 4)
        target, = [ref for ref in refs if ref.source_raw_offset == key]
        start = decode_extent_offset(target.ruo_raw_offset, 4)
        actual = data[start:start + decode_extent_size(target.replacement_raw_size)]
        self.assertEqual(actual, candidate)
        self.assertEqual(decode_record(actual, 'crip007')[2], expected)
        self.assertEqual(baseline_path.read_bytes(), before)

    def test_crip007_six_to_eight_bit_precision_upgrade_remains_allowed(self):
        row, old, _, _ = native_fixture(self.root)
        six_bit_source = bytearray(old)
        six_bit_source[0x1A:0x1D] = b'\x06\x06\x06'
        six_bit_source = bytes(six_bit_source)
        # The source is an all-black legal stream; its coding is valid at
        # either precision, while the adopted candidate uses the scoped 8-bit writer.
        self.assertEqual(decode_record(six_bit_source, 'crip007')[2], bytes((0, 0, 0, 255)) * 32)
        (self.root / row['source']['path']).write_bytes(b'PRE' + six_bit_source + b'UNRELATED-SUFFIX')
        row['source']['sha256'] = digest(six_bit_source)
        evidence = json.loads((self.root / row['binding_evidence']['path']).read_text())
        evidence['source_record_sha256'] = row['source']['sha256']
        row['binding_evidence'] = lock(self.root, 'six-to-eight-current-contract.json', json.dumps(evidence).encode())
        _, candidate, report = prepare_native_image(row, root=self.root)
        self.assertEqual(candidate[0x1A:0x1D], b'\x08\x08\x08')
        self.assertTrue(report['selected_pixels_exact'])

    def test_wrong_physical_key_and_source_hash_are_rejected(self):
        for field, value, message in [('raw_key', 0, 'physical key'), ('sha256', '0' * 64, 'source record changed')]:
            row, _, _, _ = native_fixture(self.root)
            row['source'][field] = value
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, message):
                prepare_native_image(row, root=self.root)

    def test_unresolved_language_cannot_be_approved_by_a_matching_receipt(self):
        row, _, _, _ = native_fixture(self.root)
        row['language']['mode'] = 'pending'
        evidence = json.loads((self.root / row['binding_evidence']['path']).read_text())
        evidence['language'] = row['language']
        row['binding_evidence'] = lock(self.root, 'pending-language.json', json.dumps(evidence).encode())
        with self.assertRaisesRegex(ValueError, 'language admission'):
            prepare_native_image(row, root=self.root)

    def test_crip008_six_to_eight_bit_precision_preserves_exact_pixels(self):
        row, old, _, _ = native_fixture(self.root, 'CRip008')
        source = bytearray(old)
        source[0x17:0x1A] = b'\x06\x06\x06'
        source = bytes(source)
        self.assertEqual(decode_record(source, 'crip008')[2], bytes((0, 0, 0, 255)) * 32)
        (self.root / row['source']['path']).write_bytes(b'PRE' + source + b'UNRELATED-SUFFIX')
        row['source']['sha256'] = digest(source)
        evidence = json.loads((self.root / row['binding_evidence']['path']).read_text())
        evidence['source_record_sha256'] = row['source']['sha256']
        row['binding_evidence'] = lock(self.root, 'crip008-precision-contract.json', json.dumps(evidence).encode())
        _, candidate, report = prepare_native_image(row, root=self.root)
        self.assertEqual(candidate[0x17:0x1A], b'\x08\x08\x08')
        self.assertTrue(report['selected_pixels_exact'])

    def test_candidate_and_selected_file_hash_drift_are_rejected(self):
        for field in ('candidate', 'selected_png'):
            row, _, _, _ = native_fixture(self.root)
            path = self.root / row[field]['path']
            path.write_bytes(path.read_bytes() + b'DRIFT')
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, 'content changed'):
                prepare_native_image(row, root=self.root)

    def test_wrong_current_selected_pixels_are_rejected_even_with_current_hash(self):
        row, _, _, _ = native_fixture(self.root)
        stream = BytesIO()
        Image.new('RGBA', (8, 4), (96, 96, 96, 255)).save(stream, format='PNG')
        row['selected_png'] = dict(lock(self.root, 'different.png', stream.getvalue()), size=[8, 4])
        with self.assertRaisesRegex(ValueError, 'pixel-exact'):
            prepare_native_image(row, root=self.root)

    def test_changed_native_geometry_is_rejected(self):
        row, _, _, _ = native_fixture(self.root)
        rgba = bytes((64, 64, 64, 255)) * (16 * 4)
        candidate = encode_record_from_rgba(source_header(16, 4), rgba, 16, 4)
        row['candidate'] = lock(self.root, 'larger.record', candidate)
        stream = BytesIO()
        Image.frombytes('RGBA', (16, 4), rgba).save(stream, format='PNG')
        row['selected_png'] = dict(lock(self.root, 'larger.png', stream.getvalue()), size=[16, 4])
        with self.assertRaisesRegex(ValueError, 'dimensions changed'):
            prepare_native_image(row, root=self.root)

    def test_unrelated_source_metadata_changes_are_rejected_for_every_codec(self):
        for codec in ('CRip007', 'Cr6Ti', 'CRip008'):
            row, _, candidate, _ = native_fixture(self.root, codec)
            changed = bytearray(candidate)
            changed[0x24] ^= 1  # Opaque serialized metadata, outside coding/length fields.
            row['candidate'] = lock(self.root, f'{codec}.metadata-change', bytes(changed))
            with self.subTest(codec=codec), self.assertRaisesRegex(ValueError, 'metadata/placement changed'):
                prepare_native_image(row, root=self.root)

    def test_crip007_q_and_predictor_are_preserved_by_the_scoped_writer(self):
        for position in (0x16, 0x19):
            row, _, candidate, _ = native_fixture(self.root, black=True)
            changed = bytearray(candidate)
            changed[position] ^= 1
            row['candidate'] = lock(self.root, f'q-predictor-{position}.record', bytes(changed))
            with self.subTest(position=position), self.assertRaisesRegex(ValueError, 'metadata/placement changed'):
                prepare_native_image(row, root=self.root)

    def test_non_png_container_cannot_be_adopted_as_a_png(self):
        row, _, _, expected = native_fixture(self.root)
        stream = BytesIO()
        Image.frombytes('RGBA', (8, 4), expected).convert('RGB').save(stream, format='BMP')
        row['selected_png'] = dict(lock(self.root, 'fake.png', stream.getvalue()), size=[8, 4])
        with self.assertRaisesRegex(ValueError, 'PNG'):
            prepare_native_image(row, root=self.root)

    def test_negative_archive_coordinates_cannot_cancel_each_other(self):
        for field in ('archive_offset', 'volume_base'):
            row, _, _, _ = native_fixture(self.root)
            row['source'][field] = -4
            other = 'volume_base' if field == 'archive_offset' else 'archive_offset'
            row['source'][other] = row['source']['global_offset'] + 4
            with self.subTest(field=field), self.assertRaises(ValueError):
                prepare_native_image(row, root=self.root)

    def test_duplicate_native_physical_keys_are_rejected(self):
        row, _, _, _ = native_fixture(self.root)
        with self.assertRaisesRegex(ValueError, 'duplicate native image physical key'):
            prepare_native_images([row, deepcopy(row)], root=self.root)

    def test_current_binding_contract_cannot_refer_to_another_selection_or_history(self):
        for field, wrong in [('id', 'DIFFERENT-ID'), ('candidate_record_sha256', '0' * 64),
                             ('selected_png_sha256', '0' * 64), ('evidence_scope', 'historical-native-proof')]:
            row, _, _, _ = native_fixture(self.root)
            evidence = json.loads((self.root / row['binding_evidence']['path']).read_text())
            evidence[field] = wrong
            row['binding_evidence'] = lock(self.root, 'mismatched-contract.json', json.dumps(evidence).encode())
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, 'binding'):
                prepare_native_image(row, root=self.root)


if __name__ == '__main__':
    unittest.main()
