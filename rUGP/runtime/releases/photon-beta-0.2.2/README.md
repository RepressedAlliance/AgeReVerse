# 光子 BETA 0.2.2 运行库复现

> 这一版尚未发布。下面的复现步骤和哈希对应 2026-12-10 的草稿构建，发布前会按最终代码更新。

本目录记录光子之花 PF、光子旋律 PM BETA 0.2.2 安装器里 `Ages3ResT.dll` 的构建方法。0.2.2 以正式 0.2.1 为基线，只改运行库 DLL、安装器的嵌入清单和封签；其余载荷成员和 0.2.1 逐字节相同。

| 作品 | 运行库 SHA-256 |
| --- | --- |
| 光子之花 PF BETA 0.2.2 | `F319DC8B9DE570470BE8BC4C481AB82A08FAF4898C534B169CEB3808D763B2B9` |
| 光子旋律 PM BETA 0.2.2 | `9ED74A449E2224CF656AC233D8D9B3DD6A2D9CCB0FE735E4D247860622679022` |

构建源码提交为 `bf7c17790817254f2d1ebf0b6ac74f06f8340243`。从这个提交按下面的步骤重新构建，得到的两个 DLL 和上表逐字节相同（2026-12-10 复核）。安装器和 ZIP 含有文件时间，重新打包后摘要可能不同。实机验收所用附件见各作的发布清单。

## 准备

需要 Windows、Python 3.12、Git、Zig 0.16.0（Windows x86-64 版）和 .NET Framework 4 的 `csc.exe`（`C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe`）。用环境变量 `PHOTON_ZIG` 指定 `zig.exe` 的路径（不设时用 PATH 里的 `zig`），`candidate.py` 会按 `photon-beta-0.1.3/pins.json` 核对它的 SHA-256。

两份脚本按固定的目录布局查找输入。先建一个空的工作目录 `W`，然后：

1. 把本仓库检出到 `W\repo`，确保本地已有上面的源码提交。
2. 把本目录的 `prepare.py`、`candidate.py` 复制到 `W\build`。
3. 从 GitHub Release 下载正式附件，每个 Release 的 ZIP、发布清单和 `SHA256SUMS` 放进对应目录。脚本会按 `SHA256SUMS` 和发布清单校验，不对就停止。
   - `pf-BETA-0.2.1` → `W\build\baseline\pf`
   - `pm-BETA-0.2.1` → `W\build\baseline\pm`
   - `pf-BETA-0.2.0` → `W\build\baseline\pf020`
   - `pm-BETA-0.2.0` → `W\build\baseline\pm020`
4. 取 0.2.1 发布时的运行库源码，解到 `W\build\source-021`：

   ```powershell
   git -C W\repo archive --format=zip -o W\build\source-021.zip 9f2fe6e158f82fcadf4b57db0be026ec36acfae3 rUGP/runtime
   Expand-Archive W\build\source-021.zip W\build\source-021
   ```

## 构建

在 `W\build` 里执行：

```powershell
python prepare.py
python candidate.py out bf7c17790817254f2d1ebf0b6ac74f06f8340243 pf pm
```

- `prepare.py`：解出并校验 0.2.0、0.2.1 的安装器和 DLL，再用 0.2.1 源码里的 `photon-beta-0.1.3/rebuild.py` 重建 0.1.3 底包 DLL 和 0.2.0 对照 DLL，放在 `W\build\controls`。
- `candidate.py` 从指定的 Git 提交取运行库源码，与 0.2.1 的链接输入合并，用固定的 Zig 编译，按 0.1.3 的做法写回只读段里的图片摘要。它用 0.2.1 安装器源码重新封装载荷，生成安装器、ZIP、发布清单和 `SHA256SUMS`。

输出在 `W\build\out\pf`、`W\build\out\pm`，DLL 是其中的 `Ages3ResT.dll`。

运行下面的命令可在 `W\build\repro-check` 独立重建 DLL，并和 `W\build\out` 的候选 DLL 逐字节比对。

```powershell
python candidate.py repro-check bf7c17790817254f2d1ebf0b6ac74f06f8340243 pf pm
```

## 本版改动

0.2.1 不保存玩家选的「游戏内图像语言」，冷启动后总回到中文。0.2.2 在游戏内确认选择后，把它写进 `HKCU\Software\AgeReVerse\Photon` 下的 `PF`、`PM` 两个 DWORD（0 为日文，1 为中文），启动时先读这个值。没有这个值时，保留原来的中文默认。卸载补丁不会删除这两个值；需要时可以用 `reg delete HKCU\Software\AgeReVerse\Photon /f` 手动清除。

选日文时，启动声明和篇章横幅按资源身份和 SHA-256 从 Steam 原卷读取日文原图，补丁包里不附带日文原图。

存档和读档的空档位恢复原版的 `NO DATA`。原版只有这一条字，日文模式也显示英文；0.2.x 的资源卷里是译文「无数据」，运行库在档案文字送入原渲染器时，把完整的「无数据」换回 `NO DATA`，不区分文本语言。
