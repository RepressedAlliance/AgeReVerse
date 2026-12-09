# Photon BETA 0.1.3 运行库复现

本目录固定 PF r52、PM r53 随安装器分发的 `Ages3ResT.dll`。在 Windows 上准备 Python 3.12、Git 和 Zig 0.16.0（Windows x86-64 版），从仓库根目录执行：

```powershell
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pf --zig <zig.exe的路径> --output <DLL输出路径>
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pm --zig <zig.exe的路径> --output <DLL输出路径>
```

`pf.sources.patch` 和 `pm.sources.patch` 把仓库里的通用源码和生成表还原为各作当时的链接输入。构建命令在临时目录应用这些差异。链接后按 `pins.json` 更新只读 `.rdata` 中指定位置的图片文件及 RGBA 校验摘要，重现最后几轮只换图时的处理。构建会校验 Zig、链接结果、每组写入前的字节和最终 DLL。输出旁的 `*.linked.build.json` 记录链接阶段的输入和结果。

| 作品 | 成品运行库 SHA-256 |
| --- | --- |
| 光子之花 PF r52 | `91c28f6c17d2385f43a849f215ae82f86752db2d5f129ca4feb551ab78be5ee3` |
| 光子旋律 PM r53 | `af59aba7c16565242ec7af6b485884f589040d07926946ef671f61a2f3b87b43` |

复现运行库无需游戏原卷或发行版的图片、视频等载荷。正式安装器源码和升级归属清单见 [Windows 安装器目录](../../../packaging/windows/photon-beta-0.1.3/README.md)。

## PM r51 简介返回键资源

PM r51 的 DLL 与 r50 完全相同。RUO 重定向修改了简介脚本的日文按钮槽，让普通态和悬停态读取日文原图。中文槽沿用 r50。准备合法取得的原卷 `photonmelodies11.rio.002` 和 PM r50 包中的 `photonmelodies11.rio.ruo1`，在仓库根目录运行下列命令。参数为示例路径，请替换为实际文件。

```powershell
$env:PYTHONPATH = (Get-Location).Path
python rUGP/runtime/releases/photon-beta-0.1.3/pm_information_return.py --original-volume .\photonmelodies11.rio.002 --base-ruo .\r50.ruo1 --output .\r51.ruo1 --report .\r51-ruo.json
```

生成的 RUO SHA-256 为 `b8aba308a5953f894e3fe04493221ea6be1c5bfe625e7f777be714af2e842c0e`。

## BETA 0.2.0 存档栏篇章名候选

篇章脚本用 `OM_SetUucNavigateString` 写入日文和第二语言组成的字符串。早期 UUC 的第二语言是英文，旧档恢复后又可被写入新快存。修复在两作已校验的 Steam 主程序中连接 UUC 头读、写各一个调用点，用现行中日篇名替换完整匹配的旧串。游戏继续按正文语言选择字符串的一半。原有控制字符、当前版标题和未知文本沿用原值。旧档在显示时即可使用现行篇名，新存时写入中日串。

从对应的 BETA 0.1.3 安装包取出表中的基线 DLL，再使用下列方式构建。PM 将参数中的 `pf` 换成 `pm`，并传入 PM r53 的基线 DLL。

```powershell
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pf --zig <zig.exe> --output <新版Ages3ResT.dll> --slot-chapter-names --baseline-runtime <基线Ages3ResT.dll>
```

重链接会移动只读图像摘要表。构建先验证基线 DLL 的 SHA-256，按上下文定位摘要表，再逐项校验原字节并写回基线已批准的摘要。

离线回放先用 Zig 编译 `rUGP/tests/runtime/photon_slot_chapter_replay.c`，设置 `-target x86-windows-gnu`、`-IrUGP/runtime/include` 和对应的 `-DPHOTON_BUILD_PF=1` 或 `-DPHOTON_BUILD_PM=1`。然后用 `python -m rUGP.tests.runtime.replay_photon_slot_saves --help` 查看旧档副本输入格式。回放用与运行库共用的 x86 读写函数、模拟档案对象和实际存档头，覆盖旧档、新档和旧档重存。

## 旧档首句修复

游戏读档时先恢复存档中的文字缓存，再刷新文字框。候选运行库在首次刷新前检查活动台词的日文和 Translation 缓存。两者与同一句原版脚本吻合时，用补丁脚本中的中文替换旧英文。遇到已是中文、日文模式、无法确定唯一对应或不支持的文字格式时，保留原缓存。

增加 `--save-dialogue <三槽 JSON>` 和 `--previous-dll <上一版 DLL>` 可构建候选运行库。输入取自两作日版原卷和随 PF r52／PM r53 分发的实际 Translation 脚本。UTF-8 JSON 顶层是数组，每行依次为日文、原版 Translation、补丁 Translation、脚本位置列表。上一版 DLL 必须与 `pins.json` 的 SHA-256 一致。输出旁的 `*.save-dialogue.json` 记录生成表统计和 DLL 哈希。

## PF／PM r55 合并候选

在同一运行库同时启用旧档首句和存档栏篇章名修复。下列命令以 PF r52 为基线。PM 改用 `pm`、PM r53 基线 DLL 及 PM 三槽 JSON。

```powershell
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pf --zig <zig.exe> --output <新版Ages3ResT.dll> --save-dialogue <三槽JSON> --slot-chapter-names --previous-dll <基线Ages3ResT.dll>
```

## BETA 0.2.1 说话人颜色

[PF](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pf-BETA-0.2.1) 和
[PM](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.1)
的公开附件清单保留打包时的 `source_commit`
`ece9c7f14dc736586440afa8a4eb2c1a5ad3035f`。两个公开标签均指向
`9f2fe6e158f82fcadf4b57db0be026ec36acfae3`。该提交与打包提交的
`rUGP/runtime` 树完全相同，树对象均为
`d17bae244feca1de3552d3de125a4b1da9d42bdb`。

### 1. 准备 0.1.3 基线

在 Windows 上准备 Python 3.12、Pillow、锁定的 Zig 0.16.0（x86-64 版）
及 .NET Framework 4.x 的 64 位 `csc.exe`。下面以 PF 为例。重建 PM 时
将 `$game` 改为 `'pm'`，使用该作的下载和独立工作目录。

```powershell
git worktree add --detach ../photon-021-source 9f2fe6e158f82fcadf4b57db0be026ec36acfae3
Set-Location ../photon-021-source
git rev-parse 'HEAD:rUGP/runtime'

$game = 'pf'
$zig = (Get-Command zig).Source
$work = [IO.Path]::GetFullPath("../photon-021-$game")
$rebuild = 'rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py'
$baseDll = "$work/base/Ages3ResT.dll"
py -3.12 $rebuild --game $game --zig $zig --output $baseDll
```

已有 0.1.3 底包时也可取其中的 `files/Ages3ResT.dll`，按本页开头的
`pins.json` 对应值核对 SHA-256，再令 `$baseDll` 指向该文件。

### 2. 从 0.2.0 取运行库和摘要输入

从 [PF BETA 0.2.0](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pf-BETA-0.2.0)
或 [PM BETA 0.2.0](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.0)
把玩家 ZIP、发行清单和 `SHA256SUMS` 下载到 `$work`。用 `SHA256SUMS`
核对 ZIP 和清单，然后取安装器内嵌的载荷。

```powershell
$release020 = Get-Content -Raw -Encoding utf8 "$work/$game-release-manifest.json" | ConvertFrom-Json
$zip020 = Join-Path $work $release020.asset
if ((Get-FileHash -LiteralPath $zip020).Hash -ne $release020.sha256) { throw '0.2.0 ZIP hash mismatch' }
Expand-Archive -LiteralPath $zip020 -DestinationPath "$work/020"
$exe020 = Join-Path "$work/020" $release020.installer
if ((Get-FileHash -LiteralPath $exe020).Hash -ne $release020.installer_sha256) { throw '0.2.0 installer hash mismatch' }
py -3.12 -m zipfile -e $exe020 "$work/payload020"
$dll020 = "$work/payload020/files/Ages3ResT.dll"
if ((Get-FileHash -LiteralPath $dll020).Hash -ne $release020.runtime_dll_sha256) { throw '0.2.0 runtime hash mismatch' }
```

以 0.2.0 内嵌清单 `package_manifest.20260910.json` 的 `files[].payload`
为索引。校对各 PNG 的文件 SHA-256，再用 Pillow 的
`Image.open(...).convert("RGBA").tobytes()` 计算解码像素的 SHA-256。
每项摘要为两个按顺序拼接的 32 字节值（PNG 文件、RGBA 像素）。

### 3. 构建 0.2.1 并回填摘要

第一条生成 0.2.0 对照，第二条保留同一份旧档首句表和篇章名修复，同时启用说话人颜色。
运行时优先按原名查找当前样式，原名未命中时用审过的日文别名重试。

```powershell
$common = @('--game', $game, '--zig', $zig, '--previous-dll', $baseDll,
            '--save-dialogue-from-020', $dll020, '--slot-chapter-names')
py -3.12 $rebuild @common --output "$work/control/Ages3ResT.dll"
py -3.12 $rebuild @common --speaker-color-candidate --output "$work/linked/Ages3ResT.dll"
```

对照和 0.2.0 DLL 的长度及只读 `.rdata` 范围应相同。用
`rebuild.read_only_data_range` 定位该范围，在 0.2.0 DLL 中查找第二步核对过的
摘要对，逐项比较对照 DLL 同一偏移的 64 字节，只记录有差异的位置。
按偏移排序去重，PF 应有 340 项，PM 应有 385 项。摘要 JSON 的顶层
`sha256`、`linked_sha256` 分别是 0.2.0 DLL 和对照 DLL 的小写 SHA-256，
`image_digests` 各项写入 `offset`（十进制文件偏移）、`before`（对照字节的
十六进制）、`after`（核对过的摘要对的十六进制）和 `member`（PNG 成员名）。

调用 `rebuild.finalize_candidate_runtime(linked, release, previous)` 回填，
其中 `release` 为读出的摘要 JSON，`previous` 为 0.2.0 发行 DLL 的字节。
先传入对照文件的字节，确认返回值与发行 DLL 逐字节一致。再传入开启颜色的
链接产物，由函数定位迁移后的摘要槽位，将返回值保存为新的 `Ages3ResT.dll`。

### 4. 重新封包

以 0.2.0 安装器为模板，保留成员顺序及其他载荷的原字节，只替换
`files/Ages3ResT.dll`、`package_manifest.20260910.json` 和
`package_seal.20260910.json`。更新内嵌清单的版本、`build_id`、`package_id`
及 DLL 的长度与 SHA-256，把 0.2.0 DLL 保留在 `accepted_bases`。最终版的
`build_id` 为 `beta-0.2.1-combined-saved-speaker-colors`，包 ID 为
`Photon-PF-BETA-0.2.1-r3` 或 `Photon-PM-BETA-0.2.1-r3`。若需复刻历史升级名单，
从已发布 0.2.1 安装器的内嵌清单取早期 0.2.1 DLL 的白名单条目。重算 seal
中的包 ID、清单长度与 SHA-256，保留原安装脚本的摘要。

将载荷写为 `payload.zip`（DEFLATE，级别 3），用
[`build_menu_candidate.compile_installer`](../../../evidence/photon/images/menu-r54/build_menu_candidate.py)
或下列等价命令编译。`$csc` 是对应版本的编译器路径。`$moduleName` 取
0.2.0 安装器的内部 .NET 模块名，可用同一工具的 `executable_parts` 从
`#Strings` 读取。编译完成后，按发布清单的文件名将 EXE 与 `使用说明.txt`
放回玩家 ZIP，更新说明里的版本号，按实际输出生成外部清单和 `SHA256SUMS`。

```powershell
& $csc /nologo /target:winexe /platform:anycpu /optimize+ `
  /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Web.Extensions.dll `
  /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll `
  "/out:$work/$moduleName" "/resource:$work/payload.zip,payload.zip" `
  rUGP/packaging/windows/photon-beta-0.1.3/PhotonInstaller.cs
```

### 5. 校验

用新安装器执行 `--verify <回执路径>`，等待退出并确认回执的 `verified` 为 `true`。
比较 0.2.0 和新包的载荷成员，除上述三项外，PF 其余 1,368 项、PM 其余 1,843 项
的 SHA-256 应相同。用 `executable_parts` 对照安装器的受管代码和用于比较的元数据。
用 `Get-FileHash -Algorithm SHA256` 对照 0.2.1 公开清单的安装器摘要和
`SHA256SUMS` 的 ZIP 摘要。整个 ZIP 或 EXE 的摘要会受封包元数据和编译器影响，
最终运行库应与以下公开摘要逐字节匹配。

| 作品 | 0.2.1 `Ages3ResT.dll` SHA-256 |
| --- | --- |
| PF | `A8215379AA310C7BEF58EB57FF6C7154981CDE7F10A022D2A633211F8048BF82` |
| PM | `409883C4568DD501B021FDE6766562F1E9D52A4060C426F715A0A137F4D63625` |
