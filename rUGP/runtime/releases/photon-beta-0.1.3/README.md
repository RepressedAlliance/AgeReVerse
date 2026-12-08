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

正式 0.2.0 的旧档首句表可从对应发行 DLL 读取。准备对应的 0.1.3 基线及 0.2.0 发行 DLL，选择作品后重新链接。

```powershell
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pf --zig <zig.exe> --output <重新链接的DLL> --previous-dll <0.1.3基线DLL> --save-dialogue-from-020 <0.2.0发行DLL> --slot-chapter-names --speaker-color-candidate
```

PM 使用 `--game pm` 及对应 DLL。说话人颜色沿用原版匹配优先的规则，原版查找失败后才会用审过的日文别名在当前样式中重试。

上面的输出使用 0.1.3 图片摘要。封包时，从 0.2.0 载荷核对其 PNG 和 RGBA 摘要，并用 `finalize_candidate_runtime` 将校验过的差异应用到重新链接的 DLL。先用同一命令省略 `--speaker-color-candidate` 构建对照 DLL，验证应用图片摘要后可逐字节重现 0.2.0 发行 DLL。
