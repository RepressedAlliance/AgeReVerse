from __future__ import annotations

from copy import deepcopy
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from rUGP.formats.images.crip008_kind2_encode import encode_native_pixels
from rUGP.formats.rio.crypto import encode_extent_offset, encode_extent_size
from rUGP.tests.catalog.test_rio_inventory import class_ref, u16, u32
from rUGP.tests.formats.images.test_crip008_encode import header
from rUGP.tools.images.decode_record import decode_record
from rUGP.tools.images.provider_binding import authenticate_provider_endpoint, provider_pairs
from rUGP.tools.images.replay_shared_surfaces import fnv1a64


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def serialized_provider(target_extent: int = 64) -> tuple[bytes, list[tuple[int, int]]]:
    """Serialize bounded native references, including class and object cache reuse."""
    data = bytearray(b'\x00\x01' + u16(302) + b'\x00')  # no ancestor preload
    positions = []

    def external(tag: bytes, global_offset: int, extent: int) -> None:
        data.extend(tag + u16(0x108) + u32(encode_extent_offset(global_offset, 4))
                    + u32(encode_extent_size(extent)) + u16(0) + b'\x00')

    for index in range(302):
        start = len(data)
        if index == 1:
            # Class 5 is followed by the first source/target objects at 6 and 7.
            data.extend(u16(6) + u16(7))
        else:
            external(class_ref('CRip008') if index == 0 else u16(0x8005),
                     0x2000 + index * 4, 48)
            external(u16(0x8005), 0x40000 + index * 4, target_extent)
        positions.append((start, len(data)))
    return bytes(data), positions


class ProviderBindingTests(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def endpoint_fixture(self):
        native = bytes((64, 64, 64, 0x80)) * 32
        payload, _ = encode_native_pixels(native, 8, 4)
        record = header(kind=2, width=8, height=4, payload_length=len(payload)) + payload
        (self.root / 'synthetic.rio.004').write_bytes(b'HEAD' + record + b'UNRELATED')
        provider_data, _ = serialized_provider(len(record))
        (self.root / 'provider.rio').write_bytes(provider_data)
        provider_global = 1685850512
        helper_hash = sha(b'synthetic helper; VM semantics checked separately')
        language = dict(conclusion='CInt@568804 value 0 selects Japanese; value 1 selects Translation',
                        matching_blocks=[dict(global_offset=1339182176, record_sha256=helper_hash)])
        language_data = json.dumps(language).encode()
        (self.root / 'language.json').write_bytes(language_data)
        document = dict(schema='photon-pm-provider-translation-endpoints/1', scope='current-static-input-binding')
        row = dict(
            logical_source_asset_id='pm:rio000:0x00002000',
            physical_source_asset_id='pm:rio004:0x00000004',
            provider=dict(source=dict(path='provider.rio', archive='provider.rio', unit_size=4,
                offset=0, volume_base=provider_global, global_offset=provider_global,
                raw_key=encode_extent_offset(provider_global, 4), extent=len(provider_data),
                sha256=sha(provider_data)), pair_index=0, pair=provider_pairs(provider_data)[0]),
            helper=dict(source=dict(global_offset=1339182176, sha256=helper_hash),
                language_cint_global_offset=568804, required_value=1, operation=66, mapping_command_order=2),
            language_evidence=dict(path='language.json', sha256=sha(language_data)),
            target_endpoint=dict(path='synthetic.rio.004', archive='synthetic.rio.004', local_offset=4,
                volume_base=0x40000 - 4, global_offset=0x40000, raw_key=encode_extent_offset(0x40000, 4),
                record_bytes=len(record), record_sha256=sha(record), payload_offset=0x29,
                payload_bytes=len(payload), payload_fnv1a64=fnv1a64(payload), payload_sha256=sha(payload)))
        identity = dict(source_asset_id=row['logical_source_asset_id'],
            physical_source_asset_id=row['physical_source_asset_id'], codec='CRip008', archive='synthetic.rio.004',
            record=dict(offset=4, archive_offset=4, bytes=len(record), sha256=sha(record)),
            payload=dict(offset=0x29, bytes=len(payload), fnv1a64=fnv1a64(payload), sha256=sha(payload)))
        return document, row, identity, record

    def test_all_302_pairs_consume_exact_stream_and_resolve_both_cache_kinds(self):
        data, positions = serialized_provider()
        pairs = provider_pairs(data)
        self.assertEqual(len(pairs), 302)
        self.assertEqual(pairs[0]['start'], 4)  # includes the first ancestor-preload byte
        self.assertEqual(pairs[-1]['end'], len(data))
        self.assertEqual(pairs[0]['source'], dict(class_name='CRip008', global_offset=0x2000,
            extent=48, raw_key=encode_extent_offset(0x2000, 4), reference_offset=5))
        for index in (0, 1, 94, 97, 169, 301):
            with self.subTest(index=index):
                pair = pairs[index]
                self.assertEqual(pair['index'], index)
                self.assertEqual(pair['end'], positions[index][1])
                self.assertEqual(pair['target']['class_name'], 'CRip008')
                self.assertEqual(pair['target']['global_offset'], 0x40000 + (0 if index == 1 else index * 4))
                self.assertEqual(pair['target']['extent'], 64)
        self.assertEqual(pairs[1]['source']['reference_offset'], positions[1][0])
        self.assertEqual(pairs[1]['target']['reference_offset'], positions[1][0] + 2)
        self.assertEqual(pairs[2]['start'], positions[2][0])

    def test_count_cache_and_bounded_consumption_errors_are_rejected(self):
        data, _ = serialized_provider()
        cases = [
            ('count', data[:2] + u16(301) + data[4:], '302 pairs'),
            ('trailing', data + b'\x00', 'unparsed'),
            ('truncated', data[:-1], 'read beyond'),
            ('cache index', data[:5] + u16(0x8010) + data[7:], 'cache index'),
            ('cache kind', data[:5] + u16(0x8002) + data[7:], 'cache kind'),
            ('nonphysical object', data[:5] + u16(0) + data[7:], 'physical reference'),
        ]
        for label, damaged, message in cases:
            with self.subTest(label=label), self.assertRaisesRegex(ValueError, message):
                provider_pairs(damaged)

    def test_endpoint_reads_real_provider_and_typed_appended_record(self):
        document, row, identity, record = self.endpoint_fixture()
        self.assertEqual(decode_record(record, 'crip008')[2], bytes((64, 64, 64, 255)) * 32)
        with patch('rUGP.tools.images.provider_binding._helper') as helper:
            authenticate_provider_endpoint(document, row, identity, self.root)
        helper.assert_called_once_with(row['helper']['source'], self.root, 1685850512)

    def test_wrong_pair_source_coordinates_and_appended_record_sha_are_rejected(self):
        document, original, identity, record = self.endpoint_fixture()
        for label in ('pair', 'source coordinates', 'source hash', 'target hash', 'target bytes'):
            row, current_identity = deepcopy(original), deepcopy(identity)
            target = self.root / row['target_endpoint']['path']
            target.write_bytes(b'HEAD' + record + b'UNRELATED')
            message = 'provider pair differs'
            if label == 'pair':
                row['provider']['pair_index'] = 2
            elif label == 'source coordinates':
                row['provider']['source']['raw_key'] ^= 4
                message = 'source coordinates'
            elif label == 'source hash':
                row['provider']['source']['sha256'] = '0' * 64
                message = 'source bytes changed'
            elif label == 'target hash':
                row['target_endpoint']['record_sha256'] = current_identity['record']['sha256'] = '0' * 64
                message = 'actual appended Translation record'
            else:
                target.write_bytes(b'HEAD' + record[:-1] + bytes((record[-1] ^ 1,)) + b'UNRELATED')
                message = 'actual appended Translation record'
            with self.subTest(label=label), patch('rUGP.tools.images.provider_binding._helper'), \
                    self.assertRaisesRegex(ValueError, message):
                authenticate_provider_endpoint(document, row, current_identity, self.root)

    def test_language_helper_route_and_locked_evidence_must_agree(self):
        document, original, identity, _ = self.endpoint_fixture()
        for label in ('required value', 'helper hash', 'language meaning', 'locked drift'):
            row = deepcopy(original)
            language = dict(conclusion='CInt@568804 value 0 selects Japanese; value 1 selects Translation',
                matching_blocks=[dict(global_offset=1339182176, record_sha256=row['helper']['source']['sha256'])])
            message = 'language evidence differs'
            if label == 'required value':
                row['helper']['required_value'] = 0
                message = 'provider/helper identity differs'
            elif label == 'helper hash':
                language['matching_blocks'][0]['record_sha256'] = '0' * 64
            elif label == 'language meaning':
                language['conclusion'] = 'CInt@568804 value 0 selects Translation'
            data = json.dumps(language).encode()
            (self.root / 'language.json').write_bytes(data)
            row['language_evidence']['sha256'] = sha(data)
            if label == 'locked drift':
                (self.root / 'language.json').write_bytes(data + b' ')
                message = 'content changed'
            with self.subTest(label=label), patch('rUGP.tools.images.provider_binding._helper'), \
                    self.assertRaisesRegex(ValueError, message):
                authenticate_provider_endpoint(document, row, identity, self.root)


if __name__ == '__main__':
    unittest.main()
