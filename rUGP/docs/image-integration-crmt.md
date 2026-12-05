# CRmt／CRmti 精确接入合同

`rUGP.tools.images.integration_crmt` 验证明确指定的物理记录和本次采用稿，返回现有 RUO 构建器所需的替换字节。它不扫描或按尺寸、L0 相似度寻找稳定 ID，不写玩家包，也不将离线回读升级为游戏显示成功。

```python
from pathlib import Path
from rUGP.tools.images.integration_crmt import prepare_crmt_targets

prepared = prepare_crmt_targets(rows, root=Path(manifest_path).parent)
# 每项是 (raw_key: int, record: bytes, report: dict)。
# 按 report["game"] 分组，把 (raw_key, record) 交给已有 build_ruo。
```

所有相对路径以 `root` 为准。哈希是对应现存文件的 SHA-256，大小写均可。输入缺字段、不支持的布局／mip 或验证不符均抛出异常；调用方须阻止整次构建。输入路径仅供读取。

每个物理目标的 row 包含：

- `id`：采用稿的稳定 ID；`game`：`pm` 或 `pf`；`branch`：明确的语言／共享分支；`object_id`：目录中的物理对象 ID。一个采用稿可列出多个物理分支，每个分支有独立 row。
- `kind`：`crmt` 或 `crmti`。
- `source`：下述源记录描述。必须由已有目录、原始记录及物理目标证据确定；不得将浏览分类投影或尺寸匹配结果作为目标映射。
- `candidate`：`{path, sha256}`，实际待接入的完整编码记录。
- `selected_png`：`{path, sha256, width, height}`，本次采用指针冻结的 PNG。这里核对当前内容，旧 font 证明不能替代。
- `mip_strategy`：`premultiplied-lanczos` 或 `explicit`，见下文。

源记录描述为 `{path, offset, extent, sha256, archive, volume_base, global_offset, raw_key}`。`offset` 是在 `path` 内的读取偏移；若 `path` 是独立提取的记录，另填 `archive_offset` 表示其在原卷内的位置。省略时 `archive_offset=offset`。工具检查 `global_offset=volume_base+archive_offset`、unit 4 编码的 `raw_key`、精确 extent 及整记录 SHA-256，不读取整个卷。`archive` 是明确的原卷名。

源可为权威映射绑定的原记录，或明确继承的旧目标记录。独立提取文件的位置本身不证明其属于某个稳定 ID；调用方必须保留该映射的目录及来源证据。若旧目标与原始记录不同，须在上层清单分别记录，并核对指定基线 RUO 的实际旧目标，不能把任意旧中文记录附上新坐标当成原始身份。

## 当前稿与全部 mip

`premultiplied-lanczos` 从当前 PNG 的完整 RGBA 生成 L0，再复用 `replace_crmt` 的预乘 alpha Lanczos 生成所有低层。逐层通过已有 CRmti 编码器计算可表达像素，再用解码器比较候选实际像素。该比较考虑原 codec 的颜色量化；不要求压缩字节与重编码字节相同。

`explicit` 另需 `levels`，按 0 起完整列出每层 `{level, path, sha256, width, height}`。L0 原始 RGBA 必须与 `selected_png` 相同；所有层也须通过当前文件的编码预期与候选解码比较。此模式用于有明确逐层制图依据的记录。调用方须冻结实际采用的 mip 输入；不得临时解码候选自身当作独立制图证明。

局部改图沿用已核实的原制图／编码策略，不能为统一入口而重绘未修改区域：

- `masked-native-lanczos` 另需 `mask={path,sha256}`。L0 当前 PNG 在 mask 外必须与本次源记录解码像素完全一致；低 mip 用原 mask 的 Lanczos 缩放加 `MaxFilter(5)`，仅在对应区域写入当前 PNG 的缩放图。采用现有最近五位 alpha、原 profile RGB mask 与透明像素归零的规则，再通过 codec 的已解码像素模式编码。其余原生 mip 像素保留，并逐层检查回读后的 mask 外字节完全不变。适用于已核实的状态字修正、火焰等合同。
- `boxed-lanczos` 另需 `edit_box=[x0,y0,x1,y1]`，右下为半开边界。保留源记录已有的全部中文内容，仅更新该标题矩形；低 mip 使用原配方的按比例 floor／ceil 边界与两像素外扩，普通 codec 量化。当前 PNG 及编码回读均检查矩形外像素。适用于已有五张 BETA 说明图的局部标题合同。
- `native-lanczos` 对完整当前 PNG 使用上述原生量化策略；只在已明确允许整幅改动时采用。它不提供局部保护声明。

这三种配方由 `integration_crmt_pixels` 统一产生可重算的输入。mask 或矩形本身须来自冻结的制图依据；不能扩大保护区以掩盖未经采用的改动。它们仍是相同物理目标上的明确像素约定，不认证新增资源绑定。

每层尺寸、channel profile、wrapper 及父 trailer 必须保持源记录合同。逐层核对 native capacity，保留不小于源记录且足以容纳实际活动范围的 reservation。不支持的层不会被跳过。

源 extent 必须是已有证据确定的完整记录，而不是刚好能解出 mip 的最短切片。父 trailer 全部逐字节保留；火焰已知完整父记录的 trailer 为 136 字节，不能只保留开头的两字节外部层 alias 而丢掉其后 134 字节。

## 父记录、关联外部层与定位

`crmt` row 还必须有 `placement={base_offset_before:[x,y], base_offset_after:[x,y]}`。除这两个明确的 signed i32 字段外，父 preamble 逐字节保持；尺寸、scale、依赖及其他字段改变均拒绝，应按新接入另做专项研究。

若 base offset 改变，另需 `placement.evidence={path,sha256}`。JSON 内容必须有相同 `id`、精确的 `candidate_record_sha256`、`source_record_sha256` 和 `metadata_change={old_base_offset_i32,new_base_offset_i32}`。兼容 U0491 已有证明中的 `font_record_source_sha256` 字段；它仍须等于这次实际读取的源记录哈希。工具重新解析当前父字段与 CRimp，计算前后 origin。

U0491 的合同是父 `base Y +48*65536`，共享 CRimp 与 mip 保持对应。只有在已核实的 `point32_origin_minus_base_offset` 分支，它才对应有效 origin Y 减少 48；不能把这个参数推广成其他对象的屏幕位移，或替代实际场景验收。

所有非 null 父引用必须在 `links` 完整声明：`{slot, source, target_id?, target_object_id?}`。`slot` 为 `dependency_0`、`dependency_1`、`image_mp`；别名槽也须显式声明。每项关联源记录均核对其 hash、全局 offset、extent、raw key，并解析实际 CRimp 或 standalone CRmti。父引用保持精确指向这些原物理身份，替换长度可由 RUO 重定向管理。

若同一批会替换关联层，须填 `target_id`。模块核对该 ID 的游戏、key、源哈希，并在报告绑定最终候选记录哈希；同 ID 多分支时以 `target_object_id` 消歧。漏声明批内替换关系、指向其他源记录、重复物理 key 或缺目标均拒绝。

`crmti` row 另有 `parent={source,slot,target_id?,target_object_id?}`，父 source 使用同一源记录描述。工具解析完整父记录，要求指定槽确实以精确 key／offset／extent 引用这个 CRmti；同批替换父时再核对父候选对应引用。该模块目前不改变外部依赖或 ImageMP 的原物理关系。

## 验证边界

报告列出实际源、候选、当前 PNG 的哈希、全部 mip 的回读 hash、关联和定位。`native_display_verified` 始终为 `false`。这些检查证明当前稿与声明记录合同闭合；批准资格、全库完整性、运行时语言建立、缓存生命周期、实际画面及写入门仍须使用各自的证据。

```powershell
python -m unittest rUGP.tests.tools.images.test_integration_crmt -v
```

回归使用合成记录，覆盖错物理身份、当前 PNG 漂移、L0 正确但低层陈旧、mip 遗漏／重排、父 Y+48 证据与其他字段漂移、别名／外部层关系、局部 mask 漂移与越界改图、完整尾部保留及真实 assemble 后的 RUO 逐记录回读。无需游戏或全盘解包。
