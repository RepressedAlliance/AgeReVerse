# AGE2 小版本更新

小版本以上一版正式 ZIP 为基线，只重建变动的资源。可更新译文、替换图片或修复 GUI 布局。

| 规格 | 新版 | 基线 | 变化 |
| --- | --- | --- | --- |
| [tm-BETA-0.3.1.json](tm-BETA-0.3.1.json) | 帝都燃烧篇 BETA 0.3.1 | BETA 0.3.0 | 1 张人名卡，10 个布局文件里的 32 处中文图路径 |
| [tm-BETA-0.3.2.json](tm-BETA-0.3.2.json) | 帝都燃烧篇 BETA 0.3.2 | BETA 0.3.1 | 修正上方字幕裁切及竖版读档的中文返回按钮 |

从仓库根目录运行。需要 Windows x64、CPython 3.12、`AGE2/requirements.txt` 及
.NET Framework 4.x 的 x64 C# 编译器。输入是规格里锁定 SHA-256 的上一版正式 ZIP。

## 改一句译文并构建玩家包

TDA00–03 修改 `AGE2/games/<作品>/translations/ja-zh-Hans.csv`，帝都修改
`AGE2/games/imperial-capital-burns/translations/main.ja-zh-Hans.csv`。在对应记录修改
`cn_text`，保留 `egpack`、`id`、日文源哈希和控制符。下面以 TDA00 为例。换作品时，
改用该作上一版正式 Release 标签、刷新命令中的作品 ID，以及本次的新版本号和说明。

```powershell
python -m AGE2.tools.text.refresh_translation_evidence tda00

$tag = 'tda00-BETA-0.3.0'
$work = '..\age2-point-work'
gh release download $tag --repo RepressedAlliance/AgeReVerse `
  --pattern '*.zip' --pattern '*-release-manifest.json' --dir $work
$release = Get-Content -LiteralPath (Join-Path $work 'tda00-release-manifest.json') -Raw |
  ConvertFrom-Json -AsHashtable
$installer = @($release.archive.files.Keys | Where-Object { $_ -like '*-Setup.exe' })
if ($installer.Count -ne 1) { throw '发布清单应列出一个安装器' }
$spec = Join-Path $work 'text.json'
[ordered]@{
  game = $release.game
  version = 'BETA 0.3.1'
  baseline = [ordered]@{
    version = $release.version
    tag = $tag
    archive = $release.archive.name
    archive_sha256 = $release.archive.sha256.ToLowerInvariant()
    installer = $installer[0]
    installer_sha256 = $release.archive.files[$installer[0]].ToLowerInvariant()
  }
  text = $true
  readme_notes = @('修正一处剧情译文。')
} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $spec -Encoding utf8

python -m AGE2.tools.runtime.build_point_release --spec $spec `
  --published (Join-Path $work $release.archive.name) `
  --output (Join-Path $work 'candidate')
```

下载其他作品时同步更换 `Get-Content` 中的清单文件名（例如帝都为 `tm-release-manifest.json`）。
规格中的帝都代号是 `tm`，刷新校验值用 `imperial-capital-burns`。输出目录须为新目录，
其中的 ZIP 同时含独立安装器和手动安装用文件。构建输出的 `changed_installer_members`
列出变动成员及其新旧 SHA-256。构建最后会运行新安装器的 `--verify` 自检，它只在临时目录
解包核对，不碰游戏。不能运行安装器的环境可加 `--skip-installer-verify`，只做离线 ZIP 校验；
正式发布前不要跳过。

`"text": true` 逐条校验 CSV 的 EGPACK 文件名、记录 ID 和日文源哈希，再更新同一记录的
`zh_hans`。包内 EGPACK 位于 `root/assets/data_spec/adv/game/scr/localized/`。TDA 表中的
日文哈希也接受去掉末尾分页符 `\p` 及其前全角空格的来源；构建沿用已发布中文槽的末尾
分页符，跳过标成 `structural_empty` 的结构记录。帝都的 CSV 保留运行时控制符，写回时按
完整日文槽校验。修改文案时，保留已发布中文槽中的内嵌控制符。

[历史差异表](text-carryovers.json)锁定 TDA02 两条片尾文案的 CSV 哈希及
已发布中文槽哈希（每组依次为 CSV、发布槽）。两边都仍匹配时沿用已发布字样。修改这类行
时仍须保留发布槽里的控制符；若要采用表中现有字样，先复核控制符，再移除对应差异记录。
包内其他姓名、选项、注音、UI 等沿用基线。安装器更新 `manifest.json` 和
`upgrade-history.json`，外层 ZIP 更新《安装说明》和安装器，其余未改成员的解包字节沿用。

## 更换图片与修复布局

`localized_images` 中的图片取自本作 `images/zh-Hans` 目录。`align_gui_locale_slots`
会检查 `data_spec*/gui/layers` 下的每个布局，把指向共用 `data/gui/textures` 的中文图槽
改回日文图所在的本作目录；目标图不存在时构建失败。运行脚本、原版程序差分和其他资源
都沿用基线。

帝都 0.3.2 的 `repair_tm_raised_captions` 按 0.3.1 包内中文图的可见上沿定位字幕。
构建会同时更新 `scr/` 与 `scr/localized/` 下对应的 7 组 XML，只修改抬高字幕的 Y 坐标。
复查时在琵琶湖舰队一节等小泽提督说「安倍参谋……」，确认上方两行完整，切到「是……」时消失。

帝都 0.3.2 的基线缺少 `load_v.gut` 的松散覆盖。先从自己 Steam 安装的 `obb/pack.bin`
提取该文件，使用 [第三方来源说明](../../../../docs/legal/THIRD_PARTY.md) 中固定版本和 SHA-256 的
`Scrambler.cs`。将 `--original-layout-root` 指向提取目录本身，其下面包含
`root/assets/data_spec/gui/layers/load_v.gut`。构建会按 0.3.2 规格检查该原版文件的 SHA-256。

```powershell
gh release download imperial-capital-burns-BETA-0.3.1 --repo RepressedAlliance/AgeReVerse `
  --pattern 'TM-CN-BETA-0.3.1-Patch.zip' --dir ..\age2-point-work
python -m AGE2.tools.fpd.extract_fpd 'X:\games\The Imperial Capital Burns\obb\pack.bin' `
  --scrambler 'X:\tools\Scrambler.cs' --contains 'assets/data_spec/gui/layers/load_v.gut' `
  --output '..\age2-point-work\tm-original-layout'
python -m AGE2.tools.runtime.build_point_release --spec AGE2/packaging/releases/point/tm-BETA-0.3.2.json `
  --published '..\age2-point-work\TM-CN-BETA-0.3.1-Patch.zip' --output '..\age2-point-work\tm-0.3.2' `
  --original-layout-root '..\age2-point-work\tm-original-layout'
```
