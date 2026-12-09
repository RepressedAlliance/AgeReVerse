# Photon packaging

剧情视频的接入设计见[视频整合规划](video-integration-plan.md)。该规划覆盖再诞双段、
PM 两版回顾标题及 PF 倒计时，说明如何与其他改动合并。光子旋律 BETA 0.2.0 已汉化
《时空的欠片》回顾影片和《再诞》片尾动画中的说明；各版实际收录范围以发布说明为准。

## Current player releases: BETA 0.2.1

Both games have separate BETA 0.2.1 packages; see each release page and the [player guide](../../docs/player/README.md) for what changed. Installing over an intact earlier version removes retired files that match the old patch. The installers create no backups: their remove option deletes only matching patch files, after which Steam file verification restores the original game files. See the [BETA 0.2.1 rebuild procedure](../runtime/releases/photon-beta-0.1.3/README.md#beta-021-说话人颜色) for the source and packaging inputs.

## BETA 0.1.2 release history

BETA 0.1.2 incorporated 24 光子之花 and 23 光子旋律 proofreading entries while retaining the BETA 0.1.1 images, fonts and runtime. See the [change scope, credits and known limitations](../../docs/project/photon-beta012-proofreading.md). Its installers created no backups and included no uninstaller.

## BETA 0.1.1 release history

The public player packages use uppercase **BETA** as ordinary releases.
光子之花 **BETA 0.1.1**, internal build `2026.09.14-r4`, preserves the accepted R2
and [backlog button correction](../docs/postmortems/backlog-return-action-20260910.md),
and adds 11 missing glyphs to the font with a matching DLL digest update.
See the [font coverage correction and build command](../docs/postmortems/pf-font-coverage-20260914.md).
光子之花 and 光子旋律 remain separate ZIPs, each containing one executable and a short
player guide. 光子旋律 **BETA 0.1.1**, internal build `2026.09.11-r4`, additionally
replaces seven CRsa records to render 297 affected text entries in the ordinary
font. All other r3 game payloads are unchanged; the old public 光子旋律 r3 archive
identities are admitted for direct upgrades. See the
[special-text correction](../docs/postmortems/pm-special-text-20260911.md).
`build_photon_player.py` rejects translated or rebound backlog action arguments.

## Player installer and delivery assembly

`rebuild_photon_resources.py` prepares a new package directory from one sealed
baseline package and one completed resource integration manifest. It preserves
the baseline archive deltas and other files, then replaces only manifest-listed
`PhotonR2Assets/` assets and the existing game DLL/RUO. Replaced payload identities
remain in `accepted_bases`, so the preceding package remains an admitted upgrade
base. Extra files in either input directory are never imported.
Retained payloads are read and checked against the sealed baseline. When a file
is fully replaced, its old hash comes from the sealed manifest and the archived
payload itself can stay offline.

The private input JSON uses schema `photon-resource-package-rebuild/v1`:

```json
{
  "schema": "photon-resource-package-rebuild/v1",
  "game": "pm",
  "version": "explicit version",
  "package_id": "explicit package identity",
  "build_id": "explicit build identity",
  "baseline": {
    "root": "sealed-baseline",
    "manifest": {"path": "package_manifest.20260910.json", "bytes": 123, "sha256": "actual SHA-256"},
    "seal": {"path": "package_seal.20260910.json", "bytes": 123, "sha256": "actual SHA-256"}
  },
  "resources": {
    "root": "verified-resource-bundle",
    "manifest": {"path": "resource-manifest.json", "bytes": 123, "sha256": "actual SHA-256"}
  }
}
```

Roots are relative to the private input JSON, or explicit absolute local paths.
Each document descriptor must contain its actual byte count and SHA-256. The
resource document must use the successful `isolated_resource_test_bundle`
protocol. This prepares bytes already selected and verified by the resource
workflow; it grants no additional resource or game acceptance.

```powershell
python -m rUGP.packaging.rebuild_photon_resources --manifest private-input.json --output new-package --receipt receipts/new-package.json
python -m unittest rUGP.tests.packaging.test_rebuild_photon_resources
```

Output and receipt paths must be new, separate from the inputs; the receipt must
stay outside the public package. The public manifest contains no workstation
paths. The package uses the current repository `Install-PhotonCN.ps1` and the
installer's existing manifest/seal filenames and status protocol, with explicit
`game_acceptance: AWAITING_USER_GAME_ACCEPTANCE`. This status does not claim game
QA. The preparer builds no executable and performs no installation. Its tests use
synthetic archives, DLL/RUO/asset bytes and the installer's `VerifyPackage` action.
Implementing or testing this preparer does not itself create a current player
release; preparing an actual package belongs to the subsequent release phase.

`build_photon_player.py` consumes a separately assembled and verified 光子之花/光子旋律
snapshot, builds the union of changes needed by stock and known previous bases,
and verifies the complete virtual result from every admitted base. It emits one
game per directory. It does not select, translate, or approve input artwork.

`windows/PhotonInstaller.cs` embeds one such directory as `payload.zip` in a
Windows executable. The player selects the detected game directory and clicks
Install. Windows PowerShell and .NET are used internally; Python and a separate
verification step are not required on the player's computer.

`windows/Install-PhotonCN.ps1` writes the changed ranges and package files directly,
without backups, rollback sessions or an uninstall button, as requested by the
maintainer. An interrupted or failed write requires Steam reinstallation; the
error message makes this explicit. Both Steam language fields are parsed
automatically, and unknown game versions or corrupt payloads are rejected before
game writes. Reinstalling the same completed version does not write again.
Unreferenced existing files are left alone; they cannot bypass the runtime's
sealed image identities. The installer does not clean historical developer data.

Normal GUI runs extract into a fresh process-owned temporary directory and
remove only the files they created when the window closes. They create no
persistent extraction cache or backup tree. Force-killing the process can leave
that temporary directory behind. The private `--inspect` / `--extract` verification
options intentionally retain their extraction for inspection. Steam directory
junctions are resolved before presenting the physical game path.

Runtime builds now reject image lookup tables with unordered or duplicate keys.
When supplying delivery-specific generated headers, replay
`tests/runtime/exact_rgba_table_replay.c` against that exact include root and its
package sidecars. Passing the repository tables alone does not validate newly
generated delivery tables. See the [image-index regression](../docs/postmortems/player-image-index-20260910.md).

Run synthetic transaction checks on Windows with a new output directory:

```powershell
python -m rUGP.packaging.verify_player_installer --output "X:\verification\player-installer"
```

The final combination still requires game-level QA. Installer verification and
historical scene acceptance are not a claim that every scene in a new build has
been played. See the [component limits and unresolved items](../docs/limitations.md).

## Historical Beta0.1 builder

`build_photon_cn_beta01.py` produces separate 光子之花 and 光子旋律 full-patch ZIPs from explicitly supplied, hash-locked roots. It never discovers an installed game through a developer-specific path.

Required inputs are a sealed clean archive root, sealed runtime inputs, stock fixed-file root, and independently approved final 光子之花/光子旋律 roots. The builder verifies exact archive/fixed-file identities, creates block deltas, binds every member in a manifest, rejects absolute paths, fixes ZIP timestamps, and refuses unexpected content.

One fixed file has a deliberately narrow named-identity policy. For
`Ages3ResT.dll` only, the approved final root may contain a listed historical
Beta0.1 DLL or a reviewed normalized DLL produced by `../runtime/build.py`:

- PF: historical `E886F746F937B53C712AB931BFB36889FEC5ADE7B426893EFE1E1EF44415C8DD`
  or normalized `01399562654A81C0458E269B143A9AB39B5F6892DE5B295DD0854B8A116AB1FA`
- PM: historical `84C20D878CD440950D55585A5B6D9575138CD043F157DC46D7A19F548AAE2C40`
  or historical normalized `73F5EC68A374042096CB4C900210F22537E5706E49B7EA9A8F249C583039E2CD`
  or tutorial-timer fix normalized `D92DBE093421A2E898A6E6915EC2C527F945C2FF1DD1B95C151AE55BB58941F7`

The package manifest records the selected named identity together with the
actual byte count and SHA-256. Unknown DLLs still fail closed. Every other
archive, executable, DLL, font, sidecar, and fixed file retains its existing
single exact identity check.

```powershell
python rUGP/packaging/build_photon_cn_beta01.py `
  --clean-root "X:\authority\clean" `
  --sealed-runtime-root "X:\authority\runtime" `
  --stock-fixed-root "X:\authority\stock" `
  --final-pf-root "X:\approved\pf" `
  --final-pm-root "X:\approved\pm" `
  --source-date-epoch 1788220800 `
  --output "X:\release"
```

The checked-in PowerShell installer is a template consumed by the builder. This
script is a deterministic assembler for already prepared authorities, not a
complete text/image/font/runtime authoring or source-to-release workflow. A
package is not authorized for players merely because the script completed: both
generated archives require a second clean-root rebuild, manifest audit,
installation of the downloaded ZIP, and full game QA.

The epoch is mandatory (the environment variable `SOURCE_DATE_EPOCH` is an
equivalent input), and the same value must be reused for the independent
rebuild. Package manifests also record the Python implementation/version,
NumPy, and compile/runtime zlib versions. “Deterministic” here therefore means
the same sealed authorities, epoch, pinned dependencies, and recorded build
environment; it is not an unsupported promise that arbitrary Python/zlib
installations produce byte-identical DEFLATE streams.

## Steam locale preflight

[`steam_locale_preflight.py`](steam_locale_preflight.py) is the public,
read-only gate for the two Photon routes this project has actually observed:
光子之花 (`pf`) and 光子旋律 (`pm`) must both be on Steam's
`english` route because the patch targets authenticated translation endpoints.
It validates the exact app ID plus both `UserConfig.language` and
`MountedConfig.language`, rejects malformed/duplicate KeyValues, and keeps an
in-memory file identity/hash seal that an installer must revalidate immediately
before its first write.

```powershell
python -m rUGP.packaging.steam_locale_preflight check `
  --game pf `
  --game-root "X:\Library\steamapps\common\Muv-Luv photonflowers" `
  --report ".\pf-locale-preflight.json"
```

The JSON report is path-redacted, atomic and create-only. A passing report is
not transferable write authorization: the same in-memory observation must pass
`revalidate_locale_observation()` at apply time. The tool never edits Steam
configuration. Muv-Luv and Muv-Luv Alternative deliberately fail closed because
their distinct routing policies have not been promoted into this component.

The current player installer performs the language checks internally; players
do not install Python or run this CLI. The read-only Python interface is for
development and reuse. It does not retrofit previously published archives.
The current installer's no-backup policy and failure handling are described above.
