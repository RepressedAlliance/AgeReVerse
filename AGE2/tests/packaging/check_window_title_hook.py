"""Verify native title-table selection in an isolated process using Frida on Windows."""

import json
from pathlib import Path
import subprocess
import sys

import frida

from AGE2.tools.runtime.build_script import WINDOW_TITLES


def main():
    hooks = Path(__file__).resolve().parents[2] / 'runtime/hooks'
    source = '''
const keep = [];
let arena;
const p = rva => arena.add(rva);
'''
    source += (hooks / 'window_title.js').read_text(encoding='utf-8')
    source += '''
rpc.exports = {
  check(name, rva, validKey, chineseAliasesJapanese) {
    const key = Memory.allocUtf8String(validKey ? 'appdispname' : 'other');
    const jp = Memory.allocUtf8String('日本語');
    const en = Memory.allocUtf8String('English');
    const cn = chineseAliasesJapanese ? jp : Memory.allocUtf8String('现有名称');
    const row = Memory.alloc(13 * Process.pointerSize);
    arena = row.sub(rva);
    [key, jp, jp, en, jp, jp, jp, jp, jp, jp, cn, jp, jp].forEach((value, i) => {
      row.add(i * Process.pointerSize).writePointer(value);
    });
    keep.push(key, jp, en, cn);
    installChineseWindowTitle(name, rva);
    return [0, 2, 9, 0].map(lang => row.add((lang + 1) * Process.pointerSize).readPointer().readUtf8String());
  }
};
'''
    with subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)'],
                          creationflags=subprocess.CREATE_NO_WINDOW) as fixture:
        try:
            session = frida.attach(fixture.pid)
            try:
                script = session.create_script(source)
                script.load()
                results = {}
                for game, (name, rva) in WINDOW_TITLES.items():
                    names = script.exports_sync.check(name, rva, True, True)
                    assert names == ['日本語', 'English', name, '日本語'], names
                    wrong_key = script.exports_sync.check(name, rva, False, True)
                    assert wrong_key == ['日本語', 'English', '日本語', '日本語'], wrong_key
                    changed_slot = script.exports_sync.check(name, rva, True, False)
                    assert changed_slot == ['日本語', 'English', '现有名称', '日本語'], changed_slot
                    results[game] = {'chinese': name, 'other_locales_and_guard': 'pass'}
                print(json.dumps(results, indent=2))
            finally:
                session.detach()
        finally:
            fixture.terminate()


if __name__ == '__main__':
    main()
