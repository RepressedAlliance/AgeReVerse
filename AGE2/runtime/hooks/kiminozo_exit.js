// During CRT exit, eg joins its render thread while holding the exit-table lock.
// Unloading the last RTSS Vulkan layer reference there needs the same lock.
// Keep a single reference for the game's lifetime. Never load a missing DLL.
(function keepKimiOverlay() {
  if (Process.platform !== 'windows' || !['kiminozs', 'kiminoaz'].includes(CONFIG.game)) return;

  const kernel = Process.getModuleByName('kernel32.dll');
  const address = kernel.findExportByName('GetModuleHandleExW');
  if (!address) return;
  const acquire = new NativeFunction(address, 'int', ['uint', 'pointer', 'pointer']);
  const name = Memory.allocUtf16String('RTSSVkLayer64.dll');
  const result = Memory.alloc(Process.pointerSize);

  // The Vulkan instance is created after the startup script. Check only during
  // startup, without blocking boot, and stop immediately on the first success.
  let remaining = 120;
  function check() {
    if (!acquire(0, name, result) && --remaining > 0) setTimeout(check, 250);
  }
  setTimeout(check, 250);
})();
