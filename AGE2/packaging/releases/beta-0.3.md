# AGE2 五部窗口标题和开机声明更新

| 游戏 | 新版 | 构建基线 |
| --- | --- | --- |
| TDA00 | BETA 0.3.0 | BETA 0.2.2 |
| TDA01 | BETA 0.4.0 | BETA 0.3.4 |
| TDA02 | BETA 0.3.0 | BETA 0.2.2 |
| TDA03 | BETA 0.3.0 | BETA 0.2.8 |
| 帝都燃烧篇 | BETA 0.3.0 | BETA 0.2.2 |

从仓库根目录运行。需要 Windows x64、CPython 3.12、`AGE2/requirements.txt`
及 .NET Framework 4.x 的 x64 C# 编译器。构建输入包括对应的
[12 月 5 日正式 ZIP](2026-12-05/inputs.json)、匹配的原版 Steam EXE 和同一套定稿 PNG。
声明页输入为 `AGE2-横版-1920x1440.png` 和 `AGE2-竖版-1440x1920.png`，其 SHA-256
由构建工具锁定。

```powershell
python -m AGE2.tools.runtime.build_beta_03_release --game tda00 --published <正式ZIP> --original <原版EXE> --landscape <横版PNG> --portrait <竖版PNG> --output <新目录>
python -m AGE2.tests.packaging.check_window_title_hook --installer <五部的安装器路径>
python -m unittest discover -s AGE2/tests -p "test_*.py" -v
```

其他作品使用 `--game tda01`、`tda02`、`tda03` 或 `tm`。
构建使用同一套维护安装器源码，扩充路径与哈希归属表以涵盖构建基线。
新版游戏载荷的变化仅限 `game/age2-cn.js` 及两张开机声明 WebP。
运行脚本启用中文窗口标题，标题版本号继续由游戏拼接。声明纹理沿用原有路由，
以完整画布无损编码。构建会运行安装器 `--verify`、核对安装器和手动 ZIP 的文件，
并从两种包内解码回读声明页，与各自 PNG 逐像素核对。

升级和卸载复验通过 `AGE2/tests/packaging/OfflineMaintenance.cs` 调用实际安装器入口。
在隔离目录展开基线 ZIP 的活动文件，准备同一份合法 Steam 原 EXE 作为备份。
升级后按新清单逐路径比对 SHA-256。再用历史附件验证清退已收录的旧文件。
卸载时检查原程序 SHA-256、活动补丁文件归档以及存档、设置、语言选择保留。
