# Player download, installation, rollback, and troubleshooting guide

[English overview](README.md) · [简体中文](../player/README.md) · [Research and localization](research-index.md) · [Report a bug](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=bug-report.yml)

Each current download row shows the Chinese community name or abbreviation first, followed by the full Steam title linked to its store page. See the [game-name and edition guide (Chinese)](../player/game-names.md) for aliases and compatibility. These are unofficial Simplified Chinese patches.

## Kiminozo Steam edition

The unified **1.0.0「再会」** installer supports EE, optional community EER 1.0, and installed AEC+ episodes.

The main Chinese text carries forward Muzhi's human LE translation. AI-assisted corrections to the legacy text were reviewed by Muzhi; the limited new/adjusted material went through the GPT-6 Sol / GPT-6 Astra workflow and Muzhi's human proofreading. See the [translation provenance](../../AGE2/games/kiminozo/README.md#翻译与制作).

| Game | Version | Download |
| --- | --- | --- |
| **君望／愿此刻永恒／你所期望的永远 + AEC+**<br><sub>[Kimi ga Nozomu Eien: Enhanced Edition](https://store.steampowered.com/app/1777440/)<br>[Kimi ga Nozomu Eien Enhanced Edition another episode collection+](https://store.steampowered.com/app/3112140/)</sub> | **1.0.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/kiminozo-1.0.0/KimiNozo-CN-1.0.0.zip) · [Release notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/kiminozo-1.0.0) |

1. Install/update the Steam game and any owned AEC+ DLC, then exit the game.
2. **Skip this step for ordinary EE.** Only players wanting the restored cut content need the optional community EER Patch from [Muv-Luv Verse](https://kiminozo.life/) ([upstream Steam EER 1.0 ZIP](https://files.kiminozo.life/Patches/Kiminozo_EER_Patch_EN_Steam_1.0.zip)). Follow its instructions and merge `obb` into the main game's `kiminozs` folder first.
3. Extract `KimiNozo-CN-1.0.0.zip` and run `KimiNozo-CN-1.0.0-Setup.exe`. If detection fails, select `kiminozs`, containing `kiminozs-win64vc14-release.exe`.
4. Choose “安装汉化”. The installer selects EE or the exact complete EER 1.0 and includes adjacent installed AEC+. Partial/unknown EER files are rejected before writes. Start through Steam and select Chinese in the in-game settings.

Supported input: Windows x64, Steam build 18634794 and matching AEC+. Executable and optional EER inputs are hash checked. LE, other EER editions and Proton are unsupported/unverified. New/adjusted text received human proofreading; this is not a claim of full-route runtime testing.

To restore, select English/Japanese, exit, preserve `data/user`, move aside each component's localized AppData `data/root` plus `FridaGadget.dll`, `FridaGadget.config`, `age2-cn.js`, and `COPYING-frida.txt`, then restore its own `.age2-cn/original.exe`. Returning from EER to ordinary EE additionally requires removing only the upstream-added three `obb/patch*.bin` files, following upstream instructions. Preserve official `pack*.bin` and existing backups. Steam Verify does not remove extra overlays or EER files.

Credits: **木之** — LE translation and proofreading; **压抑同盟** — revision, porting, localized images and coordination; **Muv-Luv Verse Team · Lemonov · TotSamiyMisha** — community EER Patch. Legacy translation reuse and community EER Chinese adaptation have the relevant permissions; no official IP authorization is implied. Complete dialogue tables and private correspondence are not published in Git.

## TDA00–03 and The Imperial Capital Burns (AGE2 BETA)

| Game / Steam title | Version | Download |
| --- | --- | --- |
| **TDA00**<br><sub>[\[TDA00\] Muv-Luv Unlimited: THE DAY AFTER - Episode 00 REMASTERED](https://store.steampowered.com/app/1407100/)</sub> | **BETA 0.3.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda00-BETA-0.3.0/TDA00-CN-BETA-0.3.0-Complete.zip) · [Release notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda00-BETA-0.3.0) |
| **TDA01**<br><sub>[\[TDA01\] Muv-Luv Unlimited: THE DAY AFTER - Episode 01 REMASTERED](https://store.steampowered.com/app/1407090/)</sub> | **BETA 0.4.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda01-BETA-0.4.0/TDA01-CN-BETA-0.4.0-Patch.zip) · [Release notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-BETA-0.4.0) |
| **TDA02**<br><sub>[\[TDA02\] Muv-Luv Unlimited: THE DAY AFTER - Episode 02 REMASTERED](https://store.steampowered.com/app/1342410/)</sub> | **BETA 0.3.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda02-BETA-0.3.0/TDA02-CN-BETA-0.3.0-Patch.zip) · [Release notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda02-BETA-0.3.0) |
| **TDA03**<br><sub>[\[TDA03\] Muv-Luv Unlimited: THE DAY AFTER - Episode 03 REMASTERED](https://store.steampowered.com/app/789830/)</sub> | **BETA 0.3.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda03-BETA-0.3.0/TDA03-CN-BETA-0.3.0-Patch.zip) · [Release notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda03-BETA-0.3.0) |
| **帝都燃烧篇**<br><sub>[The Imperial Capital Burns - Muv-Luv Alternative Total Eclipse](https://store.steampowered.com/app/2630300/)</sub> | **BETA 0.3.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/imperial-capital-burns-BETA-0.3.0/TM-CN-BETA-0.3.0-Patch.zip) · [Release notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/imperial-capital-burns-BETA-0.3.0) |

All five AGE2 downloads include installation instructions, `root`, `game`, and an installer; TDA00 also includes `.locale`. Either run the installer or, for a first installation, copy the five ready-made files inside `game` into the matching game directory after backing up its original EXE, and copy `root` into `%LOCALAPPDATA%\ancr\<game>\data` (tda00, tda01, tda02, tda03, or tm). Make sure no older patch is installed first; keep user saves. For TDA00, keep an existing `data\.locale`; if it is missing, copy the ZIP's top-level `.locale` into `data`, next to `root`, before the first launch. No generation tool is needed. Launch from Steam and select Chinese.

If any earlier version is installed, upgrade with the installer; it removes Chinese patch files left by older versions. Manual copying does not enforce the supported game version. To restore the original game, switch the language back to English or Japanese, exit, run the package installer and choose “卸载汉化” (uninstall). It restores the verified original EXE and keeps saves, settings and the language choice. If it reports a missing original-EXE backup, verify game files in Steam first, then uninstall. Steam verification only restores files in the game directory; it does not remove AppData overlays.

The older AGE2 ZIPs and instructions below are retained as historical records and do not describe the new installers above.

## Player downloads

### photonflowers* (PF) / photonmelodies♮ (PM)

The Simplified Chinese Windows / Steam patches are published as ordinary releases, in separate packages:

| Game | Version | Download |
| --- | --- | --- |
| **光子之花（PF）**<br><sub>[Muv-Luv photonflowers\*](https://store.steampowered.com/app/889700/)</sub> | **BETA 0.2.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pf-BETA-0.2.0/MuvLuv_PF_CN_Patch_BETA_0.2.0.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pf-BETA-0.2.0) |
| **光子旋律（PM）**<br><sub>[Muv-Luv photonmelodies♮](https://store.steampowered.com/app/889710/)</sub> | **BETA 0.2.0** | [Download Chinese patch](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pm-BETA-0.2.0/MuvLuv_PM_CN_Patch_BETA_0.2.0.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.0) |

Set the Steam game language to **English**, wait for downloads to finish, and close the game. Extract the ZIP, run its EXE, and click Install. No earlier patch or manual verification script is required.

**BETA 0.2.0** fills in Chinese text in story, gallery and scene images, and fixes language mismatches in story introductions and the auto-play button. 光子旋律 also localizes the explanatory text in the 时空的欠片 recap movie and the Resurrection ending animation. Thanks to **柚子コショウ** for proofreading and feedback. Stock Steam installations and intact BETA 0.1.2 installations can install directly; when upgrading, the installer removes retired files that match the old patch. See each release page for details, and the [BETA 0.1.2 change scope and credits](../project/photon-beta012-proofreading.md).

光子旋律 **BETA 0.1.1** fixed malformed display directives in 297 special-text entries, using the ordinary font to prevent Japanese leakage, duplicate text, and missing glyphs. Install directly over 光子旋律 BETA 0.1; no uninstall is needed. 光子之花 **BETA 0.1.1** adds 11 missing body/annotation glyphs, including those in 首席女伶 and 亟待收复. It also installs directly over 光子之花 BETA 0.1.

The installers create **no backups**. To restore the original game, exit it, run the patch installer, click “移除汉化文件” (remove patch files), then verify the game files in Steam. The installer removes only added files whose fingerprints match the patch release; personal saves are kept. If the game folder was modified or the installer reports a version mismatch, restore the original game this way before installing.

### Historical AGE2 packages

The following table and remaining installation/backup/rollback instructions apply to TDA00–03 and Imperial Capital Burns; use the separate procedure above for 光子之花 / 光子旋律.

These historical test packages were retained during migration. Font-license,
official-UI-fallback, input-version, and rollback remediation remains, so they
are **not currently recommended releases**. Do not use GitHub's source ZIP or
the 1,490-image Photon research bundle as a game patch.

| Game | Preserved version | Download |
| --- | --- | --- |
| THE DAY AFTER episode:00 | beta0.1 | [ZIP](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda00-beta0.1/MuvLuv_TDA00_CN_Patch_beta0.1.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda00-beta0.1) |
| THE DAY AFTER episode:01 | beta0.2.2 | [ZIP](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda01-beta0.2.2/MuvLuv_TDA01_CN_Patch_beta0.2.2.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-beta0.2.2) |
| THE DAY AFTER episode:02 | beta0.1 | [ZIP](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda02-beta0.1/MuvLuv_TDA02_CN_Patch_beta0.1.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda02-beta0.1) |
| THE DAY AFTER episode:03 | beta0.1.6 | [ZIP](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda03-beta0.1.6/MuvLuv_TDA03_CN_Patch_beta0.1.6_full_achievement_fix.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda03-beta0.1.6) |
| The Imperial Capital Burns | beta0.1 | [ZIP](https://github.com/RepressedAlliance/AgeReVerse/releases/download/imperial-capital-burns-beta0.1/MuvLuv_Imperial_Capital_Burns_CN_Patch_beta0.1.zip) · [release](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/imperial-capital-burns-beta0.1) |

## Before you install

The following AGE2 packages are historical prerelease/test patches. They install loose files into a per-user LocalAppData directory and do not rewrite Steam's original `pack.bin`, executable or saves. Photon source and the 1,490-image Photon Release are **not** player installers.

These beta packages predate the repository's current release gate. They do not consistently include an install manifest, input-version hash check, uninstall tool or bundled font-license notice. An `install.bat` completing successfully proves that files were copied; it does not prove that an updated or repacked game is compatible.

For new installations, use the current AGE2 packages at the top of this page; the following notes apply only to historical packages. Do not install the superseded `tda01-beta0.1`, `tda01-beta0.2`, `tda01-beta0.2.1`, or `tda03-beta0.1`: `tda01-beta0.2` introduced 603 invisible dialogue slots, while `tda03-beta0.1` carried TDA02's UI/achievement mapping.

The historical builds also did not freeze and re-verify the Steam/in-game language selection used for every title. Surviving test machines contain both Japanese and English settings, so no uniform requirement can be inferred. Do not overwrite another title or language slot just to “make the patch appear.” If the game still shows Japanese or English, report the Steam language plus `UserConfig.language` and `MountedConfig.language` from that title's appmanifest; this guide will not guess a value before per-title retesting.

## Install on Windows

1. Purchase and install the matching Steam game. Launch it once if its per-user directory has not been created, then close it completely.
2. Download the exact game's ZIP from the [table on this page](#player-downloads). Do not use GitHub's repository source ZIP.
3. When a checksum file is published, download it too and verify the ZIP before opening it.
4. Extract the entire ZIP to a short writable path. Do not run `install.bat` from inside a compressed-folder preview.
5. If you already have another patch or manually edited loose files, make a recoverable backup of that game's exact `data\root` directory first.
6. Read the package's `README.txt` for its installation layout, then run `install.bat` next to its `payload` directory. For rollback safety, this central guide overrides broad deletion advice in an old package README.
7. Restart the game completely. Returning to the title screen is not enough. Check the title/settings screen and first dialogue before continuing an old save.

### Exact Windows destinations

| Game | Loose-overlay destination |
| --- | --- |
| TDA00 | `%LOCALAPPDATA%\ancr\tda00\data\root` |
| TDA01 | `%LOCALAPPDATA%\ancr\tda01\data\root` |
| TDA02 | `%LOCALAPPDATA%\ancr\tda02\data\root` |
| TDA03 | `%LOCALAPPDATA%\ancr\tda03\data\root` |
| The Imperial Capital Burns | `%LOCALAPPDATA%\ancr\tm\data\root` |

Do not copy one game's `root` into another game's directory. TDA03 beta0.1.6 deliberately removes only its own `...\tda03\data\root` before copying the replacement, so back up any custom loose files there before running it.

TDA03 beta0.1.6 also carries a historical `0.1.6-fix-report.json` whose
`source_package` and `package_dir` metadata contain absolute paths from the
builder's workstation. Those strings are not read or executed by `install.bat`
and are not install destinations; this guide and the public release index
describe the issue without republishing the paths.

Steam Deck instructions, when present, are inside the release package. Use the exact title's Proton prefix; never copy a Windows LocalAppData path literally into an unrelated prefix.

## Verify a download

Four of the historical packages publish a SHA-256 text file beside the ZIP. TDA03 beta0.1.6 has no separate checksum attachment; its GitHub-recorded ZIP digest is `4B6CA4A531E9D07315E84DC2E02D7D8008C9B78EA4466172B45CAD1CEBA5C67D`. On Windows PowerShell:

```powershell
Get-FileHash -Algorithm SHA256 "C:\Downloads\patch.zip"
```

Compare the complete hexadecimal value with the release's checksum file. A matching download hash detects transfer or mirror corruption; it does not prove game-version compatibility.

## Restore and rollback

This section covers the historical AGE2 beta packages listed above. They do not all contain a complete per-file install manifest, so a universal precise uninstaller cannot be promised retroactively. Current packages are restored with their own installers as described at the top of this page.

1. Close the game.
2. Treat package rollback notes as historical. Never follow an instruction to delete the whole `%LOCALAPPDATA%\ancr\<game>\data` directory: TDA01 beta0.2.2 contains such obsolete advice. Do not delete `data\user`, saves or progress data.
3. If you made a pre-install backup, move the patched title's exact `data\root` out of the way and restore that backup. Prefer moving/renaming to immediate permanent deletion.
4. If no backup or complete manifest exists, do not guess at individual files and do not delete broad directories such as `%LOCALAPPDATA%\ancr`, a whole Proton prefix, `data\user`, or save/progress folders. Ask for title-specific help in a [bug report](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=bug-report.yml).
5. Steam **Verify integrity of game files** can repair files managed inside the Steam installation. It does **not** inspect or remove this patch's LocalAppData loose overlay, so verification is not a substitute for steps 2–4.

Current packages are built under the [release process](../project/release-process.md) and include their own restore steps.

## Compatibility

- Only the Steam title named by the release was tested. Other stores, consoles, mobile ports, future Steam updates and repacks are not assumed compatible.
- The historical AGE2 beta installers described above do not enforce the original `pack.bin` hash. The five historical releases did not preserve an exact Steam build/depot identity or original `pack.bin` SHA-256, so compatibility with the current Steam build cannot be established before installation. Back up the exact overlay root, test cautiously, and do not treat a successful copy as validation.
- Do not layer two patches that replace the same text, image, font or cache paths.
- Back up custom loose files before installing an update. A newer package may intentionally clean stale files in the exact title's `root`.

## Troubleshooting and feedback

Start from one known patch on the correct title and reproduce the problem after a full game restart. Include:

- game and Release tag;
- Windows or Steam Deck/Proton environment;
- whether the game or patch was updated and whether another mod is installed;
- full screenshot, scene/date/route and surrounding dialogue;
- exact error text and whether the problem is missing/English text, wrong speaker, tofu glyphs, clipping, a missing/torn/discolored image, startup failure or achievement behavior;
- what rollback steps you tried. Do not report Steam verification alone as removing a LocalAppData patch.

[Open a patch/runtime bug](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=bug-report.yml). A wording preference should instead use the [translation correction form](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=translation-review.yml) with Japanese source and context. Never upload complete game archives.
