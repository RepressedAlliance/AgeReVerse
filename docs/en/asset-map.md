# Text, terminology, image, and font asset map

[English overview](README.md) · [Research index](research-index.md) ·
[中文](../research/asset-map.md) ·
[asset and release policy](../project/asset-and-release-policy.md)

This page identifies the maintained localization assets and explains why they
do not all belong in `Localization-MakeGamesSpeak/`.

## Placement rule

| Material | Public location | Reason |
| --- | --- | --- |
| Two-pass method, review states, locale naming, shared terminology, generic image/font tools | `Localization-MakeGamesSpeak/` | Reusable without a particular engine or resource slot |
| A game's dialogue, choices, speakers, UI translation, and game-only terms | `AGE2/games/<game>/` or `rUGP/games/<game>/` | Stable IDs, hashes, scenes, locale slots, and writer contracts are game-bound |
| Image copy, paths, dimensions, source locks, and localized identities | The game's `images/`; joint PF/PM authority under `rUGP/evidence/photon/` | Display depends on game paths, parents, locale endpoints, and codecs |
| FPD, EGPACK, ICI, RIO, CRsa, RUO, Cr6Ti, CRip, and Hook code | The corresponding `AGE2/` or `rUGP/` tree | They are unrelated format/runtime families |
| Reviewed Simplified Chinese images for seven games | Each game's `images/zh-Hans/` and `images-index.csv` | Browse individual images, inspect their history, and propose changes on GitHub |
| Player installers | GitHub Releases | Download and install by version |
| Complete official text/images, containers, temporary candidates, failed batches, raw model responses | Ignored local work directories | Lawful inputs and scratch output are not public project assets; durable results become tools, manifests, recipes, or postmortems |

Complete Japanese scripts and original images therefore do **not** move into
`Localization-MakeGamesSpeak/`. Public tables retain stable IDs and source-field SHA-256 values.
A localizer extracts the source from a lawfully owned copy and joins it locally
by identity and hash.

## Maintained text

| Game | Public source | Current scale |
| --- | --- | ---: |
| TDA00 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda00/translations/ja-zh-Hans.csv) | 3,713 rows |
| TDA01 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda01/translations/ja-zh-Hans.csv) | 8,565 rows |
| TDA02 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda02/translations/ja-zh-Hans.csv) | 6,589 rows |
| TDA03 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda03/translations/ja-zh-Hans.csv) | 6,913 rows |
| The Imperial Capital Burns | [`translations/`](../../AGE2/games/imperial-capital-burns/translations/) | 5,564 main rows, plus auxiliary, choice, speaker, and UI tables |
| 光子之花 / Muv-Luv photonflowers* (PF) | [`translations/`](../../rUGP/games/photonflowers/translations/) | 13,025 maintained chapter/system rows; earlier reviewed/runtime bindings are historical evidence |
| 光子旋律 / Muv-Luv photonmelodies♮ (PM) | [`translations/`](../../rUGP/games/photonmelodies/translations/) | 44,698 maintained chapter/system rows; earlier reviewed/runtime bindings are historical evidence |
| Kiminozo and Another Episode Collection+ | [Text](../../AGE2/games/kiminozo/translations/README.md) and [terminology/baselines](../../AGE2/games/kiminozo/terminology/README.md) | Human proofreading complete; complete dialogue tables remain private by agreement |

Counts describe public records, not unique spoken lines, full in-game approval,
or automatic writer authorization. Each game README states whether a table is a
review source, an exact writer input, or a historical snapshot.

Shared series terminology lives in the
[Muv-Luv glossary](../../Localization-MakeGamesSpeak/Glossaries-KeepItConsistent/muv-luv.ja-zh-Hans.csv).
Game-only terms remain with that game.

## Image material

| Game | Image baseline | Localized images |
| --- | --- | --- |
| TDA00 | BETA 0.3.0 · 61 files | [Images and per-file index](../../AGE2/games/tda00/images/zh-Hans/README.md) |
| TDA01 | BETA 0.4.0 · 136 files | [Images and per-file index](../../AGE2/games/tda01/images/zh-Hans/README.md) |
| TDA02 | BETA 0.3.0 · 121 files | [Images and per-file index](../../AGE2/games/tda02/images/zh-Hans/README.md) |
| TDA03 | BETA 0.3.0 · 140 files | [Images and per-file index](../../AGE2/games/tda03/images/zh-Hans/README.md) |
| The Imperial Capital Burns | BETA 0.3.0 · 2,675 files | [Images and per-file index](../../AGE2/games/imperial-capital-burns/images/zh-Hans/README.md) |
| Muv-Luv photonflowers (PF) | BETA 0.2.0 · 1,303 files | [Images and per-file index](../../rUGP/games/photonflowers/images/zh-Hans/README.md) |
| Muv-Luv photonmelodies (PM) | BETA 0.2.0 · 1,772 files | [Images and per-file index](../../rUGP/games/photonmelodies/images/zh-Hans/README.md) |
| Kiminozo and Another Episode Collection+ | 1.0.0 | [UI, images and fonts](../../AGE2/games/kiminozo/images/README.md) |

The seven games have 6,208 current localized image paths. Each image retains its game-relative path and patch encoding. For a replacement PR, list the path, reason, and font and update the per-file index. See the [CI rules](../project/ci-checks.md) for format, size, and SHA-256 requirements.

The five historical AGE2 packages have 730 WebP paths. The 1,490 Photon V6 records form a [historical research catalog](../../rUGP/evidence/photon/images/README.md). Its 19 entries byte-identical to official files remain pending remediation.

A maintainable image record consists of resource identity, source hash,
localized copy, approved textless authority, font/layout parameters,
allowed-change region, output hash, and review result. See the
[localized-image workflow](../../Localization-MakeGamesSpeak/Images-MakeItLookNative/tools.md).

## Fonts and a new locale

Shared font provenance, licensing, and glyph-coverage rules live under
[`Localization-MakeGamesSpeak/Fonts-ThatFitTheGame/`](../../Localization-MakeGamesSpeak/Fonts-ThatFitTheGame/README.md). Actual selection is
engine-specific: AGE2 must verify loose paths/configuration, while rUGP must
verify registration, family substitution, GDI requests, and the build gate.

Start with the [complete English workflow](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md)
and [new-locale guide](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/new-locale.md). Extract lawful source
locally, join it by public identities and hashes, keep target text and game-bound
image copy with the relevant game, and contribute only genuinely engine-neutral
rules or tools back to `Localization-MakeGamesSpeak/`.
