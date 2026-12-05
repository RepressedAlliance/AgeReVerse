"""Replay selected PM/PF shared bindings against explicit final inputs, offline.

This does not load a final DLL, run the assembly wrappers, or start a game.
The C fixtures include the production sources and simulate native owner/state
and original decoder writes. See docs/shared-surface-replay.md for the contract.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess

FIXTURES = Path(__file__).resolve().parents[2] / 'tests/runtime'
COMMON = ('photon_v6_cpu_surface_rgba.c',
          'photon_v6_exact_rgba_sidecar_loader.c',
          'photon_pf_decoder_surface_view.c', 'photon_v6_surface_transaction.c',
          'photon_v6_internal_route_gate.c', 'photon_v6_exact_overlay_core.c',
          'photon_v6_special57_sidecar_loader.c')


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def fnv1a64(data: bytes) -> str:
    value = 0xCBF29CE484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return f'{value:016X}'


def rooted(root: Path, name: str) -> Path:
    path = (root / name).resolve()
    if path == root or not path.is_relative_to(root):
        raise ValueError(f'Path escapes its input root: {name}')
    return path


def input_identity(roots: dict[str, Path]) -> dict:
    # Full supplied source/header roots include transitive textual C includes.
    return {kind: {p.relative_to(root).as_posix(): sha(p.read_bytes())
                   for p in sorted(root.rglob('*')) if p.is_file()}
            for kind, root in roots.items()}


def select_rows(data: dict, game: str, selected_ids: list[str]) -> list[dict]:
    if not selected_ids or len(set(selected_ids)) != len(selected_ids):
        raise ValueError('selected_ids must be nonempty and unique')
    candidates = [r for r in data['rows'] if r['game'].upper() == game
                  and r['id'] in selected_ids]
    if {r['id'] for r in candidates} != set(selected_ids):
        raise ValueError('Selected IDs are missing in this game')
    physical = [(r['id'], r.get('source_asset_id'), r.get('payload_bytes'),
                 r.get('payload_fnv1a64'), r.get('transport', 'ordinary'),
                 r.get('relative_path'), r.get('context_identity_key')) for r in candidates]
    if len(set(physical)) != len(physical):
        raise ValueError('Duplicate physical bindings in selected replay rows')
    return [row for key in selected_ids for row in candidates if row['id'] == key]


def validate_cases(result: dict, game: str, codec: str, returncode: int,
                   transport: str = 'ordinary', target_index: int | None = None,
                   translation_witness: bool = False) -> None:
    cases = result['cases']
    special = game == 'PF' and transport == 'special'
    pm_special = game == 'PM' and codec == 'Cr6Ti'
    pm_ordinary = game == 'PM' and codec == 'CRip008'
    count = 19 if pm_special else 54 if pm_ordinary else 40 if special else 36
    if special and (type(target_index) is not int or not 0 <= target_index <= 6
                    or type(result['target_index']) is not int or result['target_index'] != target_index
                    or type(result['provider']) is not int or result['provider'] not in (0, 1)
                    or (target_index in (5, 6) and result['provider'] != target_index - 5)):
        raise ValueError('PF special replay target/provider differs from active route')
    if len(cases) != count or [r['case'] for r in cases] != list(range(count)):
        raise ValueError('Incomplete or duplicate shared Surface replay matrix')
    for i, case in enumerate(cases):
        positive = i < (16 if pm_special else 32 if codec == 'Cr6Ti' else 24)
        for field in ('prepared', 'pixels_ok', 'guards_ok', 'before_clean', 'passed'):
            if type(case[field]) is not bool:
                raise ValueError(f'Non-boolean replay field: {field}')
        if pm_special:
            expected = dict(state=0 if i == 16 else -1 if i == 17 else 1,
                            alt=(i & 1) if positive else 0,
                            compose=((i >> 1) & 1) if positive else 0,
                            sign=-1 if positive and i & 4 else 1,
                            slack=16 if positive and i & 8 else 0,
                            expired_before_commit=i == 18)
            prepared = positive or i == 18 or (i == 17 and translation_witness)
        elif special:
            expected = dict(state=-1 if i == 32 else 0 if i == 33 else 1,
                provider=({5: 1, 6: 0}.get(target_index, 2) if i == 39 else result['provider']),
                active=(i & 1) if positive else 0,
                alternate=((i >> 1) & 1) if positive else 0,
                compose=((i >> 2) & 1) if positive else 0,
                stride_sign=-1 if positive and i & 8 else 1,
                slack=16 if positive and i & 16 else 0)
            prepared = positive or 35 <= i <= 37
            if type(case['lease_released']) is not bool:
                raise ValueError('Non-boolean lease result')
        else:
            if codec == 'Cr6Ti':
                variant = 0 if positive else i - 31
                expected = dict(variant=variant, active=(i & 1) if positive else 0,
                                alternate=((i >> 1) & 1) if positive else 0,
                                compose=((i >> 2) & 1) if positive else 0,
                                stride_sign=-1 if positive and i & 8 else 1,
                                slack=16 if positive and i & 16 else 0, extra_bytes=0)
            else:
                variant = 0 if positive else (i - 24) // (6 if pm_ordinary else 3) + 1
                config = i // 3 if positive else ((i - 24) // 3 % 2 if pm_ordinary else 0)
                ext = i % 3
                expected = dict(variant=variant, active=0, alternate=config & 1,
                                compose=0, stride_sign=-1 if config & 2 else 1,
                                slack=16 if config & 4 else 0,
                                extra_bytes=ext + 1 if ext else 0)
            expected['state'] = 0 if variant == 1 else -1 if variant == 2 else 1
            prepared = positive or variant in (3, 4)
            if type(case['lease_released']) is not bool:
                raise ValueError('Non-boolean lease result')
        if any(type(case[key]) is not type(value) or case[key] != value for key, value in expected.items()):
            raise ValueError(f'Unexpected replay scenario at case {i}')
        if case['passed'] and (case['prepared'] != prepared or
                not all(case[k] for k in ('pixels_ok', 'guards_ok', 'before_clean')) or
                (not pm_special and not case['lease_released'])):
            raise ValueError(f'Contradictory successful case {i}')
    failures = sum(not c['passed'] for c in cases)
    if type(result['required_failures']) is not int or result['required_failures'] != failures or returncode != int(bool(failures)):
        raise ValueError('Replay failure count/exit status mismatch')


def compile_fixture(zig: Path, game: str, roots: dict, output: Path,
                    transport: str = 'ordinary') -> Path:
    lower = game.lower()
    special = game == 'PF' and transport == 'special'
    family = 'special' if special else 'shared'
    pm_ordinary = game == 'PM' and transport == 'ordinary'
    fixture = 'pf_shared_surface_replay.c' if pm_ordinary else f'{lower}_{family}_surface_replay.c'
    exe = output / ('pm-ordinary-surface.exe' if pm_ordinary else f'{lower}-{family}-surface.exe')
    command = [str(zig), 'cc', '-target', 'x86-windows-gnu', '-std=c11', '-O2',
               '-Wall', '-Wextra', '-Werror', '-municode', f'-DPHOTON_BUILD_{game}=1',
               '-DPHOTON_V6_NATIVE_TEST_HOOKS=1', f'-DPHOTON_V6_PRODUCTION_{game}=1',
               f'-DPHOTON_V6_{game}_SELECTOR_ADAPTER=1',
               f'-DPHOTON_V6_{game}_SELECTOR_TEST_HOOKS=1']
    for kind in ('generated', 'include', 'source'):
        command += ['-I', str(roots[kind])]
    command += [str(FIXTURES / fixture),
                str(FIXTURES / f'{lower}_shared_selector_bridge.c'),
                str(roots['source'] / f'photon_v6_{lower}_native_runtime.S'),
                *[str(roots['source'] / name) for name in COMMON],
                '-o', str(exe), '-Wl,--image-base,0x10000000',
                '-ladvapi32', '-luser32', '-lgdi32', '-lwindowscodecs', '-lole32']
    prefix = 'compile-ordinary' if pm_ordinary else 'compile-special' if special else 'compile'
    (output / (prefix + '-command.json')).write_text(json.dumps(command, indent=2), 'utf-8')
    run = subprocess.run(command, capture_output=True, text=True, timeout=180)
    (output / (prefix + '.log')).write_text(run.stdout + run.stderr, 'utf-8')
    if run.returncode:
        raise RuntimeError(f'Fixture compilation failed; see {output / (prefix + ".log")}')
    return exe


def run(args: argparse.Namespace) -> dict:
    game = args.game
    roots = {key: getattr(args, key + '_root').resolve()
             for key in ('source', 'include', 'generated')}
    bundle = args.final_bundle_root.resolve()
    for root in (*roots.values(), bundle):
        if not root.is_dir():
            raise ValueError(f'Missing input root: {root}')
    manifest = args.binding_manifest.resolve()
    manifest_bytes = manifest.read_bytes()
    rows = select_rows(json.loads(manifest_bytes), game, args.selected_ids)
    for row in rows:
        # Older PM Cr6Ti receipts carry a stable selector identity without a transport field.
        if game == 'PM':
            codec = row.get('codec', 'Cr6Ti')
            row.setdefault('transport', 'special' if codec == 'Cr6Ti' else 'ordinary')
            if (codec, row['transport']) not in (('Cr6Ti', 'special'), ('CRip008', 'ordinary')):
                raise ValueError('Unsupported PM shared replay transport/codec')
    transports = {row.get('transport', 'ordinary') for row in rows}
    if not transports <= {'ordinary', 'special'}:
        raise ValueError('Unsupported shared replay transport')
    before = input_identity(roots)
    output = args.output.resolve()
    # Keep generated diagnostics outside every read-only supplied input tree.
    if any(output == root or output.is_relative_to(root)
           for root in (*roots.values(), bundle, manifest.parent)):
        raise ValueError('Output must be separate from supplied input roots/manifest directory')
    output.mkdir(parents=True, exist_ok=False)
    zig = args.zig.resolve()
    report = dict(game=game, selected_ids=args.selected_ids, rows=[], all_passed=False,
                  source_roots={k: str(v) for k, v in roots.items()},
                  final_bundle_root=str(bundle), binding_manifest=str(manifest),
                  binding_manifest_sha256=sha(manifest_bytes), input_identity=before,
                  compiler=dict(path=str(zig), sha256=sha(zig.read_bytes())),
                  fixtures={p.name: sha(p.read_bytes()) for p in
                            {FIXTURES / f'{game.lower()}_shared_surface_replay.c',
                             FIXTURES / f'{game.lower()}_shared_selector_bridge.c',
                             *({FIXTURES / 'pf_shared_surface_replay.c', FIXTURES / 'shared_surface_fixture_helpers.h'}
                               if game == 'PM' and 'ordinary' in transports else set()),
                             *({FIXTURES / 'pf_special_surface_replay.c',
                                FIXTURES / 'shared_surface_fixture_helpers.h'} if game == 'PF' else set())}},
                  coverage=dict(native_c_prepare_commit=True,
                                native_c_load_surface=game == 'PM' and 'special' in transports,
                                native_c_causal_selector=game == 'PF' and 'special' in transports,
                                native_c_surface_scope='special' in transports,
                                synthetic_language_and_owner=True,
                                synthetic_original_decoder_writes=True,
                                assembly_wrapper_executed=False,
                                proprietary_decoder_executed=False,
                                final_dll_loaded=False, game_started=False, game_writes=0))
    try:
        exes = {transport: compile_fixture(zig, game, roots, output, transport)
                for transport in sorted(transports)}
        report['fixture_exes'] = {kind: dict(path=str(exe), sha256=sha(exe.read_bytes()))
                                 for kind, exe in exes.items()}
        if len(exes) == 1:
            report['fixture_exe_sha256'] = sha(next(iter(exes.values())).read_bytes())
        for row in rows:
            transport = row.get('transport', 'ordinary')
            binding = None
            if game == 'PF' and transport == 'special':
                from rUGP.tools.images.pf_special_binding import authenticate_pf_special
                binding = authenticate_pf_special(dict(game='pf', transport='special',
                    identity=dict(codec=row['codec'], source_asset_id=row['source_asset_id'],
                        payload=dict(bytes=row['payload_bytes'], fnv1a64=row['payload_fnv1a64'],
                                     sha256=row['payload_sha256'])),
                    language=dict(context=row['context_identity_key'])), roots['source'])
                if type(row.get('target_index')) is not int or row['target_index'] != binding['target_index']:
                    raise ValueError('PF special target_index differs from actual production route')
            payload_path = Path(row['payload_path'])
            if not payload_path.is_absolute():
                payload_path = manifest.parent / payload_path
            payload = payload_path.read_bytes()
            if (not 0 < len(payload) <= 128 * 1024 * 1024 or
                    len(payload) != row['payload_bytes'] or
                    sha(payload) != row['payload_sha256'].upper() or
                    fnv1a64(payload) != row['payload_fnv1a64'].upper()):
                raise ValueError(f'{row["id"]}: payload identity mismatch')
            png = rooted(bundle, row['relative_path'])
            png_hash = sha(png.read_bytes())
            if png_hash != row['png_sha256'].upper():
                raise ValueError(f'{row["id"]}: final PNG identity mismatch')
            w, h = row['source_size']
            if (type(w) is not int or type(h) is not int or
                    not 0 < w < 65536 or not 0 < h < 65536):
                raise ValueError('Invalid source dimensions')
            codec = row.get('codec', 'Cr6Ti' if game == 'PM' else '')
            if codec not in ('Cr6Ti', 'CRip008'):
                raise ValueError(f'Unsupported shared replay codec: {codec}')
            command = [str(exes[transport]), str(bundle), str(payload_path.resolve())]
            if game == 'PM' and transport == 'special':
                if type(row.get('translation_witness')) is not bool:
                    raise ValueError('PM special replay requires an explicit witness status')
                command += [str(row['stable_identity'] - 1), str(w), str(h), str(len(payload)),
                            row['source_asset_id'], row['context_identity_key'],
                            row['relative_path'].replace('/', '\\')]
            elif transport == 'special':
                if codec != 'Cr6Ti' or type(row.get('target_index')) is not int or not 0 <= row['target_index'] <= 6:
                    raise ValueError('PF special replay requires an authenticated Cr6Ti target index')
                command += [str(row['target_index']), str(w), str(h), str(len(payload)),
                            row['source_asset_id'], row['context_identity_key'],
                            row['relative_path'].replace('/', '\\')]
            else:
                expected_path = f'sidecars/{game}/{len(payload):010d}_{fnv1a64(payload)}.png'
                if row['relative_path'].replace('\\', '/') != expected_path:
                    raise ValueError('PNG path does not match the production loader identity')
                command += [str(len(payload)), str(w), str(h), '1' if codec == 'Cr6Ti' else '2']
            replay = subprocess.run(command, capture_output=True, text=True, timeout=90)
            item = dict(id=row['id'], codec=codec, transport=transport, payload_path=str(payload_path.resolve()),
                        relative_path=row['relative_path'],
                        payload_sha256=sha(payload), png_path=str(png), png_sha256=png_hash,
                        source_asset_id=row['source_asset_id'], returncode=replay.returncode,
                        stderr=replay.stderr, stdout=replay.stdout)
            report['rows'].append(item)
            if binding:
                item['active_binding'] = binding
            result = json.loads(replay.stdout)
            validate_cases(result, game, codec, replay.returncode, transport, row.get('target_index'),
                           row.get('translation_witness', False))
            item['replay'] = result
            if sha(payload_path.read_bytes()) != item['payload_sha256'] or sha(png.read_bytes()) != png_hash:
                raise ValueError('Selected payload/PNG changed during replay')
        if before != input_identity(roots) or manifest.read_bytes() != manifest_bytes:
            raise ValueError('Source/header/table/manifest changed during replay')
        report['case_count'] = sum(len(r['replay']['cases']) for r in report['rows'])
        report['all_passed'] = all(r['returncode'] == 0 for r in report['rows'])
    except Exception as exc:
        report['error'] = f'{type(exc).__name__}: {exc}'
        raise
    finally:
        (output / 'shared-surface-verification.json').write_text(
            json.dumps(report, ensure_ascii=False, indent=2), 'utf-8')
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=('PM', 'PF'), required=True)
    for name in ('source-root', 'include-root', 'generated-root', 'final-bundle-root',
                 'binding-manifest', 'zig', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--selected-ids', nargs='+', required=True)
    args = parser.parse_args()
    report = run(args)
    print(json.dumps({k: report[k] for k in ('game', 'selected_ids', 'all_passed', 'case_count')}))
    if not report['all_passed']:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
