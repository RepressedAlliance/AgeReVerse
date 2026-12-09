# 光子 BETA 0.2.2 运行库复现

本目录记录光子之花 PF、光子旋律 PM BETA 0.2.2 安装器里 `Ages3ResT.dll` 的构建方法。0.2.2 以正式 0.2.1 为基线，只改运行库 DLL、安装器的嵌入清单和封签；其余载荷成员和 0.2.1 逐字节相同。

| 作品 | 运行库 SHA-256 |
| --- | --- |
| 光子之花 PF BETA 0.2.2 | `EC54D1F04750A33DE5760E5521DCEED5DFB76E95EE1AA2F6FAD4AA3303E8D4D9` |
| 光子旋律 PM BETA 0.2.2 | `657787EE1F03F8FFD941071624159FBBC10C9C7471D96C1FDF83311EC131DA0A` |

构建源码提交为 `ad71e9d0458b8c8a78e8df5c5050661482e50349`。从这个提交按下面的步骤重新构建，得到的两个 DLL 和上表逐字节相同（2026-12-10 复核）。安装器和 ZIP 里带文件时间，重新构建时摘要会不同；正式附件用的是实机验收过的那份，摘要见各作的发布清单。

## 准备

需要 Windows、Python 3.12、Git、Zig 0.16.0（Windows x86-64 版）和 .NET Framework 4 的 `csc.exe`（`C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe`）。用环境变量 `PHOTON_ZIG` 指定 `zig.exe` 的路径（不设时用 PATH 里的 `zig`），`candidate.py` 会按 `photon-beta-0.1.3/pins.json` 核对它的 SHA-256。

两份脚本按固定的目录布局查找输入。先建一个空的工作目录 `W`，然后：

1. 把本仓库检出到 `W\repo`，切到上面的源码提交。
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
python candidate.py out ad71e9d0458b8c8a78e8df5c5050661482e50349 pf pm
```

- `prepare.py`：解出并校验 0.2.0、0.2.1 的安装器和 DLL，再用 0.2.1 源码里的 `photon-beta-0.1.3/rebuild.py` 重建 0.1.3 底包 DLL 和 0.2.0 对照 DLL，放在 `W\build\controls`。
- `candidate.py`：把 0.2.1 的链接输入和本仓库当前的运行库改动合到一起，用固定的 Zig 编译，按 0.1.3 的做法写回只读段里的图片摘要，得到 0.2.2 的 DLL；然后重新封装安装器载荷，用 0.2.1 的安装器源码编出安装器，生成 ZIP、发布清单和 `SHA256SUMS`。每一步都校验输入和结果的摘要。

输出在 `W\build\out\pf`、`W\build\out\pm`，DLL 是其中的 `Ages3ResT.dll`。

## 本版改动

0.2.1 不保存玩家选的「游戏内图像语言」，冷启动后总回到中文。0.2.2 在游戏内确认选择后，把它写进 `HKCU\Software\AgeReVerse\Photon` 下的 `PF`、`PM` 两个 DWORD（0 为日文，1 为中文），启动时先读这个值。没有这个值时，保留原来的中文默认。卸载补丁不会删除这两个值；需要时可以用 `reg delete HKCU\Software\AgeReVerse\Photon /f` 手动清除。

选日文时，启动声明和篇章横幅按资源身份和 SHA-256 从 Steam 原卷读取日文原图，补丁包里不附带日文原图。
