"""Read authenticated archive bytes directly from a sealed player package."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path


def read_package_extent(root: Path, manifest_lock: dict, archive: str, offset: int, extent: int,
                        sha256: str, *, segments: list[dict] | None = None,
                        patch_path: str | None = None) -> bytes:
    """Read a window fully supplied by the archive delta without installing it."""
    manifest_path = root / manifest_lock['path']
    raw = manifest_path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != manifest_lock['sha256'].lower():
        raise ValueError(f'player package manifest changed: {manifest_path}')
    manifest = json.loads(raw)
    if manifest.get('schema') != 'photon-player-package/v1':
        raise ValueError('unsupported player package manifest')
    rows = [row for row in manifest['archives'] if row['target'] == archive]
    if len(rows) != 1:
        raise ValueError(f'player package does not uniquely identify archive: {archive}')
    entry = rows[0]
    patch = entry['patch']
    package_root = manifest_path.parent.resolve()
    default_path = (package_root / patch['path']).resolve()
    path = root / patch_path if patch_path is not None else default_path
    end = offset + extent
    if (not default_path.is_relative_to(package_root) or path.stat().st_size != patch['bytes']
            or offset < 0 or extent <= 0 or end > entry['after']['bytes']):
        raise ValueError(f'invalid player package extent: {archive} at {offset}+{extent}')
    overlap = sorted((segment for segment in entry['segments']
                      if segment['offset'] < end and segment['offset'] + segment['length'] > offset),
                     key=lambda segment: segment['offset'])
    if segments is not None:
        fields = ('offset', 'length', 'patch_offset', 'sha256')
        evidence = [tuple(segment[key] for key in fields) for segment in segments]
        expected = [tuple(segment[key] for key in fields) for segment in overlap]
        if evidence != expected:
            raise ValueError(f'player package segment coordinates differ: {archive} at {offset}+{extent}')

    data = bytearray()
    cursor = offset
    with path.open('rb') as stream:
        for segment in overlap:
            start, length, source = segment['offset'], segment['length'], segment['patch_offset']
            if (start > cursor or (start < cursor and cursor != offset)
                    or source < 0 or source + length > patch['bytes']):
                raise ValueError(f'player package does not fully cover archive extent: {archive} at {offset}+{extent}')
            limit = min(end, start + length)
            stream.seek(source + cursor - start)
            data.extend(stream.read(limit - cursor))
            cursor = limit
    if len(data) != extent or hashlib.sha256(data).hexdigest() != sha256.lower():
        raise ValueError(f'player package archive bytes differ: {archive} at {offset}+{extent}')
    return bytes(data)
