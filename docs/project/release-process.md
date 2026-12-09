# Release process

This checklist governs new player releases. Find the current downloads and supported game builds in the [player guide](../player/README.md).

For an AGE2 point release built from the current player ZIP, follow the [AGE2 point release procedure](../../AGE2/packaging/releases/point/README.md).

## 1. Freeze inputs

- Record the game, Steam build/depot identity where available, and SHA-256 of every modified source file. A separately obtained clear-name depot manifest may be checked with [`verify_steam_depot_manifest.py`](../research/localization/tools/verify_steam_depot_manifest.py); the result proves content-map agreement, not Steam-signature authenticity.
- Freeze the translation and image manifests and record the full Git SHA used to build the package. Use that SHA as `source_commit` in the release manifest and [release index](../player/release-index.json).
- Build in a fresh staging directory; never package a live game directory directly.

## 2. Build and verify

- Run `python .github/scripts/check_quality.py` with the [Quality prerequisites](ci-checks.md).
- Run the engine-specific builder with all version gates enabled.
- For an AGE2 point release, follow the [point-release recipe](../../AGE2/packaging/releases/point/README.md). For a Photon rebuild, start with the [packaging guide](../../rUGP/packaging/README.md) and the recipe for the intended release.
- Rebuild in a second clean directory and compare normalized outputs.
- Verify every archive member against the generated manifest.

## 3. Audit contents

- Reject absolute local paths, credentials, logs, debug symbols, caches, original complete archives, and unapproved candidates.
- Confirm font licenses and third-party notices travel with their binaries.
- Confirm the installer touches only the named game and that restoration is documented.
- For 光子之花/光子旋律, require the confirmed Steam locale/app-ID preflight and revalidate its in-memory manifest seal immediately before the first write; a saved report alone is not authorization.

## 4. Prepare the tag and attachments

- Use `<game-id>-BETA-<major>.<minor>.<patch>` for BETA and `<game-id>-<major>.<minor>.<patch>` for stable. For example, use `imperial-capital-burns-BETA-0.3.2`, `pf-BETA-0.2.2`, `pm-BETA-0.2.2` or `kiminozo-1.0.0`. PF and PM each need their own reviewed artifacts and tag.
- Merge a PR that contains the release source with a merge commit. Squash and rebase merges replace the original commit IDs and can leave the recorded `source_commit` outside the history of `main`. Tag the recorded build commit, which may precede the merge or documentation commit.
- Upload the verified player ZIP, checksum list and JSON release manifest. Use the exact basenames emitted by the release recipe, including case. For example, the Imperial Capital Burns upload consists of `TM-CN-BETA-0.3.2-Patch.zip`, `tm-SHA256SUMS.txt` and `tm-release-manifest.json`. PF uses `MuvLuv_PF_CN_Patch_BETA_0.2.2.zip`, `SHA256SUMS` and `pf-release-manifest.json`. The names in the checksum list and the index URLs must match the uploaded files. The generated ZIP and binaries belong with the release attachments.
- Save the notes in the game's `releases/<tag>.md`, for example [the PF notes](../../rUGP/games/photonflowers/releases/pf-BETA-0.2.2.md). Include the Steam title and App ID, supported build and route, main changes, installation and restore steps, known limitations, credits and the build SHA. In the GitHub title use “Chinese community name or abbreviation｜full Steam title｜patch version”. Keep the repository About link pointed at the player download table.

## 5. Create a draft and publish

Set the variables to the reviewed values and the actual local attachment paths. Fetch `main` and check that the recorded source is reachable there before tagging.

```powershell
$releaseTag = '<release_tag>'
$sourceCommit = '<source_commit>'
$releaseZip = '<staging>/<asset_name>'
$releaseChecksums = '<staging>/<checksum_filename>'
$releaseManifest = '<staging>/<manifest_filename>'
$releaseNotes = '<game-directory>/releases/<release_tag>.md'
$releaseTitle = '<Chinese title>｜<full Steam title>｜<patch version>'

git fetch origin main
if ($LASTEXITCODE -ne 0) { throw 'Could not fetch main' }
git merge-base --is-ancestor $sourceCommit FETCH_HEAD
if ($LASTEXITCODE -ne 0) { throw 'The build commit is outside main' }
git tag -a $releaseTag $sourceCommit -m $releaseTag
if ($LASTEXITCODE -ne 0) { throw 'Could not create the release tag' }
git push origin "refs/tags/$releaseTag"
if ($LASTEXITCODE -ne 0) { throw 'Could not push the release tag' }

gh release create $releaseTag $releaseZip $releaseChecksums $releaseManifest `
  --repo RepressedAlliance/AgeReVerse --verify-tag --draft `
  --title $releaseTitle --notes-file $releaseNotes
if ($LASTEXITCODE -ne 0) { throw 'Could not create the draft release' }
```

Add `--prerelease` to the create command when the reviewed index entry has `prerelease: true`. BETA in the tag and GitHub's prerelease flag are separate. If the tag already exists, verify the remote tag resolves to the recorded commit before using it. A draft left by an interrupted upload can be completed through the draft's asset list.

Check the draft's title, notes, attachment names, sizes and checksums. Publish the draft once those match.

```powershell
gh release view $releaseTag --repo RepressedAlliance/AgeReVerse --json isDraft,isPrerelease,assets,url
gh release edit $releaseTag --repo RepressedAlliance/AgeReVerse --verify-tag --draft=false
```

## 6. Sync the repository and record the release

1. After publishing, update the matching game in [`release-index.json`](../player/release-index.json), under `age2_player_packages` or `photon_player_packages`. Record the version, tag, exact attachment names and URLs, byte count, ZIP SHA-256, `source_commit`, supported Steam build and install roots, and the actual limitations. For the unified Kiminozo package, record the installer basename as `installer_name`. Keep historical AGE2 entries under `player_packages`.
2. Run the commands below. The sync tool updates the four README download tables, both player guides, the changelog's current table, project manifests, game pages and other current release references. Review the generated diff with the index change.

   ```powershell
   python .github/scripts/sync_player_releases.py
   python .github/scripts/sync_player_releases.py --check
   ```

3. In `docs/project/patch-distribution-history.md`, insert one row per published player tag in descending GitHub `published_at` order, using the UTC date, game name and Release link. Get the date with `gh api "repos/RepressedAlliance/AgeReVerse/releases/tags/$releaseTag" --jq .published_at`. Add verified public mirror or announcement links under the relevant platform.
4. Verify the download on a clean supported installation using the public attachment. Record full-route testing and triage feedback by game, version and resource identity. Preserve superseded release records and publish fixes under a new tag so players can identify exactly which bytes they received.
