# 文本、术语、图片与字体资产地图

[返回研究入口](README.md) · [English](../en/asset-map.md) ·
[通用本地化工作区](../../Localization-MakeGamesSpeak/README.md) ·
[内容与发布政策](../project/asset-and-release-policy.md)

本页回答两个问题：项目真正可维护的文字、图片和字体资料在哪里，以及为什么它们没有
全部堆进 `Localization-MakeGamesSpeak/`。

## 归类规则

| 内容 | 公开位置 | 原因 |
| --- | --- | --- |
| 两轮翻译方法、审核状态、语言命名、共用术语、图片与字体通用工具 | `Localization-MakeGamesSpeak/` | 不依赖某个引擎或某个资源槽，可由其他语言和其他游戏复用 |
| 某作正文、选项、说话人、UI 译文和作内术语 | `AGE2/games/<game>/` 或 `rUGP/games/<game>/` | 稳定 ID、源哈希、场景、语言槽和写回契约都绑定具体游戏 |
| 某作图片文案、路径、尺寸、源图锁和成品身份 | 对应游戏的 `images/`；跨光子之花/光子旋律的联合权威放 `rUGP/evidence/photon/` | 图片是否显示由游戏路径、父对象、语言端点和编码共同决定，不能脱离引擎保存 |
| FPD、EGPACK、ICI、RIO、CRsa、RUO、Cr6Ti、CRip 和 Hook | 对应的 `AGE2/` 或 `rUGP/` | 这些是完全不同的格式与运行时体系 |
| 七作已审定的中文成品图 | 各作 `images/zh-Hans/` 和 `images-index.csv` | 在 GitHub 逐张查看、查历史和提交修订 |
| 玩家安装包 | GitHub Releases | 按版本下载安装 |
| 完整官方原文、原始图片、游戏容器、临时候选、失败批次、模型原始响应 | 贡献者本地、受 `.gitignore` 保护的 `work/` 等目录 | 合法输入和制作中间物不是公开项目资产；可复现结论应提升为工具、清单、配方或复盘 |

因此，**原始日文文本和原始图片不应搬进 `Localization-MakeGamesSpeak/`**。公开表使用稳定 ID 和源字段
SHA-256；制作者从自己合法拥有的游戏重新提取日文/源图，在本地按哈希连接。这样既能
复现工作，也不会把公开仓库变成游戏原始资源镜像。

## 当前公开文字

| 游戏 | 可维护文字入口 | 当前规模与用途 |
| --- | --- | --- |
| TDA00 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda00/translations/ja-zh-Hans.csv) | 3,713 行，含稳定 ID、场景、说话人、源哈希、中文与审核状态 |
| TDA01 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda01/translations/ja-zh-Hans.csv) | 8,565 行 |
| TDA02 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda02/translations/ja-zh-Hans.csv) | 6,589 行 |
| TDA03 | [`translations/ja-zh-Hans.csv`](../../AGE2/games/tda03/translations/ja-zh-Hans.csv) | 6,913 行 |
| 帝都燃烧篇 | [`translations/`](../../AGE2/games/imperial-capital-burns/translations/) | 5,564 行正文，另有 21 行辅助文字、18 个选项、91 个说话人和 UI 字符串表 |
| 光子之花 | [`translations/`](../../rUGP/games/photonflowers/translations/) | 当前 13,025 条章节／系统中文记录；旧审校与精确绑定另作历史证据 |
| 光子旋律 | [`translations/`](../../rUGP/games/photonmelodies/translations/) | 当前 44,698 条章节／系统中文记录；旧审校与精确绑定另作历史证据 |
| 君望 EE／可选 EER／AEC+ | [文本维护位置](../../AGE2/games/kiminozo/translations/README.md) · [术语与基线](../../AGE2/games/kiminozo/terminology/README.md) | 人工校对完成；完整正文按许可约定不公开 |

这些计数描述公开表中的记录，不自动等于“独立台词数”“全部已实机通过”或“可直接
写回”。每个游戏 README 会说明其表是审校来源、精确 writer 输入还是历史快照。

共用系列术语放在
[`Localization-MakeGamesSpeak/Glossaries-KeepItConsistent/muv-luv.ja-zh-Hans.csv`](../../Localization-MakeGamesSpeak/Glossaries-KeepItConsistent/muv-luv.ja-zh-Hans.csv)；
只在单作成立的术语跟随游戏，例如
[帝都燃烧篇术语](../../Localization-MakeGamesSpeak/Glossaries-KeepItConsistent/imperial-capital-burns.ja-zh-Hans.csv)。

## 当前公开图片资料

| 游戏 | 图片基线 | 中文成品目录 |
| --- | --- | --- |
| TDA00 | BETA 0.3.0 · 61 张 | [浏览图片和逐图索引](../../AGE2/games/tda00/images/zh-Hans/README.md) |
| TDA01 | BETA 0.4.0 · 136 张 | [浏览图片和逐图索引](../../AGE2/games/tda01/images/zh-Hans/README.md) |
| TDA02 | BETA 0.3.0 · 121 张 | [浏览图片和逐图索引](../../AGE2/games/tda02/images/zh-Hans/README.md) |
| TDA03 | BETA 0.3.0 · 140 张 | [浏览图片和逐图索引](../../AGE2/games/tda03/images/zh-Hans/README.md) |
| 帝都燃烧篇 | BETA 0.3.0 · 2,675 张 | [浏览图片和逐图索引](../../AGE2/games/imperial-capital-burns/images/zh-Hans/README.md) |
| 光子之花 | BETA 0.2.0 · 1,303 张 | [浏览图片和逐图索引](../../rUGP/games/photonflowers/images/zh-Hans/README.md) |
| 光子旋律 | BETA 0.2.0 · 1,772 张 | [浏览图片和逐图索引](../../rUGP/games/photonmelodies/images/zh-Hans/README.md) |
| 君望 EE／可选 EER／AEC+ | 1.0.0「再会」 | [UI、图片与字体维护说明](../../AGE2/games/kiminozo/images/README.md) |

七作合计 6,208 个现行中文成品路径。成品沿用游戏内相对路径和补丁编码。换图的 PR 请列出图片路径、修改原因、字体并更新逐图索引，检验格式、大小及 SHA-256 的规则见 [CI 检查](../project/ci-checks.md)。

五个 AGE2 历史包另有 730 个 WebP 路径。Photon V6 的 1,490 项是[历史研究清单](../../rUGP/evidence/photon/images/README.md)，其中仍有 19 项官方来源同字节图待整改。

图片制作的长期可维护内容不是某次批次目录，而是：资源身份、源哈希、中文文案、无字底
权威、字体和排版参数、允许变化区域、输出哈希与审核结论。完整方法见
[图片本地化工作流](../../Localization-MakeGamesSpeak/Images-MakeItLookNative/README.md)。字体按游戏运行时／图片制作集中于[字体目录](../../Localization-MakeGamesSpeak/Fonts-ThatFitTheGame/README.md)，术语取舍、源槽关联与原文保留实例见[本地化参考](localization/README.md)。

## 字体

字体的共用选择、许可证、来源和字形覆盖规则放在
[`Localization-MakeGamesSpeak/Fonts-ThatFitTheGame/`](../../Localization-MakeGamesSpeak/Fonts-ThatFitTheGame/README.md)。具体游戏如何选中字体仍属于
引擎层：AGE2 要验证松散路径和配置，rUGP 要验证注册、家族替换、GDI 请求和版本门。

仓库不收来源不明的字体二进制。允许再分发的字体应连同完整许可证、上游版本、SHA-256、
修改/子集化命令和覆盖报告一起进入 Release。

## 新语言从哪里开始

1. 阅读[完整工作流](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.md)或
   [English workflow](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md)。
2. 按[新语言指南](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/new-locale.md)建立 `ko`、`ru` 等独立目标。
3. 从合法游戏本地提取源文字/源图并按公开哈希连接，不把中文改名成新语言源表。
4. 把目标语言译文和作内图片文案放回对应游戏目录；把可跨游戏复用的新规则或工具贡献到
   `Localization-MakeGamesSpeak/`。
