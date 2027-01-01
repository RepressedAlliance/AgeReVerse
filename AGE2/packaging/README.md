# AGE2 打包

[返回 AGE2](../README.md) · [打包工具](../tools/README.md#runtime运行时与打包) · [发布流程](../../docs/project/release-process.md)

这里放生成玩家安装包所需、但不是 Python 工具本身的东西。

| 目录 | 内容 |
| --- | --- |
| [`windows/`](windows/README.md) | Windows 安装器的 C# 源码（单作、整合包、君望统一安装器），以及安装器内嵌字体的来源记录（`*-source.txt`）。构建命令和安装、恢复流程见该目录说明 |
| [`steamdeck/`](steamdeck/README.md) | 君望的 SteamOS 桌面入口，调用同包的 Windows 安装器。构建时生成与该安装器匹配的启动脚本 |
| `releases/` | 每批公开发布的版本号配置，按日期命名。`2026-09-20.json` 对应五部作品的 BETA 0.2.0 批次（TDA01 为 0.3.2、TDA03 为 0.2.6），`2026-09-21.json` 对应随后的 BETA 0.2.1 批次（TDA01 为 0.3.3、TDA03 为 0.2.7） |

`releases/` 里的文件作为 `--versions` 参数交给 [`stage_packages.py`](../tools/runtime/stage_packages.py)，决定安装包清单里的版本号、Release tag 和标题；已发布批次的文件保留原样，作为历史记录，不要回头修改。

玩家下载的当前版本以[玩家版本索引](../../docs/player/release-index.json)和 [GitHub Releases](https://github.com/RepressedAlliance/AgeReVerse/releases) 为准。
