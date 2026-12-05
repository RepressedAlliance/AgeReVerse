# AGE2 测试

[返回 AGE2](../README.md) · [工具](../tools/README.md) · [CI 检查范围](../../docs/project/ci-checks.md)

这些测试只用合成数据和仓库里的公开表，不需要安装游戏。它们证明格式分支和数据结构没有退化，不代替真实版本的安装、显示和全路线实机检查。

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
```

它们只在新建的临时目录里操作，不碰 Steam、AppData 或存档。详细说明见[运行时技术说明](../runtime/README.md)和 [Windows 安装工具说明](../packaging/windows/README.md)。
