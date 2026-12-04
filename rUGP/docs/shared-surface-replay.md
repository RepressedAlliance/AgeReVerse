# PM/PF shared 图片离线 Surface 回放

`tools/images/replay_shared_surfaces.py` 将指定的生产 C 源码、头文件、生成表和最终 bundle 编译为独立 Windows x86 fixture，并仅回放明确选择的稳定 ID。它不组装或发布玩家补丁，不写游戏目录。

## 调用

在仓库根目录运行（以下路径为占位符，替换成同一次组装的实际输入）：

```powershell
python -m rUGP.tools.images.replay_shared_surfaces --game PM --source-root 'C:/build/runtime/src' --include-root 'C:/build/runtime/include' --generated-root 'C:/build/generated/pm' --final-bundle-root 'C:/build/pm/PhotonR2Assets/v6' --binding-manifest 'C:/build/manifests/shared-pm.json' --selected-ids G4095 S05496 --zig 'C:/toolchains/zig/zig.exe' --output 'C:/replays/pm-run-01'
```

PF 使用 `--game PF` 及对应的源码、表、bundle、manifest、ID。所有路径均显式指定；没有历史工作树、旧稿目录、38/5 图清单或默认采用稿。`source-root` 是 `src` 本身，`include-root` 是 `include` 本身；`final-bundle-root` 是运行时实际加载的 `PhotonR2Assets/v6` 根目录。工具同时启用对应的 `PHOTON_BUILD_PM=1` 或 `PHOTON_BUILD_PF=1`。

输出目录必须是新目录，并位于输入目录和 manifest 所在目录之外。重复运行请指定新的输出目录。失败会返回非零；已经进入编译/执行阶段的失败会留下 `shared-surface-verification.json` 和诊断。工具不会清理旧输出。

## Binding manifest

使用统一组装阶段生成的明确绑定投影，不按浏览分类、文件修改时间或路径名称猜测采用关系。manifest 是 `{"rows": [...]}`。选择一个 ID 会回放它在指定游戏中的全部明确物理端点；缺失 ID 或重复物理绑定直接失败，不会按逻辑 ID 去重而漏掉 JP／EN 等分支。最小 PM 行如下：

```json
{
  "id": "G4095",
  "game": "PM",
  "source_asset_id": "pm:rio003:0x41b74520",
  "source_size": [210, 123],
  "payload_path": "payloads/G4095.payload",
  "payload_bytes": 44674,
  "payload_fnv1a64": "F2294F909433DF9A",
  "payload_sha256": "9A656AC23C94944174A97E4EA450B80C65C7B440CD4428CDBD90373762713313",
  "relative_path": "payload/PM/beta013/G4095_44674_F2294F909433DF9A.png",
  "png_sha256": "REPLACE_WITH_ADOPTED_FINAL_PNG_SHA256",
  "stable_identity": 79,
  "context_identity_key": "PM_SHARED_CR6:44674:F2294F909433DF9A:9A656AC23C94944174A97E4EA450B80C65C7B440CD4428CDBD90373762713313",
  "translation_witness": false
}
```

`payload_path` 可以是绝对路径，也可以相对于 manifest；`relative_path` 必须落在最终 bundle 内。`png_sha256` 必须绑定本次最终 PNG 的字节，不接受只有候选路径或历史人工批准而没有本次内容摘要。PNG 的像素/尺寸还由生产 loader 和 fixture 检查。PM fixture 将 stable identity、source asset 和 context 与实际编译表交叉核对，没有旧索引上限。G4095（stable 79）和 S05496（stable 84）可以正常选择；所提供表若没有对应项则失败。

PF ordinary 行保留公共字段，另加 `"codec": "Cr6Ti"` 或 `"codec": "CRip008"`；不需要 PM 专用字段。未填写 `transport` 的旧 PF 行按 `ordinary` 处理。PF ordinary loader 按实际 payload 身份查询普通表，其 `source_asset_id` 被记录为上游来源声明；本工具不重新读取 archive 或认证该字符串与 archive record 的对应关系。payload 的 SHA-256、长度、FNV 必须全部吻合；archive/parent/record 来源证明由上游精确绑定合同负责。

PF active special 行使用相同公共字段，增加以下字段；`codec` 只接受 `Cr6Ti`：

```json
{
  "transport": "special",
  "target_index": 0,
  "source_asset_id": "pf:rio000:0x1c5e589c",
  "context_identity_key": "612A599BB2D8C7ABCDBCF47B77B141904A64B5651F5ECC91DCBCD333D41962D6:PRIMARY:0x000006F8:0x00000138:0x0E6AD8FC",
  "relative_path": "payload/PF/pf_rio000_1c5e589c.png"
}
```

`pf_special_binding.py` 从实际选择的生产源码解析 `targets[0..6]` 与完整 `routes`，并检查独立 native collision gate。它返回 target index、primary／secondary 角色与两个源文件的哈希。fixture 再通过实际 C `route_is_translation_provider` 和完整 payload 身份交叉核对。当前生产表包含 12 个 Translation 入口：五组信息页状态和 Auto-Read 的两个独立状态。Auto-Read 两个状态各自绑定实际原图和对应的 provider。

## 检查范围

- PM 每图 19 例，经过真实 C `hook_load_impl → surface_common → prepare → commit`，覆盖正负 stride、行尾 padding、两个 decoder prepare、replace/compose，以及 Japanese、UNKNOWN 和提交前语言代次失效。对于生成表明确指定的语言见证项，UNKNOWN 用例要求初始化翻译状态并成功绘制。其余项在 UNKNOWN 时应保留原画面。
- PF ordinary 每图 36 例：真实 C prepare/commit、Translation lease 获取/验证/释放。Cr6Ti 含 active binding、两个 prepare、replace/compose、正负 stride 和 padding；CRip008 含 direct/常规入口、stride、padding 和声明长度/额外字节变体。负例覆盖 UNKNOWN、Japanese、commit 前语言失效、payload 变化。
- PF special 每入口 40 例：用生产 selector 的 test-input helper 构造 graph／CRef／materializer／Load-note 因果链，再进入真实 C Surface scope 与 native special prepare／commit。32 例组合覆盖 fresh／cached、active binding／精确 decoder lookup、两个 prepare、replace／compose、正负 stride 和 padding。八个负例覆盖 UNKNOWN、Japanese、prepare 前错误 owner、commit 前 generation／owner／payload 漂移、错 object 与禁用 provider。Auto-Read 两个状态分别试用对方的 provider，其他目标试用 Japanese provider。测试要求 prepared 对象来自 special57，并检查离开 scope 后所有写 lease 已释放。ordinary 和 special 可在同一清单中混合选择。
- 每例检查 prepare 前不写入、提交后逐像素结果、保护区和 padding。像素 oracle 独立计算 BGRA/alpha/compose 结果。失效语言或身份负例应保留模拟原 decoder 的输出。
- 报告记录编译命令、编译器、四类实际输入、fixture、exe、每个 payload 和最终 PNG 的 SHA-256；输入在执行中变化会失败。矩阵缺项、重复、状态不符或成功标志自相矛盾会失败。

语言状态、owner/vtable/对象、原 decoder 写入均由 fixture 构造。PM 的 C hook 回放不会执行汇编 wrapper；PF 没有调用 retail load／Surface hook，special 模式通过生产 selector 的因果 helper 与 Surface scope API。两者均未加载最终 DLL、执行原游戏 decoder、验证游戏初始化、场景可达性、真实缓存/对象生命周期或真实语言建立。离线通过不能写成“实机显示成功”，也不能扩大为当前选图之外的图片已通过。只换稿可复用已证实的物理入口研究；物理资源、尺寸、状态、语言或 placement 改变仍需专项验证。
