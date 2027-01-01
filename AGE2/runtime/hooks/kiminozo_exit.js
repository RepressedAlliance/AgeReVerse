// During CRT exit, the engine joins its render thread while holding the exit-table lock.
// Releasing the last reference to either DLL there can require the same lock.
// Retain each loaded module once until exit. Never load a missing DLL.
(function keepKimiRenderModules() {
  if (Process.platform !== 'windows' || !['kiminozs', 'kiminoaz'].includes(CONFIG.game)) return;

  const kernel = Process.getModuleByName('kernel32.dll');
  const address = kernel.findExportByName('GetModuleHandleExW');
  if (!address) return;
  const acquire = new NativeFunction(address, 'int', ['uint', 'pointer', 'pointer']);
  let pending = ['RTSSVkLayer64.dll', 'dxilconv.dll'].map(name => Memory.allocUtf16String(name));
  const result = Memory.alloc(Process.pointerSize);

  // Both modules can load after the startup script, independently of each other.
  let remaining = 120;
  function check() {
    pending = pending.filter(name => !acquire(0, name, result));
    if (pending.length && --remaining > 0) setTimeout(check, 250);
  }
  setTimeout(check, 250);
})();
