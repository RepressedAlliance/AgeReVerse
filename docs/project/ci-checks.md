# PR 检查：保护权限与数据，不冻结开发

普通分支不再同时触发 push 和 pull_request 两轮 Quality；只检查 PR 与 main。
新提交取消同一 PR 的旧检查。三个既有必需状态名称保留，避免破坏分支保护。

- Linux 始终验证数据、脚本回归和公开仓库边界。
- 纯译文、术语参考、同步基线、导出清单或 Markdown 不申请 Windows runner，也不编译 DLL。
- AGE2/localization 及本地化研究 Python 改动增加 Windows 回归，检查编码、路径等平台差异；研究代码不单独触发 Photon DLL 构建。
- 运行时、图片构建输入、工作流、未知路径保守地执行全部检查。
- 删除与重命名按旧、新路径共同判断，不通过改名逃过运行时检查。

## 本地运行

在仓库根目录用 Python 3.12 安装依赖，并把 Zig 0.16.0 加入 PATH（或用 `--zig` 指定可执行文件）。

```powershell
python -m pip install -r requirements-dev.txt
python .github/scripts/check_quality.py
```

默认运行当前平台支持的全部检查。下表各组选项可单独使用，Quality 也调用同一入口。

| 选项 | 覆盖范围 |
| --- | --- |
| `--only portable` | Linux 任务，Windows 本机也可运行。构建并测试 `rugp-tools`，跑 AGE2、rUGP、localization、保留的翻译研究及仓库策略测试，再做 Python 编译、仓库策略、玩家版本同步和语言占比检查。 |
| `--only windows` | Windows 任务。构建并测试 `rugp-tools`，重跑五套 Python 测试，用合成数据跑 Photon 安装器回归，并编译独立安装界面。 |
| `--only runtime` | Photon runtime 任务，需要 Windows。编译 PF/PM 默认运行库、候选和诊断变体，跑 PM 图片准入、解码器绑定与 PF 加载顺序、PF 冷启动重试、两作空档提示及 CRsi 编解码回归。 |
| `--only native` / `--only rugp` | 只构建并测试 `rugp-tools`，或在此基础上再跑 rUGP Python 测试。 |

`--skip-zig` 跳过 Zig 构建及依赖它们的 rUGP Python 测试和 Photon runtime 检查。`--skip-player-installer` 跳过运行安装器的合成检查，仍编译独立安装界面。入口会打印跳过的组和原因。Windows 检查产物默认放在 `rUGP/native/build/quality-*`，可用 `--output-dir` 指定父目录。

运行时检查编译当前默认代码和候选，保留合成资源功能回归。不再要求当前 DLL 等于历史安装版本，
也不在普通 PR 使用 `--verify-release-code` 冻结旧发布代码。历史安装证据不改写，发布验证工具仍可显式使用。
源记录哈希用于发现原文错配、同步双边哈希用于冲突判断，不是禁止中文改动的批准名单。
导出清单随正文自动更新，只说明当前导出身份，不能用来证明译文正确或代码安全。

## 简体中文图片

TDA00–03、帝都燃烧篇、光子之花与光子旋律的成品放在各作的 `images/zh-Hans/`。仓库检查允许 PNG、WebP、JPEG 与 AVIF，单文件上限 10 MiB。每张必须在本作 `images-index.csv` 里恰好登记一次，仓库相对路径、真实格式、尺寸和 SHA-256 都要对上。多出来的图片、缺失的图片和错误的索引都会使检查失败。其它目录仍按原有的二进制文件限制和截图白名单执行。

哈希用于核对文件。PR 审查需另外确认图是简体中文成品、符合收录范围且未夹带原版日文图。正式快照的导入和复核见[图片同步工具](../../localization/tools/images/sync-localized-images.md)。

## 安全边界

- Quality 使用 pull_request、GitHub 托管临时 runner 和只读 contents 权限。
- 不使用 pull_request_target 执行 PR 代码；不向 PR 检查传递 ParaTranz Secret。
- checkout 不持久化凭据，降低受测脚本取得 Git 凭据的机会。
- ParaTranz 同步工作流仅允许手动 main 分支写入对应项目的限定文件；帝都与 PF／PM／TDA 分开处理，不自动审核、合并或发版。
- 陌生 PR 对工作流、权限、依赖和执行脚本的修改必须人工审查。测试通过并不保证没有恶意代码。

Bot PR 如需 Approve and run，维护者先看文件范围再批准；所有必需检查通过后才合并。
