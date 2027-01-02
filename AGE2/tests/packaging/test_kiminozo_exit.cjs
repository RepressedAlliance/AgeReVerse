// Exercise the production startup fragment with an in-memory Windows API stub.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const script = fs.readFileSync(path.join(__dirname, '../../runtime/hooks/kiminozo_exit.js'), 'utf8');

const modules = ['RTSSVkLayer64.dll', 'dxilconv.dll'];
// Model a game session that ends after 30 minutes.
const sessionMs = 30 * 60 * 1000;
const polls = 120 + (sessionMs - 30000) / 2000;
function run(game, appearsAt, platform = 'windows', hasApi = true) {
  const queue = [];
  let elapsed = 0;
  const calls = [0, 0], references = [0, 0];
  vm.runInNewContext(script, {
    CONFIG: {game},
    Process: {
      platform, pointerSize: 8,
      getModuleByName(name) {
        assert.equal(name, 'kernel32.dll');
        return {findExportByName(api) {
          assert.equal(api, 'GetModuleHandleExW');
          return hasApi ? api : null;
        }};
      }
    },
    Memory: {allocUtf16String: name => name, alloc: size => ({size})},
    NativeFunction: function (api, ret, args) {
      assert.equal(api, 'GetModuleHandleExW');
      assert.equal(ret, 'int');
      assert.deepEqual([...args], ['uint', 'pointer', 'pointer']);
      return (flags, name, ptr) => {
        assert.equal(flags, 0);
        const index = modules.indexOf(name);
        assert.notEqual(index, -1);
        assert.equal(ptr.size, 8);
        if (++calls[index] < appearsAt[index]) return 0;
        references[index]++;
        return 1;
      };
    },
    setTimeout(fn, ms) {
      assert.equal(ms, elapsed < 30000 ? 250 : 2000);
      assert.equal(queue.length, 0);
      assert.ok(references.includes(0), 'stop when both modules are retained');
      if (elapsed + ms <= sessionMs) queue.push(() => { elapsed += ms; fn(); });
    }
  });
  assert.deepEqual(calls, [0, 0], 'do not block startup');
  let ticks = 0;
  while (queue.length) {
    assert.ok(++ticks <= polls, 'at most one outstanding timer');
    queue.shift()();
  }
  return [calls, references, ticks];
}
const inactive = [[0, 0], [0, 0], 0];
for (const game of ['kiminozs', 'kiminoaz']) {
  for (const layer of [1, 19, 120, 121, 302, polls, Infinity]) {
    for (const converter of [1, 25, 120, 121, 887, polls, Infinity]) {
      const times = [layer, converter];
      const calls = times.map(t => Math.min(t, polls));
      assert.deepEqual(run(game, times), [calls, times.map(t => Number(t <= polls)), Math.max(...calls)]);
    }
  }
  assert.deepEqual(run(game, [1, 1], 'windows', false), inactive);
  assert.deepEqual(run(game, [1, 1], 'linux'), inactive);
}
assert.deepEqual(run('tda00', [1, 1]), inactive);
console.log('KimiNozo exit checks passed');
