"""Synthetic baseline/evidence tests; no proprietary bytes or payload inference.

They run through integrate_bundle.authenticate_existing_binding, the wrapper around
`rugp-tools existing-binding`; EXISTING_BINDING_PINS stands in for the pinned BETA012 profiles.
"""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from rUGP.tools.images.integrate_bundle import (
    EXISTING_BINDING_PINS, ExistingBindingError, authenticate_existing_binding,
)

ROW = struct.Struct("<I4xQII32s32s")  # one Ages3ResT baseline row


def sha(data):
    return hashlib.sha256(data).hexdigest()


class ExistingBindingTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.baseline_row = dict(payload_bytes=1234, payload_fnv1a64='0123456789ABCDEF',
                                 size=[8, 4], png_sha256='a'*64, rgba_sha256='b'*64)
        binary = bytes(64)+ROW.pack(1234, 0x0123456789ABCDEF, 8, 4, bytes.fromhex('a'*64), bytes.fromhex('b'*64))
        dll = self.file('Ages3ResT.dll', binary)
        pinned = dict(sha256=dll['sha256'], table_offset=64, count=1)
        self.pins = patch.dict(EXISTING_BINDING_PINS, {'pm': pinned})
        self.pins.start(); self.addCleanup(self.pins.stop)
        locations = self.json('locations.json', dict(tables=[dict(build='pm', game_table='pm',
            dll_sha256=dll['sha256'], table_offset=64, count=1, rows=[dict(offset=64, **self.baseline_row)])]))
        self.target = 'PhotonR2Assets/v6/sidecars/PM/0000001234_0123456789ABCDEF.png'
        self.runtime = dict(game='PM', identity_source='CUSTOM_TRANSLATION_RECORD',
            fallback_role='primary for rewritten/custom archive paths',
            aliases=['pm:rio003:0x12345678'], geometry=dict(width=8, height=4),
            runtime_identity=dict(payload_bytes=1234, payload_fnv1a64='0123456789ABCDEF', payload_sha256='c'*64),
            # Historical sidecar revisions need not equal the later BETA012 PNG.
            sidecar=dict(path='sidecars/PM/0000001234_0123456789ABCDEF.png', png_sha256='d'*64))
        runtime_file = self.json('historical-runtime.json', dict(rows=[self.runtime]))
        selection = self.json('historical-selection.json', dict(bindings=[dict(
            key=['PM', 1234, '0123456789ABCDEF'], selected_group_id=1, route='existing_authenticated_alias')]))
        self.identity = dict(origin='existing-runtime-binding', game='pm', selected_id='G1',
            source_asset_id='pm:rio003:0x12345678', codec='historical-native-runtime-payload',
            declared_review_format='Cr6Ti', integration='existing', transport='ordinary',
            language=dict(mode='translation', exclusive=True),
            payload=dict(bytes=1234, fnv1a64='0123456789ABCDEF', sha256='c'*64),
            target=dict(path=self.target, size=[8, 4]),
            baseline=dict(dll=dll, table_locations=locations, build='pm', game_table='pm',
                          row_offset=64, row=deepcopy(self.baseline_row)),
            runtime_evidence=dict(runtime_file, pointer='/rows/0'),
            selection_evidence=dict(selection, pointer='/bindings/0', kind='followup-binding'))

    def file(self, name, data):
        (self.root/name).write_bytes(data)
        return dict(path=name, sha256=sha(data))

    def json(self, name, value):
        return self.file(name, json.dumps(value).encode())

    def test_authenticates_actual_row_and_declaration_without_payload_bytes(self):
        report = authenticate_existing_binding(self.identity, self.root)
        self.assertEqual(ROW.size, 88)
        self.assertEqual(report['baseline_row'], self.baseline_row)
        self.assertEqual(report['declared_runtime_payload_sha256'], 'c'*64)
        self.assertIsNone(report['payload'])
        for field in ('payload_bytes_available', 'runtime_payload_rehashed', 'native_display_verified',
                      'source_alias_payload_equivalence_asserted', 'historical_approval_content_hash_claim',
                      'runtime_codec_verified'):
            self.assertFalse(report[field], field)
        self.assertEqual(report['declared_review_format'], 'Cr6Ti')

    def test_new_shared_special_cannot_use_the_exception(self):
        for key, value in [('integration', 'new'), ('transport', 'special'), ('origin', 'source-record'),
                           ('language', dict(mode='shared', exclusive=True)),
                           ('language', dict(mode='translation', exclusive=False))]:
            identity = deepcopy(self.identity); identity[key] = value
            with self.subTest(key=key, value=value), self.assertRaises(ExistingBindingError):
                authenticate_existing_binding(identity, self.root)

    def test_dll_hash_and_wrong_table_game_are_rejected(self):
        identity = deepcopy(self.identity)
        identity['baseline']['dll']['sha256'] = '0'*64
        with self.assertRaisesRegex(ExistingBindingError, 'pinned'):
            authenticate_existing_binding(identity, self.root)
        (self.root/'Ages3ResT.dll').write_bytes(bytes(160))
        with self.assertRaisesRegex(ExistingBindingError, 'SHA-256'):
            authenticate_existing_binding(self.identity, self.root)
        identity = deepcopy(self.identity); identity['baseline']['game_table'] = 'pf'
        with self.assertRaisesRegex(ExistingBindingError, 'own ordinary table'):
            authenticate_existing_binding(identity, self.root)

    def test_table_offset_and_each_identity_field_are_checked(self):
        for key, value in [('payload_bytes', 1235), ('payload_fnv1a64', '0'*16),
                           ('size', [4, 8]), ('png_sha256', 'e'*64), ('rgba_sha256', 'f'*64)]:
            identity = deepcopy(self.identity); identity['baseline']['row'][key] = value
            with self.subTest(field=key), self.assertRaises(ExistingBindingError):
                authenticate_existing_binding(identity, self.root)
        identity = deepcopy(self.identity); identity['baseline']['row_offset'] = 65
        with self.assertRaisesRegex(ExistingBindingError, 'offset'):
            authenticate_existing_binding(identity, self.root)

    def test_actual_dll_row_is_read_instead_of_trusting_location_json(self):
        identity = deepcopy(self.identity)
        binary = bytearray((self.root/'Ages3ResT.dll').read_bytes())
        binary[64+24] ^= 1  # Change actual PNG digest, leaving declared row intact.
        identity['baseline']['dll'] = self.file('changed.dll', binary)
        locations = json.loads((self.root/'locations.json').read_bytes())
        locations['tables'][0]['dll_sha256'] = sha(binary)
        identity['baseline']['table_locations'] = self.json('changed-locations.json', locations)
        with patch.dict(EXISTING_BINDING_PINS, {'pm': dict(sha256=sha(binary), table_offset=64, count=1)}):
            with self.assertRaisesRegex(ExistingBindingError, 'actual DLL ordinary row'):
                authenticate_existing_binding(identity, self.root)

    def test_locked_runtime_sha_alias_geometry_and_codec_are_required(self):
        for key, value in [('payload', dict(bytes=1234, fnv1a64='0123456789ABCDEF', sha256='f'*64)),
                           ('source_asset_id', 'pm:rio003:0x12340000'), ('codec', 'Cr6Ti'),
                           ('target', dict(path=self.target, size=[4, 8]))]:
            identity = deepcopy(self.identity); identity[key] = value
            with self.subTest(field=key), self.assertRaises(ExistingBindingError):
                authenticate_existing_binding(identity, self.root)
        identity = deepcopy(self.identity); identity['runtime_evidence']['pointer'] = '/rows/99'
        with self.assertRaisesRegex(ExistingBindingError, 'pointer'):
            authenticate_existing_binding(identity, self.root)

    def test_selection_cannot_be_inferred_from_alias_or_similar_png(self):
        identity = deepcopy(self.identity); identity['selected_id'] = 'G2'
        with self.assertRaisesRegex(ExistingBindingError, 'stable ID'):
            authenticate_existing_binding(identity, self.root)
        identity = deepcopy(self.identity); identity['selection_evidence']['sha256'] = '0'*64
        with self.assertRaisesRegex(ExistingBindingError, 'SHA-256'):
            authenticate_existing_binding(identity, self.root)

    def test_three_other_exact_selection_adapters(self):
        for kind, item in [('existing-route-update', dict(group_ids=[1], row=self.runtime)),
                           ('static-plan-route', dict(selected_id='G1', game='pm', target=self.target)),
                           ('v8-file', dict(ids=['G1'], game='pm', path=self.target))]:
            identity = deepcopy(self.identity)
            spec = self.json('selection-'+kind+'.json', [item])
            identity['selection_evidence'] = dict(spec, pointer='/0', kind=kind)
            self.assertEqual(authenticate_existing_binding(identity, self.root)['selected_id'], 'G1')

    def test_typed_codec_must_come_from_runtime_evidence(self):
        identity = deepcopy(self.identity)
        runtime = deepcopy(self.runtime); runtime['source'] = dict(native_record_codec='CRip008')
        spec = self.json('typed-runtime.json', runtime)
        identity['runtime_evidence'] = dict(spec, pointer='')
        identity['codec'] = 'CRip008'
        self.assertTrue(authenticate_existing_binding(identity, self.root)['runtime_codec_verified'])
        identity['codec'] = 'Cr6Ti'
        with self.assertRaisesRegex(ExistingBindingError, 'codec differs'):
            authenticate_existing_binding(identity, self.root)


if __name__ == '__main__':
    unittest.main()
