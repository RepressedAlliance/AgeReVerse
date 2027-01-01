// Simulate only the module headers, call sites and window styles used by this fix.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const script = fs.readFileSync(path.join(__dirname, '../../runtime/hooks/kiminozo_window.js'), 'utf8');

function run(game, stamp, options = {}) {
  let callback, style, attempts = 0;
  const queue = [];
  function ptr(value) {
    return {
      value,
      add: delta => ptr(value + delta),
      sub: delta => ptr(value - delta),
      readU16: () => (value === options.changed ? 0 : 0x15ff),
      readU32: () => ({60: 128, 128: 0x4550, 136: stamp})[value],
      equals: other => other.value === value,
      toInt32: () => value
    };
  }
  vm.runInNewContext(script, {
    CONFIG: {game}, ptr,
    Process: {
      platform: options.platform || 'windows', arch: options.arch || 'x64',
      getModuleByName(name) {
        if (name === 'ntdll.dll') return {findExportByName: api => api === 'wine_get_version' && options.wine};
        if (name === 'user32.dll') return {getExportByName(api) {
          if (options.missing === api) throw new Error('unavailable');
          return api;
        }};
      },
      findModuleByName(name) {
        if (name !== 'erc_nospfx.dll' || ++attempts <= (options.delay || 0)) return null;
        return {size: options.size || 0x1297000, base: ptr(0)};
      }
    },
    NativeFunction: function (api, ret, args) {
      assert.equal(api, 'GetWindowLongW');
      assert.equal(ret, 'uint');
      assert.deepEqual([...args], ['pointer', 'int']);
      return (window, index) => {
        assert.equal(index, -16);
        assert.equal(window, 'game');
        return style;
      };
    },
    Interceptor: {attach(api, hooks) {
      if (api === 'ShowWindow') callback = hooks.onEnter;
    }},
    setTimeout(fn, ms) {
      assert.equal(ms, 250);
      queue.push(fn);
    }
  });
  while (queue.length) {
    assert.ok(attempts < 120);
    queue.shift()();
  }
  if (!callback) return null;
  return (value, rva = 0xbf442, command = 9) => {
    style = value;
    const args = ['game', ptr(command)];
    callback.call({returnAddress: ptr(rva)}, args);
    return args[1].value;
  };
}
for (const [game, stamp] of [['kiminozs', 0x681ace1c], ['kiminoaz', 0x67ea6410]]) {
  for (const delay of [0, 19, 119]) {
    const show = run(game, stamp, {delay});
    assert.equal(show(0x170b0000), 8);
    assert.equal(show(0x170b0000, 0xbf497), 9); // final restore
    assert.equal(show(0x170b0000, 0xbf554), 9);
    assert.equal(show(0x170b0000, 0xbf442, 3), 3);
    for (const style of [0, 0x070b0000, 0x160b0000, 0x17cf0000, 0x370b0000, 0x570b0000])
      assert.equal(show(style), 9);
  }
  for (const config of [{wine: true}, {arch: 'ia32'}, {platform: 'linux'}, {delay: 120},
      {changed: 0xbf43c}, {changed: 0xbf491}, {missing: 'ShowWindow'}, {missing: 'GetWindowLongW'},
      {size: 0x1298000}]) assert.equal(run(game, stamp, config), null);
  assert.equal(run(game, stamp + 1), null);
}
assert.equal(run('tda00', 0x681ace1c), null);
console.log('KimiNozo window restore checks passed');
