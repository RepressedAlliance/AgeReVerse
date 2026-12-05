"""Build an AGE2 window-title candidate from the sealed December 5 installer."""

import argparse
from copy import copy
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from .build_maintenance_release import (
    AGE2, compile_installer, compiler, file_sha, member_sha, read_inputs, write_member,
)
from .build_script import build_script


RUNTIME = 'game/age2-cn.js'
HISTORY = 'upgrade-history.json'


def recognize_sealed_release(raw, manifest, runtime_sha):
    history = json.loads(raw)
    game = 'imperial-capital-burns' if manifest['game'] == 'tm' else manifest['game']
    version = game + '-' + manifest['version'].replace(' ', '-')
    history['versions'] = sorted(set(history['versions']) | {version})
    for entry in history['files']:
        if entry['path'] == RUNTIME:
            entry['hashes'] = sorted(set(entry['hashes']) | {runtime_sha})
            break
    else:
        history['files'].append({'path': RUNTIME, 'hashes': [runtime_sha]})
        history['files'].sort(key=lambda entry: entry['path'])
    return json.dumps(history, ensure_ascii=False, indent=2).encode()


def write_candidate_payload(source, payload, game, spec, suffix):
    for name, digest in spec['source_member_sha256'].items():
        if member_sha(source, name) != digest:
            raise ValueError(f'Unexpected sealed installer member: {name}')
    manifest = json.loads(source.read('manifest.json'))
    if (manifest['game'], manifest['version'], manifest['status']) != (game, spec['version'], 'BETA'):
        raise ValueError('Unexpected sealed manifest')
    if set(source.namelist()) != {
        'manifest.json', 'exe.delta.json', HISTORY, *(row['path'] for row in manifest['files'])
    }:
        raise ValueError('Sealed installer resources do not match the manifest')

    hooks = AGE2 / 'runtime/hooks'
    ready = manifest['native']['ready_rva']
    baseline = build_script(game, ready, hooks, gallery_routes=True).replace('\n', '\r\n').encode()
    if baseline != source.read(RUNTIME):
        raise ValueError('Unmodified runtime does not reproduce the sealed installer')
    runtime = build_script(game, ready, hooks, gallery_routes=True, window_title=True)
    runtime = runtime.replace('\n', '\r\n').encode()
    entry = next(row for row in manifest['files'] if row['path'] == RUNTIME)
    history = recognize_sealed_release(source.read(HISTORY), manifest, entry['sha256'])
    entry.update(size=len(runtime), sha256=sha256(runtime).hexdigest())
    manifest['version'] += suffix
    manifest['status'] = 'candidate'
    replacements = {RUNTIME: runtime, HISTORY: history,
                    'manifest.json': json.dumps(manifest, ensure_ascii=False, indent=2).encode()}

    with ZipFile(payload, 'x') as target:
        for info in source.infolist():
            if info.filename in replacements:
                target.writestr(copy(info), replacements[info.filename])
            else:
                write_member(source, target, info)
    return {name: sha256(raw).hexdigest() for name, raw in replacements.items()}


def build_candidate(game, published_zip, output, csc):
    spec = read_inputs()['games'][game]
    if file_sha(published_zip) != spec['archive_sha256']:
        raise ValueError('Published archive SHA-256 does not match the release input')
    suffix = '-window-title-rc2' if game.startswith('tda') else '-window-title-rc1'
    filename = spec['installer'].replace('-Setup.exe', suffix + '-Setup.exe')
    installer = output / filename
    verify = output / f'{game}-verify.json'
    if installer.exists() or verify.exists():
        raise FileExistsError(f'Candidate already exists: {installer}')
    output.mkdir(parents=True, exist_ok=True)

    with TemporaryDirectory(prefix='age2-window-title-') as tmp:
        payload = Path(tmp) / 'payload.zip'
        with ZipFile(published_zip) as archive:
            sealed = archive.read(spec['installer'])
        if sha256(sealed).hexdigest() != spec['installer_sha256']:
            raise ValueError('Sealed installer SHA-256 does not match the release input')
        with ZipFile(BytesIO(sealed)) as source:
            changed = write_candidate_payload(source, payload, game, spec, suffix)
            compile_installer(payload, installer.resolve(), csc)
            with ZipFile(installer) as built:
                if built.namelist() != source.namelist():
                    raise ValueError('Candidate package paths differ from the sealed installer')
                for name in built.namelist():
                    expected = changed[name] if name in changed else member_sha(source, name)
                    if member_sha(built, name) != expected:
                        raise ValueError(f'Candidate package member differs: {name}')
                unchanged = len(built.namelist()) - len(changed)
        subprocess.run([installer.resolve(), '--verify', verify.resolve()], check=True, timeout=180)
        receipt = json.loads(verify.read_bytes())
        if not receipt['verified'] or Path(receipt['temporaryRoot']).exists():
            raise ValueError('Candidate verification did not finish cleanly')
        return {'game': game, 'installer': filename, 'installer_sha256': file_sha(installer),
                'sealed_installer_sha256': spec['installer_sha256'], 'unchanged_members': unchanged,
                'changed_members_sha256': changed, 'verify': verify.name}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=read_inputs()['games'], required=True)
    parser.add_argument('--published-zip', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--csc', type=Path, default=compiler())
    args = parser.parse_args()
    print(json.dumps(build_candidate(args.game, args.published_zip, args.output, args.csc), indent=2))


if __name__ == '__main__':
    main()
