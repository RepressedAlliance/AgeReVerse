#!/usr/bin/python3
"""Run the unified KimiNozo installer in Steam's existing Proton environment."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

APP = '1777440'
NAME = 'Kimi ga Nozomu Eien'
STEAM = (Path.home() / '.local/share/Steam').resolve()
HERE = Path(__file__).resolve().parent
EXE = HERE / '@INSTALLER@'
DIGEST = '@SHA256@'
RUNTIMES = {'11.0': 'SteamLinuxRuntime_4', '10.0': 'SteamLinuxRuntime_sniper'}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def attributes(path):
    data = path.read_text('utf-8-sig', errors='replace')
    return re.findall(r'^\s*"([A-Za-z_][A-Za-z0-9_]*)"\s+"([^"\n]+)"', data, re.M)


def libraries():
    roots = [STEAM]
    config = STEAM / 'steamapps/libraryfolders.vdf'
    if config.is_file():
        for name, value in attributes(config):
            if name.lower() == 'path' and value.startswith('/'):
                library = Path(value).resolve()
                if library not in roots and (library / 'steamapps').is_dir():
                    roots.append(library)
    return roots


def detect(roots):
    games, prefixes = [], set()
    for library in roots:
        apps = library / 'steamapps'
        manifest = apps / ('appmanifest_' + APP + '.acf')
        if manifest.is_file():
            cfg = {key.lower(): value for key, value in attributes(manifest)}
            require(cfg.get('appid') == APP and cfg.get('installdir') == NAME,
                    '未能识别君望的安装记录，请先在 Steam 检查游戏文件。')
            require(cfg.get('stateflags') == '4', '请等 Steam 完成下载或更新，退出游戏后再试。')
            game = apps / 'common' / NAME
            require(game.resolve() == game and (game / 'kiminozs/kiminozs-win64vc14-release.exe').is_file(),
                    '没有找到本篇的实际程序，请检查 Steam 的安装目录。')
            games.append((apps, game))
        compat = apps / 'compatdata' / APP
        if (compat / 'pfx/drive_c/users/steamuser/AppData/Local').is_dir() and (compat / 'config_info').is_file():
            prefixes.add(compat.resolve())

    require(games, '没找到 Steam 版君望，请先安装本篇。')
    require(len(games) == 1, '发现多个君望安装目录，请先确认 Steam 正在使用哪一份。')
    require(prefixes, '请先从 Steam 启动一次君望，进到标题后退出，再运行补丁。')
    require(len(prefixes) == 1, '发现多个君望兼容环境，已停止安装。请先确认 Steam 正在使用哪一份。')
    apps, game = games[0]
    compat = prefixes.pop()
    prefix = compat / 'pfx'
    require(compat.name == APP and compat.parent.name == 'compatdata' and
            compat.parent.parent.name == 'steamapps' and prefix.resolve() == prefix,
            '游戏兼容目录异常，已停止。')
    local = prefix / 'drive_c/users/steamuser/AppData/Local'
    require(local.resolve() == local and os.access(local, os.W_OK), '兼容环境中的 AppData 目录不可用。')
    info = (compat / 'config_info').read_text('utf-8', errors='replace').splitlines()
    require(len(info) >= 3, '请先从 Steam 进入游戏，看到标题后正常退出。')
    tools = []
    for version, runtime_name in RUNTIMES.items():
        for library in roots:
            proton = library / 'steamapps/common' / ('Proton ' + version)
            if not (proton / 'proton').is_file():
                continue
            if not any(proton.resolve().as_posix() + '/files/' in line for line in info[1:4]):
                continue
            for location in roots:
                runtime = location / 'steamapps/common' / runtime_name
                if (runtime / '_v2-entry-point').is_file():
                    tools.append((version, proton, runtime))
                    break
    require(len(tools) == 1, '请检查游戏所用的 Proton 和 Steam Linux Runtime。此入口适配官方 Proton 10 和 11。')
    drive = prefix / 'dosdevices/s:'
    if os.path.lexists(drive):
        require(drive.is_symlink() and drive.resolve() in (apps, apps.parent),
                'S 盘已有其他用途，已停止。请保留现有盘符。')
    return apps, game, compat, *tools[0]


def check_idle():
    # Both editions have the same executable names. Avoid inspecting other
    # processes' environment variables or relying on Steam's currently selected app.
    programs = (b'kiminozs-win64vc14-release.exe', b'kiminoaz-win64vc14-release.exe')
    for item in Path('/proc').glob('[0-9]*'):
        try:
            if item.stat().st_uid != os.getuid():
                continue
            args = (item / 'cmdline').read_bytes().lower().split(b'\0')
        except OSError:
            continue
        if any(arg.strip(b'"').endswith(programs) for arg in args):
            raise RuntimeError('请先退出君望本篇和追加篇，等 Steam 显示可以开始游戏后再安装。')


def launch(roots):
    require(os.getuid() != 0, '请用平时玩 Steam 的用户打开，不需要管理员权限。')
    apps, game, compat, version, proton, runtime = detect(roots)
    check_idle()
    require(EXE.is_file() and not EXE.is_symlink(), '请先完整解压补丁，在解压出的文件夹里打开 Deck 入口。')
    if shutil.which('notify-send') and os.getenv('DBUS_SESSION_BUS_ADDRESS'):
        try:
            subprocess.run(['notify-send', '--expire-time=9000', '--hint=boolean:transient:true',
                            '君望中文补丁', '正在准备安装窗口，请稍候。只需打开一次。'],
                           timeout=2, check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except (OSError, subprocess.TimeoutExpired):
            pass
    digest = hashlib.sha256()
    with EXE.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    require(digest.hexdigest() == DIGEST, '安装器文件不完整或版本不匹配，请完整解压同一个安装包。')
    env = os.environ.copy()
    for key in ('LD_PRELOAD', 'WINEPREFIX', 'STEAM_RUNTIME', 'PROTON_LOG', 'PROTON_LOG_DIR',
                'PROTON_SET_STEAM_DRIVE', 'WINEDLLOVERRIDES', 'WINEDLLPATH'):
        env.pop(key, None)
    env.update(STEAM_COMPAT_DATA_PATH=str(compat), STEAM_COMPAT_CLIENT_INSTALL_PATH=str(STEAM),
               STEAM_COMPAT_TOOL_PATHS=str(proton) + ':' + str(runtime), STEAM_COMPAT_INSTALL_PATH=str(game),
               STEAM_COMPAT_LIBRARY_PATHS=str(apps if version == '11.0' else apps.parent),
               PROTON_SET_GAME_DRIVE='1', KIMINOZO_DECK_SETUP='1',
               SteamAppId='0', SteamGameId='0', STEAM_COMPAT_APP_ID='0')
    command = [str(runtime / '_v2-entry-point'), '--verb=waitforexitandrun', '--',
               str(proton / 'proton'), 'waitforexitandrun', str(EXE)]
    status = subprocess.run(command, env=env, cwd=HERE).returncode
    require(status == 0, '安装器未正常退出，请查看安装窗口提示并检查磁盘空间。')


def main():
    import fcntl
    lock_dir = Path('/run/user') / str(os.getuid())
    with (lock_dir / 'kiminozo-cn-setup.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError('安装器已经打开，请稍候或切回安装窗口。')
        launch(libraries())


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError, ValueError) as exc:
        print(exc, file=sys.stderr, flush=True)
        if shutil.which('kdialog') and (os.getenv('DISPLAY') or os.getenv('WAYLAND_DISPLAY')):
            subprocess.run(['kdialog', '--title', '君望中文补丁 · Steam Deck', '--error', str(exc)], check=False)
        sys.exit(1)
