function installChineseWindowTitle(name, tableRva, localeCount) {
  const row = p(tableRva);
  if (row.readPointer().readUtf8String() !== 'appdispname') return;
  const slots = Array.from({length: localeCount}, (_, i) => row.add((i + 1) * Process.pointerSize));
  const japanese = slots[0].readPointer();
  const english = slots[2].readPointer();
  // In the supported tables all locales except English alias the Japanese title.
  if (japanese.isNull() || english.isNull() || english.equals(japanese)) return;
  if (slots.some((slot, i) => !slot.readPointer().equals(i === 2 ? english : japanese))) return;
  const title = Memory.allocUtf8String(name);
  keep.push(title);
  for (const slot of slots) slot.writePointer(title);
}
