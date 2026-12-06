"""Pin reviewed AGE2 image choices by design set before building a revision."""

import argparse
from collections import defaultdict
import csv
from hashlib import sha256
import json
from pathlib import Path, PurePosixPath

from PIL import Image

from .build_maintenance_release import file_sha


GAMES = {'TDA00': 'TDA00', 'TDA01': 'TDA01', 'TDA02': 'TDA02', 'TDA03': 'TDA03',
         'TM': '帝都燃烧篇'}
GROUP = {
    'A': ('组别', '改图', '现包 SHA-256', '新 SHA-256'),
    'B': ('套', '替换图', '现包SHA256', '新SHA256'),
    'D': ('套', '修图', None, '新SHA256'),
}
PROTECTED_B = {'世界基地地图'}
DELEGATED_B = {'界面与非场景资源', 'A 线字幕条', 'A 线开机声明', 'A 线设置名牌'}
DELEGATED_D = {'开机声明', '设置人名牌', '战术地图', '驾驶舱 HUD 与图层'}
PENDING = {
    'A:设置人名牌': 'A', 'A:OSP-1400 地点字卡': 'A', 'A:NORAD 轨道作战示意图': 'A',
    'D:标题按钮': 'B', 'D:帝都新闻画面': 'B', 'D:画廊按钮 TM-18': 'B',
}
KEEP_D = {'D:帝都地点卡', 'D:滚动字体贴图'}
NOTICE = {
    '00_note000_zh.webp': 'AGE2-横版-1920x1440.png',
    '00_v_note000_zh.webp': 'AGE2-竖版-1440x1920.png',
}
NOTICE_GROUP = 'A:开机声明（横版、竖版）'


def read_json(path):
    return json.loads(path.read_bytes())


def dump(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def choices_for_line(deliveries, line, directory=None):
    grouping, files, old_column, new_column = GROUP[line]
    directory = directory or deliveries / f'{line}线' / '整行重排-1205'
    with (directory / '清单.csv').open(encoding='utf-8-sig', newline='') as stream:
        rows = list(csv.DictReader(stream))
    cohort = {row[grouping] for row in rows if (directory / files / row['作品'] / row['游戏内路径']).is_file()}
    sets = defaultdict(list)
    for row in rows:
        label, action, game = row[grouping], row['处理'], row['作品']
        path = PurePosixPath(row['游戏内路径'])
        if path.is_absolute() or '..' in path.parts or not path.parts or path.parts[0] != 'assets':
            raise ValueError(f'Unsafe listed path: {path}')
        if game not in GAMES:
            raise ValueError(f'Unrecognized title: {game}')
        if line == 'D' and label == '画廊按钮' and path.name == '09_chr_bt05_zh.webp' and game == 'TM':
            label = '画廊按钮 TM-18'
        if line == 'B' and label == 'NORAD 轨道图解':
            continue
        if line == 'D' and (label in DELEGATED_D or '由 A/B' in action or '由 A/B' in label):
            continue
        if line == 'B' and label not in cohort | PROTECTED_B and (label in DELEGATED_B or '别线' in action):
            continue
        source = directory / files / game / path
        before = row[old_column].lower() if old_column else ''
        after = row[new_column].lower()
        has_image = source.is_file()
        if has_image and (not after or file_sha(source) != after or before == after):
            raise ValueError(f'Delivery differs from its CSV: {source}')
        if not has_image and before and after and before != after:
            raise ValueError(f'No file for revised CSV row: {source}')
        sets[label].append({'game': game, 'path': path.as_posix(), 'before': before, 'after': after,
                            'source': source.relative_to(deliveries).as_posix() if has_image else '',
                            'action': action})
    return sets


def notice_pins(directory):
    result = {}
    for member, name in NOTICE.items():
        path = directory / name
        with Image.open(path) as image:
            result[member] = {'png': name, 'png_sha256': file_sha(path),
                              'size': list(image.size),
                              'rgba_sha256': sha256(image.convert('RGBA').tobytes()).hexdigest()}
    return result


def collect(baseline, deliveries, keep, alternates, notice_dir):
    plan = {'games': {}, 'sets': {}, 'boot_notice': notice_pins(notice_dir)}
    claims = set()
    for short, folder in GAMES.items():
        proof_path = baseline / folder / '_rc11' / '封包核验.json'
        if not proof_path.exists():
            proof_path = baseline / folder / '封包核验.json'
        proof = read_json(proof_path)
        keys = ['installer', 'installer_sha256', 'archive', 'archive_sha256',
                'previous_public_archive', 'previous_public_archive_sha256', 'source_commit']
        plan['games'][short] = {k: proof[k] for k in keys}
    for line in GROUP:
        for label, rows in choices_for_line(deliveries, line).items():
            key = f'{line}:{label}'
            if key in alternates:
                directory = (deliveries / alternates[key]).resolve()
                if not directory.is_relative_to(deliveries.resolve()):
                    raise ValueError(f'Alternate delivery must stay inside the delivery root: {key}')
                review_line = PENDING.get(key, line)
                alternate = choices_for_line(deliveries, review_line, directory).get(label, [])
                members = lambda batch: {(row['game'], row['path']) for row in batch}
                if members(rows) != members(alternate) or len(rows) != len(alternate):
                    raise ValueError(f'Alternate delivery must cover the exact original cohort: {key}')
                rows = alternate
            changed = [row for row in rows if row['source']]
            pending = PENDING.get(key) if key not in alternates else None
            selected = bool(changed) and key not in keep and not pending and key not in KEEP_D | {NOTICE_GROUP}
            actions = sorted({row['action'].split('（本图')[0] for row in rows})
            if changed and len(actions) != 1:
                raise ValueError(f'Multiple choices in {key}: {actions}')
            plan['sets'][key] = {
                'choice': actions[0] if changed and selected else '整套沿用 rc11',
                'reports': actions, 'listed': len(rows), 'selected': selected, 'pending_line': pending, 'cohort': [],
            }
            for row in rows:
                if not (changed or key in PENDING or line == 'B' and label in PROTECTED_B):
                    continue
                member = (row['game'], row['path'])
                if member in claims:
                    raise ValueError(f'Multiple selected families claim {member}')
                claims.add(member)
                plan['sets'][key]['cohort'].append({k: row[k] for k in ('game', 'path', 'before', 'after', 'source')})
    missing = (set(keep) | set(alternates)) - set(plan['sets'])
    if missing:
        raise ValueError(f'Unknown rollback sets: {sorted(missing)}')
    return plan


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', required=True, type=Path)
    parser.add_argument('--deliveries', required=True, type=Path)
    parser.add_argument('--plan', required=True, type=Path)
    parser.add_argument('--notice-dir', required=True, type=Path, help='Directory containing the two approved PNG canvases')
    parser.add_argument('--keep-set', action='append', default=[], metavar='LINE:SET',
                        help='Keep this entire cohort at the pinned baseline version')
    parser.add_argument('--adopt-set', action='append', default=[], metavar='LINE:SET=RELATIVE-DIRECTORY',
                        help='Use a complete alternate delivery with the same CSV dialect and group name')
    args = parser.parse_args()
    alternates = dict(arg.split('=', 1) for arg in args.adopt_set)
    plan = collect(args.baseline.resolve(), args.deliveries.resolve(), args.keep_set, alternates, args.notice_dir)
    dump(args.plan, plan)


if __name__ == '__main__':
    main()
