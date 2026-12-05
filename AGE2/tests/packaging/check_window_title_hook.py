"""Verify native title-table selection in an isolated process using Frida on Windows."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
from zipfile import ZipFile

import frida

from AGE2.tools.runtime.build_script import WINDOW_TITLES


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    packages = parser.add_mutually_exclusive_group()
    packages.add_argument('--candidate-dir', type=Path)
    packages.add_argument('--installer', type=Path, nargs='+', help='One built installer per AGE2 game')
    args = parser.parse_args()
    installers = {}
    if args.installer:
        for installer in args.installer:
            with ZipFile(installer) as package:
                game = json.loads(package.read('manifest.json'))['game']
            if game not in WINDOW_TITLES or game in installers:
                parser.error(f'Unexpected or duplicate installer: {installer}')
            installers[game] = installer
        if installers.keys() != WINDOW_TITLES.keys():
            parser.error('--installer requires all five AGE2 installers')
    elif args.candidate_dir:
        for game in WINDOW_TITLES:
            installers[game], = args.candidate_dir.glob(f'{game}-*-window-title-rc3-Setup.exe')
    hooks = Path(__file__).resolve().parents[2] / 'runtime/hooks'
    hook = (hooks / 'window_title.js').read_text(encoding='utf-8')
    source = '''
const keep = [];
let arena;
const p = rva => arena.add(rva);
'''
    fixture_code = '''
rpc.exports = {
  check(mode) {
    const key = Memory.allocUtf8String(mode === 'key' ? 'other' : 'appdispname');
    const jp = Memory.allocUtf8String('日本語');
    const en = Memory.allocUtf8String('English');
    const other = Memory.allocUtf8String('现有名称');
    const next = Memory.allocUtf8String('下一行');
    const locales = Array.from({length: localeCount}, (_, i) => i === 2 ? en : jp);
    if (mode === 'chinese') locales[9] = other;
    if (mode === 'last') locales[localeCount - 1] = other;
    if (mode === 'english') locales[2] = jp;
    const row = Memory.alloc((localeCount + 2) * Process.pointerSize);
    arena = row.sub(rva);
    const before = [key, ...locales, next];
    before.forEach((value, i) => {
      row.add(i * Process.pointerSize).writePointer(value);
    });
    runTitleHook();
    const after = before.map((_, i) => row.add(i * Process.pointerSize).readPointer());
    return {
      names: after.slice(1, -1).map(value => value.readUtf8String()),
      boundaries: after[0].equals(key) && after[after.length - 1].equals(next),
      tableUnchanged: after.every((value, i) => value.equals(before[i])),
    };
  }
};
'''
    with subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)'],
                          creationflags=subprocess.CREATE_NO_WINDOW) as fixture:
        try:
            session = frida.attach(fixture.pid)
            try:
                results = {}
                for game, (name, rva, count) in WINDOW_TITLES.items():
                    call = 'installChineseWindowTitle(...' + json.dumps(
                        WINDOW_TITLES[game], ensure_ascii=False) + ');'
                    actual_hook = hook + call
                    if installers:
                        with ZipFile(installers[game]) as package:
                            runtime = package.read('game/age2-cn.js').decode().replace('\r\n', '\n')
                        start = runtime.index('function installChineseWindowTitle(')
                        actual_hook = runtime[start:runtime.index('\n\nInterceptor.flush()', start)]
                        assert actual_hook == hook + call
                    module, invocation = actual_hook.rsplit('\n', 1)
                    setup = f'const rva = {rva}, localeCount = {count};\n'
                    entry = 'function runTitleHook() { ' + invocation + ' }\n'
                    script = session.create_script(source + setup + module + '\n' + entry + fixture_code)
                    script.load()
                    correct = script.exports_sync.check('valid')
                    assert correct['boundaries'] and correct['names'] == [name] * count, correct
                    for fault in ('key', 'chinese', 'last', 'english'):
                        guarded = script.exports_sync.check(fault)
                        assert guarded['tableUnchanged'], (fault, guarded)
                    script.unload()
                    results[game] = {'name': name, 'language_slots_verified': count,
                                     'abnormal_table_and_bounds': 'pass'}
                print(json.dumps(results, indent=2))
            finally:
                session.detach()
        finally:
            fixture.terminate()


if __name__ == '__main__':
    main()
