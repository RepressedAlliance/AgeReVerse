# AGE2 独立中文运行时

本目录保存 Steam 帝都燃烧、TDA00–03 的版本专用运行时源码及《君望》的退出和窗口兼容处理。
源码包含中文语言、资源选择、正文排版、字体缓存与存档摘要修正。挂钩和配置按游戏版本绑定，完整内容与实机覆盖范围见[适用范围](../docs/limitations.md)。

## 君望关闭窗口后仍在运行

本篇与 AEC+ 退出时，主线程会持有 C 运行库的退出锁并等待渲染线程。若渲染线程在卸载 RTSS 的 Vulkan 图层或 DirectX 着色器转换组件时请求同一把锁，窗口虽已关闭，Steam 仍在计时。

构建中文资源时，在 EE、社区 EER、AEC+ 各自的 `age2-cn.js` 初始化块中加入一次 [kiminozo_exit.js](hooks/kiminozo_exit.js)，再生成组件清单。脚本启动后的前 30 秒每 250 毫秒用 [GetModuleHandleExW](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getmodulehandleexw) 分别查询 `RTSSVkLayer64.dll` 和 `dxilconv.dll`。之后只对尚未出现的模块每 2 秒查询一次，兼顾进入剧情后才加载组件的情况。每找到一个已加载的模块就为当前游戏保留一个引用到进程结束，随即停止查询该模块。这样渲染线程退出时不必卸载最后一份引用。脚本不加载新 DLL，也不修改 RTSS、Steam 或系统的设置。

在仓库根目录运行 `node AGE2/tests/packaging/test_kiminozo_exit.cjs` 检查两个模块的加载顺序、长期缺失、延迟加载和停止查询的时机。实机用有图层和无图层的环境分别验证标题退出、读档后退出和重新启动，核对 Steam 已停止跟踪游戏进程。其他原因引起的退出异常需另行定位。

## 君望从全屏返回窗口后无法使用播放控制

日文 EE 和 AEC+、中文 EE 和 EER 都在 Windows 上复现过。先进入剧情，再到设置中打开全屏并关掉。回到剧情，台词可以继续，底部的自动播放和快进面板却点不开。旧版本可先用标题栏最大化再还原窗口。

原程序在恢复边框前后各执行了一次窗口还原。第一次用无边框时的尺寸触发重新布局，画面和可点击范围出现偏差。构建时把 [kiminozo_window.js](hooks/kiminozo_window.js) 接在上述退出修正后面。它只对已核对的 Windows 引擎生效。第一次调用 [ShowWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-showwindow) 时保留最大化状态，交给原程序恢复边框后再还原。其他调用、未知版本和 Wine / Proton 均保持原行为。

运行 `node AGE2/tests/packaging/test_kiminozo_window.cjs` 检查适用范围和还原顺序。游戏内需验证切换前后同一位置均能打开面板，自动播放和快进都能开启及停止，右侧菜单仍可用。

## 加载流程

`tools/runtime/pe_loader.py` 在本地原版 x64 EXE 中增加 Frida Gadget 导入及
初始化等待入口。Gadget 的配置加载生成的 `age2-cn.js`；脚本安装挂钩后设置
就绪标记，入口再进入原程序。初始化超时会提示并退出，不带病进入游戏。
玩家不需要浏览器、Python 或 Frida 命令行。

`tools/runtime/exe_delta.py` 生成并验证程序差分，安装器检查原版与结果的哈希。
原版 EXE、Gadget DLL、商业游戏资源与字体不随源码提交。生成的差分和安装包
也是本地构建产物。挂钩使用固定 RVA，不得直接用于未知版本。

## 各层的中文标识

| 层级 | 中文标识 | 实现 |
| --- | --- | --- |
| 游戏语言 | 9 | 放行语言编号，菜单映射 Auto / EN / JP / CN |
| EGPACK 正文 | `zh_hans` | TDA 使用原生多语言字段；帝都额外保有中文字符串 |
| 菜单图片 | `_zh` | 需同时准备图片与 GUI 资源声明，支持切回日英 |
| 剧情图片 | `_ck` | 修正独立的剧情图片语言选择入口 |
| 字体配置 | `Font_cn.cfg` | 仅在中文模式条件选择，保留日英配置 |
| 存档摘要键 | `ck` | 简中 9 的序列化键；不能使用会被读成 8 的 `zh` |

松散资源仍放在 `%LOCALAPPDATA%/ancr/<game>/data/root`。
仅放置文件不会自动创建上述语言通道。`build_script.py` 组合基础模块、各作挂钩、
存档摘要、TDA GUI 字体缓存以及正文排版模块。

`build_script(..., window_title=True)` 启用中文窗口标题。`window_title.js` 在启动时校验
原生 `appdispname` 表，并将表内各语言项指向同一个中文名称。引擎照原样拼接版本号。
游戏内切换语言时窗口标题持续显示同一个名称。表只在进程内修改，卸载脚本并恢复原版程序后，
启动游戏即显示原版标题。

君望的 EE 与社区 EER 使用「你所期望的永远 ～增强版～」，AEC+ 在其后加「追加篇合集+」。
将 [共用标题脚本](hooks/window_title.js) 和 [君望标题配置](hooks/kiminozo_title.js) 按此顺序放在各自的
`age2-cn.js` 中，位于 `keep` 初始化之后、`Interceptor.flush()` 之前。两个程序各有 12 个语言项。
配置会核对原始标题，表不匹配时保持原样。此改动不涉及 Steam 库名称、游戏文件名、存档路径和游戏版本号。
在仓库根目录运行 `node AGE2/tests/packaging/test_kiminozo_title.cjs` 可独立检查两个标题表。

## 正文与字体

- 正文自动换行仍使用引擎显示链路，在其基础上调整中文分片与分行选择。
  TDA01–03 的普通正文另有针对已选字体标定的布局规划；复杂控制符、注音、
  多记录及不匹配的几何条件走保守分支，不把普通句模型套用到所有节点。
- `body_layout` 中的字宽数据与当前可可体 Bold 对应，换字体后不能直接声称标定仍有效。
- EGPACK 的字面 `\n` 与真实 CR/LF 不同。默认拒绝手动换行；原文同数量保留或
  逐项 `line_break_reason` 审定的中文正文可使用字面 `\n`。写回与重新解析通过
  不等于该位置的视觉布局已实测。普通正文不逐句添加强制换行。
- 中文沿用原版 CJK 字号选择，避免误用英文尺寸；帝都修正字体/高度变化后
  父节点位置未刷新的裁切问题。
- `tda_gui_locale.js` 在语言改变时使同文节点重新生成文字纹理，解决“音量”等
  中日相同文字仍沿用启动语言字体的问题。

当前选字：正文白无常可可体 Bold，角色名美呗嘿嘿体 3.0，系统 IBM Plex Sans SC Regular。
字库与补字二进制不在本目录；免费商用声明与开源许可应分别核实，不能混用概念。

## 存档摘要修正

`save_preview.js` 修正两个独立问题：原生摘要生成只遍历 JP/EN，增加 CN=9；
原生写入把 9 写成 `zh`，读取却将其识别为 8，因此只在摘要写入调用点改成 `ck`。
不更改全局图片后缀，不修改玩家存档结构。此前没有中文摘要的旧档需载入后重新保存。

新增语言或移植到另一作时，应分别检查保存、退出重启和跨语言读档页。

## 使用限制

语言切换、缓存、Log 和细线显示应按各作实际调用与原版行为验证。格式检查不能代替全路线或所有显示条件。具体问题见[适用范围](../docs/limitations.md)，实现原因见[缓存与资源读取](../docs/postmortems/language-switch-cache.md)和[细横线显示](../docs/postmortems/horizontal-bar.md)。

## 可复用入口

- `../tools/runtime/build_script.py`：`build_script(game, ready_rva, hooks)`，其中
  `ready_rva` 来自 `embed_runtime` 的返回元数据，不能任意填写。
- `../tools/runtime/build_installers.py`：从已有、已审定 staging 构建安装器。
- `../tools/runtime/verify_release_resources.py --help`：按提取的原版检查语言隔离。
- `../packaging/windows/README.md`：安装器布局、备份与失败恢复。
- `../tools/images/`：保留原英文主体的 UI 副标题、字幕、说明与语音标签绘制。

仓库提供技术组件，不包含一键重建所有最终图片和字体所需的私有输入及全部本地
研究脚本。不要把源码公开等同于已发布新的玩家补丁。

在仓库根目录运行：

```powershell
python -m unittest discover -s AGE2/tests -p "test_*.py"
node AGE2/tests/packaging/test_gui_locale_cache.cjs
python AGE2/tests/packaging/run_install_engine_tests.py
```

最后一项需要 Windows .NET Framework 编译器，会自行编译测试程序，只操作新建的
合成游戏目录，不接触 Steam 安装或真实存档。PE 构建的额外依赖见
`../tools/runtime/requirements.txt`；运行与再分发 Gadget 时另遵守其上游许可。
