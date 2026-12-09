# 复用既有 ordinary 运行时绑定

`rUGP.tools.images.integrate_bundle.authenticate_existing_binding(identity, root)`（C 子命令 `rugp-tools existing-binding` 的包装）只认证既有、排他的 Translation ordinary 入口。历史 `CUSTOM_TRANSLATION_RECORD` 或动态 primary 的实际运行时压缩流不一定等于其 source alias 的原始归档记录；缺少旧运行时字节时，不能把原 alias 流当作替代输入。

这个接口不要求重新取得所有历史 payload。它读取实际 BETA012 DLL 的确切表行，再核对内容锁定的历史完整 payload SHA、alias、尺寸和精确 ID→目标证据，返回认证范围以及显式 `payload=None`。它不为新接入、shared、special 或语言关系变化提供豁免，不验证当前 PNG 的采用决定或游戏显示。

## 必需合同

```python
identity = {
    "origin": "existing-runtime-binding",
    "game": "pm",
    "selected_id": "G1046",
    "source_asset_id": "pm:rio003:0x41f8e7f8",  # 历史alias，不是payload字节来源
    "codec": "historical-native-runtime-payload",
    "declared_review_format": "Cr6Ti",         # 可选；不据此认证runtime codec
    "integration": "existing",
    "transport": "ordinary",
    "language": {"mode": "translation", "exclusive": True},
    "payload": {"bytes": 31490, "fnv1a64": "593464AEF3B509E4",
                "sha256": "<既有完整runtime payload SHA-256>"},
    "target": {"path": "PhotonR2Assets/v6/sidecars/PM/0000031490_593464AEF3B509E4.png",
               "size": [210, 123]},
    "baseline": {
        "dll": {"path": "<实际BETA012 DLL或其逐字节副本>", "sha256": "<锁定摘要>"},
        "table_locations": {"path": "<release-runtime-table-locations.json>", "sha256": "<文件摘要>"},
        "build": "pm", "game_table": "pm",
        "row_offset": 0,  # 替换为locations中准确的行文件偏移
        "row": {"payload_bytes": 31490, "payload_fnv1a64": "593464AEF3B509E4",
                "size": [210, 123], "png_sha256": "<基线旧PNG摘要>", "rgba_sha256": "<基线旧RGBA摘要>"}
    },
    "runtime_evidence": {"path": "<原历史runtime JSON>", "sha256": "<文件摘要>", "pointer": "/rows/0"},
    "selection_evidence": {"path": "<原历史选择JSON>", "sha256": "<文件摘要>",
                           "pointer": "/bindings/0", "kind": "followup-binding"}
}
```

示例中的offset和占位摘要不是可执行素材。所有证据文件先核SHA，再按准确JSON pointer定位原始记录；不能只指向今天重新生成的浏览分类或聚合副本而失去原证据。标准JSON pointer使用`~0`/`~1`转义；runtime pointer直接指向原始runtime row，也可指向`.../row`。

历史runtime证据必须具有完整`runtime_identity.payload_bytes/payload_fnv1a64/payload_sha256`、游戏、alias、geometry和sidecar目标。仅接受已建立的`CUSTOM_TRANSLATION_RECORD`及其primary角色，或`OFFICIAL_TRANSLATION_TARGET`及其直接恢复角色。没有typed codec时必须使用`historical-native-runtime-payload`；只有`runtime_identity.codec`、`row.codec`或`row.source.native_record_codec`已经明确声明时才可填写相同的具体codec。图片审核中的asset_format不证明运行时压缩格式。

## 认证实际 DLL 表行

不是用 Git 默认生成表代替实际包。固定基线如下：

| 游戏 | 实际BETA012 DLL SHA-256 | 自身ordinary表文件起点 / 行数 |
|---|---|---|
| PF | `e7f3b5d1d3e6b63cbd2e69ca408c820fbbe5644de4a371b49626f6ef1a06a9ec` | 313152 / 1197 |
| PM | `f3eeea147cfc746eb57db51b9370e8051aaffeae5044237342f5035a780217b3` | 388296 / 1596 |

布局已由实际DLL字节与`release-runtime-table-locations.json`复核：每行88字节，Python `struct.Struct("<I4xQII32s32s")`。payload长度在+0，FNV在+8，宽/高在+16/+20，旧PNG摘要在+24，旧RGBA摘要在+56。代码验证locations的连续行偏移、数量、基线DLL整体摘要，随后实际unpack所指定行并逐字段比对；不接受另一游戏编译中的交叉表或随意猜测的offset。

历史runtime row里的sidecar修订摘要可能早于BETA012。本接口分别保留：DLL实读的旧表摘要与历史声明的payload身份。既不拿今天采用的PNG反填旧表，也不把当前媒体摘要追认为旧批准时的内容。

## 精确 ID→目标证据

`selection_evidence.kind`只支持已经存在的结构：

| kind | pointer所指内容与检查 |
|---|---|
| `followup-binding` | 原followup binding；`selected_group_id`或`group_id`锁定`G数字`，`key`锁游戏、payload长度、FNV；shared/special路由标签拒绝 |
| `existing-route-update` | 原更新项；`group_ids`必须含对应ID，内嵌`row`重复核对完整runtime身份、alias、尺寸、目标 |
| `static-plan-route` | 原计划route；`selected_id`、`game`、`target`必须精确一致 |
| `v8-file` | 原v8文件项；`ids`必须包含所选ID，`game`、`path`必须精确一致 |

alias仅在已有runtime证据中验证归属，不靠图像相似度推测。多个alias的宽泛旧映射若被后来的明确选择推翻，调用方须先按有效采用决定消歧，不能让本接口把失效路线重新加入。

## 报告与调用边界

结果包括`origin=existing-runtime-binding`、实际基线DLL摘要、行offset/内容、历史证据摘要和声明的完整payload SHA，并明确：

- `payload=None`、`payload_bytes_available=false`、`runtime_payload_rehashed=false`：没有伪造字节，也未重新计算不可得payload的摘要。
- `source_alias_payload_equivalence_asserted=false`：不声称原alias压缩流就是历史runtime流。
- `native_display_verified=false`、`historical_approval_content_hash_claim=false`：没有新实机或追认批准结论。
- `runtime_codec_verified`只反映历史证据是否有具体typed codec。

统一入口除了调用此函数，还必须检查外层target确实是`integration=existing`、ordinary、排他Translation，且与identity中的相同字段一致；验证最新PNG的内容、尺寸、clip/alpha、最终生成表和已有采用决定。shared/special、新物理身份、尺寸或语言关系变化仍走完整新接入合同。离线回放若确实需要payload字节，应明确记为不可得，不得从alias原record补一个不相同的流。

回归命令：`python -m unittest rUGP.tests.tools.images.test_existing_binding -v`（经包装调用 C 版）和 `rUGP/native/build/run-tests.exe existing_binding`。测试使用合成DLL/历史JSON并在测试内替换固定基线profile，不包含实际游戏派生物。
