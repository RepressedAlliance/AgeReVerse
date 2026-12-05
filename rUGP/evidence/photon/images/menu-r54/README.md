# Photon menu and title artwork

This delta updates the PF and PM menu/footer state artwork and the PF chapter banners and Chronicles title shown in the r54 menu candidate. Each manifest binds a replacement PNG to the exact embedded installer member, original PNG SHA-256, and reviewed replacement SHA-256. Some picture files have several aliases.

- PF baseline: `光子之花_汉化补丁_BETA_0.1.3_r52.exe`.
- PM baseline: `光子旋律_汉化补丁_BETA_0.1.3_r53.exe`.
- The expected installer hashes and member mappings are in `PF.json` and `PM.json`.

On Windows, run `build_menu_candidate.py` with Python and Pillow. Pass the matching installer to `--baseline`, the manifest to `--delta`, and the existing installer C# source to `--source`. The PF source is `rUGP/packaging/windows/PhotonInstaller.cs`. The PM source is `rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs`. Pass a directory that already exists to `--output` and a new path to `--work`.

The builder reuses the original package member list and validates the new PNGs, the corresponding runtime integrity table entries, the installer code, and the untouched payloads. It runs the installer’s offline verifier before delivering the executable. For an integrated release, carry over the individual image changes and rebuild the image checksum table against the integrated payload.

`render_menu_families.py` regenerates the shared-baseline footer and in-game button artwork from the original registration data, clean plates, and the package member index. The external workbench with those inputs, the chapter and shadow source material, and the three-way review sheets is under the local `PFPM-r54-menu` handoff folder.

`PF-atonement.json` lists the four member replacements for the Atonement title and thumbnail. It is an asset handoff for the integrated PF package. Verify each current member against its recorded PNG hash before replacing it, then regenerate the PF runtime integrity table for the integrated payload. `pf-inheritance/render_atonement.py` uses the same title compositor and font settings as Inheritance.
