# Photon menu and title artwork

This delta updates the PF and PM menu/footer state artwork and the PF chapter banners and Chronicles title shown in the r54 menu candidate. Each manifest binds a replacement PNG to the exact embedded installer member, original PNG SHA-256, and reviewed replacement SHA-256. Some picture files have several aliases.

- PF baseline: `光子之花_汉化补丁_BETA_0.1.3_r52.exe`.
- PM baseline: `光子旋律_汉化补丁_BETA_0.1.3_r53.exe`.
- The expected installer hashes and member mappings are in `PF.json` and `PM.json`.

On Windows, run `build_menu_candidate.py` with Python and Pillow. Pass the matching installer to `--baseline`, the manifest to `--delta`, and the existing installer C# source to `--source`. The PF source is `rUGP/packaging/windows/PhotonInstaller.cs`. The PM source is `rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs`. Pass a directory that already exists to `--output` and a new path to `--work`.

The builder reuses the original package member list and validates the new PNGs, the corresponding runtime integrity table entries, the installer code, and the untouched payloads. It runs the installer’s offline verifier before delivering the executable. For an integrated release, carry over the individual image changes and rebuild the image checksum table against the integrated payload.

`render_menu_families.py` regenerates the shared-baseline footer and in-game button artwork from the original registration data, clean plates, and the package member index. The external workbench with those inputs, the chapter and shadow source material, and the three-way review sheets is under the local `PFPM-r54-menu` handoff folder.

## Apply the approved delta on top of r55

Use `build_menu_merge.py` to make r56. Pass `--game PF` or `--game PM`, the matching r55 EXE to `--baseline`, and the reviewed B menu EXE to `--approved`. For both games, pass `rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs` to `--source`. Use an existing `--output` directory and a new `--evidence` directory.

The builder verifies the final menu members byte-for-byte against the reviewed candidate and the delta. It updates the affected PNG and decoded-pixel checksums in the r55 runtime, verifies that reversing these edits recovers the original DLL, and retains the existing package members and ownership history. The receipt includes these checks and the installer's offline verification.
