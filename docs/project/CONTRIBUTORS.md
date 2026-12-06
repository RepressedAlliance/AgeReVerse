# 贡献者与致谢

[返回项目首页](../../README.md) · [参与贡献](CONTRIBUTING.md) · [第三方来源与许可证](../legal/THIRD_PARTY.md) · [研究参考](../research/references.md)

本页区分三件事：直接维护本项目的人、使用 AI 工具完成的受监督工作，以及提供公开技术
先例或汉化思路的前人项目。被致谢不等于其作者审核、认可或共同发布了本补丁。

## 项目维护

| 名称 | 贡献 |
| --- | --- |
| [RepressedAlliance](https://github.com/RepressedAlliance) / 压抑同盟 | 项目发起、翻译与术语决策、实机验证、资源整理、Release 发布，以及对所有公开内容的最终审核与责任 |

## AI 辅助贡献

| 工具 | 贡献范围 | 责任边界 |
| --- | --- | --- |
| [OpenAI Codex](https://openai.com/codex) | 在维护者指挥下协助仓库架构、代码实现、格式分析、日文语境翻译与逐项复核、术语整理、测试、文档、清单生成及故障复盘；包括光子之花／光子旋律 CRsa 漏提取字段审计和批注绑定修复 | AI 辅助工作与人工复核分别记录，不宣称完成未实际执行的人工听校或全路线验证；维护者负责最终审核与发布 |
| OpenAI 图像模型／GPT Image 系列 | 在部分图片工作中辅助生成无字底或候选视觉修改 | 仅是图片制作的一步；文案、布局、身份、像素检查和最终入包仍须人工审核，具体可复现边界见[图片工作流](../../Localization-MakeGamesSpeak/Images-MakeItLookNative/tools.md) |

GitHub 已为 OpenAI Codex 提供可识别的 [`@codex`](https://github.com/codex) 身份。由
Codex 实质参与且经维护者审核的提交使用：

```text
Co-authored-by: Codex <codex@openai.com>
```

这会把共同作者连接到真实 Codex 账号，使提交页和 Contributors 正确显示，而提交作者与
最终责任仍属于人类维护者。仅做轻微查询或没有形成提交内容时不机械添加署名。格式遵循
[GitHub 共同作者说明](https://docs.github.com/en/pull-requests/how-tos/commit-changes/creating-a-commit-with-multiple-authors)。

## 最初的汉化思路

我们从“主任保护协会”公开的
[Steam 版 Muv-Luv Alternative Total Eclipse 汉化实践](https://www.moyu.moe/patch/5461/resource)
中学到了 **通过松散文件结构覆盖游戏资源的方法**。
正是这份启发，让我们迈出了汉化的第一步，对此我们由衷感谢。

后续资源提取、翻译、工具开发与补丁制作由本项目自行完成。
对其他工具、代码和技术资料的使用或参考，按具体范围列在下文。
历史上另有对该补丁成品 EGPACK 的只读结构对照，见
[EGPACK 兼容性记录](../../AGE2/tools/egpack/README.md#兼容性)；该记录不代表使用了对方的译文或实现。

## 文本提供与校对

| 公开署名 | 已有记录确认的贡献 | 依据 |
| --- | --- | --- |
| ScRm | TDA00 审核与校对；各篇文本纠错与修订 | [TDA00 BETA 0.2.1 发布说明](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda00-BETA-0.2.1) |
| 骁飞、Tsubaki-G | 各篇文本纠错与修订 | [TDA01 BETA 0.3.3 发布说明](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-BETA-0.3.3) |
| ScRemilia、Tsubaki-G、X1AOFEI | TDA ParaTranz 已采用记录中的校对与修正 | [署名记录](../../Localization-MakeGamesSpeak/ParaTranz-KeepImprovingTogether/tda/contributors.json)与[同步说明](../../Localization-MakeGamesSpeak/ParaTranz-KeepImprovingTogether/README.md) |
| 柚子コショウ | 光子之花／光子旋律校对、用词与称呼反馈及修正建议 | [BETA 0.1.2 校对更新](photon-beta012-proofreading.md) |
| 红桃皇后假说 | 为光子之花《樱花盛开之前》提供部分文本 | [贡献范围说明](../research/photon/README.md)；现有证据不支持把全章条数计为其贡献 |
| 子冰 | 对 TDA01 提供反馈 | [TDA01 beta0.2.2 发布说明](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-beta0.2.2) |

各行保留其来源中的公开署名，不据相似名字擅自合并身份，也不将名单视为去重人数。木之的君望协助及技术前人的贡献分别见下文。
部分文本经过校对不代表全篇完成日中人工校对，也不表示所有修改已进入历史下载包。

## rUGP／AGES 技术前人

| 项目 | 本项目具体受益 |
| --- | --- |
| [GARbro](https://github.com/morkt/GARbro) | 提供 RIO/ICI 目录读取先例；本项目的 Python 目录读取器明确移植其 MIT 许可的 `ArcRIO.cs` 思路并保留完整版权声明。GARbro 负责“找到对象”，不是 Photon 万能重封工具。 |
| [AFHook／AFEditor](https://github.com/eplightning/afhook) | 提供“补丁制作工具与实机运行时分离”的 AGES/rUGP Hook 架构先例，以及 Cr6Ti C++ 解码与 C# 编解码行为参考；光子之花/光子旋律的版本门、字体和图片运行时由本项目按自身目标重新实现。 |
| [rugptools](https://github.com/osmium76/rugptools) | 提供历史 rUGP、alterdec 与对象行为术语参考；因仓库整体许可证边界不够明确，本项目不复制其源码。 |
| alterdec | 早期 rUGP 对象与图片行为资料；Cr6Ti 编码器和独立回读器明确记录了其 C++ 解码行为与状态机参考。 |
| RioX／muzhi | 已核实实际参考版本 **1.2.143.810**（随包 readme 日期 2013-10-08）；反汇编用于 CRmti 位流、整数、行范围、透明段及颜色预测规则。原始下载渠道未查实；不列作当前构建依赖。 |

光子之花／光子旋律各组件的直接移植、参考适配和本项目实现，详细请见[技术来源分类与完整蓝图](../research/photon/README.md)，其中列出实际版本、哈希、七阶段路线及正式包构成。

上述参考的仓库证据见[研究参考](../research/references.md)、
[Cr6Ti 编码器说明](../../rUGP/formats/images/cr6ti_encode.py)和
[独立回读器说明](../../rUGP/formats/images/cr6ti_reference.py)。

CRsa/CVM 边界、8311、RUO 使用限制、Cr6Ti/CRip007/CRip008 编码、42 个
shared/common 端点和光子之花/光子旋律 1,490 图闭环均由本项目针对自己的样本继续实验、测试和实机
验证；参考前人入口不等于照抄最终实现。

## AGE2／FPD 前人

| 项目 | 本项目具体受益 |
| --- | --- |
| [FatePackageManager](https://github.com/DaZombieKiller/FatePackageManager) | 主要参考 FPD v2／`pack.bin` 结构、提取流程和 `Scrambler.cs` 密钥调度；本项目增加严格边界、路径、哈希检查，并采用 LocalAppData 松散覆盖而非声称完成通用 `pack.bin` 重封。 |

## 仓库与工作流参考

本项目还研究了 [thcrap](https://github.com/thpatch/thcrap)、
[07th-Mod python-patcher](https://github.com/07th-mod/python-patcher)、
[Committee of Zero SGHD Patch](https://github.com/CommitteeOfZero/sghd-patch)、
[Tsukihimates](https://github.com/Tsukihimates/Tsukihime-Translation)、
[VNTranslationTools](https://github.com/arcusmaximus/VNTranslationTools) 与
[Kuriimu2](https://github.com/FanTranslatorsInternational/Kuriimu2)。采用的主要经验是玩家与
开发者入口分离、语言分层、输入哈希、格式/运行时边界、生成物不进入 Git，以及文本、
图片、字体和构建逻辑清晰归类。

## 君望旧译与校对协助

本次君望中文化承接 **木之** 的 LE 汉化，感谢其原译、旧译纠错审核及新增／调整文本的全文校对；**压抑同盟** 负责译文修订、移植、图片制作与统筹。感谢 **Muv-Luv Verse Team · Lemonov · TotSamiyMisha** 制作补全 EE 删减内容的可选社区 EER Patch，并允许中文适配。[君望 1.0.0「再会」](../../AGE2/games/kiminozo/README.md)支持 EE／EER 1.0／AEC+。完整旧译、调整后全文、私人通信和内部审校附件不在公开 Git 中发布。

测试与反馈：**垃圾站麻婆、一般路过咖喱**。

## 玩家测试与反馈（âgeReVerse 反馈交流群）

感谢反馈群里的玩家。下面列出能在群聊记录里核实到具体反馈、测试或资料的群友，统计范围为 2026 年 6 月 17 日至 12 月 5 日（北京时间）的全部群聊记录，按导出记录逐条核对。名字优先用本人给的公开署名，其余用群内显示名；上文已列出的玩家不再重复。

| 名字 | 贡献 |
| --- | --- |
| olivie | 指出君望 EE／EER 片尾职员表遗漏和 CG 鉴赏异常，自行测试、校对开场并提供对照 |
| 网格 | 实测四条线，报告后日谈显示问题和贴图异常 |
| 本堂沙也加 | 早期试跑补丁；报告君望 EER 萤结局图片漏读，已修复 |
| Azathoth | 指出 tama 人名应译为「小珠」 |
| 栩 | 反馈帝都燃烧篇全屏问题，并实测从 Steam 大屏幕模式进入可以规避 |
| 优优123 | 截图指出对白断行异常（人名中的〈2060〉被拆行） |
| chang | 反馈光子之花正文和注音缺字，已补齐 11 个字 |
| 一碗酒 | 报告光子之花《樱花盛开之前》通关后重选章节汉化失效 |
| Konia1234 | 建议在安装说明里写明安装前应选日文还是英文 |
| logos | 报告 TDA01 打补丁后新游戏和读档都进不去；又发现 TDA03 标题界面误用了 ATE 的图片 |
| UI | 提供 TDA01《Chicken Divers》《Rain Dancers》和光子旋律《憧憬》等篇的翻译与换行资料 |
| 一般路过 | 反复测试 TDA03 中文下成就不解锁的问题，帮助确认是补丁导致 |
| 释怀 | 截图指出人名竖排和换行两处排版错误 |
| 异世界反卷总局重☁️万 | 提交光子旋律截图和三处脚本定位，帮助查出构建时误加回的控制符 |
| 酒醉胜似百合花 | 报告 TDA03 一处译文异常，并定位到具体文本条目 |
| 歪比巴卜 | 截图指出 TDA01 前期有译文没有覆盖 |
| 修助 | 对比两种浏览器下载帝都燃烧篇补丁的情况并提供报错材料，实测确认群文件版能安装、能显示中文 |
| 朝昔予 | 提供 TDA 片尾曲作参考，帮忙把光子旋律缺字幕的位置定位到《再诞》结尾 |
| 塞特 | 实测光子旋律，独立确认《再诞》结尾缺字幕 |
| 打工战士 | 实测光子之花，报告最后一个成就不解锁 |
| TOKI | 发来游戏内字幕截图，建议更换字体 |

希望修改显示名、加链接或不公开名字，请在 Issue 里说明。

## 待维护者补充的人类贡献

下列名单由项目维护者核对本人希望公开的名字和链接后继续补充：

- 部分译文提供者；
- 日文、中文和术语校对者；
- 提供有效截图、章节定位与复现步骤的玩家反馈者；
- 图片文案、无字底、排版和字体测试贡献者；
- 代码、文档、安装器和多语言移植贡献者。

如果希望被列出、修改署名或匿名，请在 Issue/PR 中说明显示名称、链接和贡献范围；不要
未经本人同意公开私人账号或聊天截图。

## TDA ParaTranz 校对贡献

此次带入此前确认的人工优先改文，感谢 ScRemilia、Tsubaki-G、X1AOFEI 及维护者参与校对。
逐项采用记录见 `Localization-MakeGamesSpeak/ParaTranz-KeepImprovingTogether/tda/first-merge-decisions.json`，计数及署名依据见
`Localization-MakeGamesSpeak/ParaTranz-KeepImprovingTogether/tda/contributors.json`。计数可以重叠，不表示独占作者权或全篇已审核。

## English summary

[RepressedAlliance](https://github.com/RepressedAlliance) / 压抑同盟 is the human maintainer and final reviewer. Material
OpenAI Codex work is disclosed with the GitHub-recognized
`Co-authored-by: Codex <codex@openai.com>` trailer. The project warmly thanks
主任保护协会 for the AGE2 loose-file overlay approach that began this patch-making
journey, and credits the listed upstream tools for their narrowly described
technical precedents. Players in the âgeReVerse QQ feedback group who reported
bugs, tested builds or supplied material are listed above, under the public
names they chose where available and otherwise their group display names.
