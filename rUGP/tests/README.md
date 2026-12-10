# rUGP 测试

[返回 rUGP](../README.md) · [工具](../tools/README.md) · [CI 检查范围](../../docs/project/ci-checks.md)

这些测试只用合成样本和仓库里的公开清单，不需要安装游戏。它们验证编解码、清单和工具行为，不代替真实版本的完整封装和逐路线实机检查。

在仓库根目录用 CI 共用的入口构建 C 工具并运行 rUGP 测试：

```powershell
python -m pip install -r requirements-dev.txt
python .github/scripts/check_quality.py --only rugp
```

`tools/images/` 里的 `test_decode_crmti.py`、`test_export_crmt_layers.py` 调用 C 版 `rugp-tools`。直接运行单个 Python 测试时，可用环境变量 `RUGP_TOOLS` 指向已编译的可执行文件。

缺少编译好的 CRsi C 库（环境变量 `RUGP_CRSI_LIBRARY`）、FFmpeg 或可选的 NumPy／Numba 时，相关视频用例会自动跳过。Windows 上的 `--only runtime` 会先用 Zig 编译 CRsi 库再跑视频测试，见 [PR 检查](../../docs/project/ci-checks.md)。

| 目录 | 覆盖的代码 |
| --- | --- |
| `formats/images/` | [`formats/images/`](../formats/images/README.md)：Cr6Ti、CRip007／008、CRmt／CRmti、CRimp |
| `formats/rio/` | [`formats/rio/`](../formats/rio/README.md)：RIO 核心、CRsa 文本与 VM 字段 |
| `formats/video/` | [`formats/video/`](../formats/video/README.md)：CRsi 编解码、无损格式、字幕轨和制作流程 |
| `catalog/` | [`tools/catalog/`](../tools/catalog/README.md)：RIO 资源目录导出 |
| `text/` | [`tools/text/`](../tools/text/README.md)：章节表审核、导出、拆分，以及 CRsa 文本提取和增量 |
| `images/` | `tools/images/` 的图片路由闭环检查 |
| `tools/images/` | [`tools/images/`](../tools/images/README.md)：解码、导出、替换和检查 |
| `packaging/` | [`packaging/`](../packaging/README.md)：候选包构建、Steam 语言预检 |
| `runtime/` | [`runtime/`](../runtime/README.md)：运行时构建、说话人颜色、字体摘要重绑定。这里的 `.c` 文件是离线回放用的 C 程序，由 `tools/images/` 下的回放和核对脚本（如 `verify_pm_production.py`）编译调用 |
| 根目录 | `test_repair_pm_vertical_metrics.py`：PM 字体纵向度量修复 |
