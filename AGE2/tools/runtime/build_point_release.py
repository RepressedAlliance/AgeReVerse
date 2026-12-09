"""Build an AGE2 point release from a published BETA ZIP and a pinned release spec.

The spec under ``AGE2/packaging/releases/point/`` pins the published baseline,
lists the localized images to replace from the title's tracked ``zh-Hans``
directory, and can align Chinese GUI image slots with their Japanese texture
set (see ``gui_locale_slots``).  The runtime script and every other payload
member are carried over byte for byte.
"""

import argparse
from copy import copy
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from . import gui_locale_slots
from .build_beta_03_release import HISTORY, RUNTIME, extend_history, json_bytes, localized_images
from .build_maintenance_release import (
    AGE2, build_complete, compile_installer, compiler, file_sha, member_sha, write_member,
)

SPECS = AGE2 / 'packaging/releases/point'
README = '安装说明.txt'


def read_spec(path):
    spec = json.loads(Path(path).read_text(encoding='utf-8'))
    for key in ('game', 'version', 'baseline', 'readme_notes'):
        if key not in spec:
            raise ValueError(f'Release spec lacks {key}')
    return spec


def align_layouts(source):
    members = set(source.namelist())
    replacements, changes = {}, {}
    for name in sorted(filter(gui_locale_slots.is_layout, members)):
        raw = source.read(name)
        fixed, changed = gui_locale_slots.align(name, raw, members)
        if changed:
            replacements[name] = fixed
            changes[name] = [{'slot': base, 'previous': old, 'path': new} for base, old, new in changed]
        if gui_locale_slots.misdirected(name, fixed):
            raise ValueError(f'{name} still has Chinese slots outside the Japanese set')
    return replacements, changes


def write_payload(source, output, spec):
    previous = json.loads(source.read('manifest.json'))
    baseline = spec['baseline']
    if (previous['game'], previous['version'], previous['status']) != (spec['game'], baseline['version'], 'BETA'):
        raise ValueError('Unexpected baseline manifest')
    paths = {row['path'] for row in previous['files']}
    if set(source.namelist()) != paths | {'manifest.json', 'exe.delta.json', HISTORY}:
        raise ValueError('Baseline installer has unexpected resources')
    images = localized_images(spec['game'], spec.get('localized_images', []))
    layouts, layout_changes = align_layouts(source) if spec.get('align_gui_locale_slots') else ({}, {})
    resources = {**images, **layouts}
    if not set(resources) <= paths:
        raise ValueError('A replacement is not part of the baseline payload')
    if RUNTIME in resources:
        raise ValueError('Point releases keep the baseline runtime script')
    for name, raw in resources.items():
        if source.read(name) == raw:
            raise ValueError(f'Replacement does not change {name}')
    changed = {name: sha256(raw).hexdigest() for name, raw in resources.items()}
    history = extend_history(json.loads(source.read(HISTORY)), previous)
    manifest = {**previous, 'version': spec['version'],
                'files': [{**row, 'size': len(resources[row['path']]), 'sha256': changed[row['path']]}
                          if row['path'] in resources else row for row in previous['files']]}
    replacements = {**resources, 'manifest.json': json_bytes(manifest), HISTORY: json_bytes(history)}
    with ZipFile(output, 'x') as target:
        for info in source.infolist():
            if info.filename in replacements:
                target.writestr(copy(info), replacements[info.filename])
            else:
                write_member(source, target, info)
    return manifest, history, replacements, layout_changes


def player_readme(old, spec, old_installer, installer):
    text = old.decode('utf-8-sig')
    lines = text.split('\r\n')
    old_number, new_number = spec['baseline']['version'], spec['version']
    if not lines[0].endswith(old_number):
        raise ValueError('Unexpected readme title')
    end = next(i for i, line in enumerate(lines) if line.startswith('适用 Windows'))
    lines = [lines[0].replace(old_number, new_number), *spec['readme_notes'], *lines[end:]]
    text = '\r\n'.join(lines).replace(old_installer, installer)
    if old_number in text or old_installer in text:
        raise ValueError('The readme still names the baseline version')
    return '﻿'.encode() + text.encode('utf-8') if old.startswith(b'\xef\xbb\xbf') else text.encode()


def build(spec, published, output, csc):
    baseline = spec['baseline']
    if file_sha(published) != baseline['archive_sha256']:
        raise ValueError('Published ZIP SHA-256 does not match the pinned baseline')
    old_number = baseline['version'].split()[-1]
    new_number = spec['version'].split()[-1]
    output.mkdir(parents=True, exist_ok=False)
    installer = output / baseline['installer'].replace(old_number, new_number)
    archive = output / baseline['archive'].replace(old_number, new_number)
    readme = output / README
    with ZipFile(published, metadata_encoding='utf-8') as public:
        sealed = public.read(baseline['installer'])
        if sha256(sealed).hexdigest() != baseline['installer_sha256']:
            raise ValueError('Published installer SHA-256 does not match the pinned baseline')
        readme.write_bytes(player_readme(public.read(README), spec, baseline['installer'], installer.name))
        with ZipFile(BytesIO(sealed)) as source, TemporaryDirectory(prefix='age2-point-payload-') as tmp:
            payload = Path(tmp) / 'payload.zip'
            manifest, history, replacements, layout_changes = write_payload(source, payload, spec)
            exe_name = 'game/' + manifest['exe']
            patched = public.read(exe_name)
            if sha256(patched).hexdigest() != manifest['native']['patched_sha256']:
                raise ValueError('Published executable does not match the release manifest')
            if public.read(RUNTIME) != source.read(RUNTIME):
                raise ValueError('Published runtime script differs from the installer payload')
            compile_installer(payload, installer.resolve(), csc)
            with ZipFile(installer) as built:
                if built.namelist() != source.namelist():
                    raise ValueError('The published and rebuilt installer member lists differ')
                changes = {}
                for name in built.namelist():
                    before = member_sha(source, name)
                    after = member_sha(built, name)
                    expected = sha256(replacements[name]).hexdigest() if name in replacements else before
                    if after != expected or (name in replacements and before == after):
                        raise ValueError(f'Unexpected installer member contents: {name}')
                    if name in replacements:
                        changes[name] = {'previous_sha256': before, 'sha256': after}
                unchanged = len(built.namelist()) - len(changes)
            verify_path = Path(tmp) / 'verify.json'
            subprocess.run([installer.resolve(), '--verify', verify_path], check=True, timeout=180)
            verify = json.loads(verify_path.read_bytes())
            if not verify['verified'] or Path(verify['temporaryRoot']).exists():
                raise ValueError('Installer verification failed to finish cleanly')
            archive_sha = build_complete(archive, payload, installer, manifest, patched, readme)
            with ZipFile(archive, metadata_encoding='utf-8') as built:
                before_names = set(public.namelist())
                if set(built.namelist()) != (before_names - {baseline['installer']}) | {installer.name}:
                    raise ValueError('The manual ZIP layout differs from the published release')
                for name, raw in replacements.items():
                    if name.startswith(('root/', 'game/')) and built.read(name) != raw:
                        raise ValueError(f'The manual ZIP has a stale {name}')
    return {'game': spec['game'], 'version': manifest['version'],
            'archive': archive.name, 'archive_sha256': archive_sha,
            'installer': installer.name, 'installer_sha256': file_sha(installer),
            'changed_installer_members': changes, 'unchanged_installer_members': unchanged,
            'gui_locale_slots': layout_changes,
            'installer_verify': verify, 'historical_versions': history['versions']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--spec', type=Path, required=True, help='Release spec JSON')
    parser.add_argument('--published', type=Path, required=True, help='Published baseline ZIP (read as data)')
    parser.add_argument('--output', type=Path, required=True, help='New output directory')
    parser.add_argument('--csc', type=Path, default=compiler())
    args = parser.parse_args()
    result = build(read_spec(args.spec), args.published, args.output, args.csc)
    print(json_bytes(result).decode(), end='')


if __name__ == '__main__':
    main()
