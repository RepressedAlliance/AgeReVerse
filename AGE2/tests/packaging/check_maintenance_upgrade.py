"""Check install, upgrade, and uninstall of the rebuilt standalone installer."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from AGE2.tools.runtime.build_maintenance_release import compiler, file_sha, read_inputs


def installed_files(manifest, installer_exe):
    files = {row['path']: row['sha256'] for row in manifest['files']}
    files[installer_exe] = manifest['native']['patched_sha256']
    return files


def disk_path(name, game, data):
    scope, relative = name.split('/', 1)
    return game / relative if scope == 'game' else data / name


def extract(archive, name, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    with archive.open(name) as raw, target.open('wb') as out:
        shutil.copyfileobj(raw, out, 1024 * 1024)


def active_files(game, data):
    files = {p.relative_to(data).as_posix(): file_sha(p)
             for p in (data / 'root').rglob('*') if p.is_file()}
    files.update({'game/' + p.name: file_sha(p) for p in game.iterdir() if p.is_file()})
    return files


def transition(args, work, previous):
    code = args.game
    package, game, profile = (work / name for name in ('payload', 'game', 'profile'))
    data = profile / 'ancr' / code / 'data'
    with ZipFile(args.installer) as installer:
        installer.extractall(package)
    current = json.loads((package / 'manifest.json').read_bytes())
    ownership = json.loads((package / 'upgrade-history.json').read_bytes())
    assert current['game'] == ownership['game'] == previous['game'] == code
    assert args.installer.name == read_inputs()['games'][code]['installer']
    exe = 'game/' + current['exe']
    current_files = installed_files(current, exe)
    previous_files = installed_files(previous, exe)
    obsolete = previous_files.keys() - current_files.keys()
    harness = work / 'harness.exe'
    subprocess.run([compiler(), '/nologo', f'/out:{harness}',
                    Path(__file__).with_name('OfflineMaintenance.cs')], check=True)

    def run(action, game_dir=game, profile_dir=profile, *, refuse=False):
        result = subprocess.run([harness, args.installer.resolve(), action, package, game_dir, profile_dir],
                                capture_output=True, encoding='utf-8', timeout=180)
        if refuse:
            assert result.returncode != 0, result.stdout
            return result.stderr
        if result.returncode:
            raise RuntimeError(result.stderr)
        return json.loads(result.stdout)

    with ZipFile(args.previous_archive) as old:
        for path in previous_files:
            extract(old, path, disk_path(path, game, data))
    assert active_files(game, data) == previous_files
    backup = game / '.age2-cn/original.exe'
    backup.parent.mkdir()
    shutil.copyfile(args.original, backup)
    assert file_sha(backup) == current['native']['original_sha256']
    install = run('Install')
    assert install['status'] == 'installed' and not install['preserved']
    assert active_files(game, data) == current_files
    assert all(file_sha(Path(install['backups'][p])) == previous_files[p] for p in obsolete)

    # Put one real old file and one user-modified old filename back before uninstall.
    modified, reintroduced = sorted(obsolete)[:2]
    with ZipFile(args.previous_archive) as old:
        extract(old, reintroduced, disk_path(reintroduced, game, data))
    protected = {disk_path(modified, game, data): b'unowned historical filename',
                 game / 'stock.dat': b'base game data',
                 data / 'user/save.bin': b'user save',
                 data / '.locale': b'ja'}
    for path, content in protected.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
    uninstall = run('Uninstall')
    assert uninstall['status'] == 'uninstalled' and uninstall['preserved'] == [modified]
    assert file_sha(Path(uninstall['backups'][reintroduced])) == previous_files[reintroduced]
    for path, value in protected.items():
        assert path.read_bytes() == value
    tree = active_files(game, data)
    assert tree == {exe: current['native']['original_sha256'], 'game/stock.dat': file_sha(game / 'stock.dat'),
                    modified: file_sha(disk_path(modified, game, data))}

    fresh_game, fresh_profile = work / 'fresh-game', work / 'fresh-profile'
    fresh_data = fresh_profile / 'ancr' / code / 'data'
    fresh_game.mkdir()
    shutil.copyfile(args.original, fresh_game / current['exe'])
    fresh = run('Install', fresh_game, fresh_profile)
    assert fresh['initializedLocale'] == ('ck' if code == 'tda00' else None)
    assert active_files(fresh_game, fresh_data) == current_files
    target = next(name for name in current_files if name.startswith('root/assets/'))
    disk_path(target, fresh_game, fresh_data).write_bytes(b'unowned same-name collision')
    before_refusal = active_files(fresh_game, fresh_data)
    assert target in run('Install', fresh_game, fresh_profile, refuse=True)
    assert active_files(fresh_game, fresh_data) == before_refusal
    return {'game': code, 'files_verified': len(current_files), 'obsolete_archived': len(obsolete),
            'uninstall_restored_original': True, 'unknown_files_preserved': True}


def main():
    lock = read_inputs()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=lock['games'], required=True)
    for option in ('installer', 'original', 'previous-archive', 'previous-manifest'):
        parser.add_argument('--' + option, type=Path, required=True)
    args = parser.parse_args()
    spec = lock['games'][args.game]
    if (file_sha(args.previous_archive) != spec['previous_archive_sha256'] or
            file_sha(args.previous_manifest) != lock['public_history'][spec['previous']]['sha256']):
        raise ValueError('The prior release inputs do not match the lock')
    previous = json.loads(args.previous_manifest.read_bytes())['package']
    with TemporaryDirectory(prefix='age2-test-upgrade-') as tmp:
        print(json.dumps(transition(args, Path(tmp), previous)))


if __name__ == '__main__':
    main()
