# Photon 光子之花/光子旋律 runtime

This is a fail-closed 32-bit Windows proxy/runtime for the exact reviewed Steam builds. It forwards the original `Ages3ResT` plugin surface to a hash-locked private DLL, installs a local PhotonR2 font route, rewrites the host's single `CreateFontIndirectW` import, and optionally starts the exact-image runtime.

`DllMain` performs no file, registry, font, hook, thread, or loader work. Initialization begins on the first official plugin export call. The runtime verifies the host executable, private DLL, font, generated tables, and game-specific configuration; optional image initialization is shut down on a contract failure.

## Image language across launches

Beginning with BETA 0.2.2, PF and PM store the last confirmed in-game image
selection in separate per-user values at `HKCU\Software\AgeReVerse\Photon`.
An absent or invalid value retains the patch's existing Chinese default.
Each runtime restores the preference before the first image selection.
PF also includes the cold-start retry from PR #77, which waits for a trusted
CRef identity and a stable selector when the initial read is unavailable.
The retry alone does not persist a selection.

Japanese startup and chapter images are decoded from the supported Steam
installation using exact resource identities and source digests. The patch
contains no copies of those original images. Ordinary save loads keep the
current image selection on the authenticated image route. Text follows its
own route, and already-drawn cockpit surfaces refresh on scene reload.

The steps that rebuild the exact BETA 0.2.2 runtime DLLs from the published
0.2.0/0.2.1 packages are in
[releases/photon-beta-0.2.2](releases/photon-beta-0.2.2/README.md).

## Build

Install Zig 0.16.0, then build 光子之花 and 光子旋律 separately:

```powershell
python rUGP/runtime/build.py --game pf --zig "X:\zig\zig.exe" `
  --output "X:\build\pf\Ages3ResT.dll" `
  --authorize-pinned-build --verify-release-code

python rUGP/runtime/build.py --game pm --zig "X:\zig\zig.exe" `
  --output "X:\build\pm\Ages3ResT.dll" `
  --authorize-pinned-build --verify-release-code
```

Without `--authorize-pinned-build`, the binary is intentionally unable to install production routes. Authorization only enables checked-in identities; it does not make an arbitrary game version compatible.

For the reviewed 光子旋律 U+73E5 font candidate only, add `--pm-font-candidate`
alongside `--authorize-pinned-build` and, for the Latin-name review,
`--speaker-color-candidate`. This pins the isolated build to font hash
`3D1CDF9B8C3CA71D09ECBF5A380FA7F6E9D2F2EE4BB020805711B42FA4322F3B`.
It is PM-only, cannot be combined with `--verify-release-code`, and does not
modify sealed headers or default release identities. See the
[font repair contract](../docs/postmortems/pm-er-20260909.md).

The builder compiles twice and normalizes only non-runtime PE/PDB provenance:
the PE file-header timestamp, every debug-directory timestamp, and the single
CodeView `RSDS` GUID. The CodeView signature, PDB age/path, executable code, and
runtime data are preserved. Normalization is idempotent and the release does not
ship a matching PDB.

The reviewed historical-to-normalized Beta0.1 identities are:

- 光子之花 historical raw: `E886F746F937B53C712AB931BFB36889FEC5ADE7B426893EFE1E1EF44415C8DD`
  -> normalized: `01399562654A81C0458E269B143A9AB39B5F6892DE5B295DD0854B8A116AB1FA`
- 光子旋律 historical raw: `84C20D878CD440950D55585A5B6D9575138CD043F157DC46D7A19F548AAE2C40`
  -> normalized: `73F5EC68A374042096CB4C900210F22537E5706E49B7EA9A8F249C583039E2CD`

Applying the normalization to either historical raw DLL produces its listed
historical normalized identity. The currently approved reproducible outputs are
光子之花 `9CCD76162F20316AF3E6BFA4FE6CC2F3590596D7A7D6AB78B0E8F2CC22909B8E`
and 光子旋律 `F4AF72BA6DFC87D8B3478F63135A44A281C8DCA464070B9C69ED4402620DE666`.
光子旋律 includes the tutorial-timer and selector repair plus the CRip008 direct
image hooks, matching nine-hook production admission, and the exact-host RUO
base repair. Both games include sealed image-table snapshots. The
packaging assembler accepts only its named hash-locked identities and records
which one it copied. This does not turn the runtime builder into a complete
source-to-player-release pipeline; packaging still requires the other sealed
and approved authorities described in `../packaging/README.md`.

Build options describe source configurations, not a live player installation.
The image catalog includes fixed manifests for default and explicit
`--speaker-color-candidate` profiles. Later player assembly and font rebinding
can produce other package-specific identities. Use the selected package's
manifest, not a dated local-install hash, to identify a player runtime.
See [configuration snapshots](../evidence/photon/images/static-review-20260909/README.md)
and [packaging scope](../packaging/README.md).

Generated headers are [sealed reviewed configuration](generated/README.md),
not publicly regenerable source. Updating their identities requires repeating
the executable/runtime audit, not merely editing a hash until the build passes.

Each build also writes a `*.build.json` manifest (or the path supplied with
`--manifest`). Schema `photon-runtime-build-v2` records the Zig version and
executable hash, target, flags, defines, link libraries, a portable command
description, all command-line `.c`/`.S` inputs, the 光子旋律 source-level `.c`
dependency, the module `.def`, the complete local header root, and every
authorization-adjusted generated header. Manifest paths are repository-relative
or explicit placeholders; temporary directories and the caller's Zig path are
never embedded. Generated-header hashes therefore describe the exact staged
bytes seen by the compiler, after `--authorize-pinned-build` is applied.
The manifest marks this repository-controlled input closure with
`sources_complete: true`; it does not claim to snapshot Zig's own internal
toolchain files. DLL and manifest paths must be different, and the builder
refuses to overwrite either existing artifact. Each file is fsynced under a
same-directory temporary name and atomically published only after its bytes are
complete; the DLL is then read back and compared with the twice-compiled,
normalized candidate before its manifest can be written. Use a new staging
directory for every build and promote only the reviewed hashes.
