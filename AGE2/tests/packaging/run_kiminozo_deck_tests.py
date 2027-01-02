"""Exercise the shipped desktop launcher against synthetic Steam directories."""
import hashlib
import importlib.util
import os
from pathlib import Path
import sys
from types import SimpleNamespace
from unittest.mock import patch
import uuid

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from AGE2.tools.runtime.build_kiminozo_unified_installer import write_deck_entry


def expect_failure(call, phrase):
    try:
        call()
    except RuntimeError as error:
        assert phrase in str(error), error
        return
    raise AssertionError('expected rejection: ' + phrase)


def main():
    work = ROOT / 'local-internal/age2-installer-tests' / ('deck-' + uuid.uuid4().hex[:8])
    work.mkdir(parents=True)
    installer = work / 'KimiNozo-CN-test-Setup.exe'
    installer.write_bytes(b'synthetic installer')
    digest = hashlib.sha256(installer.read_bytes()).hexdigest()
    files = write_deck_entry(installer, digest)
    assert set(files) == {'Steam-Deck.desktop', 'KimiNozo-Deck.py'}
    for name, expected in files.items():
        data = (work / name).read_bytes()
        assert b'\r' not in data and hashlib.sha256(data).hexdigest() == expected
    assert 'KimiNozo-Deck.py' in (work / 'Steam-Deck.desktop').read_text('utf-8')
    spec = importlib.util.spec_from_file_location('deck', work / 'KimiNozo-Deck.py')
    deck = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(deck)
    assert deck.DIGEST == digest and deck.EXE == installer

    # Exercise the actual %k expression for a desktop path and a file URI.
    desktop = (work / 'Steam-Deck.desktop').resolve()
    expression, = [s.split(' -c "', 1)[1].removesuffix('" %k') for s in
                   desktop.read_text('utf-8').splitlines() if s.startswith('Exec=')]
    with patch('runpy.run_path') as invoke:
        for value in ('/home/deck/My Folder/Steam-Deck.desktop',
                      'file:///home/deck/My%20Folder/Steam-Deck.desktop'):
            with patch.object(sys, 'argv', ['-c', value]):
                exec(compile(expression, str(desktop), 'exec'), {})
            invoke.assert_called_with(str(Path('/home/deck/My Folder/KimiNozo-Deck.py').resolve()),
                                      run_name='__main__')

    proc = work / '97'
    proc.mkdir()
    with patch.object(deck, 'Path', return_value=work), \
            patch.object(deck.os, 'getuid', return_value=proc.stat().st_uid, create=True):
        (proc / 'cmdline').write_bytes(b'Hello\0Other game.exe\0')
        deck.check_idle()
        for program in (b'kiminozs', b'kiminoaz'):
            (proc / 'cmdline').write_bytes(b'wine\0"S:\\common\\' + program + b'-WIN64VC14-RELEASE.exe"\0')
            expect_failure(deck.check_idle, '先退出君望')
    library = work / 'Steam Library'
    tools = work / 'Tools'
    roots = [library, tools]
    apps = library / 'steamapps'
    game = apps / 'common' / deck.NAME
    manifest = apps / 'appmanifest_1777440.acf'
    compat = apps / 'compatdata/1777440'
    info = compat / 'config_info'
    expect_failure(lambda: deck.detect(roots), '没找到')
    (game / 'kiminozs').mkdir(parents=True)
    (game / 'kiminozs/kiminozs-win64vc14-release.exe').write_bytes(b'game')
    text = '"appid" "1777440"\n"installdir" "Kimi ga Nozomu Eien"\n"StateFlags" "4"\n'
    manifest.write_text(text.replace('"4"', '"1026"'), 'utf-8')
    expect_failure(lambda: deck.detect(roots), '完成下载')
    manifest.write_text(text, 'utf-8')
    expect_failure(lambda: deck.detect(roots), '启动一次')
    (compat / 'pfx/drive_c/users/steamuser/AppData/Local').mkdir(parents=True)
    info.write_text('1\nunknown\n3\n', 'utf-8')
    expect_failure(lambda: deck.detect(roots), 'Proton')
    launched = []

    def run(command, **kwargs):
        launched.append((command, kwargs['env']))
        return SimpleNamespace(returncode=0)

    with patch.object(deck.os, 'getuid', return_value=1000, create=True), \
            patch.object(deck, 'check_idle'), patch.object(deck.shutil, 'which', return_value=None), \
            patch.object(deck.subprocess, 'run', side_effect=run), \
            patch.dict(os.environ, {'WINEPREFIX': 'different-prefix'}):
        for version, rt, mapped in [('10.0', 'SteamLinuxRuntime_sniper', library),
                                    ('11.0', 'SteamLinuxRuntime_4', apps)]:
            proton = tools / 'steamapps/common' / ('Proton ' + version)
            runtime = tools / 'steamapps/common' / rt
            proton.mkdir(parents=True)
            runtime.mkdir()
            (proton / 'proton').touch()
            (runtime / '_v2-entry-point').touch()
            info.write_text('1\n' + proton.as_posix() + '/files/share/default_pfx\n3\n', 'utf-8')
            deck.launch(roots)
            cmd, env = launched[-1]
            assert cmd == [str(runtime / '_v2-entry-point'), '--verb=waitforexitandrun', '--',
                           str(proton / 'proton'), 'waitforexitandrun', str(installer)]
            assert env['STEAM_COMPAT_DATA_PATH'] == str(compat)
            assert env['STEAM_COMPAT_LIBRARY_PATHS'] == str(mapped)
            assert env['STEAM_COMPAT_INSTALL_PATH'] == str(game)
            assert env['KIMINOZO_DECK_SETUP'] == env['PROTON_SET_GAME_DRIVE'] == '1'
            assert 'WINEPREFIX' not in env
        with patch.object(deck.os.path, 'lexists', return_value=True):
            expect_failure(lambda: deck.detect(roots), 'S 盘')
        installer.write_bytes(b'wrong')
        expect_failure(lambda: deck.launch(roots), '不完整或版本不匹配')
        other = tools / 'steamapps/compatdata/1777440'
        (other / 'pfx/drive_c/users/steamuser/AppData/Local').mkdir(parents=True)
        (other / 'config_info').write_text(info.read_text('utf-8'), 'utf-8')
        expect_failure(lambda: deck.detect(roots), '多个君望兼容环境')
        (tools / 'steamapps/common' / deck.NAME / 'kiminozs').mkdir(parents=True)
        (tools / 'steamapps/common' / deck.NAME / 'kiminozs/kiminozs-win64vc14-release.exe').touch()
        (tools / 'steamapps/appmanifest_1777440.acf').write_text(text, 'utf-8')
        expect_failure(lambda: deck.detect(roots), '多个君望安装目录')
        assert len(launched) == 2
    print('Deck launcher checks passed: packaging, Proton 10/11, busy and ambiguous libraries, prefix, S: and digest')


if __name__ == '__main__':
    main()
