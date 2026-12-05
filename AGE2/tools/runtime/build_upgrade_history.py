"""Regenerate ownership ledgers from pinned public manifests and legacy ZIPs."""

import argparse
import json
from pathlib import Path
from zipfile import ZipFile

from .build_maintenance_release import SPEC, file_sha, member_sha, read_inputs


def legacy_paths(archive, game):
    for name in archive.namelist():
        if name.endswith('/'):
            continue
        parts = name.split('/')
        if 'payload' in parts:
            index = parts.index('payload')
            section = parts[index + 1]
            suffix = '/'.join(parts[index + 2:])
            if section == 'root':
                yield f'root/{suffix}', name
            elif game == section == 'tda01':
                yield f'root/assets/data_spec/adv/game/scr/localized/{suffix}', name
            else:
                raise ValueError(f'Unknown legacy payload path: {name}')
        elif game == 'tda01' and 'font_payload' in parts:
            suffix = '/'.join(parts[parts.index('font_payload') + 1:])
            yield f'root/assets/data/gui/font/{suffix}', name


def path_index(rows):
    result = {}
    for name, digest in rows:
        key = name.upper()
        if ('\\' in name or ':' in name or key in result or
                any(not part or part in {'.', '..'} or part.endswith((' ', '.'))
                    for part in name.split('/'))):
            raise ValueError(f'Invalid or duplicate ownership path: {name}')
        result[key] = (name, digest)
    return result


def manifest_files(manifest):
    return ((row['path'], row['sha256']) for row in manifest['files'])


def build_history(game, manifest, inputs, sources):
    canonical = path_index(manifest_files(manifest))
    versions = []
    patched_exes = set()
    owned = {}
    prefix = 'imperial-capital-burns-' if game == 'tm' else game + '-'
    for tag, asset in sorted(sources.items()):
        if not tag.startswith(prefix):
            continue
        path = inputs / tag / asset['asset']
        if file_sha(path) != asset['sha256']:
            raise ValueError(f'Historical input did not match SHA-256: {tag}')
        if asset['manifest']:
            previous = json.loads(path.read_bytes())['package']
            if (previous['game'] != game or
                    previous['native']['original_sha256'] != manifest['native']['original_sha256']):
                raise ValueError(f'Historical manifest is for another game or Steam EXE: {tag}')
            patched_exes.add(previous['native']['patched_sha256'])
            rows = path_index(manifest_files(previous))
        else:
            with ZipFile(path) as archive:
                rows = path_index((dest, member_sha(archive, name))
                                  for dest, name in legacy_paths(archive, game))
        if not rows:
            raise ValueError(f'No installed paths found in {tag}')
        for key, (dest, digest) in rows.items():
            name, hashes = owned.setdefault(key, (canonical.get(key, (dest, None))[0], set()))
            hashes.add(digest)
        versions.append(tag)
    if not versions:
        raise ValueError(f'No pinned public inputs for {game}')
    return {'format': 'age2-cn-history-1', 'game': game, 'versions': versions,
            'patched_exes': sorted(patched_exes),
            'files': [{'path': name, 'hashes': sorted(hashes)}
                      for name, hashes in sorted(owned.values())]}


def main():
    lock = read_inputs()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=lock['games'], required=True)
    parser.add_argument('--candidate', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True, help='Directory with <tag>/<asset> inputs')
    parser.add_argument('--output', type=Path, help='Optional new JSON path. Always check against the frozen ledger.')
    args = parser.parse_args()
    if file_sha(args.candidate) != lock['games'][args.game]['candidate_sha256']:
        raise ValueError('Candidate SHA-256 does not match the release input')
    with ZipFile(args.candidate) as candidate:
        manifest = json.loads(candidate.read('manifest.json'))
    ledger = build_history(args.game, manifest, args.inputs, lock['public_history'])
    raw = (json.dumps(ledger, ensure_ascii=False, indent=2) + '\n').encode()
    if raw != (SPEC / 'history' / f'{args.game}.json').read_bytes():
        raise ValueError('Regenerated history differs from the shipped history')
    if args.output:
        with args.output.open('xb') as out:
            out.write(raw)
    print(f"{args.game}: {len(ledger['versions'])} releases, {len(ledger['files'])} owned paths")


if __name__ == '__main__':
    main()
