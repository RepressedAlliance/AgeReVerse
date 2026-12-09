# AGE2 workflow

For an edit to a maintained TDA or Imperial translation CSV, use the
[point-release workflow](../packaging/releases/point/README.md#改一句译文并构建玩家包).
It takes the preceding player ZIP and builds a new installer and manual ZIP with the
changed Simplified Chinese slots. The extraction workflow below serves source inspection
and field-level writeback experiments with legally installed game files.

From the repository root, install the pinned cross-workflow dependencies first:

```powershell
python -m pip install -r requirements-dev.txt
```

## 1. Inspect and extract

First freeze the executable and `obb/pack.bin` identities. When you have the
matching clear-name Steam depot manifest, use the engine-neutral
[`verify_steam_depot_manifest.py`](../../docs/research/localization/tools/verify_steam_depot_manifest.py)
content check described in the [new-locale guide](../../localization/text/new-locale.md#3-freeze-the-legal-source-baseline).

Obtain `Scrambler.cs` from the immutable FatePackageManager revision recorded in [`THIRD_PARTY.md`](../../docs/legal/THIRD_PARTY.md), verify its recorded SHA-256, and use your legally installed game:

```powershell
python AGE2/tools/fpd/fpd_codec.py "X:\game\obb\pack.bin" `
  --scrambler "X:\tools\FatePackageManager\Scrambler.cs" `
  --contains "assets/data_spec/adv/game/scr/localized" --limit 20

python AGE2/tools/fpd/extract_fpd.py "X:\game\obb\pack.bin" `
  --scrambler "X:\tools\FatePackageManager\Scrambler.cs" `
  --contains "assets/data_spec/adv/game/scr/localized" `
  --output "X:\work\fpd-extract"
```

Use a new output directory. Never commit the extraction.

## 2. Export EGPACK fields

```powershell
python AGE2/tools/egpack/extract_egpack_manifest.py "X:\work\fpd-extract" `
  --output "X:\work\egpack-manifest.csv"
```

Select the authoritative source-language slot by field key, not by the nearest readable byte sequence.

Under the [localization principles](../../localization/principles.md#english-summary),
content/function, meaning evidence, presentation, authoring base and target are
separate decisions. Original meaning may come from Japanese text, audio or images;
suitable official-edition templates and implementations may support the target
language. Source-field joins do not determine the writeback slot or image base.
Retain the actual source and every target identity; the examples below remain
limited to their documented text-table and writer contracts.

按[通用原则](../../localization/principles.md)分别确认内容与功能、原意依据、呈现方案、制作底稿和交付目标。原作信息可来自日文文本、日语语音或画面，适用的官方各版模板与实现可用于目标语言。源字段连接不决定写回槽或图片底稿；保留实际来源及每个目标身份，下方示例仍只适用于其声明的文本表与写入合约。

## 3. Prepare exact changes

The example below shows the JP-slot writeback used by historical test patches.
For current BETA point releases, the builder joins against the published payload and
writes the existing `zh_hans` slot. See the [point-release workflow](../packaging/releases/point/README.md).

The EGPACK writer's change CSV is `relative_path,id,slot,expected_text,replacement_text`. `expected_text` is an optimistic lock; if the installed version differs, the build stops. Preserve the format's control sequences explicitly. Do not pass a game's maintained translation snapshot directly to the repacker; first bind it to the legal local manifest with the strict converter:

```powershell
python AGE2/tools/egpack/build_changes.py `
  AGE2/games/tda00/translations/ja-zh-Hans.csv `
  --manifest "X:\work\egpack-manifest.csv" `
  --slot jp `
  --output "X:\work\changes.csv"

python AGE2/tools/egpack/repack_egpack.py "X:\work\fpd-extract" `
  --changes "X:\work\changes.csv" --output-dir "X:\work\localized"

python AGE2/tools/egpack/verify_egpack.py "X:\work\fpd-extract" `
  "X:\work\localized" --changes "X:\work\changes.csv"
```

`build_changes.py` refuses to overwrite an existing output by default. Use a
new path for the first build, `--check` to compare an existing artifact, and
`--force` only for an intentional atomic rebuild; see the
[EGPACK tool contract](../tools/egpack/README.md).

## 4. Build the loose tree

Place only changed EGPACK/WebP/config/font files under their original `root/...` relative paths. Validate every input hash and final manifest. Do not modify or redistribute the source `pack.bin`.

Before shipping a font, verify its target-language cmap and then perform
layout/in-game checks:

```powershell
python -m localization.tools.font_coverage "X:\fonts\TargetFont.ttf" `
  AGE2/games/tda00/translations/ja-zh-Hans.csv --column cn_text `
  --output "X:\work\font-coverage.json"
```

The font license/notice must travel with any redistributed font binary.

## 5. Test and release

Test clean install, update over the exact prior release, rollback/Steam restore, title/settings/first dialogue, every changed image family, full-route text, font coverage, and achievements. Publish the player installer through Releases. Keep approved Chinese image files, their original encodings, and their per-file index in the game's `images/zh-Hans/`.
