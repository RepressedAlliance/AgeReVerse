# rUGP 资源接入与隔离验证

第一阶段统一入口：

```powershell
python -m rUGP.tools.resources.integrate --manifest 'X:/inputs/resources.json' --output 'X:/checks/new-resource-bundle' --zig 'X:/tools/zig/zig.exe'
```

它组合[图片合同](image-integration.md)、[CRmt／CRmti](image-integration-crmt.md)、
完整原生图片记录和[视频合同](video-integration-contract.md)。第一阶段仅生成
隔离资源测试目录；流程及必要检查完成后，第二阶段再将明确的最终 manifest
交给现有玩家包构建器。两阶段按顺序进行，不把隔离测试目录当玩家补丁。

## 总合同

```json
{
  "schema": "photon-resource-integration/v1",
  "images": {"path": "images.json", "sha256": "完整图片合同的SHA-256"},
  "required_resources": ["image:采用ID", "video:采用ID", "native-image:采用ID"],
  "videos": [],
  "native_images": [],
  "unresolved": []
}
```

`required_resources` 必须与实际声明的全部逻辑资源精确对应；每个逻辑资源的
完整物理目标仍由所属合同约束。非空 `videos` 需包含 Photon 已知的全部五条
视频资源，包含两版回顾。没有视频的隔离图片测试允许空列表。

images 引用里的路径以该图片合同所在目录为准；外层视频、native_images 的
路径以外层合同目录为准。路径不能靠当前工作目录、mtime 或目录遍历来选稿。
视频与图片必须声明同一个准确基线 RUO，不允许用后写入的资源覆盖冲突。

每类准备器先完成身份／内容验证，再按游戏和物理 raw key 汇总。CRmt、
原生图片、视频共用一次累计 RUO 合并；任何跨类型的同 key 更新直接阻断。
未涉及的 redirect、record 和旧数据区前缀全部逐字节核对。实际 writer
读取的基线 hash 也必须与声明一致，不能在检查后悄悄换基线。

## 完整原生图片记录

`native_images` 支持 Cr6Ti、CRip007、CRip008。每行包含：

- `id,game,codec,branch`；准确的采用和物理分支。
- `source={path,offset,extent,archive,archive_offset?,volume_base,global_offset,raw_key,sha256}`。
- `candidate={path,sha256}`；完整编码 record，复用既有 codec 生成。
- `selected_png={path,sha256,size:[w,h]}`、`pixel_policy="exact"`。
- `language`、`binding_evidence={path,sha256}`、`expected_previous={exists,record_sha256?}`。

本入口严格比较候选解码 RGBA 与本次 PNG。不能精确表达的 PNG 不会被悄悄
量化后算通过；可用图片合同中已有的 sidecar 路由，或明确完成新的 codec
接入研究。尺寸、绘制几何和非编码字段保持原合同。CRip007 允许既有无损
writer 的编码精度升级，不允许顺便改 q 或 prediction 字段。
CRip008 同样允许 channel coding precision 升级，仍逐像素验证当前 PNG；其余
flags、尺寸、placement 和类型字段保持不变。语言模式必须已明确为
translation、japanese 或 shared，pending／未解决声明不能通过接入。

binding_evidence 是本次输入合同 JSON，字段精确为：
`schema="photon-native-image-binding/v1"`、`evidence_scope="current-input-contract"`、
`id,game,codec,branch,source_global_offset,raw_key,source_record_sha256,`
`candidate_record_sha256,selected_png_sha256,language`。
它绑定当前声明，不追认为历史实机证明；上游仍须保留实际 source/caller
的来源依据。

## 新绑定与既有绑定换稿

明确的新 ordinary／PM special 绑定可以在图片 target 中使用
`registration.authority={path,sha256}`。authority schema 为
`photon-static-binding-authority/v1`，直接锁定 game、source_asset_id、codec、
payload 长度／FNV／SHA、size、transport、language_mode、context，并列出
实际 static/source/caller 证据文件的 path／SHA。这是静态绑定合同，仍需
对应接入验证；图片已经获批不等于新入口已经实机通过。

普通 Translation 绑定使用 `exclusive-translation-endpoint`。PF shared
ordinary 使用 `translation-state-required` 并声明
`requires_pf_language_lease: true`。PM shared CRip008 同样使用 ordinary
和 `translation-state-required`，声明 `requires_pm_language_lease: true`，
并在 `baseline.generated.pm` 冻结 `photon_v6_pm_shared_image_table.h`。
首次接入以仓库 `rUGP/runtime/include` 下的空表为基线。
PM shared Cr6Ti 使用 special、non-witness，稳定 ID 在当前表末尾追加。
相册图的 JP／EN 若是独立物理端点，两个端点都要列出。witness 索引保持 39..49。

PF 现有普通图如果与日文共用同一压缩载荷，可以保留原表行和路径，给该行加
中文语言状态限制。使用 `integration="existing"`，并在 shared authority 中声明
`existing_sidecar_requires_lease: true`。接入按现有表校验上一版 PNG 摘要，
新增语言限制后用常规换稿流程更新 PNG 摘要。

PF Auto-Read 第二个状态从设置脚本中的 alias 读另一条 Cr6Ti 记录。用
`pf-autoread-secondary` 证据核对脚本、alias 和原记录。若修正已有 special
绑定，使用 `active-native-special-replacement`，同时声明旧 payload 长度和 FNV，
在原表行更新物理身份。

需要旧补丁引入的原始记录时，可以直接读取封存包的对应 delta。构建按归档名、
偏移和有效范围读取数据，并核对 manifest 和该范围的 SHA-256。delta 单独存放时
可在合同中明确给出文件路径。这些读取不需要先修改 Steam 安装。

部分历史 ordinary 行是自定义 Translation payload 或运行时 primary，原档
alias 处的压缩流不是这份 runtime payload。只换稿时可用
`origin="existing-runtime-binding"` 复用已建立的绑定：必须核对实际 BETA012
DLL 表行、完整历史 runtime payload 摘要和精确的选用目标证据。不能把 alias
当原 record；此路径不适用于新接入、shared 或 special。其报告明确没有
重新读取历史 payload，不把目录分类充当 runtime codec 身份。

## 输出与验收边界

`resource-manifest.json` 是这次资源组装完成的标志；引用同次图片 manifest、
全部最终文件摘要、实际源码／表编译记录、累计 RUO 和资源检查报告。失败
留下的目录没有这一成功标志，不能用于第二阶段。新运行指定新目录，不
清空旧目录，也不把残留文件扫描回包里。

独立区分当前输入核对、离线 codec、生产 C prepare/commit、原生 resolver／
decoder 和真实游戏显示／播放证据。批量检查避免逐图人工操作，未覆盖状态
不能记为通过。用户自行验收图片；最终视频前存档需能从正式游戏的普通
Load 列表加载，文件存在或与历史副本相同不能证明这一点。
