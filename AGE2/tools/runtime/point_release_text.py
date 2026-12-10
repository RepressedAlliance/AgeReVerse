"""Bind the maintained CSV to the existing Simplified Chinese EGPACK slots."""

from collections import defaultdict
import json
from pathlib import Path

from ..egpack.build_changes import read_csv, text_sha256
from ..egpack.egpack_codec import EgpackChange, apply_changes, extract_control_codes, parse_egpack_bytes
from ..text.refresh_translation_evidence import IMPERIAL, TDA


MEMBER_ROOT = 'root/assets/data_spec/adv/game/scr/localized/'
LEGACY = Path(__file__).resolve().parents[2] / 'packaging/releases/point/text-carryovers.json'


def edit_text(source, game, table):
    fields, rows = read_csv(table)
    required = {'egpack', 'id', 'source_text_sha256', 'record_kind', 'cn_text'}
    if not rows or not required <= set(fields):
        raise ValueError(f'{table}: expected a nonempty portable translation table')
    tda = game in TDA
    if not tda and game != IMPERIAL:
        raise ValueError(f'No point release text mapping for {game}')
    carryovers = json.loads(LEGACY.read_bytes()).get(game, {})
    grouped = defaultdict(dict)
    for row in rows:
        filename, text_id = row['egpack'], row['id']
        if not filename.endswith('.egpack') or any(c in filename for c in '/\\:') or not text_id:
            raise ValueError(f'{table}: invalid EGPACK/ID {filename!r}/{text_id!r}')
        if text_id in grouped[filename]:
            raise ValueError(f'{table}: duplicate EGPACK/ID {filename}/{text_id}')
        grouped[filename][text_id] = row

    replacements = {}
    for filename, entries in grouped.items():
        name = MEMBER_ROOT + filename
        raw = source.read(name)
        records = {r.text_id: r for r in parse_egpack_bytes(raw, name).records}
        changes = []
        for text_id, row in entries.items():
            location = f'{name}/{text_id}'
            record = records.get(text_id)
            if record is None:
                raise ValueError(f'{location}: record is missing from the baseline')
            jp, old = (record.slots[slot].text for slot in ('jp', 'zh_hans'))
            new = row['cn_text']
            digest = row['source_text_sha256'].upper()
            if row['record_kind'] == 'structural_empty':
                empty_slots = jp == old == '' or (tda and jp == old == r'\f')
                if new or digest != text_sha256('') or not empty_slots:
                    raise ValueError(f'{location}: invalid structural empty row')
                continue
            if row['record_kind'] != 'text' or not jp or not new:
                raise ValueError(f'{location}: invalid text row')
            source_variants = {jp}
            if tda:
                # The TDA authoring snapshots omit terminal page breaks and sometimes trailing padding.
                unpaged = jp.removesuffix(r'\p')
                source_variants.update((unpaged, unpaged.rstrip('\u3000')))
            if not any(text_sha256(value) == digest for value in source_variants):
                raise ValueError(f'{location}: Japanese source hash mismatch')
            if carryovers.get(filename, {}).get(text_id) == [text_sha256(new), text_sha256(old)]:
                continue
            if tda and old.endswith(r'\p') and not new.endswith(r'\p'):
                new += r'\p'
            if new == old:
                continue
            if extract_control_codes(old) != extract_control_codes(new):
                raise ValueError(f'{location}: preserve the baseline Chinese control codes')
            changes.append(EgpackChange(name, text_id, 'zh_hans', old, new))
        if changes:
            replacements[name] = apply_changes(raw, changes, name, preserve_existing_line_breaks=True)
    return replacements
