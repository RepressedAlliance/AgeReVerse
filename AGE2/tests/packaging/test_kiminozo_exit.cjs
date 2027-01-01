// Exercise the production startup fragment with an in-memory Windows API stub.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const script = fs.readFileSync(path.join(__dirname, '../../runtime/hooks/kiminozo_exit.js'), 'utf8');

function run(game, appearsAt, platform = 'windows', hasApi = true) {
  const queue = [];
  let calls = 0, references = 0;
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
        assert.equal(name, 'RTSSVkLayer64.dll');
        assert.equal(ptr.size, 8);
        if (++calls < appearsAt) return 0;
        references++;
        return 1;
      };
    },
    setTimeout(fn, ms) {
      assert.equal(ms, 250);
      assert.equal(queue.length, 0);
      queue.push(fn);
    }
  });
  assert.equal(calls, 0, 'must not wait for Vulkan during script initialization');
  while (queue.length) {
    assert.ok(calls < 120, 'must stop on machines without the overlay');
    queue.shift()();
  }
  return [calls, references];
}
for (const game of ['kiminozs', 'kiminoaz']) {
  for (const attempt of [1, 19, 120]) assert.deepEqual(run(game, attempt), [attempt, 1]);
  assert.deepEqual(run(game, Infinity), [120, 0]);
  assert.deepEqual(run(game, 1, 'windows', false), [0, 0]);
  assert.deepEqual(run(game, 1, 'linux'), [0, 0]);
}
assert.deepEqual(run('tda00', 1), [0, 0]);
console.log('KimiNozo exit checks passed');
