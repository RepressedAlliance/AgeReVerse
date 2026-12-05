# AGE2：TDA 帝都燃烧与君望

[返回首页](../README.md) · [游戏与汉化资产](games/README.md) · [工具](tools/) · [工作流](docs/workflow.md) · [问题复盘](docs/postmortems/README.md) · [测试](tests/)

这里负责较新的 AGE2 移植体系，与 [rUGP](../rUGP/README.md) 完全独立。当前包括 THE DAY AFTER episode:00–03、The Imperial Capital Burns／帝都燃烧篇，以及[君望 Steam EE／可选社区 EER 1.0／AEC+](games/kiminozo/README.md)。君望已发布 1.0.0「再会」，采用独立的文本、图片、字体配置和统一安装器；各作具体支持范围分别以 Release 为准。

## 独立中文通道与运行时修正

[中文运行时技术说明](runtime/README.md)介绍中文语言通道、独立图片与
字体选择、正文排版保护、语言切换缓存以及存档中文摘要修正；
[Windows 安装工具](packaging/windows/README.md)提供版本校验、程序差分和安装恢复。
源码组件与玩家发布版分别维护，适用版本及尚需确认的内容见[使用范围](docs/limitations.md)。

## 先看懂资源层级

```text
pack.bin                         FPD 外层容器（TDA00 为 v1，其余已支持样本为 v2）
└─ root/assets/...
   ├─ localized/*.egpack        多语言正文与结构字段
   ├─ gui/**/*.webp             可直接查看的图片
   ├─ uistring.epk              单独加密的 UI 字符串
   └─ 字体、配置、XML 等

%LOCALAPPDATA%/ancr/<游戏>/data/root/...
└─ 保持相同相对路径的松散覆盖文件；游戏优先于 pack.bin 读取
```

FPD 与 EGPACK 是两层不同格式：先从 `pack.bin` 的 FPD 目录找到文件，再解析具体 EGPACK 的语言槽。现有补丁不修改原始 `pack.bin`，而是安装少量松散覆盖文件。

## 游戏与核心汉化资产

| 游戏 | 文本与术语 | 现行简体中文图片 | 历史图片清单 |
| --- | --- | --- | --- |
| TDA00 | [`games/tda00/translations/`](games/tda00/translations/) | [61 张](games/tda00/images/zh-Hans/README.md) | [beta0.1](games/tda00/images/release-inventory.json) |
| TDA01 | [`games/tda01/translations/`](games/tda01/translations/) | [136 张](games/tda01/images/zh-Hans/README.md) | [beta0.2.2](games/tda01/images/release-inventory.json) |
| TDA02 | [`games/tda02/translations/`](games/tda02/translations/) | [121 张](games/tda02/images/zh-Hans/README.md) | [beta0.1](games/tda02/images/release-inventory.json) |
| TDA03 | [`games/tda03/translations/`](games/tda03/translations/) | [140 张](games/tda03/images/zh-Hans/README.md) | [beta0.1.6](games/tda03/images/release-inventory.json) |
| 帝都燃烧篇 | [正文、选项、说话人、UI](games/imperial-capital-burns/translations/)与[作内术语](../Localization-MakeGamesSpeak/Glossaries-KeepItConsistent/imperial-capital-burns.ja-zh-Hans.csv) | [2,675 张](games/imperial-capital-burns/images/zh-Hans/README.md) | [beta0.1](games/imperial-capital-burns/images/release-inventory.json) |
| 君望及附加篇 | [文本公开范围](games/kiminozo/translations/)与[术语、基线](games/kiminozo/terminology/) | [UI、图片与字体](games/kiminozo/images/) | [1.0.0「再会」](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/kiminozo-1.0.0) |

五作的中文成品和逐图索引随游戏放在 `images/zh-Hans/`。表中按实际资源路径计数，同样的图可能出现在多个路径。君望的图片与字体另有维护说明及发布清单。公开表、旧分支与历史发布载荷之间的差异见[快照与发布兼容性](evidence/translations/snapshots/compatibility.md)。

## 工具按层分开

- [`tools/fpd/`](tools/fpd/)：读取和筛选提取 FPD；密钥调度参考 FatePackageManager 的 `Scrambler.cs`。
- [`tools/egpack/`](tools/egpack/)：导出语言字段、按准确槽位写回并验证允许变化的字节。
- [`tools/text/`](tools/text/)：把私有原文审校表导出为以哈希绑定的公开翻译表；它不是 EGPACK 写入器。
- [`tools/uistring/`](tools/uistring/)：修改已经解密的 UI 数据；不负责 FSNr EPK 解密。
- [`tools/font/`](tools/font/)：记录已淘汰的字形替换方案，并连接到通用字体覆盖检查。
- [`tools/images/`](tools/README.md#images图片排字)：UI 副标题、操作说明、剧情字卡、开场声明页等图片排字。
- [`tools/runtime/`](tools/README.md#runtime运行时与打包)：运行时脚本组装、程序差分、候选包整理和安装器打包。

其余目录：[`localization/`](localization/README.md) 保存 TDA00—03 的界面文字表，[`packaging/`](packaging/README.md) 保存安装器源码和各批发布的版本号配置，[`evidence/`](evidence/README.md) 保存译文快照和复核清单，[`docs/`](docs/README.md) 是技术文档索引，[`tests/`](tests/README.md) 说明各组测试覆盖什么。

完整步骤、质量门与依据分别见[工作流](docs/workflow.md)、[架构](docs/architecture.md)、[质量检查](docs/quality.md)和[来源说明](docs/provenance.md)。

## 测试

在仓库根目录运行：

```powershell
python -m pip install -r AGE2/requirements.txt
python -m unittest discover -s AGE2/tests -p "test_*.py" -v
```

测试只使用合成数据，不需要安装游戏。它证明被覆盖的格式分支，不代替真实版本、字体、图片与全路线实机验证。

## English summary

This directory contains AGE2-specific text, indexed Simplified Chinese images for five games, FPD/EGPACK tooling, the loose-overlay workflow, tests, evidence, and postmortems. Inventories for the 730 WebP paths in the five historical releases remain available. It is independent
from `rUGP/`; start with the [game index](games/README.md).
