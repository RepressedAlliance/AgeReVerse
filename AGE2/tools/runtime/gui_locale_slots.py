"""Align Chinese GUI texture sets and repair missing Chinese image paths.

An AGE2 layout (``.gut``) under ``data_spec*/gui/layers`` lists one ImageAsset per
language: ``<name>_ja``, ``<name>_en`` and the dormant ``<name>_zh`` that the
runtime activates.  A bare path such as ``main/13_bt020_zh.png`` resolves to the
shared ``data/gui/textures`` set, whereas the game's own artwork sits under the
title's ``data_spec*`` directory and is addressed as
``../../../data_spec/gui/textures/...``.  Imperial Capital Burns 0.3.0 left 32
Chinese slots on the shared set, so its main menu, save screen and voice-option
title showed the blue base-game artwork instead of the title's orange set.
"""

from html import unescape
import posixpath
import re

ASSET = re.compile(rb'(<Label>)([^<]+)(</Label>\s*<Path>)([^<]+)(</Path>)')
SHARED_TEXTURES = 'root/assets/data/gui/textures'
IMAGE_SUFFIXES = ('.webp', '.png', '.avif')


def resolve(member, path):
    """Return the payload member a layout path refers to (without suffix checks)."""
    path = unescape(path)
    if path.startswith('../'):
        return posixpath.normpath(posixpath.join(posixpath.dirname(member), path))
    return f'{SHARED_TEXTURES}/{path}'


def texture_set(resolved):
    return resolved.split('/')[2]


def image_member(resolved, members):
    stem = resolved.rsplit('.', 1)[0]
    return next((stem + suffix for suffix in IMAGE_SUFFIXES if stem + suffix in members), None)


def _slots(raw):
    return {m.group(2).decode(): m.group(4).decode() for m in ASSET.finditer(raw)}


def misdirected(member, raw):
    """List ``(base, zh_path, ja_path)`` for Chinese slots outside the Japanese set."""
    slots = _slots(raw)
    found = []
    for label, ja_path in slots.items():
        if not label.endswith('_ja'):
            continue
        zh_path = slots.get(label[:-3] + '_zh')
        if zh_path is None:
            continue
        ja_set = texture_set(resolve(member, ja_path))
        if ja_set.startswith('data_spec') and texture_set(resolve(member, zh_path)) != ja_set:
            found.append((label[:-3], zh_path, ja_path))
    return found


def align(member, raw, members):
    """Point misdirected Chinese slots at the Japanese slot's set; return new bytes and changes."""
    slots = _slots(raw)
    changes = []

    def replace(match):
        label = match.group(2).decode()
        ja_path = slots.get(label[:-3] + '_ja') if label.endswith('_zh') else None
        if ja_path is None:
            return match.group(0)
        zh_path = match.group(4).decode()
        ja_set = texture_set(resolve(member, ja_path))
        if not ja_set.startswith('data_spec') or texture_set(resolve(member, zh_path)) == ja_set:
            return match.group(0)
        head, sep, tail = ja_path.rpartition('_ja.')
        if not sep:
            raise ValueError(f'{member}: unexpected Japanese path {ja_path}')
        target = f'{head}_zh.{tail}'
        if image_member(resolve(member, target), members) is None:
            raise ValueError(f'{member}: {label} has no Chinese image at {target}')
        changes.append((label[:-3], zh_path, target))
        return match.group(1) + match.group(2) + match.group(3) + target.encode() + match.group(5)

    return ASSET.sub(replace, raw), changes


def repair_missing(member, raw, members):
    """Repair broken paths when the same-name Chinese peer of the JA image exists."""
    slots = _slots(raw)
    changes = []

    def replace(match):
        label = match[2].decode()
        if not label.endswith('_zh'):
            return match[0]
        zh_path = match[4].decode()
        if image_member(resolve(member, zh_path), members) is not None:
            return match[0]
        ja_path = slots.get(label[:-3] + '_ja', '')
        head, sep, extension = ja_path.rpartition('_ja.')
        if not sep:
            return match[0]
        target = f'{head}_zh.{extension}'
        if image_member(resolve(member, target), members) is None:
            return match[0]
        changes.append((label[:-3], zh_path, target))
        return match[1] + match[2] + match[3] + target.encode() + match[5]

    return ASSET.sub(replace, raw), changes


def is_layout(member):
    parts = member.split('/')
    return (member.endswith('.gut') and len(parts) > 4 and parts[:2] == ['root', 'assets'] and
            parts[2].startswith('data_spec') and parts[3:5] == ['gui', 'layers'])
