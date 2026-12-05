const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const [runtimePath, routesPath, game] = process.argv.slice(2);
const runtime = fs.readFileSync(runtimePath, 'utf8').replace(/\r\n/g, '\n');
const routes = JSON.parse(fs.readFileSync(routesPath, 'utf8'))[game];
const start = runtime.indexOf('const chineseGalleryImages=');
if (!routes) {
  assert.equal(start, -1);
  process.exit(0);
}

const hooks = new Map();
let language = 0;
class Pointer {
  constructor(data = new Map(), offset = 0) { this.data = data; this.offset = offset; }
  add(count) { return new Pointer(this.data, this.offset + count); }
  isNull() { return false; }
  readPointer() { return this.data.get(this.offset); }
  writePointer(value) { this.data.set(this.offset, value); }
  readU16() { return this.data.get(this.offset); }
  writeU16(value) { this.data.set(this.offset, value); }
  readUtf16String(length) { return this.data.get(this.offset).slice(0, length); }
}
function stringPointer(value) {
  const buffer = new Pointer();
  buffer.data.set(0, value);
  return buffer;
}
function pathArgument(value) {
  const name = new Pointer();
  name.writeU16(value.length * 2);
  name.add(8).writePointer(stringPointer(value));
  const argument = new Pointer();
  argument.add(16).writePointer(name);
  return argument;
}
function readPath(argument) {
  const name = argument.add(16).readPointer();
  return name.add(8).readPointer().readUtf16String(name.readU16() / 2);
}
const end = runtime.indexOf('\n}\n', runtime.indexOf('const nt=Process.getModuleByName', start)) + 3;
assert.ok(start >= 0 && end > start);
vm.runInNewContext(runtime.slice(start, end), {
  language: () => language,
  Process: {getModuleByName: name => {
    assert.equal(name, 'ntdll.dll');
    return {getExportByName: symbol => symbol};
  }},
  Interceptor: {attach: (name, handler) => hooks.set(name, handler)},
  Memory: {
    allocUtf16String: stringPointer,
    alloc: () => new Pointer(),
    copy: (dest, src, bytes) => {
      assert.equal(bytes, 48);
      for (const [offset, value] of src.data) dest.data.set(offset, value);
    },
  },
});
assert.deepEqual([...hooks.keys()],
  ['NtCreateFile', 'NtOpenFile', 'NtQueryAttributesFile', 'NtQueryFullAttributesFile']);

function check(path, replacement, lang) {
  language = lang;
  for (const [name, handler] of hooks) {
    const index = name.startsWith('NtQuery') ? 0 : 2;
    const args = [];
    const original = pathArgument(path);
    args[index] = original;
    handler.onEnter.call({}, args);
    assert.equal(readPath(args[index]), replacement, name);
    assert.equal(readPath(original), path, name);
  }
}
const prefix = 'C:\\fixture\\data\\root\\';
const windows = path => path.replaceAll('/', '\\');
for (const [original, target] of routes) {
  for (const lang of [0, 2, 9, 0, 9]) {
    const expected = lang === 9 ? target : original;
    check(original, expected, lang);
    check(prefix + windows(original), prefix + windows(expected), lang);
  }
}
const other = 'C:\\fixture\\other\\root\\' + windows(routes[0][0]);
check(other, other, 9);
const movie = prefix + windows(routes[0][0]).replace(/\.webp$/, '.ogv');
check(movie, movie, 9);
const font = prefix + 'assets\\data\\gui\\font\\font_ck.cfg';
check(font, font, 0);
check(font, font.replace('font_ck.cfg', 'Font_cn.cfg'), 9);
console.log(game + ': replay paths and language isolation verified');
