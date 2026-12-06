# Asset and release policy

## Asset classes

| Class | Git policy | Release policy |
| --- | --- | --- |
| Original game file | Never track | Never redistribute as a replacement for the game |
| Source identity/hash/locator | Track | Include in manifests where useful |
| Selected in-game screenshots for player documentation | Track only the explicitly reviewed paths under `docs/player/screenshots/`, with a content-rights notice | Preview only; not installable resources |
| Translation table | Track when needed for maintenance, with rights notice | May be embedded in a patch |
| Localized/derived image | Track the approved Simplified Chinese output for the seven [indexed game directories](../en/asset-map.md#image-material), with a rights notice | Include the applicable outputs in player installers |
| Font | Track license/identity, not the binary by default | Bundle only if its license permits redistribution |
| Compiled code | Do not track | Build from tagged source and attach with hashes |
| Generated archive/delta | Do not track | Attach to the corresponding release |

## Provenance chain

Every production item should answer:

1. Which legal game/version and stable resource identity supplied the input?
2. Which source-language text or visual region was localized?
3. Which reviewed translation or textless background is authoritative?
4. Which deterministic tool, font, parameters, and format encoder produced the runtime form?
5. Which manifest and SHA-256 bind the published bytes?

Absolute workstation paths are not provenance. Use logical game IDs, relative resource paths, hashes, and tool versions.

## Image publication

The player preview contains selected Steam screenshots for the games listed
in the preview page. The exact paths are allowlisted in
`.github/scripts/verify_repository.py`; each must be a valid JPEG no larger than
1 MiB and within the supported screenshot dimensions. This is a narrow documentation
exception, not permission to commit extracted image collections, original game
resources, or arbitrary binaries. See [the preview and its rights notice](../player/screenshots.md).

The seven approved games keep their localized patch images in each game's `images/zh-Hans/`, with the original patch encoding and game-relative paths. The per-game `images-index.csv` records the repository path, SHA-256, and dimensions. The [repository checks](ci-checks.md#简体中文图片) verify that every PNG, WebP, JPEG, or AVIF in scope has exactly one matching index row and fits the 10 MiB file limit. Review each replacement for localization and rights, and record the changed path, reason, and font in the PR. Keep unmodified original game images and local comparison inputs outside Git.

The Photon V6 image evidence stores manifests and verification records in Git,
with a historical image bundle on Releases. That historical bundle is still
`pending-remediation`: 19 PNGs match official source bytes and must be removed
or reconstructed from legal local inputs before a future distributable bundle.
Technical identity verification is not distribution approval. Some entries are
represented by a native encoded record rather than a preview PNG; the manifest
identifies the packaging authority. See the [Photon image evidence](../../rUGP/evidence/photon/images/README.md).

## Public explanations and local records

Public documentation explains what an asset or tool is for, how to use it,
which versions it supports, its source and license, and its real limitations.
Keep manifests, stable identities, build inputs and regression data that
contributors need to reproduce or maintain the result.

Per-run transcripts, local screenshots, process IDs, temporary candidate
inventories and command logs stay in ignored local storage. Extract useful
technical methods into guides or worked examples. Preserve unresolved defects
with their trigger, affected scope and status; cleaning up a log must not hide
the problem it recorded.

## Release gate

A release must be rejected if any of these are unknown:

- exact game and supported input hashes;
- complete file list and output hashes;
- installation destination and uninstall/restore path;
- source commit and reproducible build command;
- font and third-party licenses;
- test/QA status and known limitations;
- whether the package accidentally contains original archives, credentials, local paths, debug symbols, or unapproved candidates.

See [`release-process.md`](release-process.md) for the operational checklist.
