"""Rebuild the five AGE2 updates from their pinned December 5 release archives."""

import argparse
from copy import copy
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from AGE2.tools.images.package_boot_notice import (
    NOTICE_CANVASES, NOTICE_DIR, encode_notices, load_canvas, verify_pixels,
)
from .build_maintenance_release import (
    AGE2, build_complete, compile_installer, compiler, file_sha, member_sha, read_inputs, write_member,
)
from .build_script import build_script
from .exe_delta import apply_delta


VERSIONS = {'tda00': '0.3.0', 'tda01': '0.4.0', 'tda02': '0.3.0', 'tda03': '0.3.0', 'tm': '0.3.0'}
NOTICE_INPUT_SHA256 = (
    '22f87ca072d5cce12176e2d64e15fb22b0c8fdb25d1d8a38b5750a8de3e3fe8c',
    '1c41c0b0f009486cfff176f580cf1d1447cb557e7f5182b36ed7e88dc09fb13b',
)
RUNTIME = 'game/age2-cn.js'
HISTORY = 'upgrade-history.json'


def notice_members(landscape, portrait):
    if tuple(file_sha(path) for path in (landscape, portrait)) != NOTICE_INPUT_SHA256:
        raise ValueError('Boot notice inputs do not match the two approved PNGs')
    canvases = {}
    notices = {}
    for (name, raw), path in zip(encode_notices(landscape, portrait).items(),
                                 (landscape, portrait), strict=True):
        member = f'root/{(NOTICE_DIR / name).as_posix()}'
        notices[member] = raw
        canvases[member] = load_canvas(path, NOTICE_CANVASES[name])
    return notices, canvases


def extend_history(history, previous):
    rows = {row['path'].upper(): row for row in history['files']}
    for row in previous['files']:
        path = row['path']
        entry = rows.setdefault(path.upper(), {'path': path, 'hashes': []})
        entry['hashes'] = sorted(set(entry['hashes']) | {row['sha256']})
    game = 'imperial-capital-burns' if previous['game'] == 'tm' else previous['game']
    tag = game + '-' + previous['version'].replace(' ', '-')
    return {
        **history,
        'versions': sorted(set(history['versions']) | {tag}),
        'patched_exes': sorted(set(history['patched_exes']) | {previous['native']['patched_sha256']}),
        'files': sorted(rows.values(), key=lambda entry: entry['path']),
    }


def json_bytes(value):
    return (json.dumps(value, ensure_ascii=False, indent=2) + '\n').encode()


def localized_images(game, paths):
    game_id = 'imperial-capital-burns' if game == 'tm' else game
    root = (AGE2 / 'games' / game_id / 'images/zh-Hans').resolve()
    replacements = {}
    for raw_path in paths:
        path = Path(raw_path)
        if (path.is_absolute() or not path.parts or path.parts[0] != 'assets' or
                '..' in path.parts or path.suffix.lower() not in {'.avif', '.webp', '.png'}):
            raise ValueError(f'Expected a game-relative localized image path: {raw_path}')
        source = (root / path).resolve(strict=True)
        if not source.is_relative_to(root):
            raise ValueError(f'Image resolves outside the localized image directory: {raw_path}')
        member = f'root/{path.as_posix()}'
        if member in replacements:
            raise ValueError(f'Duplicate localized image: {raw_path}')
        replacements[member] = source.read_bytes()
    return replacements


def write_payload(source, output, game, spec, notices, images=None):
    for name, digest in spec['source_member_sha256'].items():
        if member_sha(source, name) != digest:
            raise ValueError(f'Unexpected baseline installer member: {name}')
    previous = json.loads(source.read('manifest.json'))
    if (previous['game'], previous['version'], previous['status']) != (game, spec['version'], 'BETA'):
        raise ValueError('Unexpected baseline manifest')
    paths = {row['path'] for row in previous['files']}
    images = images or {}
    if (set(source.namelist()) != paths | {'manifest.json', 'exe.delta.json', HISTORY} or
            len(source.namelist()) != len(paths) + 3 or not (set(notices) | set(images)) <= paths):
        raise ValueError('Baseline installer has unexpected resources')
    if set(notices) & set(images):
        raise ValueError('Boot notices have their own pixel-verified inputs')
    hooks = AGE2 / 'runtime/hooks'
    ready = previous['native']['ready_rva']
    baseline = build_script(game, ready, hooks, gallery_routes=True).replace('\n', '\r\n').encode()
    if baseline != source.read(RUNTIME):
        raise ValueError('The runtime with window titles disabled differs from the baseline')
    runtime = build_script(game, ready, hooks, gallery_routes=True, window_title=True)
    resources = {RUNTIME: runtime.replace('\n', '\r\n').encode(), **notices, **images}
    changed = {name: sha256(raw).hexdigest() for name, raw in resources.items()}
    history = extend_history(json.loads(source.read(HISTORY)), previous)
    manifest = {**previous, 'version': f'BETA {VERSIONS[game]}',
                'files': [{**row, 'size': len(resources[row['path']]), 'sha256': changed[row['path']]}
                          if row['path'] in resources else row for row in previous['files']]}
    replacements = {**resources, 'manifest.json': json_bytes(manifest), HISTORY: json_bytes(history)}
    with ZipFile(output, 'x') as target:
        for info in source.infolist():
            if info.filename in replacements:
                target.writestr(copy(info), replacements[info.filename])
            else:
                write_member(source, target, info)
    return manifest, history, replacements


def build_release(game, published, original, output, notices, canvases, csc, images=None):
    spec = read_inputs()['games'][game]
    if file_sha(published) != spec['archive_sha256']:
        raise ValueError('Published ZIP SHA-256 does not match the pinned baseline')
    old_number = spec['version'].split()[-1]
    new_number = VERSIONS[game]
    output.mkdir(parents=True, exist_ok=False)
    installer = output / spec['installer'].replace(old_number, new_number)
    archive = output / spec['archive'].replace(old_number, new_number)
    readme = output / '安装说明.txt'
    with ZipFile(published) as public:
        sealed = public.read(spec['installer'])
        if sha256(sealed).hexdigest() != spec['installer_sha256']:
            raise ValueError('Published installer SHA-256 does not match the pinned baseline')
        old_readme = public.read(readme.name)
        readme.write_bytes(old_readme.replace(spec['version'].encode(), f'BETA {new_number}'.encode())
                           .replace(spec['installer'].encode(), installer.name.encode()))
        with ZipFile(BytesIO(sealed)) as source, TemporaryDirectory(prefix='age2-beta03-payload-') as tmp:
            payload = Path(tmp) / 'payload.zip'
            manifest, history, replacements = write_payload(source, payload, game, spec, notices, images)
            patched = apply_delta(original.read_bytes(), json.loads(source.read('exe.delta.json')))
            if sha256(patched).hexdigest() != manifest['native']['patched_sha256']:
                raise ValueError('Patched executable does not match the release manifest')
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
                for name, canvas in canvases.items():
                    verify_pixels(built.read(name), canvas)
                unchanged = len(built.namelist()) - len(changes)
            verify_path = Path(tmp) / 'verify.json'
            subprocess.run([installer.resolve(), '--verify', verify_path], check=True, timeout=180)
            verify = json.loads(verify_path.read_bytes())
            if not verify['verified'] or Path(verify['temporaryRoot']).exists():
                raise ValueError('Installer verification failed to finish cleanly')
            archive_sha = build_complete(archive, payload, installer, manifest, patched, readme)
            with ZipFile(archive) as built:
                before_names = set(public.namelist())
                if set(built.namelist()) != (before_names - {spec['installer']}) | {installer.name}:
                    raise ValueError('The manual ZIP layout differs from the published release')
                for name, canvas in canvases.items():
                    verify_pixels(built.read(name), canvas)
    return {'game': game, 'version': manifest['version'], 'package': manifest,
            'archive': archive.name, 'archive_sha256': archive_sha,
            'installer': installer.name, 'installer_sha256': file_sha(installer),
            'changed_installer_members': changes, 'unchanged_installer_members': unchanged,
            'installer_verify': verify, 'historical_versions': history['versions']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=VERSIONS, required=True)
    for option in ('published', 'original', 'output', 'landscape', 'portrait'):
        parser.add_argument('--' + option, type=Path, required=True)
    parser.add_argument('--csc', type=Path, default=compiler())
    parser.add_argument('--localized-image', action='append', default=[], metavar='ASSETS_PATH',
                        help='Replace one existing payload image from this game’s tracked zh-Hans directory')
    args = parser.parse_args()
    notices, canvases = notice_members(args.landscape, args.portrait)
    images = localized_images(args.game, args.localized_image)
    result = build_release(args.game, args.published, args.original, args.output, notices, canvases, args.csc, images)
    result.pop('package')
    print(json_bytes(result).decode(), end='')


if __name__ == '__main__':
    main()
