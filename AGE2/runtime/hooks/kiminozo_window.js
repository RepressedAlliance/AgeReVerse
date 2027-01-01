// Keep the real SW_RESTORE after the non-client area has been restored.
// Otherwise the engine sizes the click targets using a borderless outer rect.
(function restoreKimiWindow() {
  if (Process.platform !== 'windows' || Process.arch !== 'x64') return;
  const stamps = {kiminozs: 0x681ace1c, kiminoaz: 0x67ea6410};
  const stamp = stamps[CONFIG.game];
  if (!stamp) return;

  let retries = 120;
  function install() {
    try {
      if (Process.getModuleByName('ntdll.dll').findExportByName('wine_get_version')) return;
      const engine = Process.findModuleByName('erc_nospfx.dll');
      if (!engine) {
        if (--retries > 0) setTimeout(install, 250);
        return;
      }
      if (engine.size !== 0x1297000) return;
      const pe = engine.base.add(engine.base.add(0x3c).readU32());
      if (pe.readU32() !== 0x4550 || pe.add(8).readU32() !== stamp) return;
      const first = engine.base.add(0xbf442);
      const last = engine.base.add(0xbf497);
      if (first.sub(6).readU16() !== 0x15ff || last.sub(6).readU16() !== 0x15ff) return;

      const user = Process.getModuleByName('user32.dll');
      const show = user.getExportByName('ShowWindow');
      const style = new NativeFunction(user.getExportByName('GetWindowLongW'), 'uint', ['pointer', 'int']);
      Interceptor.attach(show, {
        onEnter(args) {
          if (args[1].toInt32() !== 9 || !this.returnAddress.equals(first)) return;
          // Visible, maximized top-level window, no caption, not minimized.
          if ((style(args[0], -16) & 0x71c00000) === 0x11000000) args[1] = ptr(8); // SW_SHOWNA
        }
      });
    } catch (_) {
      // Optional Windows compatibility fix. Do not interrupt language setup.
    }
  }
  install();
})();
