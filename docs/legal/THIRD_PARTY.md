# 第三方软件、前人工作与许可证边界

[返回文档中心](../README.md) · [贡献者与致谢](../project/CONTRIBUTORS.md) · [研究参考](../research/references.md)

本项目区分“学习设计”“依赖外部工具”和“复制代码”。除源码文件另行声明外，本仓库自写
代码按根目录 MIT License 维护；MIT 不自动覆盖翻译、游戏内容、字体、图片或发布包。

## 直接技术参考

| 项目 | 上游观察到的许可证 | 与本仓库的准确关系 |
| --- | --- | --- |
| [GARbro](https://github.com/morkt/GARbro/tree/b09ee4570ccb1daf6ac56710ee8934dc0b8baeb0) | MIT | `rUGP/tools/catalog/rio_inventory.py` 是 [`ArcFormats/rUGP/ArcRIO.cs`](https://github.com/morkt/GARbro/blob/b09ee4570ccb1daf6ac56710ee8934dc0b8baeb0/ArcFormats/rUGP/ArcRIO.cs) 的维护型 Python 移植；上游文件 SHA-256 为 `DEF71FDDD334C6DC2BD03671600A3F4C3987355CE9C2E579C32EF1F73FDB4AB5`，完整 morkt/MIT 声明保留在源码中。未附带 GARbro 二进制或游戏资源。 |
| [AFHook](https://github.com/eplightning/afhook/tree/3f613a097c07d3d9fb9969a130ea6d859b544f8a) | MIT | 提供 AGES/rUGP 制作端与游戏运行时分离的架构先例；Photon 运行时代码由本项目针对光子之花/光子旋律独立实现并严格锁定版本。 |
| [rugptools](https://github.com/osmium76/rugptools/tree/3ff587416e41eeeee7122fb122c90f7a36c409dd) | README 对原始部分提及 GPL；未观察到清晰的全仓许可证文件 | 用于 rUGP/alterdec 行为研究，包括 CRmti 探索所参考的 Cr6Ti 预测基础。因许可证边界不够明确，不复制源码。 |
| [FatePackageManager](https://github.com/DaZombieKiller/FatePackageManager/tree/080c2cac36391e2d2de473f8f8a841b08cf752dc) | MIT | AGE2 FPD v2 提取/实验性重封及 `Scrambler.cs` 密钥调度的主要参考。观察到的 `Scrambler.cs` SHA-256 为 `5AA8BCEFB9F2F1D14917FE11027B32FFFFD0A8C8C3F25C3AE8D690827EEAE33E`；本项目要求用户显式提供该上游文件，不复制第二份密钥表。 |

alterdec 与 RioX 也在[历史研究参考](../research/references.md)中留有记录。
其中 AFEditor 与 alterdec 的 Cr6Ti 编解码行为参考，明确记载于
[`cr6ti_encode.py`](../../rUGP/formats/images/cr6ti_encode.py)及
[`cr6ti_reference.py`](../../rUGP/formats/images/cr6ti_reference.py)的说明。
实际参考的 alterdec 副本提交及 RioX **1.2.143.810** 的文件身份、用途，已补充至
[光子之花／光子旋律技术来源分类](../research/photon/provenance.md)。RioX 原始下载渠道及部分历史资料的许可证边界仍未闭合；版本核实不代表取得源码或程序再分发许可，也不将 RioX 列为当前构建依赖。

## 随仓库附带的第三方源码

| 项目 | 许可证 | 用途 |
| --- | --- | --- |
| [zlib 1.3.1](https://github.com/madler/zlib/releases/tag/v1.3.1) | zlib License | `third_party/zlib/` 原样附带压缩用到的源码文件。`rUGP/native/` 的 rugp-tools 写 PNG 时用它压缩，输出与此前 Python 版的 `zlib.compress` 逐字节一致。来源、签名校验和每个文件的 SHA-256 见 [`third_party/zlib/INFO.md`](../../third_party/zlib/INFO.md)。 |

## 汉化思路来源

本项目最初参考了主任保护协会发布的
[Steam 版 Muv-Luv Alternative Total Eclipse 汉化补丁](https://www.moyu.moe/patch/5461/resource)
所展示的松散文件结构覆盖游戏资源的方法；这份启发让我们开始了汉化之路，谨致诚挚感谢。
后续资源提取、翻译、工具开发与补丁制作由本项目自行完成，具体技术参考分别列明。
历史 EGPACK 只读结构对照保留在[兼容性记录](../../AGE2/tools/egpack/README.md#兼容性)中。
根据项目发起者保存的沟通记录，对方允许发布本项目独立制作的
TDA 汉化，并要求在发布时致谢其提供汉化思路。该公开补丁页面同时禁止拆解、二次修改和
移植，因此本仓库不复制其补丁文件、译文、字体、图片或代码。

## 君望原译与可选社区 EER

木之允许在非商业、非官方的 Steam EE 及相关版本中文补丁中复用 LE 原译，并参与译文校对。完整旧译及调整后全文不作为公开 Git 数据表发布；必要校对样例、术语和技术工具与全文公开分开处理。私人邮件、聊天和内部审校附件不发布。

[Muv-Luv Verse](https://kiminozo.life/) 的社区 EER Patch 补全 EE 删减内容；制作署名 **Muv-Luv Verse Team · Lemonov · TotSamiyMisha**。本项目已获得其中文适配许可。EER 可选，上游包由玩家从原站获取，不在本仓库镜像。两项许可均不表示取得原作 IP 官方授权。原作版权归原权利人。

## 仓库与工作流参考

[thcrap](https://github.com/thpatch/thcrap)、
[07th-Mod python-patcher](https://github.com/07th-mod/python-patcher)、
[Committee of Zero SGHD Patch](https://github.com/CommitteeOfZero/sghd-patch)、
[Tsukihimates](https://github.com/Tsukihimates/Tsukihime-Translation)、
[VNTranslationTools](https://github.com/arcusmaximus/VNTranslationTools) 和
[Kuriimu2](https://github.com/FanTranslatorsInternational/Kuriimu2) 被用于研究仓库边界与
维护方式，不是直接依赖。吸收的做法包括：玩家/开发者分层、语言层、输入哈希、插件与
格式边界、生成物排除，以及文本/图片/字体/构建逻辑分开。

## 构建依赖

- Python 依赖分别固定在 `AGE2/requirements.txt`、`rUGP/requirements.txt` 和
  `localization/requirements.txt`；根开发文件汇总三者。
- Photon 原生构建使用 [Zig](https://ziglang.org/) 0.16.0，不将编译器提交到仓库。
- GitHub Actions 在 `.github/workflows/quality.yml` 中锁定到不可变提交。
- 字体是带许可证的 Release 输入；当前 Git 不追踪字体二进制，详见
  [`localization/fonts/`](../../localization/fonts/README.md)。

新增依赖必须记录准确版本、上游 URL、许可证、是否复制代码/数据，以及采用它的可复现
或安全理由。

## 图片制作使用的字体

七作汉化图片的字体来源、作者与许可集中在[图片字体致谢](../../localization/fonts/attribution.md)，[使用表](../../localization/fonts/images.md)区分实际制作、历史试样、被替换和局部未完成方案。除 Noto／思源／狮尾外，已补入霞鹜文楷 GB、得意黑、小赖、马善政等遗漏来源；楷体、宋体、MS Mincho、微软雅黑等 Windows 字体独立标明，不称作开源字体。

当前发布图逐项关联实际采用的字层与字体；本地在制另列狮尾 SemiBold、美呗嘿嘿体等输入。美呗依据作者使用声明维护，不能归入 OFL；Noto Sans 静态 700 则记录其可变字体来源与导出方式。同名文件、旧候选和生成替换不代替实际采用关系，详见上述用字表中的发布与在制清单。

新图与返修须同步[用字登记](../../localization/fonts/registration.md)。公开登记是项目的归纳与致谢要求；单纯渲染图片和分发字体软件的许可义务分别处理，随字体软件交付时保留其实际版权与完整许可，不能以本页替代。

## English summary

The project distinguishes design study, external dependencies and copied code.
Direct relationships and pinned upstream revisions are documented above; no
upstream game assets or ambiguously licensed source are silently vendored.
