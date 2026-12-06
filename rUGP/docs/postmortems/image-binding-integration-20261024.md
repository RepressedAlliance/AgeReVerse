# Photon 图片接入中的绑定遗漏

当前主线起点 `2059af9` 未包含历史 `e93f6db` 的两项修复：复用 decoder
地址时选择最新且仍与对象头一致的绑定，以及在 Surface 阶段把同对象、同
payload 的精确 selector 身份补回已有绑定。本次按相关逻辑恢复，没有覆盖
整个历史源文件。

PF 的显式 shared 图片另需 Translation 写入 lease；该扩展原在图片工作树的
本地 native 源码中。本次将取得、重验和释放接入 Cr6Ti／CRip008 的
prepare/commit。公开空表保留原有非 shared 行为，显式 generated 头提供实际
shared 身份。不能仅凭普通 PNG 表存在就授权 shared 图片写入。

PM 的特殊表数量由实际表决定；初始化检查稳定 ID、必需字段和重复 payload
键。Translation witness 仍限于索引 39..49；新增条目自身不能把 UNKNOWN
变成 Translation。

离线回归覆盖默认 50 项和本地 84 项 PM 配置、错误 witness／重复键／错误
稳定 ID 拒绝、PF／PM decoder 复用，以及 PF Load/Surface 177 项检查。
修复前源码对照重现拒绝或未写入；修复后相同检查通过。既有 PM production、
RUO 和 selector 生命周期回归也通过。

这些检查使用生产 C 代码与合成宿主，不执行原游戏 decoder。它们证明恢复的
机制及其拒绝条件，不能证明 G4095／S05496 当前实机问题的完整根因，也不能
替代最终 DLL、原 decoder、汇编 wrapper 与游玩现场的写入回读。
