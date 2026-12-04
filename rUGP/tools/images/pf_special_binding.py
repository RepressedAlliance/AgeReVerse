"""Resolve PF active special endpoints from the selected production C source.

The larger special57 PNG table also contains dormant historical entries. Only
the typed payload targets and permitted Translation routes admit a binding.
Native C fixtures independently exercise the causal and write gates.
"""
from pathlib import Path
import hashlib
import json
import re

from rUGP.formats.rio.crsa import read_crsa_record
from rUGP.formats.rio.crsa_vm_stream import CrsaVmStream, NativeVmSchema
from rUGP.formats.rio.crypto import decode_extent_offset, decode_extent_size


def authenticate_autoread_secondary(document: dict, row: dict, identity: dict, root: Path) -> None:
    from rUGP.tools.images.integrate_bundle import _authenticate_special57_endpoint, digest, locked_file

    if (document.get('schema') != 'photon-pf-autoread-secondary/v1' or row.get('game') != 'pf'
            or identity['codec'] != 'Cr6Ti' or not identity['source_asset_id'].startswith('pf:rio000:')):
        raise ValueError('unsupported PF Auto-Read binding evidence')
    endpoint, parent, branch = row['target_endpoint'], row['parent'], row['branch']
    _authenticate_special57_endpoint(dict(
        game=row['game'], source_asset_id=row['logical_source_asset_id'],
        target_asset_id=row['physical_source_asset_id'], context_identity_key=row['context_identity_key'],
        selected_codec='Cr6Ti', physical_translation_endpoint=endpoint,
    ), identity, identity['physical_source_asset_id'])
    record_path = root / identity['record']['path']
    if (endpoint['payload_offset'] != identity['payload']['offset']
            or record_path.name != identity['archive'] or Path(parent['path']).name != record_path.name):
        raise ValueError('PF Auto-Read image and script must be in the same archive')

    script = read_crsa_record(record_path, parent['offset'])
    plain = script.plaintext
    if (len(script.record) != parent['record_bytes'] or digest(script.record) != parent['record_sha256'].lower()
            or digest(plain) != parent['plaintext_sha256'].lower()):
        raise ValueError('PF Auto-Read settings script identity differs')
    audit = json.loads(locked_file(row['script_audit'], root))
    nodes = audit['nodes'][f"{branch['raw_handle']:08X}"]
    direct, aliases = nodes['direct'], nodes['aliases']
    if len(aliases) != 1:
        raise ValueError('PF Auto-Read secondary must have exactly one alias')
    alias = aliases[0]
    if (direct['start'] != branch['definition_start'] or direct['object_handle'] != branch['definition_handle']
            or direct['archive_ordinal'] != branch['definition_ordinal'] or alias['start'] != branch['alias_start']
            or alias['object_handle'] != branch['object_handle'] or alias['archive_ordinal'] != branch['archive_ordinal']
            or not direct['raw_handle'] == alias['raw_handle'] == alias['alias_repeat'] == branch['raw_handle']
            or digest(plain[direct['start']:direct['start'] + 62]) != direct['node_sha256']
            or digest(plain[alias['start']:alias['start'] + 50]) != alias['node_sha256']
            or direct['asset']['pair_hex'] != branch['resource_pair']
            or direct['asset']['offset'] != endpoint['local_offset'] or direct['asset']['extent'] != endpoint['record_bytes']):
        raise ValueError('PF Auto-Read secondary alias or its image reference differs')

    context = identity['context_identity_key'].split(':')
    if (len(context) != 6 or context[-1] != 'OPTIONS_AUTOPLAY_VM_SECONDARY'
            or tuple(int(part, 16) for part in context[2:5]) !=
            (branch['object_handle'], branch['archive_ordinal'], branch['raw_handle'])):
        raise ValueError('PF Auto-Read secondary context does not identify the alias')
    commands = CrsaVmStream(plain, NativeVmSchema('pf')).parse()['commands']
    matches = [item for item in commands if item['order'] == branch['command_order']]
    if len(commands) != parent['commands'] or len(matches) != 1:
        raise ValueError('PF Auto-Read settings command is missing')
    command = matches[0]
    fields = command['fields']
    args = fields.get('arguments', [])
    if (command['name'] != 'CVmCall' or command['target'] != branch['object_handle']
            or command['flags'] != branch['archive_ordinal'] or len(args) != 6
            or args[-1].get('integer') != branch['locale'] or branch['locale'] != 1
            or fields['script']['key'] != branch['parent_callee_key']
            or any(ref.get('name') != 'Cr6Ti' or decode_extent_offset(ref['key'], 4) != endpoint['local_offset']
                   or decode_extent_size(ref['size']) != endpoint['record_bytes'] for ref in args[2:4])):
        raise ValueError('PF Auto-Read Translation command does not read the declared image')


def parse_pf_special_bindings(source_root: Path) -> list[dict]:
    root = Path(source_root)
    path = root / 'photon_v6_pf_selector_adapter.c'
    raw = path.read_bytes()
    source = raw.decode('utf-8-sig')
    native_path = root / 'photon_v6_pf_native_runtime.c'
    native_raw = native_path.read_bytes()
    native = native_raw.decode('utf-8-sig')
    arrays = {}
    for kind, name in (('RouteDef', 'routes'), ('TargetDef', 'targets')):
        matches = re.findall(r'static const ' + kind + r' ' + name + r'\[\]\s*=\s*\{(.*?)\n\};', source, re.S)
        if len(matches) != 1:
            raise ValueError('PF production ' + name + ' definition is ambiguous')
        arrays[name] = matches[0]
    target_pattern = re.compile(r'\{(\d+),UINT64_C\(0x([0-9A-Fa-f]+)\),"([^"]+)","([0-9A-Fa-f]{64})"\}')
    targets = target_pattern.findall(arrays['targets'])
    if len(targets) not in (6, 7) or target_pattern.sub('', arrays['targets']).replace(',', '').strip():
        raise ValueError('PF active payload target grammar/count changed')
    # Require the native independent collision gate, including its actual exact
    # source/context/raw handle. Unknown future C shapes require review.
    collision = {}
    for index, role in enumerate(('primary', 'secondary')[:len(targets) - 5], 5):
        identity = re.search(r'c07_' + role + r'_identity=decision->raw_handle==UINT32_C\(0x([0-9A-Fa-f]+)\) &&\s*'
            r'selector_string_equal\(decision->special_source_asset_id,\s*"([^"]+)"\) &&\s*'
            r'selector_string_equal\(decision->special_context_identity_key,\s*"([^"]+)"\);', native)
        predicate = r'return decision->provider_role==\s*PHOTON_V6_PF_SELECTOR_PROVIDER_TRANSLATION_' + role.upper() + r' &&\s*c07_' + role + r'_identity;'
        gate = (rf'if \(decision->target_index=={index}\)\s*' if len(targets) == 7 else '') + predicate
        if not identity or not re.search(gate, native):
            raise ValueError(f'PF native collision-07 {role} gate changed')
        collision[index] = role, int(identity[1], 16), identity[2], identity[3]
    route_pattern = re.compile(r'\{(0x[0-9A-Fa-f]+),(0x[0-9A-Fa-f]+),(0x[0-9A-Fa-f]+),(-?\d+),(-?\d+),(ROUTE_[A-Z0-9_]+),\s*'
        r'("[^"]*"|NULL),("[^"]*"|NULL)\}')
    parsed = route_pattern.findall(arrays['routes'])
    if not parsed or route_pattern.sub('', arrays['routes']).replace(',', '').strip():
        raise ValueError('PF production route grammar changed')
    result = []
    for handle, owner, ordinal, index, group, role, asset, context in parsed:
        index = int(index)
        if role not in ('ROUTE_TRANSLATION_PRIMARY', 'ROUTE_TRANSLATION_SECONDARY'):
            continue
        if not 0 <= index < len(targets):
            raise ValueError('PF Translation route references a missing target')
        if asset == 'NULL' or context == 'NULL':
            raise ValueError('PF Translation route lacks full source/context')
        asset, context = asset[1:-1], context[1:-1]
        provider = 'primary' if role == 'ROUTE_TRANSLATION_PRIMARY' else 'secondary'
        if index in collision and (provider, int(handle, 16), asset, context) != collision[index]:
            raise ValueError('PF collision-07 route differs from its exact native gate')
        if index in collision and tuple(int(part, 16) for part in context.split(':')[-4:-1]) != (
                int(owner, 16), int(ordinal, 16), int(handle, 16)):
            raise ValueError('PF collision-07 route owner differs from its context')
        size, fnv, physical, digest = targets[index]
        result.append(dict(target_index=index, source_asset_id=asset, context_identity_key=context,
            role=provider,
            raw_handle=int(handle, 16), payload_bytes=int(size), payload_fnv1a64=fnv.upper(),
            payload_sha256=digest.lower(), physical_source_asset_id=physical,
            source_sha256=hashlib.sha256(raw).hexdigest(), native_source_sha256=hashlib.sha256(native_raw).hexdigest()))
    expected = 10 + len(collision)
    if len(result) != expected or len({r['source_asset_id'] for r in result}) != expected:
        raise ValueError('PF active Translation endpoint census changed')
    return result


def authenticate_pf_special(target: dict, source_root: Path) -> dict:
    identity = target['identity']
    payload = identity['payload']
    if target['game'].lower() != 'pf' or target['transport'] != 'special' or identity['codec'] != 'Cr6Ti':
        raise ValueError('PF active special binding requires PF/Cr6Ti/special')
    wanted = (identity['source_asset_id'], target['language']['context'], payload['bytes'],
              payload['fnv1a64'].upper(), payload['sha256'].lower())
    rows = [r for r in parse_pf_special_bindings(source_root)
            if (r['source_asset_id'], r['context_identity_key'], r['payload_bytes'],
                r['payload_fnv1a64'], r['payload_sha256']) == wanted]
    if len(rows) != 1:
        raise ValueError('PF special binding is not an active Translation endpoint')
    physical = identity.get('physical_source_asset_id')
    if physical is not None and physical != rows[0]['physical_source_asset_id']:
        raise ValueError('PF special source offset differs from its production payload target')
    return dict(rows[0], source=rows[0]['source_asset_id'], context=rows[0]['context_identity_key'])
