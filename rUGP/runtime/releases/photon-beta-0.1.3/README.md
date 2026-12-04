# Photon BETA 0.1.3 运行库复现

本目录固定 PF r52、PM r50 随安装器分发的 `Ages3ResT.dll`。在 Windows 上准备 Python 3.12、Git 和 Zig 0.16.0（Windows x86-64 版），从仓库根目录执行：

```powershell
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pf --zig <zig.exe的路径> --output <DLL输出路径>
python rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py --game pm --zig <zig.exe的路径> --output <DLL输出路径>
```

`pf.sources.patch` 和 `pm.sources.patch` 把仓库里的通用源码和生成表还原为各作当时的链接输入。构建命令在临时目录应用这些差异。链接后按 `pins.json` 更新只读 `.rdata` 中指定位置的图片文件及 RGBA 校验摘要，重现最后几轮只换图时的处理。构建会校验 Zig、链接结果、每组写入前的字节和最终 DLL。输出旁的 `*.linked.build.json` 记录链接阶段的输入和结果。

| 作品 | 成品运行库 SHA-256 |
| --- | --- |
| 光子之花 PF r52 | `91c28f6c17d2385f43a849f215ae82f86752db2d5f129ca4feb551ab78be5ee3` |
| 光子旋律 PM r50 | `d995c1012195a247ecf4d248492fb73b5a416df6c5e050ffe0aa5d079d1d9de1` |

复现运行库无需游戏原卷或发行版的图片、视频等载荷。正式安装器源码和升级归属清单见 [Windows 安装器目录](../../../packaging/windows/photon-beta-0.1.3/README.md)。
