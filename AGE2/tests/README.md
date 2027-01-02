# AGE2 测试

[返回 AGE2](../README.md) · [工具](../tools/README.md) · [CI 检查范围](../../docs/project/ci-checks.md)

自动测试只用合成数据和仓库里的公开表，不需要安装游戏。它们检查格式分支和数据结构。安装、显示和各路线演出还需实机验证。

在仓库根目录运行（CI 跑的就是这一条）：

```powershell
python -m pip install -r AGE2/requirements.txt
python -m unittest discover -s AGE2/tests -p "test_*.py" -v
```

| 目录 | 覆盖的代码或数据 |
| --- | --- |
| `fpd/` | [`tools/fpd/`](../tools/fpd/README.md)：FPD 目录解析与筛选提取 |
| `egpack/` | [`tools/egpack/`](../tools/egpack/README.md)：编解码、清单导出、变更表、写回与校验 |
| `text/` | [`tools/text/`](../tools/text/README.md)：公开译文表导出和复核清单 |
| `uistring/` | [`tools/uistring/`](../tools/uistring/README.md)：UI 字符串精确替换 |
| `images/` | `tools/images/ui_zh.py` 的中文副标题排版 |
| `games/` | 各作公开译文表的行身份、冻结行数，以及与公开导出附表是否一致 |
| `imperial/` | 帝都燃烧篇构建脚本、图片清单、共用字卡渲染、程序差分和字体角色 |
| `packaging/` | Windows 安装引擎和语言切换缓存（见下文，需单独运行） |

`packaging/` 里的脚本不在 `unittest` 自动发现范围内，因为它们要编译并运行真实的 C# 安装引擎，或需要 Node.js：

```powershell
node AGE2/tests/packaging/test_gui_locale_cache.cjs
python AGE2/tests/packaging/run_install_engine_tests.py
python AGE2/tests/packaging/run_kiminozo_installer_tests.py
python AGE2/tests/packaging/run_kiminozo_deck_tests.py
```

它们只在新建的临时目录里操作，不碰 Steam、AppData 或存档。详细说明见[运行时技术说明](../runtime/README.md)和 [Windows 安装工具说明](../packaging/windows/README.md)。

### 君望后续版本的打包检查

`run_kiminozo_deck_tests.py` 使用模拟的 Steam 库检查桌面入口、校验值、进程占用、Proton 映射和异常目录。脚本不会启动 Steam 或调用 Proton。实机范围单独记录。

运行 `node AGE2/tests/packaging/test_kiminozo_exit.cjs` 可在无游戏的环境下模拟 RTSS 图层与 DirectX 着色器转换组件的延迟加载和缺失情况。运行 `node AGE2/tests/packaging/test_kiminozo_window.cjs` 可检查全屏切回窗口的调用顺序和适用范围。打包检查还会确认三个组件的运行脚本中各有一份对应的[退出和窗口修正](../runtime/README.md#君望关闭窗口后仍在运行)。

每次构建统一包时，另用 Python 3.11 或更新版本检查本地暂存目录。安装器展开后也可再查一次。将下方路径换成含 `manifest.json`、`variants` 和 `kiminoaz` 的目录。

```powershell
python -B -X utf8 AGE2/tests/packaging/check_kiminozo_resources.py --staging 'D:\KimiNozo\staging'
```

此项使用维护者本地持有的资源，不在公开 CI 中运行。1.0.1 及以后的统一包在编译前自动调用。检查覆盖餐厅制服图及定位文件、书架背景、鉴赏选图、翻页语音选项、鸽群拟声字、鉴赏空位的语种、退出、窗口恢复与中文标题。退出码 1 表示需要复核。历史 1.0.0 的资源范围不同，不能用新清单统计旧版问题数。

- KZ-10 双向核对剧情及片尾的调用表与实际图片。一个逻辑名可以对应多张视图。另查 EER 鉴赏缩略图的直接读取路径。
- KZ-11 独立核对场景文件范围和内容，包含带编号的视图和原版有定位信息的组件。即使图片和调用表同时漏掉一项，或把日文原图改名放回中文目录，也会报错。
- KZ-12 分别核对三版界面图片、布局中声明的资源路径和控件选择的图片标签。文字一致的普通及高亮状态也要分别核对。声明一张图并不能保证按钮用到了它。
- KZ-13 按文字编号核对简体中文片尾表，另查电视新闻的说话人名牌和追加篇倒数口令。日版原写作 `Special Thanks` 的行保留英文，原写作「スペシャルサンクス」的行使用中文。修改译稿时先核对原译者的指定用法，再按岗位、本人署名和作品名分别审阅。

图片或鉴赏列表有意更新时，先核查同一镜头、不同光线和同一进程的语言切换，确认内容后再更新测试中的摘要。文本长度或字体变更时，同步核对 `voice` 使用的三档字数和可用范围。这个脚本只读清单指定的文件，无法判断游戏实际显示效果、解锁情况或行文质量。
