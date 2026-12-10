# rugp-tools

`rugp-tools` 是 rUGP 命令行工具的 C 版，一个可执行文件带多个子命令。每个子命令的参数、输出、写出的文件和退出码都和原来的 Python 工具逐字节一致；错误信息里的程序名也沿用原来的脚本名（例如 `verify_route_closure.py`），方便对照旧记录。只有 `--help` 的排版和未捕获异常时的输出不同：Python 打印 traceback，C 打印一行 `<prog>: internal error: <类型>: <信息>`，退出码同样是 1。

## 构建

需要 Zig 0.16.0（CI 也用这个版本）。在仓库根目录执行：

```powershell
$flags = '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-ffp-contract=off', '-DNO_GZIP', '-Ithird_party/zlib', '-municode'
$zlib = 'adler32', 'deflate', 'trees', 'zutil' | ForEach-Object { "third_party/zlib/$_.c" }
zig cc @flags rUGP/native/src/rugp_tools.c @zlib -o rUGP/native/build/rugp-tools.exe
zig cc @flags rUGP/native/tests/run_tests.c @zlib -o rUGP/native/build/run-tests.exe
```

Linux 和 macOS 去掉 `-municode`，输出文件不带 `.exe`。zlib 用的是 `third_party/zlib` 里附带的 1.3.1 源码，只编译压缩需要的四个文件。`build/` 不进仓库。

仓库里的 Python 代码经 `rUGP/tools/native_tools.py` 调用它：默认找 `rUGP/native/build/rugp-tools(.exe)`，也可以用环境变量 `RUGP_TOOLS` 指向别处。CI 在跑 Python 测试前先编译好它。

## 测试

在仓库根目录运行 `rUGP/native/build/run-tests.exe`，可以加套件名只跑一部分，例如 `run-tests.exe inspect_crimp`。每个失败打印一行，最后打印各套件的检查数；有失败时退出码非零。

`tests/data/` 里的期望输出是用 Python 版工具生成的，不含零售游戏文本：`groupA/` 是前三个子命令的，`writeback/` 是写回三个子命令和 CRsa VM 解析、字段清单、原生字段编辑的（编辑结果按 SHA-256 和报告全文比对），`images/` 是三个图片子命令和图片解码器的，`display/` 是 `existing-binding` 和两个 CRsa 显示缺口子命令的（合成卷只存非零字节段）。路径写成 `{ROOT}`、`{ROOT2}`、`{ROOT4}`，分别代表反斜杠写 1、2、4 次的用例目录；依赖 Windows 路径或系统错误文字的用例在其他平台上跳过；文本模式写出的文件，期望值存 `
`，标了 `crlf_on_windows` 的在 Windows 上按 `
` 比对。

## 子命令

| 子命令 | 原 Python 工具 | 用途 |
| --- | --- | --- |
| `verify-route-closure ROUTES IMAGE_MANIFEST [--expect-routes-sha256 H] [--expect-images-sha256 H]` | `rUGP/tools/images/verify_route_closure.py` | 不读游戏文件，核对光子 1,490 张图片的语言路由是否闭合 |
| `inspect-crimp --source FILE --offset N --extent N` | `rUGP/tools/images/inspect_crimp.py` | 只读一段 CRimp 元数据，打印带类型的 JSON，不写文件 |
| `extract-crsa-text --inventory JSON --game-id pf\|pm [--volume NAME=PATH ...] [--local-output CSV] [--template-output CSV] [--seeds CSV] [--limit N] [--expect-slots N] [--fail-on-warning] [--force]` | `rUGP/tools/text/extract_crsa_text.py` | 从 RIO 清单只读提取 CRsa 文本，写本地审校 CSV 和只含哈希的翻译模板 |
| `build-crsa-native-increment --spec JSON --source-dir DIR [--base-ruo RUO] --output RUO` | `rUGP/tools/text/build_crsa_native_increment.py` | 按审校过的增量把光子之花的原生字段写进一份累积候选 RUO，另写 `<output>.json` 报告 |
| `build-crsa-native-volume-patch --spec JSON --source-dir DIR --output-dir DIR` | `rUGP/tools/text/build_crsa_native_volume_patch.py` | 复制要改的干净分卷，按固定长度写入原生字段，输出到新目录并写 `crsa-native-volume-stage.json` |
| `rebase-speaker-prefix-repairs --record-file FILE --block-offset N --game pf\|pm --entries JSON --output JSON` | `rUGP/tools/text/rebase_speaker_prefix_repairs.py` | 把说话人前缀修复重新绑定到现行正文（`rebind_entries`），写出新条目文件。Python 模块本身没有命令行，C 版的命令行照它的 `rebind_entries` 流程设计 |
| `decode-record --source FILE --offset N --extent N --codec cr6ti\|crip007\|crip008\|crmt --output PNG [--report JSON]` | `rUGP/tools/images/decode_record.py` 的命令行 | 只读一段图片记录，解码后用只新建、不覆盖的方式写审阅 PNG 和 JSON 报告；`crmt` 只出顶层 |
| `decode-crmti --source FILE --offset N --extent N --output PNG [--report JSON]` | `rUGP/tools/images/decode_crmti.py` | 按完整尺寸解码一段独立 CRmti 记录，写审阅 PNG 和报告 |
| `export-crmt-layers --source FILE --offset N --extent N --sha256 H --output-dir DIR` | `rUGP/tools/images/export_crmt_layers.py` | 核对记录 SHA-256 后把 CRmt 的全部内嵌层导出为 PNG 和 `manifest.json`，输出目录必须是新的 |
| `existing-binding`（请求从标准输入读） | `rUGP/tools/images/existing_binding.py` 的 `authenticate_existing_binding` | 认证既有、排他的 Translation ordinary 运行时绑定；由 `integrate_bundle.authenticate_existing_binding` 包装调用，请求和结果都是 JSON，异常以类型和参数回传给包装函数重新抛出 |
| `build-crsa-display-increment --spec JSON --source RIO --base-ruo RUO --output RUO` | `rUGP/tools/text/build_crsa_display_increment.py` | 按绑定哈希的增量规格追加显示字符串、改选定的译文索引，写出新的累积候选 RUO 和 `<output>.json` 报告 |
| `audit-crsa-display-gaps --root DIR --output DIR` | `rUGP/tools/text/audit_crsa_display_gaps.py` | 只读扫描 ICI 主卷和 `.002`-`.009` 分卷里所有 CRsa 签名，写 RIO 清单、普查和每个记录的解码与证据；分块读卷，不整卷映射 |

写回的三个子命令解析 CRsa VM 时要读 `rUGP/formats/rio/crsa_vm_schema.json`：默认找可执行文件旁边的 `../../formats/rio/crsa_vm_schema.json`（即从 `rUGP/native/build/` 到 `rUGP/formats/rio/`），设了环境变量 `RUGP_CRSA_VM_SCHEMA` 就用它指的文件。每个进程第一次解析时读一次。

## 代码结构

- `src/rugp_tools.c`：整个程序的唯一编译入口（unity build），包含下面所有 `.c`，并有子命令表。
- `src/common/`：公共代码，包括文件读写、JSON、CSV、参数解析（照 argparse 的行为）、UTF-8/UTF-16、Python 整数和字符串方法的对应实现。
- `src/rio/`、`src/images/`：从 `rUGP/formats` 移植过来的格式代码，只移植工具实际用到的部分。图片解码器（Cr6Ti、CRip007、CRip008、CRmt/CRmti）和 PNG 写出在 `src/images/`，PNG 用附带的 zlib 以 9 级压缩，输出与 Python 的 `zlib.compress(data, 9)` 相同。
- `src/tools/<name>.c`：每个子命令一个文件，入口是 `int rugp_cmd_<name>(int argc, char **argv)`。
- `tests/run_tests.c`：测试入口；每个子命令的测试在 `tests/test_<name>.c`。

新增子命令：写 `src/tools/<name>.c`，在 `src/rugp_tools.c` 里加一行 `#include` 和一行子命令表；测试同理在 `tests/run_tests.c` 里登记。

## 生成的表

`src/common/unicode_tables.h` 由 `generators/gen_unicode_tables.py` 用 Python 3.12 的字符串方法生成，让 C 版的 `isprintable()`、`isalpha()`、大小写转换等和 Python 完全一致。不要手改；升级 Python 版本后重新生成。

`src/rio/crsa_vm_cp932.h` 由 `generators/gen_cp932_table.py` 生成，记录 Python 严格 `cp932` 解码接受哪些双字节组合，让 C 版拒绝和报错的位置与 Python 一致。同样不要手改。

`src/rio/rio_inventory_tables.h` 由 `generators/gen_rio_inventory_tables.py` 生成，记录 Python `cp932` 的 `replace` 解码和 `str.casefold()` 与 `lower()` 不同的码位，供 RIO 清单读取 CString 和匹配分卷名。同样不要手改。

这三个表都在 `.gitattributes` 里标为生成文件（`linguist-generated`），GitHub 的差异视图默认折叠。
