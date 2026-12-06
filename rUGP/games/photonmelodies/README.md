# 光子旋律（PM）Steam 简体中文汉化补丁

[Muv-Luv photonmelodies♮](https://store.steampowered.com/app/889710/)／マブラヴ photonmelodies♮。AgeReVerse · 压抑同盟作品项目。

[返回 rUGP 游戏](../README.md) · [项目清单](project.toml) · [文本](translations/) · [术语与基线](terminology/README.md) · [图片](images/) · [完整工作流](../../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.md)

- Steam App ID：`889710`
- 目标语言：简体中文（`zh-Hans`）
- 玩家包：已发布 [BETA 0.2.0](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.0)
- 最新章节编辑表：44,698 条（包含系统文本与补提取消息）
- 历史已审校文本：Adoration + Resurrection 8,407 行、时空碎片 36,176 行，共 44,583 行
- 当前精确运行时绑定表：151 行
- Photon 图片权威：光子旋律 854 项

剧情视频另有《再诞》[开头／结尾字幕](video-localization/README.md)和
《时空的欠片》[两版回顾标题](../../docs/story-video-labels.md)。这些制作成果未包含在
BETA 0.1.2 中；BETA 0.2.0 已汉化《时空的欠片》回顾影片和《再诞》片尾动画中的说明，详见发布说明。接入方式见[视频接入规划](../../packaging/video-integration-plan.md)。

[按章节命名的 CSV](translations/README.md) 是最新人工编辑入口。
`text-data/history/reviewed/` 保留早期审校中文、稳定 ID 和日文源哈希，作为封存证据，不再人工编辑。
`text-data/runtime/zh-Hans.csv` 仍是原有 151 行生产绑定契约，包含对象偏移、容量、精确运行时
值、控制符和写入路线。章节 CSV 读取接口不会把审校文本自动变成可安全写回的原生字段。

光子旋律的 CRsa 路线暴露了 AGES Internal Error 8311：带长度的 CString 内混入 `U+0000`
会被运行时拒绝，即使静态结构和校验和都正确。根因与修复保存在
[8311 复盘](../../docs/postmortems/error-8311.md)。图片使用光子之花/光子旋律共用清单，但光子旋律的
多个 RIO 分卷、shared/common 端点与运行时表面替换必须单独验证。

原生 CRsa 写回还有一条独立边界：后续分卷中的记录即使做内容完全相同的
RUO 重定向，实机仍会触发 `InternalError(831)`；相同字节写回原分卷的固定范围则通过。
因此光子旋律原生 CRsa 不再由 RUO 构建器输出，而由
[`build_crsa_native_volume_patch.py`](../../tools/text/build_crsa_native_volume_patch.py)
从哈希锁定的干净原卷生成新分卷副本，发布时再转换为安装用区段补丁。当前玩家安装器不创建备份，可移除汉化文件；恢复原版按玩家指南操作。
写回方式、适用范围和 831／8311 的区别见
[CRsa 原生写回](../../docs/postmortems/crsa-writeback.md)。

玩家包已发布 BETA 0.2.0，安装、恢复及已知问题见[玩家指南](../../../docs/player/README.md)。
源码组件本身不等于安装包；当前发布不代表全路线已人工遍历，后续构建仍需独立验证。

## 校对与致谢

感谢 **柚子コショウ** 参与本作校对、提出用词与称呼问题并提供修正建议；详见[BETA 0.1.2 更新记录](../../../docs/project/photon-beta012-proofreading.md)。
项目维护、技术参考与其他贡献见[贡献者总表](../../../docs/project/CONTRIBUTORS.md)。

## English summary

光子旋律 has 44,698 latest review entries in chapter CSVs, a sealed legacy
44,583-row review dataset, 151 existing runtime contracts and 854 image authorities.
Error 8311 and multi-volume native writing remain distinct from CSV organization.
