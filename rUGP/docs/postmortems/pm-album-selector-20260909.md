# 光子旋律 Extra → Album terminates on a remembered CInt address

The affected build from commit `6c0b790` reported exception `0xC0000602`
at `Ages3ResT.dll+0xCEB0`. Its DLL SHA-256 was
`2259884FF2CC52C3A94D917BCC5508D5951340FF8461612D89C270CE3FFC525E`. Disassembly identifies the return from
`RaiseFailFastException` in the 光子旋律 selector's `relevant_setter_failure`, with
termination code `0xE0005841`.

The captured failure preserves a remembered CInt address and owner matching the current
call, previous value 1, requested value 0, and a metadata type of `0x16000001`.
The selector authenticates type `0x16000000`. The transition had drained and
entered the failure branch with `known_anomaly` set; the original store was
already called. The captured stack also contains the four known Options-action
parent RVAs. These observations do not establish whether the object was reused
or its metadata changed in place. A remembered address alone is insufficient to
continue treating this call as an authenticated image-language change.

The fix keeps the existing lease drain, then revokes the remembered object/owner,
purges surface bindings, advances the language generation, and sets language to
UNKNOWN before forwarding an unrecognized relevant setter call. This call does
not authorize any localized write. An exact later language action or existing
Translation-only payload witness must establish language again. A failed drain,
an owned lease, or an authenticated setter that fails to store its value retains
the failure behavior.

[`pm_selector_lifecycle.c`](../../tests/runtime/pm_selector_lifecycle.c) replays
the observed field shape using synthetic objects and a supplied stack fingerprint.
The old implementation fails at the drift call; the new implementation passes
that call, UNKNOWN/Japanese write rejection, exact rebinding and language changes,
failed-store rejection, and owned-lease rejection. The fixture is included in
[`verify_pm_production`](../../tools/images/verify_pm_production.py). It runs the
actual selector dispatcher but does not execute a real game action or prove that
all album images are translated. The repaired selector resolved the observed album-entry crash; this does
not establish that every album image is translated.

## Follow-up on album images still using the original art

The November reproduction found two integers on the same VM setter path. The
archive object at `CInt@568804` held the selected image language, Translation.
On entering the album, the old selector associated its state with a different
integer that used the same command and object layout. A subsequent store to the
menu integer revoked that association. The game still selected Translation,
but the selector had returned to UNKNOWN and declined the shared images.

The selector now authenticates the language object's archive key, extent, and
linked owner before using a native write. A profile can restore its settings
before the setter hook sees a write. On first use of a language-dependent
route, the selector can recover the value from a unique live instance of the
same archive object. Cached Cr6Ti objects are checked against their complete
payload identity again before a surface can use them in the new generation.

Run [`verify_pm_production`](../../tools/images/verify_pm_production.py) for
the cold Translation and Japanese cases, the menu flag, and ambiguous owner
rejection. For in-game verification, open the album straight from the title,
then load an Adoration save and return to the album. Check the hanging scroll,
the two Resurrection thumbnails, and an ordinary image such as the notebook.
The Adoration story scene uses its own physical hanging-scroll resource. A
diagnostic build can report the exact commits and pixel readbacks for those
routes and confirm that Japanese mode keeps the original shared images.

A separate 光子之花 festival case shows a translated thumbnail and
Japanese signs during the animated presentation. The thumbnail G2498 is Cr6Ti
210×123; background G2018 is CRip008 800×600, and a partial G2019 variant also
exists. All three have installed sidecars. A separate
[光子之花 padding/partial-frame fix](pf-festival-presentation-20260909.md) resolved those observed resources. File presence and gallery thumbnails alone did not
prove presentation coverage.
