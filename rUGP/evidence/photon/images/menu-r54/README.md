# Photon menu and title artwork

This delta updates the PF and PM menu/footer state artwork and the PF chapter banners and Chronicles title shown in the r54 menu candidate. Each manifest binds a replacement PNG to the exact embedded installer member, original PNG SHA-256, and reviewed replacement SHA-256. Some picture files have several aliases.

- PF baseline: `光子之花_汉化补丁_BETA_0.1.3_r52.exe`.
- PM baseline: `光子旋律_汉化补丁_BETA_0.1.3_r53.exe`.
- The expected installer hashes and member mappings are in `PF.json` and `PM.json`.

The build and render scripts named below were archived on 2026-12-09 because the releases they rebuild have been superseded. The manifests and PNGs stay here and are still checked by the repository policy. To rerun a step, check out [commit `4309290`](https://github.com/RepressedAlliance/AgeReVerse/tree/4309290513a766701d35b7c60f792832f031ef23/rUGP/evidence/photon/images/menu-r54) (`git switch --detach 4309290513a766701d35b7c60f792832f031ef23`).

On Windows, run `build_menu_candidate.py` with Python and Pillow. Pass the matching installer to `--baseline`, the manifest to `--delta`, and the existing installer C# source to `--source`. The PF source is `rUGP/packaging/windows/PhotonInstaller.cs`. The PM source is `rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs`. Pass a directory that already exists to `--output` and a new path to `--work`.

The builder reuses the original package member list and validates the new PNGs, the corresponding runtime integrity table entries, the installer code, and the untouched payloads. It runs the installer’s offline verifier before delivering the executable. For an integrated release, carry over the individual image changes and rebuild the image checksum table against the integrated payload.

`render_menu_families.py` regenerates the shared-baseline footer and in-game button artwork from the original registration data, clean plates, and the package member index. The external workbench with those inputs, the chapter and shadow source material, and the three-way review sheets is under the local `PFPM-r54-menu` handoff folder.

The repository check uses these production manifests to validate the tracked
replacement PNGs. The shared BETA 0.2.0 boot notice is pinned by its build SHA-256.
This scope contains the localized build inputs. Rights in the original and
derived artwork remain with the original rights holders. See the
[project notice](../../../../../docs/legal/NOTICE.md).

## Apply the approved delta on top of r55

Use `build_menu_merge.py` from commit `e2324a2` to make r56. Pass `--game PF` or `--game PM`, the matching r55 EXE to `--baseline`, and the reviewed B menu EXE to `--approved`. For both games, pass `rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs` to `--source`. Use an existing `--output` directory and a new `--evidence` directory.

The builder verifies the final menu members byte-for-byte against the reviewed candidate and the delta. It updates the affected PNG and decoded-pixel checksums in the r55 runtime, verifies that reversing these edits recovers the original DLL, and retains the existing package members and ownership history. The receipt includes these checks and the installer's offline verification.

## Apply the Inheritance and Atonement title revisions on top of r56

`PF-atonement.json` lists the four member replacements for the Atonement title and thumbnail. It is an asset handoff for the integrated PF package. Verify each current member against its recorded PNG hash before replacing it, then regenerate the PF runtime integrity table for the integrated payload. `pf-inheritance/render_atonement.py` uses the same title compositor and font settings as Inheritance.

`PF-chapter-r57.json` records the four Inheritance and four Atonement members against their PF r56 hashes. Run `build_pf_chapter_r57.py` with the PF r56 EXE as `--baseline`, PM r56 as `--pm`, and the integrated installer C# source above as `--source`. Use an existing `--output` directory and a new `--evidence` directory. When the local B-line handoff is available, pass its root to `--approved-dir` to check the handed-off PNG bytes against the tracked images as well.

The receipt lists every changed member, matching image aliases in both games, and the checksum-only runtime changes. The builder verifies the installer offline and reads back all eight images before handing off PF r57.

## Apply the Sakura selection banners on top of r57

Run `build_pf_chapter_r57.py --revision r58` with the PF r57 EXE as `--baseline`, PM r56 as `--pm`, and the same integrated installer source. The inputs are defined in `PF-sakura-logo.json`. When available, point `--approved-dir` at the B-line folder containing the approved `G449.png` and `G452.png`.

The receipt checks the new banners against the approved artwork and records the eight Inheritance and Atonement members retained from r57. The native runtime changes only the image integrity entries. The new lettering uses Glow Sans SC v0.93 under SIL OFL 1.1. See the font files, roles, and fingerprints in [the Sakura banner handoff](pf-sakura-logo/README.md) for the next font registry update.

## Apply the Sakura full-screen titles on top of r58

Run `build_pf_chapter_r57.py --revision r59` with PF r58 as `--baseline`, PM r56 as `--pm`, and the same installer source. `PF-sakura-full-titles.json` lists the four members. Point `--approved-dir` at the B-line folder containing the approved `G1272.png` and `G1273.png` to compare the handoff files with the repository.

The builder verifies all four readbacks and records that both Sakura selection banners and the eight Inheritance and Atonement members retain their r58 bytes. See [the full-screen title handoff](pf-sakura-logo/full-titles.md) for the artwork provenance.
