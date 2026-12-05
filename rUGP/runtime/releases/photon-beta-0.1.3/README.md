# Photon BETA 0.1.3 运行库复现

本目录固定 PF r52、PM r51 随安装器分发的 `Ages3ResT.dll`。在 Windows 上准备 Python 3.12、Git 和 Zig 0.16.0（Windows x86-64 版），从仓库根目录执行：

```powershell
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pf --zig <zig.exe的路径> --output <DLL输出路径>
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pm --zig <zig.exe的路径> --output <DLL输出路径>
```

`pf.sources.patch` 和 `pm.sources.patch` 把仓库里的通用源码和生成表还原为各作当时的链接输入。构建命令在临时目录应用这些差异。链接后按 `pins.json` 更新只读 `.rdata` 中指定位置的图片文件及 RGBA 校验摘要，重现最后几轮只换图时的处理。构建会校验 Zig、链接结果、每组写入前的字节和最终 DLL。输出旁的 `*.linked.build.json` 记录链接阶段的输入和结果。

| 作品 | 成品运行库 SHA-256 |
| --- | --- |
| 光子之花 PF r52 | `91c28f6c17d2385f43a849f215ae82f86752db2d5f129ca4feb551ab78be5ee3` |
| 光子旋律 PM r51 | `d995c1012195a247ecf4d248492fb73b5a416df6c5e050ffe0aa5d079d1d9de1` |

复现运行库无需游戏原卷或发行版的图片、视频等载荷。正式安装器源码和升级归属清单见 [Windows 安装器目录](../../../packaging/windows/photon-beta-0.1.3/README.md)。

## PM r51 简介返回键资源

PM r51 的 DLL 与 r50 完全相同。RUO 重定向修改了简介脚本的日文按钮槽，让普通态和悬停态读取日文原图。中文槽沿用 r50。准备合法取得的原卷 `photonmelodies11.rio.002` 和 PM r50 包中的 `photonmelodies11.rio.ruo1`，在仓库根目录运行下列命令。参数为示例路径，请替换为实际文件。

```powershell
$env:PYTHONPATH = (Get-Location).Path
python rUGP/runtime/releases/photon-beta-0.1.3/pm_information_return.py --original-volume .\photonmelodies11.rio.002 --base-ruo .\r50.ruo1 --output .\r51.ruo1 --report .\r51-ruo.json
```

生成的 RUO SHA-256 为 `b8aba308a5953f894e3fe04493221ea6be1c5bfe625e7f777be714af2e842c0e`。

## PF r53／PM r54 候选的旧档首句

游戏读档时先恢复存档中的文字缓存，再刷新文字框。候选运行库在首次刷新前检查活动台词的日文和 Translation 缓存。两者与同一句原版脚本吻合时，用补丁脚本中的中文替换旧英文。遇到已是中文、日文模式、无法确定唯一对应或不支持的文字格式时，保留原缓存。

增加 `--save-dialogue <三槽 JSON>` 和 `--previous-dll <上一版 DLL>` 可构建候选运行库。输入取自两作日版原卷和随 PF r52／PM r53 分发的实际 Translation 脚本。UTF-8 JSON 顶层是数组，每行依次为日文、原版 Translation、补丁 Translation、脚本位置列表。上一版 DLL 必须与 `pins.json` 的 SHA-256 一致。输出旁的 `*.save-dialogue.json` 记录生成表统计和 DLL 哈希。
