# AGE2 工具

[返回 AGE2](../README.md) · [工作流](../docs/workflow.md) · [测试](../tests/README.md)

这里放 TDA00—03、帝都燃烧篇和君望共用的 AGE2 工具。每个子目录只做一层事情，互相之间按文件输入输出衔接；与 rUGP 的工具完全分开，不互相 import。

| 目录 | 用途 | 说明 |
| --- | --- | --- |
| [`fpd/`](fpd/README.md) | 读取 `pack.bin`（FPD 外层容器），按路径筛选提取 | 只读，不改原包 |
| [`egpack/`](egpack/README.md) | 导出 EGPACK 语言字段、按准确槽位写回、校验只有允许的字节变化 | 格式说明见 [`EGPACK_FORMAT.md`](egpack/EGPACK_FORMAT.md) |
| [`text/`](text/README.md) | 把私有原文审校表导出成以源哈希绑定的公开译文表，生成复核清单 | 不是 EGPACK 写入器 |
| [`uistring/`](uistring/README.md) | 在已解密的 UI 字符串数据里按 `id + 日文原文` 精确替换 | 不负责 EPK 解密／加密 |
| [`font/`](font/README.md) | 语言选择器字体角色、U+2015 横线加粗的改名字体 | 字形覆盖检查用通用工具 |
| `images/` | 图片排字：UI 副标题、操作说明、剧情字卡、语音标签、开场声明页、君望标题菜单 | 见下表 |
| `runtime/` | 运行时脚本组装、程序差分、整理候选包、打包安装器、核对发布包 | 见下表 |

## `images/`：图片排字

这些脚本只排中文和计算版式，需要调用者提供合法提取的原图和字体，输出新文件，不改原图。

- `caption_layout.py`：按可见墨迹居中、统一底线间距的通用排版函数，供其他脚本调用。
- `ui_zh.py`：在原生菜单贴图上加中文副标题，保留英文原图字样。
- `manual_zh.py`：渲染中英对照的操作说明页，保留原生边框和英文标题图。
- `story_caption.py`、`voice_label.py`：剧情纯文字字卡、语音选项标签；同一类 UI 用同一套字号。
- `boot_notice_template.py`、`package_boot_notice.py`：开场声明页的 HTML 模板（Chrome 1920×1080 渲染），以及把渲染结果放进原生 1920×1440 画布的打包步骤。这是已发布版本使用的模板，字体登记里也引用它。
- [开机声明页 v3](images/boot-notice-v3.md) · 用 Chrome 复现 AGE2 横版、竖版定稿。
- [TDA 驾驶舱 HUD](images/tda-hud.md) · 四作日文资源索引与定稿排字配方。
- `kiminozo_title_layout.py`、`kiminozo_title_layout.cjs`：君望标题菜单整行排版和悬停状态效果，见[君望标题菜单说明](../games/kiminozo/images/title-menu-layout.md)。

图片的制作与审核流程见[图片本地化](../../Localization-MakeGamesSpeak/Images-MakeItLookNative/README.md)，实际用字见[字体目录](../../Localization-MakeGamesSpeak/Fonts-ThatFitTheGame/README.md)。

## `runtime/`：运行时与打包

- `build_script.py`、`pe_loader.py`、`exe_delta.py`：按游戏版本组装本地运行时脚本、给程序加载入口、生成带版本校验的程序差分（不分发原版 EXE）。
- `stage_packages.py`：从私有合法资源工作区整理出每部作品一个可复核的候选包。
- `build_installers.py`、`build_copy_only_package.py`、`build_kiminozo_unified_installer.py`：打包五部作品的安装器、手动复制版整合包和君望统一安装器。
- `verify_release_resources.py`：对照合法提取的原版资源，核对候选包的语言隔离。
- `verify_complete_package.py`：用整合包里实际附带的安装器，比较“运行安装器”和“手动复制”两种安装方式的结果。

命令和输入格式见 [Windows 安装工具说明](../packaging/windows/README.md)和[运行时技术说明](../runtime/README.md)。`runtime/requirements.txt` 只列生成 PE 加载入口时需要的可选依赖（LIEF、pefile），玩家不需要。
