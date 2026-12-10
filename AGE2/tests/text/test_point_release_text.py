import csv
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

from AGE2.tests.egpack.fixtures import build_egpack
from AGE2.tools.egpack.build_changes import text_sha256
from AGE2.tools.egpack.egpack_codec import parse_egpack_bytes
from AGE2.tools.runtime import build_point_release as point
from AGE2.tools.runtime import point_release_text as text


FILE = text.MEMBER_ROOT + 'scene.egpack'
IMAGE = 'root/assets/scene.webp'
BASELINE = 'BETA 0.1.0'
SPEC = {'game': 'tda00', 'version': 'BETA 0.1.1', 'baseline': {'version': BASELINE}, 'text': True}


class PointReleaseTextTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)
        self.table = self.directory / 'translation.csv'

    def baseline(self, *, game='tda00', jp='この文　' + r'\p', cn=r'译文\p'):
        resources = {
            FILE: build_egpack([
                {'id': 'game_t00001', 'jp': jp, 'zh_hans': cn, 'en': 'Example', 'zh_hant': '舊話'},
                {'id': 'game_t00002', 'jp': r'\f', 'zh_hans': r'\f'},
            ]),
            IMAGE: b'image',
        }
        manifest = {
            'game': game, 'status': 'BETA', 'version': BASELINE,
            'native': {'patched_sha256': 'test'},
            'files': [{'path': name, 'size': len(data), 'sha256': sha256(data).hexdigest()}
                      for name, data in resources.items()],
        }
        archive = BytesIO()
        with ZipFile(archive, 'w') as out:
            for name, data in resources.items():
                out.writestr(name, data)
            out.writestr('manifest.json', json.dumps(manifest))
            out.writestr(point.HISTORY, json.dumps({'files': [], 'versions': [], 'patched_exes': []}))
            out.writestr('exe.delta.json', b'{}')
        return ZipFile(archive)

    def write_table(self, cn, *, jp='この文', tda=True, empty_text=''):
        with self.table.open('w', encoding='utf-8', newline='') as f:
            writer = csv.writer(f)
            writer.writerow(['egpack', 'id', 'source_text_sha256', 'record_kind', 'cn_text'])
            writer.writerow(['scene.egpack', 'game_t00001', text_sha256(jp), 'text', cn])
            if tda:
                writer.writerow(['scene.egpack', 'game_t00002', text_sha256(''), 'structural_empty', empty_text])

    def test_tda_csv_roundtrip_and_single_edit(self):
        for csv_text, expected_files in [('译文', set()), ('更新译文', {FILE})]:
            with self.subTest(csv_text=csv_text), self.baseline() as base:
                self.write_table(csv_text)
                output = self.directory / f'{csv_text}.zip'
                with patch.object(point, 'translation_path', return_value=self.table):
                    _, _, replacements, _ = point.write_payload(base, output, SPEC)
                self.assertEqual(set(replacements), expected_files | {'manifest.json', point.HISTORY})
                with ZipFile(output) as rebuilt:
                    actual = {name for name in base.namelist() if base.read(name) != rebuilt.read(name)}
                    self.assertEqual(actual, set(replacements))
                    raw = rebuilt.read(FILE)
                    records = parse_egpack_bytes(raw).records
                    self.assertEqual(records[0].slots['zh_hans'].text, csv_text + r'\p')
                    self.assertEqual(records[0].slots['jp'].text, 'この文　' + r'\p')
                    self.assertEqual(records[0].slots['en'].text, 'Example')
                    self.assertEqual(records[0].slots['zh_hant'].text, '舊話')
                    self.assertEqual(records[1].slots['zh_hans'].text, r'\f')
                    manifest = json.loads(rebuilt.read('manifest.json'))
                    entry = next(row for row in manifest['files'] if row['path'] == FILE)
                    self.assertEqual((entry['size'], entry['sha256']), (len(raw), sha256(raw).hexdigest()))

    def test_imperial_uses_exact_source_and_keeps_existing_newline(self):
        with self.baseline(game='tm', jp=r'この文\p', cn=r'旧\n译\p') as base:
            self.write_table(r'新\n译\p', tda=False)
            with self.assertRaisesRegex(ValueError, 'Japanese source hash mismatch'):
                text.edit_text(base, 'imperial-capital-burns', self.table)
            self.write_table(r'新\n译\p', jp=r'この文\p', tda=False)
            changed = text.edit_text(base, 'imperial-capital-burns', self.table)
            self.assertEqual(parse_egpack_bytes(changed[FILE]).records[0].slots['zh_hans'].text, r'新\n译\p')
            self.write_table(r'新译\p', jp=r'この文\p', tda=False)
            with self.assertRaisesRegex(ValueError, 'control codes'):
                text.edit_text(base, 'imperial-capital-burns', self.table)

    def test_legacy_wording_is_kept_until_the_csv_row_is_edited(self):
        carryover = self.directory / 'carryovers.json'
        carryover.write_text(json.dumps({'tda00': {'scene.egpack': {
            'game_t00001': [text_sha256('旧译'), text_sha256(r'正式译文\p')],
        }}}), encoding='utf-8')
        with patch.object(text, 'LEGACY', carryover), self.baseline(cn=r'正式译文\p') as base:
            self.write_table('旧译')
            self.assertEqual(text.edit_text(base, 'tda00', self.table), {})
            self.write_table('修订译文')
            changed = text.edit_text(base, 'tda00', self.table)
            self.assertEqual(parse_egpack_bytes(changed[FILE]).records[0].slots['zh_hans'].text, r'修订译文\p')

    def test_structural_slot_refuses_text(self):
        self.write_table('译文', empty_text='不该出现')
        with self.baseline() as base, self.assertRaisesRegex(ValueError, 'structural empty'):
            text.edit_text(base, 'tda00', self.table)
