"""Keep obsolete ordinary metadata without calling it a live source stream."""
from __future__ import annotations

import json
from pathlib import Path


def authenticate_retained_binding(target: dict, selected_id: str, siblings: list[dict],
                                  headers: dict, root: Path, source_root: Path | None = None) -> dict:
    from rUGP.tools.images.existing_binding import _pointer
    from rUGP.tools.images.integrate_bundle import authenticate_identity, authenticate_selector, locked_file
    proof = target['retention_evidence']
    document = json.loads(locked_file(proof, root))
    row = _pointer(document, proof['pointer'])
    identity = {k: v for k, v in target['identity'].items() if k != 'origin'}
    if (document.get('schema') != 'photon-dormant-held-native-bindings/1'
            or row['id'] != selected_id or row['game'] != target['game']
            or row['status'] != 'dormant-held-ordinary-row' or row['held_target'] != target['path']
            or row['held_identity'] != identity or target['transport'] != 'ordinary'
            or target['integration'] != 'existing' or target.get('registration')):
        raise ValueError('retained native candidate differs from its dormant existing binding')
    # These bytes authenticate the held candidate only, never the archive alias.
    authenticate_identity(identity, root)
    expected = row['active']['identity']
    candidates = [t for t in siblings if t is not target and t['game'] == target['game']
                  and t['identity'].get('origin') != 'retained-native-candidate'
                  and t['identity']['source_asset_id'] == row['logical_source_asset_id']
                  and t['identity']['payload'] == expected['payload']
                  and t['identity']['record']['sha256'] == expected['record']['sha256']
                  and t['placement'] == target['placement']]
    if not candidates:
        raise ValueError('retained candidate lacks its same-image actual source route')
    routes = []
    for active in candidates:
        authenticate_identity(active['identity'], root)
        route = authenticate_selector(active, headers, source_root=source_root, siblings=siblings)
        routes.append((active, route))
    active, route = next(((t, r) for t, r in routes
                          if not r or not r['status'].startswith('dormant-')), routes[0])
    return dict(origin='retained-native-candidate', status='dormant-held-ordinary-row',
                source_alias_payload_equivalence_asserted=False, source_stream_proven=False,
                held_native_record_bytes_available=True, active_path=(route or {}).get('active_path', active['path']),
                active_transport=(route or {}).get('active_transport', active['transport']),
                retention_evidence_sha256=proof['sha256'], native_display_verified=False)
