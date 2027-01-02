# AGE2 Windows 安装程序

整合包由 `AGE2/tools/runtime/build_copy_only_package.py --package <本作 staging> --original <合法原版 EXE> --output <新输出目录> --installer <同版安装器>` 生成。ZIP 顶层只有 `安装说明.txt`、`root/`、`game/` 和安装器。`game/` 直接包含预先应用差分的程序与四个运行组件，手动安装无需运行安装器或生成工具。构建端验证原程序、差分结果及全部资源哈希；手动复制时不自动校验目标版本，因此仅适用于发布清单中的对应 Steam 版本。安装器继续保留版本校验。

恢复原版前应先在游戏设置中切回 English 或日本語。仅恢复 EXE、移走覆盖资源而保留中文语言选择，可能暴露原包中文槽自带的红色 `zh` 和错误篇章 logo 占位图。

每部作品生成一个内嵌资源的 Windows x64 EXE。界面沿用 PM/PF 安装程序的目录选择方式，识别 Steam 库中的对应游戏；执行引擎直接使用 .NET，不依赖玩家安装 Python、Frida 命令行或 PowerShell 7。

安装引擎先验证包内文件和原游戏 EXE 版本，生成该版本的程序差分结果，然后准备完整的新 `root`。准备完成后才切换活动目录，安装中文资源、三份基础文件与运行组件。游戏运行时拒绝安装。

原 `root` 移入本作 `data/.age2-cn-backups/<事务号>/root`，原程序保存在游戏目录 `.age2-cn/original.exe`；逐次被替换的程序文件与安装记录保存在 `.age2-cn/transactions/<事务号>`。失败恢复也保留诊断文件。此流程不会删除 `data/user`，也不删除玩家存档；旧覆盖资源仍作为副本保留，不再参与游戏读取。

安装过程中遇到链接目录、版本不符、包文件损坏、过长的资源路径或文件锁定，会停止或恢复安装前状态。事务与文件布局检查使用合成目录，不能代替对应 Steam 版本的完整安装与显示验证。

构建命令：

```powershell
python AGE2/tools/runtime/build_installers.py --staging <五部候选包目录> --output <新的输出目录>
```

输入采用 `age2-cn-package-1` 清单和 `age2-exe-delta-1` 差分。构建需要 Windows 自带的 .NET Framework C# 编译器。`--inspect <报告路径>` 只展开包并检查安装界面／目录识别，不执行安装，保留展开目录供复核。

公开发布使用 `--release`，版本配置见 `../releases/2026-09-20.json`。该模式输出 `*-CN-BETA-<版本>-Setup.exe`，界面不再附加“验收版”。安装程序通过不代表内容翻译、全部场景和语言切换均已验收；内容状态以对应 Release 的验证范围为准。

私有合法资源工作区的整理入口已公开为 `AGE2/tools/runtime/stage_packages.py --workspace <研究资源根目录> --versions AGE2/packaging/releases/2026-09-20.json`。它读取每部现有运行配置、候选资源和合法提取的原程序，在新的 staging 目录创建清单、程序差分及资源副本；公开仓库不包含原游戏资源或研究工作区。

用 `package_boot_notice.py --landscape <横版PNG> --portrait <竖版PNG> --root <覆盖根目录>` 将两张定稿分别转为无损 WebP。横版输入为原生 1920×1440 画布（可见区 y=180 至 1259），竖版输入为独立排版的原生 1440×1920 画布。工具逐像素核对解码结果，直接保留两张完整画布。

## 君望 EE／社区 EER／AEC+ 统一安装器

生成 Steam Deck 桌面入口时，在构建命令末尾加 `--steam-deck`。入口与 Windows 共用同一份安装器，打包方法、适用环境及用户操作见 [Steam Deck 说明](../steamdeck/README.md)。

安装中断时，《君望》在当前事务的 `bad` 子目录中保留未能启用的程序和资源。游戏目录的 `.age2-cn/transactions` 与用户数据目录的 `.age2-cn-work` 分别存放对应文件。恢复路径不超过安装时的准备路径，避免追加篇出错后，本篇因恢复路径过长而无法还原。

从电脑迁移后更新时，若检测到汉化程序或同名组件而缺少原程序备份，安装器会在写入前指出具体篇章。本篇需要 `kiminozs/.age2-cn/original.exe`，追加篇需要 `kiminoaz/.age2-cn/original.exe`，两份不可混用。请从自己的同版安装补回相应文件。没有备份时，先保留 `data/user`，另存中文覆盖资源和额外的汉化运行文件，通过 Steam 验证恢复原程序后再装。Steam 验证不会移走额外的汉化文件。

`build_kiminozo_unified_installer.py` 接受已经冻结并核对的完整私有资源目录，顶层为 `age2-cn-variants-1` 清单，包含 `variants/ee`、`variants/eer`、`kiminoaz` 三部分。各部分使用独立的 `zh_hans` 中文资源，版本须一致。这个目录及游戏资源不随维护源码提交。

```powershell
python AGE2/tools/runtime/build_kiminozo_unified_installer.py --staging <完整候选资源目录> --output <新的输出目录>
```

正式版使用稳定版本号及可选的中文名称，不以人工校对完成与否推断程序测试状态：

```powershell
python AGE2/tools/runtime/build_kiminozo_unified_installer.py --staging <完整候选资源目录> --output <新的输出目录> --version 1.0.0 --release-name 再会
```

此模式仅统一包清单的版本与发布渠道，保持经核验的文本、图片、字体和运行负载不变。安装界面显示 `1.0.0「再会」`；稳定渠道不附加“验收版”。未指定稳定版本时，继续保留 staging 中的版本和原有渠道行为。

构建器需要 Python 3.11 及以上和 [运行工具依赖](../../tools/runtime/requirements.txt)。从 1.0.1 候选版起，构建前自动运行[君望资源检查](../../tests/README.md#君望后续版本的打包检查)。缺图、缺少调用路径或图片与已审版本不一致时停止。复现原有 1.0.0 时仍使用当时的资源范围。

构建器逐项核对大小及 SHA-256，内嵌完整负载，记录四份编译输入的摘要。编译结束后检查 .NET 元数据和入口，逐字节比对内嵌 ZIP。通过后才写出构建报告和可选的 Steam Deck 入口。仅有改图覆盖层的目录不能作为完整输入。

玩家选择 Steam 游戏根目录或本篇／追加篇目录。统一安装器检查本篇的三份指定 EER BIN：全无时选 EE；三份均符合清单时选受支持的社区 EER 1.0；部分存在或内容不符时停止，避免把不完整 EER 当成 EE。此识别不代表支持其他社区补丁或商业日文 EER。

AEC+ 未安装时仅处理本篇；已存在时先核对本篇和追加篇，全部通过才开始写入。合并安装中断时，按各组件记录恢复已经完成的组件，保留事务记录。程序使用实际包内清单校验，不运行游戏，不替玩家进行版本转换。

合成目录测试入口为 `python AGE2/tests/packaging/run_kiminozo_installer_tests.py`。这些测试与通用引擎测试不触及真实 Steam、AppData 或存档，保留新建测试目录；不能代替用户对安装器界面和游戏显示的实际验证。
