// Test both KimiNozo display-name tables without starting a game.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const hooks = path.join(__dirname, '../../runtime/hooks');
const source = ['window_title', 'kiminozo_title']
  .map(k => fs.readFileSync(path.join(hooks, k + '.js'), 'utf8')).join('\n');

function run(game, expectedRva, fault) {
  const str = text => ({
    readUtf8String: () => text,
    isNull: () => false,
    equals(other) { return this === other; }
  });
  const jp = str('君が望む永遠 ～Enhanced Edition～' + (game === 'kiminoaz' ? ' another episode collection+' : ''));
  const en = str('Kimi ga Nozomu Eien Enhanced Edition' + (game === 'kiminoaz' ? ' Another Episode Collection+' : ''));
  const slots = [str('appdispname'), ...Array(12).fill(jp), str('next')];
  slots[3] = en;
  if (fault === 'key') slots[0] = str('other');
  if (fault === 'locale') slots[12] = str('other');
  if (fault === 'english') slots[3] = jp;
  if (fault === 'wrong-game') {
    const wrong = str('君が望む永遠 ～Enhanced Edition～' + (game === 'kiminoaz' ? '' : ' another episode collection+'));
    slots.fill(wrong, 1, 13);
    slots[3] = en;
  }
  if (fault === 'edition') {
    slots.fill(str('other'), 1, 13);
    slots[3] = en;
  }
  const before = slots.slice();
  const keep = [];
  function ref(i) {
    return {
      readPointer() { return slots[i]; },
      add(bytes) { return ref(i + bytes / 8); },
      writePointer(s) {
        assert.ok(i >= 1 && i <= 12);
        slots[i] = s;
      }
    };
  }
  vm.runInNewContext(source, {
    keep, CONFIG: {game}, Memory: {allocUtf8String: str},
    Process: {platform: fault === 'platform' ? 'other' : 'windows', arch: 'x64', pointerSize: 8},
    p(rva) {
      if (fault === 'unreadable') throw Error('unreadable');
      assert.equal(rva, expectedRva);
      return ref(0);
    }
  });
  if (fault) {
    assert.deepEqual(slots, before);
    assert.equal(keep.length, 0);
    return;
  }
  const title = '你所期望的永远' + jp.readUtf8String().slice('君が望む永遠'.length);
  assert.equal(keep.length, 1);
  assert.equal(slots[0], before[0]);
  assert.equal(slots[13], before[13]);
  for (const q of slots.slice(1, 13)) {
    assert.equal(q, keep[0]);
    assert.equal(q.readUtf8String(), title);
  }
}
for (const [game, rva] of [['kiminozs', 0x9ee250], ['kiminoaz', 0x9eb250]]) {
  for (const fault of [null, 'key', 'english', 'locale', 'edition', 'wrong-game', 'platform', 'unreadable']) run(game, rva, fault);
}
run('tda01', 0, 'unsupported');
console.log('KimiNozo window titles and language slots passed');
