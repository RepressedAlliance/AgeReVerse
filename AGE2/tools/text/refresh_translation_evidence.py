"""Refresh the byte identities of the maintained AGE2 translation tables."""

import argparse
import csv
from copy import deepcopy
from hashlib import sha256
from io import StringIO
import json
from pathlib import Path


TDA = ('tda00', 'tda01', 'tda02', 'tda03')
IMPERIAL = 'imperial-capital-burns'
GAMES = (*TDA, IMPERIAL)
EVIDENCE = Path('AGE2/evidence/translations')
LEDGER = EVIDENCE / 'review-ledger/manifest.json'


def translation_path(game):
    if game not in GAMES:
        raise ValueError(f'No maintained AGE2 translation table for {game}')
    filename = 'main.ja-zh-Hans.csv' if game == IMPERIAL else 'ja-zh-Hans.csv'
    return Path('AGE2/games') / game / 'translations' / filename


def plan(repo, translations):
    """Plan evidence edits also used by ParaTranz sync before it writes its CSVs."""
    outputs = {}

    def update(path, edit):
        before = json.loads((repo / path).read_bytes())
        after = deepcopy(before)
        edit(after)
        if after != before:
            outputs[path] = (json.dumps(after, ensure_ascii=False, indent=2) + '\n').encode()

    identities = {}
    for game, raw in translations.items():
        table = translation_path(game)
        reader = csv.DictReader(StringIO(raw.decode('utf-8-sig'), newline=''), strict=True)
        if 'cn_text' not in (reader.fieldnames or ()):
            raise ValueError(f'{table}: missing cn_text')
        rows = sum(1 for _ in reader)
        digest = sha256(raw).hexdigest().upper()

        def bind_snapshot(snapshot):
            if rows != snapshot['rows']:
                raise ValueError(f'{table}: row count changed; review the snapshot before rebinding')
            snapshot.update(output_bytes=len(raw), output_sha256=digest)

        update(EVIDENCE / 'snapshots' / f'{game}.json', bind_snapshot)
        if game in TDA:
            identities[game.upper()] = (rows, len(raw), digest)

    if identities:
        def bind_current_inputs(ledger):
            if 'current_translation_inputs' not in ledger:
                ledger['current_translation_inputs'] = deepcopy(ledger['translation_inputs'])
            for game, (rows, size, digest) in identities.items():
                current = ledger['current_translation_inputs'][game]
                if current['rows'] != rows:
                    raise ValueError(f'{game}: row count differs from the review ledger')
                current.update(bytes=size, sha256=digest)

        update(LEDGER, bind_current_inputs)
    return outputs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('games', nargs='+', choices=GAMES)
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[3]
    for path, raw in plan(repo, {game: (repo / translation_path(game)).read_bytes() for game in args.games}).items():
        (repo / path).write_bytes(raw)
        print(path.as_posix())


if __name__ == '__main__':
    main()
