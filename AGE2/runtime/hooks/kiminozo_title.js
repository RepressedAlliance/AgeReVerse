// EE and community EER share the same executable and display-name table.
// Keep the engine's own version suffix and leave the Steam library entry alone.
(function localizeKimiTitle() {
  if (Process.platform !== 'windows' || Process.arch !== 'x64') return;
  const edition = CONFIG.game;
  if (edition !== 'kiminozs' && edition !== 'kiminoaz') return;
  const extra = edition === 'kiminoaz';
  const row = extra ? 0x9eb250 : 0x9ee250;
  try {
    const original = p(row).add(Process.pointerSize).readPointer().readUtf8String();
    const expected = '君が望む永遠 ～Enhanced Edition～' + (extra ? ' another episode collection+' : '');
    if (original !== expected) return;
    // Preserve the Japanese edition's English wording, casing, spaces and punctuation.
    installChineseWindowTitle(original.replace(/^君が望む永遠/, '你所期望的永远'), row, 12);
  } catch (_) {
    // An unsupported title table must not prevent the game from starting.
  }
})();
