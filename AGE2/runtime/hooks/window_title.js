function installChineseWindowTitle(name, tableRva) {
  const row = p(tableRva);
  if (row.readPointer().readUtf8String() !== 'appdispname') return;
  const japanese = row.add(Process.pointerSize).readPointer();
  // The first pointer is the key. Effective locale 9 originally aliases JP.
  const chinese = row.add((1 + 9) * Process.pointerSize);
  if (!chinese.readPointer().equals(japanese)) return;
  const title = Memory.allocUtf8String(name);
  keep.push(title);
  chinese.writePointer(title);
}
