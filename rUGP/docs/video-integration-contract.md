# Photon 视频输入合同

`rUGP.tools.video.integration_contract` 把已经采用的完整 CRsi 记录准备为统一资源组装器的输入。它不制作视频、不运行解码器或游戏、不写 RUO、安装目录或玩家包；继承记录与视频/图片/CRmt 的重复键检查由统一组装器负责。

```python
from pathlib import Path
from rUGP.tools.video.integration_contract import prepare_video_targets

prepared = prepare_video_targets(rows, root=Path("explicit-input-root"))
# 每项：(原资源raw_key, 完整CRsi bytes, 当前检查report)
```

空列表用于纯图片构建；非空列表必须完整声明五条已研究资源：PM 的117665112、27493704、217595660、1911342516，PF的3724567232。另一版回顾即使没有自然入口验收，也不能因此漏掉。`prepare_video_target(row, root)` 仅供单项诊断，不能代替完整覆盖入口。

## 每项字段

| 字段 | 必需内容 |
|---|---|
| `id`, `game`, `kind` | 稳定ID；`pm`或`pf`；固定`crsi` |
| `source` | 原始归档的`path, archive, offset, extent, volume_base, global_offset, raw_key, unit_size, sha256` |
| `candidate` | 完整`.crsi`记录的`path, sha256`；不接受MP4、MKV、裸帧或局部载荷 |
| `adoption` | 当前采用决定`decision`和明确`candidate_sha256`，不按mtime选稿 |
| `clock` | `width, height, rate, frame_count`；rate是原格式每秒帧数×100 |
| `route` | `language`为`japanese`、`translation`或`shared`，表示原资源的语言bank；明确`natural_entry_verified`布尔值、`description`、非空`callers`原脚本extent列表及`evidence: {path, sha256}`。`relationship_status`可为`established`、`static-direct`或`static-provider`；后者须提供非空`providers`原对象extent列表。caller/provider每条字段与source相同 |
| `audio` | `mode: external-unchanged`、原音轨`resources`列表与关系`evidence`；每条音轨也声明和source相同的精确归档字段。`external`指不在CRsi内部，原RIO里的`COptimizedObs`属于此类；审阅抽出的WAV不冒充原资源。`relationship_status`可为`established`或`static-script-provider-bound`；未解决关系拒绝。确实无独立音轨时资源列表为空，必须显式`silent: true`并提供相应关系证据 |
| `binding_evidence` | 当前输入合同声明JSON的`path, sha256`，结构见下文；它不是历史native验收记录 |
| `proof` | `native: {path, sha256}`及`build: {path, sha256}`，内容必须符合已支持的精确证据格式 |
| `baseline` | 本阶段指定累计RUO的`path, sha256` |
| `expected_previous` | 显式`exists`；存在时加`record_sha256`，不存在时不能携带记录摘要 |

归档basename必须等于`archive`，且属于游戏对应`photonmelodies11.rio[.002/.003/.004]`或`photonflowers11.rio[.002/.003/.004]`。`offset`是该文件内偏移，`global_offset = volume_base + offset`，`raw_key = encode_extent_offset(global_offset, 4)`。代码实际读取所声明的完整extent并核SHA，不凭尺寸或临近位置认定资源。音轨只读，不作为替换输出。

若所需范围由旧玩家补丁完整覆盖，在该 source、caller、provider 或音轨条目中加
`package: {"manifest": {"path": "...", "sha256": "..."}, "patch_path": "..."}`。
`path` 和归档坐标仍指向原归档。只有 delta 存放在 manifest 指定位置之外时才需
填写 `patch_path`。读取后仍按原范围的 SHA-256 核对，绑定声明保留原来的身份字段。

候选和原CRsi都经现有`formats.video.crsi.parse`检查完整头、全部帧行、载荷边界及无尾随字节。两者父头须相同：1024×600；PM开头1875帧、结尾1905帧、两版回顾各351帧，rate=3000；PF倒计时51帧，rate=2500。此处只检查格式、时钟和身份，不重复像素/声音审阅。

PF 候选中的 `0x03FF` 帧必须可独立解码。用这个模式编码依赖前一帧的版本时，
离线测试注入参考帧后得到了正确像素，PF 实机却在整个倒计时区间黑屏。这里会
拒绝这种编码组合。PM 仍可使用其播放器已使用的 `0x0575` 依赖帧。

## 当前绑定声明与历史proof分开

`binding_evidence`必须是如下精确对象，不接受缺字段或额外字段替代：

```json
{
  "schema": "photon-video-integration-binding/1",
  "evidence_scope": "current-input-contract",
  "id": "stable-video-id",
  "game": "pm",
  "source": {"archive": "photonmelodies11.rio", "offset": 117665112,
    "extent": 90163517, "volume_base": 0, "global_offset": 117665112,
    "raw_key": 2763802151, "unit_size": 4, "sha256": "<原记录64位摘要>"},
  "candidate_sha256": "<采用记录64位摘要>",
  "clock": {"width": 1024, "height": 600, "rate": 3000, "frame_count": 1875},
  "route": "与row.route相同，但callers/providers每条只保留source的八个身份字段",
  "audio": "与row.audio完整相同，但resources每条只保留source的八个身份字段"
}
```

上例route/audio字符串仅为结构说明，实际必须为对象。source、caller、provider及audio资源的身份字段不含本机path，SHA规范为小写，数值为整数。代码读取并核对所声明原脚本、provider和音轨extent。未定位原caller的资源不能只填`natural_entry_verified: false`就绕过合同；空caller或未解决route/audio关系默认阻断。`natural_entry_verified`记录历史自然入口实测覆盖，静态provider链已闭合但未自然播放过时仍为false。声明由输入准备者根据已读脚本/音轨关系证据制作；当前代码验证证据文件字节与声明一致，**不重新解释任意研究文档的语义**，report明确标记`route_evidence_semantics_revalidated=false`。不能仅因新建一份声明就将历史native验证扩写为音轨、语言路由或最终游戏验收。

## 两版回顾与音轨的实际关系

标准caller `7265456340`向helper `1339182176`传入`CPmVideoRef@1913544864`和`CRsi@1911342516`。该helper依据`CInt@568804`调用`CRefMappingSingle@1685850512`。完整302对provider中，第295对为`1911342516 → 217595660`，第296对为`1913544864 → 219563224`。与同表已确认的正篇Japanese→Translation映射及既有语言选择证据结合，标准源1911342516属于Japanese bank，另一源217595660由Translation provider到达。没有直接caller不代表资源未使用。

两版使用同一caller先发出的`CVmSound`，其`COptimizedObs@7335139948`及`CPmBgm@7335139876`均不在完整provider表内。原RIO音轨保持不变，不是借用预览WAV证明关系。PM正篇音轨分别是5342501372和7785014604；PF倒计时音效是3581184444。PF helper/provider完整168对中没有倒计时CRsi、VideoRef或该音效的映射，故此资源为shared。

本次实际输入检查读取五个source、四个自然caller、两个helper、两个provider与四个音轨extent，并锁定所采用候选及v8基线RUO。五条静态输入关系可准备；历史自然播放证据仍为四条，本次自然播放为零。旧另一源版录像使用测试overlay，将217595660放到1911342516入口，不能升级为原Translation provider路径的实机验证。正式存档列表可见性仍是另一项未解决交接。

支持两种既有native证据：

1. `photon-crsi-replacement-native/1`：必须绑定当前candidate摘要、build报告摘要、已锁定PM oracle EXE及完整帧表；build报告还必须绑定当前original与candidate。
2. 已有temporal/B档legacy报告：`all_native_rgb_exact=true`、candidate摘要、帧数、`game_playback_tested=false`及精确native table记录。build报告也需直接绑定candidate。它没有历史build报告摘要或original绑定，report保留`historical_build_report_bound=false`、`historical_original_bound=false`；当前原记录关系只来自独立的本阶段绑定声明。

两者均核对native table记录中的候选摘要、帧数、rate、尺寸及全部行匹配。部分验证、未知schema或未提供完整依赖链的reuse报告拒绝。PF素材复用PM离线oracle时，report仍写`oracle_game=pm`，不伪称PF EXE已验证。B档有损素材的native RGB一致不表示与原无损视频完全相同。

## 与统一RUO合并器衔接

report包含游戏固有`overlay_target`、原物理身份、当前候选摘要、明确基线与`expected_previous`。代码先校验基线整体摘要，读取footer，再对目标是否存在及旧记录摘要核对。不能让最后一次写入决定版本冲突。

统一组装器应汇总video、CRmt和其他原生替换，拒绝同游戏/同overlay/raw_key重复；复用现有`build_ruo`一次合并，回读所有替换和继承记录，保持未涉及数据和redirect。`native_display_verified=false`、`audio_verified_by_native_proof=false`及`game_started=false`始终保留；片前存档可见性与最终人工验收另行交接。

回归：`python -m unittest rUGP.tests.formats.video.test_integration_contract -v`。测试使用合成完整记录和合成proof，仅验证合同的接受/拒绝行为，不为真实素材产生新native验收。
