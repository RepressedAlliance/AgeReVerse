"""Authenticate the PM Translation provider's actual appended image records."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import struct

from rUGP.formats.rio.crsa import CRSA_HEADER_SIZE, CRSA_PREFIX, decode_crsa_encrypted
from rUGP.formats.rio.crsa_vm_stream import CrsaVmStream, NativeVmSchema
from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size, encode_extent_offset
from rUGP.tools.images.decode_record import read_exact_extent
from rUGP.tools.resources.package_extent import read_package_extent


def _require(value: bool, message: str) -> None:
    if not value:
        raise ValueError(message)


def _source(source: dict, root: Path, packaged: bytes | None = None) -> bytes:
    path = root / source['path']
    _require(path.name == source['archive'] and source['unit_size'] == 4
             and source['global_offset'] == source['volume_base'] + source['offset']
             and source['raw_key'] == encode_extent_offset(source['global_offset'], 4),
             'provider source coordinates differ')
    data = read_exact_extent(path, source['offset'], source['extent']) if packaged is None else packaged
    _require(hashlib.sha256(data).hexdigest() == source['sha256'].lower(), 'provider source bytes changed')
    return data


def provider_pairs(data: bytes, game: str = 'pm') -> list[dict]:
    """Read the complete bounded Photon CRefMappingSingle object."""
    _require(data[:2] == b'\x00\x01', 'unsupported provider preamble')
    count = struct.unpack_from('<H', data, 2)[0]
    expected = {'pf': 168, 'pm': 302}[game]
    _require(count == expected, f'{game.upper()} provider must retain all {expected} pairs')
    parser = CrsaVmStream(data, NativeVmSchema(game))
    parser.cache.extend(dict(kind='object', name='provider_root_' + str(i)) for i in range(3))
    parser.pos = 4
    pairs = []
    for index in range(count):
        start = parser.pos
        left, right = parser.objref('mapping.source'), parser.objref('mapping.target')
        def compact(ref):
            _require('key' in ref and 'size' in ref, 'provider pair lacks an exact physical reference')
            return dict(class_name=ref['name'], global_offset=decode_extent_offset(ref['key'], 4),
                        extent=decode_extent_size(ref['size']), raw_key=ref['key'],
                        reference_offset=ref.get('reference_offset', ref.get('offset')))
        pairs.append(dict(index=index, start=start, end=parser.pos, source=compact(left), target=compact(right)))
    _require(parser.pos == len(data), 'provider has unparsed or truncated bytes')
    return pairs


def _helper(source: dict, root: Path, provider_global: int, packaged: bytes | None = None) -> None:
    record = _source(source, root, packaged)
    _require(record.startswith(CRSA_PREFIX), 'provider helper is not a Crsa record')
    plaintext, consumed, _ = decode_crsa_encrypted(record[CRSA_HEADER_SIZE:])
    _require(CRSA_HEADER_SIZE + consumed == source['extent'], 'provider helper extent differs')
    commands = CrsaVmStream(plaintext, NativeVmSchema('pm')).parse()['commands']
    _require(len(commands) >= 2, 'provider helper commands are missing')
    first, second = commands[:2]
    flag, call = first['fields'], second['fields']
    _require(first['name'] == 'CVmFlagOp' and flag['operation'] == 66 and flag['mode'] == 1
             and flag['a'] == dict(integer=1) and decode_extent_offset(flag['b']['key'], 4) == 568804
             and call['operation']['name'] == 'OM_RefMapping'
             and decode_extent_offset(call['receiver']['key'], 4) == provider_global,
             'provider is not enabled by the exact Translation language helper')


def _packaged_source(root: Path, package: dict, role: str, archive: str, offset: int, extent: int,
                     sha256: str, patch_paths: dict) -> bytes:
    source = package[role]
    _require((source['archive'], source['offset'], source['bytes'], source['virtual_sha256'].lower())
             == (archive, offset, extent, sha256.lower()), f'player package {role} extent differs')
    return read_package_extent(root, package['manifest'], archive, offset, extent, sha256,
                               segments=source['segments'], patch_path=patch_paths.get(archive))


def authenticate_provider_endpoint(document: dict, row: dict, identity: dict, root: Path) -> None:
    from rUGP.tools.images.integrate_bundle import locked_file
    _require(document.get('schema') == 'photon-pm-provider-translation-endpoints/1'
             and document.get('scope') == 'current-static-input-binding', 'unsupported provider binding evidence')
    provider, helper, endpoint = row['provider'], row['helper'], row['target_endpoint']
    source = provider['source']
    _require(source['global_offset'] == 1685850512 and helper['source']['global_offset'] == 1339182176
             and helper['language_cint_global_offset'] == 568804 and helper['required_value'] == 1
             and helper['operation'] == 66 and helper['mapping_command_order'] == 2,
             'provider/helper identity differs from the established language route')
    package = row.get('beta012')
    patch_paths = identity.get('physical_binding_evidence', {}).get('package_patch_paths', {})
    provider_bytes = None
    if package is not None:
        provider_bytes = _packaged_source(root, package, 'provider', source['archive'], source['offset'],
                                          source['extent'], source['sha256'], patch_paths)
    pairs = provider_pairs(_source(source, root, provider_bytes))
    index = provider['pair_index']
    _require(type(index) is int and 0 <= index < len(pairs) and pairs[index] == provider['pair'],
             'provider pair differs from actual serialized references')
    pair = pairs[index]
    if package is None:
        _helper(helper['source'], root, source['global_offset'])
    else:
        script = helper['source']
        script_bytes = _packaged_source(root, package, 'helper', script['archive'], script['offset'],
                                        script['extent'], script['sha256'], patch_paths)
        _helper(script, root, source['global_offset'], script_bytes)
    language = json.loads(locked_file(row['language_evidence'], root))
    _require(language['conclusion'].startswith('CInt@568804 value 0 selects Japanese')
             and any(r['global_offset'] == 1339182176 and r['record_sha256'].lower() == helper['source']['sha256'].lower()
                     for r in language['matching_blocks']), 'provider language evidence differs from the actual helper')
    logical = re.fullmatch(r'pm:rio000:0x([0-9a-fA-F]+)', identity['source_asset_id'])
    record, payload = identity['record'], identity['payload']
    _require(logical is not None and int(logical[1], 16) == pair['source']['global_offset']
             and row['logical_source_asset_id'] == identity['source_asset_id']
             and row['physical_source_asset_id'] == identity['physical_source_asset_id']
             and pair['target']['class_name'] == identity['codec'] == 'CRip008'
             and endpoint['archive'] == identity['archive']
             and endpoint['local_offset'] == record.get('archive_offset', record['offset'])
             and endpoint['global_offset'] == endpoint['volume_base'] + endpoint['local_offset'] == pair['target']['global_offset']
             and endpoint['raw_key'] == pair['target']['raw_key']
             and endpoint['record_bytes'] == record['bytes'] == pair['target']['extent']
             and endpoint['record_sha256'].lower() == record['sha256'].lower()
             and endpoint['payload_offset'] == payload['offset'] and endpoint['payload_bytes'] == payload['bytes']
             and endpoint['payload_fnv1a64'].upper() == payload['fnv1a64'].upper()
             and endpoint['payload_sha256'].lower() == payload['sha256'].lower(),
             'provider target differs from the declared logical/physical image identity')
    if package is None:
        actual = read_exact_extent(root / endpoint['path'], endpoint['local_offset'], endpoint['record_bytes'])
    else:
        actual = _packaged_source(root, package, 'target', endpoint['archive'], endpoint['local_offset'],
                                  endpoint['record_bytes'], endpoint['record_sha256'], patch_paths)
    _require(hashlib.sha256(actual).hexdigest() == record['sha256'].lower(),
             'actual appended Translation record differs from the held native record')
