# PM／PF 图片接入与隔离构建

统一入口是 `python -m rUGP.tools.images.integrate_bundle`。它接受本次明确采用
的稳定 ID 与完整物理目标合同，输出新的本地图片测试目录。PNG、有效生成表、
CRmt／RUO 替换和 manifest 来自同一组 resolved rows。它不安装、发布或构建
新的整合玩家补丁，也不把离线通过标成游戏显示成功。

## 输入与基线

使用 `photon-image-integration/v1` JSON。私有路径、图片和原档不提交 Git。
根对象字段如下：

| 字段 | 含义 |
| --- | --- |
| `scope_ids` | 本次明确处理的稳定 ID；与 rows 恰好对应，不代表全图库完成 |
| `unresolved` | 必须为空；不能带着冲突或缺目标继续 |
| `baseline.id` | 实际包或明确测试快照的名称 |
| `baseline.anchors` | 可核对的实际 DLL／包索引／表定位证据，均用 path＋sha256 锁定 |
| `baseline.files` | 显式列出的图片／RUO：game、target、path、sha256 |
| `baseline.generated` | 按 pf／pm 分组的头文件列表：target、path、sha256 |
| `rows` | 本次采用或明确继承的逻辑图片与全部必需物理目标 |
| `runtime` | 可选的 speaker_color_candidate、pm_font_candidate、diagnostic_native_trace；只作用于本次构建 |

默认 Git 生成表是 sealed 历史配置，不能冒充 BETA012 实包。BETA012 继承
BETA011 的图片／runtime；应复用实际 DLL 表定位结果与对应 PNG。退役条目按
实际生效表处理，不把两个已退役目标重新报成遗漏。`anchors` 的内容摘要只证明
指定证据未变；表定位与包之间的来源结论仍需对应审计，名称本身不能证明。

可先冻结指定配置及其实际包 PNG，不查浏览分类或文件时间：

```powershell
python -m rUGP.tools.images.freeze_image_baseline --id 'explicit package snapshot' --generated-root 'pm=X:/inputs/generated/pm' --asset-root 'pm=X:/actual-package/files' --asset-root 'pm=X:/declared-image-delta/files' --output 'X:/inputs/baseline.json'
```

每个有效表目标都必须找到尺寸、PNG 摘要和 RGBA 摘要完全匹配的文件。不会按
尺寸或内容相似度寻找原生身份。将结果放到合同的 `baseline`，并附本次所需的
实际包证据 anchors；RUO 单独显式追加。该工具仅冻结声明快照，不自动证明
它与某 DLL 的表关系。

## 采用行

每行必须有 `id`、`decision`、`required_targets` 和 `targets`。`decision`
包含 `action`（adopt／inherit／defer）和可追溯的 `evidence`。adopt 使用
`selected={path,sha256,size:[w,h]}`。inherit／defer 保留已锁定基线，报告
`adoption_applied=false`；不会声称当前新稿已接入。

历史批准只有 URL／label／size 而没有当时内容 hash 时，保留批准，明确记录
`historical_content_hash_available=false`。本次冻结的 hash 绑定本次输入，
不追认为历史批准的内容 hash。图片聊天的新采用决定应显式更新指针；不按
mtime、“静态PNG”等浏览 family、旧 manifest 的 draft 状态猜测采用。

普通／特殊 PNG target 的必需字段：

| 字段 | 合同 |
| --- | --- |
| `game,path,transport` | pf／pm，准确包路径，ordinary／special |
| `integration,binding_evidence` | existing／new；明确原入口依据和新增接入状态 |
| `previous.sha256` | 本次替换前目标 PNG 的准确基线摘要 |
| `identity` | source_asset_id、archive、codec、record、payload |
| `identity.record` | path、offset、bytes、sha256；独立提取记录另给 archive_offset |
| `identity.payload` | record 内 offset、bytes、fnv1a64、sha256 |
| `language` | mode（translation／shared）、准确 context；PM special 另给 translation_witness |
| `placement` | size、clip（null，保持完整源图，实际裁切仍由原 decoder 参数处理）、alpha（straight-rgba） |
| `stable_identity` | PM special 表中的实际稳定 ID |

`required_targets` 的每项为 `game:path`，必须与 targets 完全一致。语言、状态、
尺寸、clip、alpha、父几何或资源身份变化是新接入，不能沿用只换稿的结论。
入口替换明确配置中已声明的普通／特殊绑定；新增绑定使用[显式注册合同](resource-integration.md)，不自动发明新路由。新增
绑定先提供源身份与静态路由证据，再以 new 状态验证；它
仍然不能因文件齐全升级为实机通过。

PM 的 shared Cr6Ti 使用 special selector。PF shared 普通目标和 PM shared
CRip008 普通目标都必须完整匹配本作生成表的 codec／长度／FNV／SHA。只在当前
图像语言为 Translation 时取得写入租约，提交前复核语言代次和载荷。PM 的特殊
payload、source、context、stable 身份均交叉核对，witness 固定为索引 39..49。
G4095 的 stable 79 和 S05496 的 stable 84 都不是 witness，自身加载不能解除 UNKNOWN。

逻辑 source 与物理 Translation record 不同时，`physical_source_asset_id` 必须
给出实际归档位置，`physical_binding_evidence` 锁定原始证据和准确 JSON pointer。
旧 special57 证据逐项比对其完整 endpoint；11 条教程 witness 则使用
`kind=pm-tutorial-translation-field`，只接受已有 v2 教程路由中的准确逻辑／物理
端点、语言关系及完整 payload 身份。两者都仍读取当前 record 并核对全部
payload 字节，不能把逻辑 alias 的另一份压缩流当作输入。

旧 PM CRip008 special PNG 是保留入口，不属于 Cr6Ti selector。只有实际选用的
PM 源码明确启用 ordinary table、固定 payload 和尺寸吻合，且同一采用行包含
完全相同 payload 的 Translation ordinary 入口时，才允许保留并更新该旧 PNG。
报告将它记为 `dormant-legacy-special` 并指出实际入口，不导出 Cr6Ti 回放，
不把它算作活跃 shared 路由；不满足这些条件时阻断。

## 旧存档中的图片

PM 和 PF 的剧情存档会带回已入场的图片编号，有时还会带回旧的图片语言。读取时要按游戏内选定的图片语言恢复这些编号。两作也可能在启动时直接续玩，跳过标题脚本的中文初始化。PM 会在恢复画面前补上初始化。PF 的图片语言对象可能随画面一起加载，因此先选择中文图片编号，再等实际对象出现后补上初始化。

`audit_installed_routes` 从实际安装目录读 ICI、RIO 和 RUO，依照已验证的对应表核对原图、中文端和批准稿。对照结果要与本次构建用的图片清单一起保存。`build_photon_saved_image_update` 接收这份结果和上一版的生成表，补齐能明确对应到正式稿的记录，再编译玩家版运行库。PM 西瓜教程的完整画面和计时层用同一条命令生成。

```powershell
python -m rUGP.tools.images.audit_installed_routes --pm <PM测试目录> --pf <PF测试目录> --manifest <本次图片清单> --ledger <批准稿总表> --catalog rUGP/evidence/photon/routes/routes.json --image-catalog rUGP/evidence/photon/images/manifest.json --output <全量对应报告>
python -m rUGP.tools.images.resolve_installed_providers --census <全量对应报告> --pm <PM测试目录> --pf <PF测试目录> --pm-generated <PM原生成表目录> --pf-generated <PF原生成表目录> --ledger <批准稿总表> --output <已核对语言入口报告>
python -m rUGP.tools.resources.build_photon_saved_image_update --game pm --installed <PM测试目录> --generated <PM原生成表目录> --census <已核对语言入口报告> --saves <PM普通存档副本目录> --zig <zig.exe> --output <新输出目录>
```

第二条命令从已装归档读取两作各自的语言映射，跟到实际生效的图。两个游戏的原图和翻译端压缩字节、类型、画布和放置位置都相同，才允许复用另一作已采用的稿。脚本还有自己的语言分支时，将该分支的实际引用补进同一份对应报告。

PF 用同一条构建命令，将游戏和目录换成 PF。如果上一版启用了说话人姓名颜色，构建时加 `--speaker-colors`。把输出的 `images/resource-manifest.json` 交给既有安装包构建程序。用独立安装各截取相册缩略图和大图、正常剧情、同一旧档的中文和日文对照、重启自动续玩四类样本。

游戏解密后在内存里选择相应编号。存档引用要求原图与翻译端同类、同画布，通常还要求同一绘制矩形。已经从实际语言映射证实的 CRip008 可以在同一画布内由局部图切到整图，绘制矩形由原生图片记录提供。`peer-bindings.json` 列出替换的图片、旧档实际命中的引用和仍需按脚本入口核对的例外。提供 `--saves` 时，构建会扫描当前收集到的剧情存档。如果命中一条还不能安全替换的引用，报告会指出存档和图片。安装包保留其余 CRmt／CRmti、CRip007、CRip008、Cr6Ti 和视频资源。

## CRmt／CRmti

target 使用 `transport=crmt`，将[精确 CRmt 合同](image-integration-crmt.md)
放在 `crmt` 字段中。required target 是 `game:path#object_id`，允许同一
逻辑图多个父资源／分支进入同个 RUO。当前只支持已知会被游戏加载的
`photonmelodies11.rio.ruo1`／`photonflowers11.rio.ruo1`，且必须提供基线。
同一物理 raw key 的采用／继承冲突会阻断。

每层 mip 都从本次 PNG 重算或绑定完整显式层，父/global offset、原 record
hash、分支、共享外部层逐项校验。不会用尺寸加 L0 像素匹配 ID，不引用旧
font proof 证明当前稿。U0491 的 parent Y+48 需要准确源／候选和参数证据，
不是仅看 PNG 判断定位。此入口验证已有候选 record，不代替现有 codec 制作。

## 构建和验证

```powershell
python -m rUGP.tools.images.integrate_bundle --manifest 'X:/inputs/adoptions.json' --output 'X:/checks/new-image-bundle' --zig 'X:/tools/zig/zig.exe' --source-root 'X:/checkout/rUGP/runtime/src' --include-root 'X:/checkout/rUGP/runtime/include'
```

省略 Zig 只组装与校验；提供 Zig 则调用现有 runtime builder，使用本次有效
generated 表。source/include 默认是当前入口所在工作树，不复制其他工作树、
不做字符串补丁。builder 记录实际源码、头、表及编译器，并保留既有双编译
确定性检查。source 同目录的同名头文件遮蔽受控表时拒绝。

输出必须是新目录。缺输入、冲突、尺寸变化、基线漂移、未知 transport、缺
有效表或未列出的有效 PNG 都失败。失败留下的部分目录没有成功 manifest，
不能交给打包；换新目录重试，不自动删除或扫描旧输出重新入包。

`files/<game>/` 是声明的图片／RUO 和本次 DLL；`generated/<game>/` 是相应
有效配置，`manifest.json` 记录本次范围、采用状态、文件摘要和验证边界。
`replay-bindings.json` 与 `replay-payloads/` 来自同一 resolved rows，可用于
[shared Surface 回放](shared-surface-replay.md)。同一游戏同 ID 多物理目标会
全部回放，不能去重而遗漏分支。CRmt 不走 shared 回放工具。

只换稿且入口、尺寸、语言和几何约定不变时复用已验证研究，检查新 PNG 与最终
写入。离线生产 C 回放仍不等于最终 DLL＋原 decoder＋汇编 wrapper 的实机链。
安装器文件核验只证明实际文件字节；实机验收还需记录本次进程、DLL 身份、
语言建立、对象生命周期、场景及 commit 回读。报告始终把未验证状态保留为
false，不能以文件存在自动升级。
