"""Rebuild a pinned AGE2 release with reviewed, whole-set image selections."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from copy import copy
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import re
from shutil import copyfile
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from PIL import Image

from .build_maintenance_release import AGE2, build_complete, compile_installer, compiler, file_sha, member_sha, write_member
from .plan_image_revision import GAMES, dump, read_json


def replace_text(data, value):
    if b'\r\n' in data:
        value = value.replace('\n', '\r\n')
    return (b'\xef\xbb\xbf' if data.startswith(b'\xef\xbb\xbf') else b'') + value.encode('utf-8')


def add_player_summary(readme, choices):
    changes = []
    if 'A:设置人名牌' in choices:
        changes.append('设置人名')
    if 'B:西雅图战术地图' in choices:
        changes.append('西雅图战术地图')
    if any(key.startswith('B:') and key != 'B:西雅图战术地图' for key in choices):
        changes.append('驾驶舱提示')
    if 'D:帝都新闻画面' in choices:
        changes.append('新闻画面')
    if 'D:帝都地点卡' in choices:
        changes.append('地点和时间卡')
    if 'D:滚动字体贴图' in choices:
        changes.append('滚动提示字')
    if choices & {'A:传输完成提示条', 'A:英文版专用字幕'}:
        changes.append('部分画面提示和字幕')
    menus = []
    if 'D:标题按钮' in choices:
        menus.append('标题菜单')
    if 'D:画廊按钮' in choices:
        menus.append('鉴赏菜单')
    value = '调整了' + '、'.join(changes) + '里的中文小字。' if changes else ''
    if menus:
        value += '恢复了' + '和'.join(menus) + '按钮的光效和间距。'
    if not value:
        return readme, value
    original = readme.decode('utf-8-sig').replace('\r\n', '\n')
    first, rest = original.split('\n', 1)
    return replace_text(readme, f'{first}\n{value}\n{rest}'), value


def raw_sha(raw):
    return sha256(raw).hexdigest()


def pixels(raw):
    with Image.open(BytesIO(raw)) as image:
        return image.size, image.convert('RGBA').tobytes()


def pinned_baseline(root, folder, pin):
    backup_dir = pin.get('backup_dir', '_rc11')
    if not re.fullmatch(r'_rc[0-9]+', backup_dir):
        raise ValueError(f'Invalid baseline backup directory: {backup_dir}')
    for base in (root / folder / backup_dir, root / folder):
        if (base / pin['installer']).is_file() and file_sha(base / pin['installer']) == pin['installer_sha256']:
            if file_sha(base / pin['archive']) != pin['archive_sha256']:
                raise ValueError(f'Baseline ZIP SHA-256 differs: {base}')
            return base
    raise ValueError(f'Pinned baseline not found for {folder}')


def selected_members(plan, game, old, deliveries, image_root):
    changes, choices = {}, set()
    files = {row['path']: row['sha256'] for row in json.loads(old.read('manifest.json'))['files']}
    for key, choice in plan['sets'].items():
        for row in choice['cohort']:
            if row['game'] != game:
                continue
            member = 'root/' + row['path']
            if member not in files or (row['before'] and row['before'] != files[member]):
                raise ValueError(f'Unexpected baseline SHA-256: {game} {key} {member}')
            if not choice['selected'] or not row['source']:
                continue
            source = (deliveries / row['source']) if deliveries else (image_root / row['path'])
            raw = source.read_bytes()
            if raw_sha(raw) != row['after'] or raw_sha(raw) == files[member] or member in changes:
                raise ValueError(f'Invalid selected SHA-256 or overlapping set: {source}')
            changes[member] = (raw, key)
            choices.add(key)
    return changes, choices


def write_payload(path, old, changes):
    manifest = json.loads(old.read('manifest.json'))
    for row in manifest['files']:
        if row['path'] in changes:
            raw, _ = changes[row['path']]
            row.update(size=len(raw), sha256=raw_sha(raw))
    patched = json.dumps(manifest, ensure_ascii=False, indent=2).encode('utf-8') + b'\n'
    with ZipFile(path, 'x') as new:
        for info in old.infolist():
            if info.filename == 'manifest.json':
                new.writestr(copy(info), patched)
            elif info.filename in changes:
                new.writestr(copy(info), changes[info.filename][0])
            else:
                write_member(old, new, info)
    return manifest


def verify_built(old, installer, archive, changes, manifest, approved_notices):
    replaced = {}
    notices = {}
    with ZipFile(installer) as built, ZipFile(archive) as outer:
        if set(old.namelist()) != set(built.namelist()) or member_sha(outer, installer.name) != file_sha(installer):
            raise ValueError(f'Installer structure differs: {installer}')
        for member in old.namelist():
            if member in changes:
                raw, key = changes[member]
                actual = built.read(member)
                manual = outer.read(member)
                reference = pixels(raw)
                if actual != raw or manual != raw or pixels(actual) != reference or pixels(manual) != reference:
                    raise ValueError(f'Image payload differs from the reviewed source: {member}')
                replaced[member] = {'set': key, 'sha256': raw_sha(raw), 'dimensions': list(reference[0]),
                                    'installer_and_zip_pixels_identical': True}
            elif member != 'manifest.json' and member_sha(old, member) != member_sha(built, member):
                raise ValueError(f'An unrelated member changed: {member}')
        for row in manifest['files']:
            member = row['path']
            if re.search(r'/boot/00_(?:v_)?note000_zh\.webp$', member):
                baseline = old.read(member)
                approved = approved_notices[Path(member).name]
                expected = pixels(baseline)
                if (list(expected[0]) != approved['size'] or raw_sha(expected[1]) != approved['rgba_sha256']
                        or pixels(built.read(member)) != expected or pixels(outer.read(member)) != expected):
                    raise ValueError(f'Invalid boot notice {member}')
                notices[member] = {'sha256': raw_sha(baseline), 'width': expected[0][0],
                                   'height': expected[0][1], 'pixels_match': True,
                                   'reference_png_sha256': approved['png_sha256'],
                                   'reference_rgba_sha256': approved['rgba_sha256']}
    if len(notices) != 2 or {tuple(x[k] for k in ('width', 'height')) for x in notices.values()} != {(1920, 1440), (1440, 1920)}:
        raise ValueError('Both original notice canvas sizes are required')
    return replaced, notices


def build_game(game, plan, baseline, output, deliveries, csc):
    folder = GAMES[game]
    pin = plan['games'][game]
    base = pinned_baseline(baseline, folder, pin)
    target = output / folder
    target.mkdir()
    slug = 'tm' if game == 'TM' else game.lower()
    image_game = 'imperial-capital-burns' if game == 'TM' else slug
    image_root = AGE2 / 'games' / image_game / 'images/zh-Hans'
    installer = target / pin['installer']
    complete = target / pin['archive']
    readme = target / '安装说明.txt'
    receipt = target / 'verify.json'
    with TemporaryDirectory(prefix='age2-rc12-', dir=output) as temp:
        with ZipFile(base / installer.name) as old, ZipFile(base / complete.name) as old_outer:
            changes, choices = selected_members(plan, game, old, deliveries, image_root)
            manual_note = (base / readme.name).read_bytes()
            summary = pin.get('player_summary')
            if summary is None:
                manual_note, summary = add_player_summary(manual_note, choices)
            elif summary:
                first, rest = manual_note.decode('utf-8-sig').replace('\r\n', '\n').split('\n', 1)
                manual_note = replace_text(manual_note, f'{first}\n{summary}\n{rest}')
            readme.write_bytes(manual_note)
            reuse_package = plan.get('preserve_unchanged_packages', False) and not changes and not summary
            manifest = json.loads(old.read('manifest.json'))
            stock_patched = old_outer.read('game/' + manifest['exe'])
            if raw_sha(stock_patched) != manifest['native']['patched_sha256']:
                raise ValueError(f'Baseline patched EXE hash differs: {game}')
            if reuse_package:
                copyfile(base / installer.name, installer)
                copyfile(base / complete.name, complete)
                archive_sha = file_sha(complete)
                if archive_sha != pin['archive_sha256'] or file_sha(installer) != pin['installer_sha256']:
                    raise ValueError(f'Reused package differs from its baseline: {game}')
            else:
                payload = Path(temp) / 'payload.zip'
                manifest = write_payload(payload, old, changes)
                compile_installer(payload, installer, csc)
            subprocess.run([installer, '--verify', receipt], timeout=360, check=True)
            verified = read_json(receipt)
            if not verified['verified'] or Path(verified['temporaryRoot']).exists():
                raise ValueError(f'Installer verification failed: {game}')
            if not reuse_package:
                archive_sha = build_complete(complete, payload, installer, manifest, stock_patched, readme)
            replaced, notices = verify_built(old, installer, complete, changes, manifest, plan['boot_notice'])
            with ZipFile(complete) as z:
                outer_files = {name: member_sha(z, name) for name in z.namelist()}
            result = {'installer': installer.name, 'installer_sha256': file_sha(installer),
                      'archive': complete.name, 'archive_sha256': archive_sha, 'archive_files': outer_files,
                      'manifest': manifest, 'replacement_images': replaced, 'boot_notice': notices,
                      'unchanged_installer_members': len(old.namelist()) - len(changes) - 1,
                      'verified': True, 'summary': summary}
            dump(target / 'build-result.json', result)
    print(game, len(replaced), archive_sha, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plan', required=True, type=Path)
    parser.add_argument('--baseline', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--deliveries', type=Path, help='Verify the line deliverables directly; otherwise use the repo images')
    parser.add_argument('--jobs', type=int, default=len(GAMES))
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    plan = read_json(args.plan)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = [pool.submit(build_game, game, plan, args.baseline, output, args.deliveries, compiler()) for game in GAMES]
        for job in jobs:
            job.result()


if __name__ == '__main__':
    main()
