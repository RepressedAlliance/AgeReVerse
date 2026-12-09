# AGE2 小版本更新

小版本以上一版正式 ZIP 为基线，只替换规格文件列出的资源，其余载荷逐字节沿用。

| 规格 | 新版 | 基线 | 变化 |
| --- | --- | --- | --- |
| [tm-BETA-0.3.1.json](tm-BETA-0.3.1.json) | 帝都燃烧篇 BETA 0.3.1 | BETA 0.3.0 | 1 张人名卡，10 个布局文件里的 32 处中文图路径 |

从仓库根目录运行。需要 Windows x64、CPython 3.12、`AGE2/requirements.txt` 及
.NET Framework 4.x 的 x64 C# 编译器。输入是规格里锁定 SHA-256 的上一版正式 ZIP。

```powershell
python -m AGE2.tools.runtime.build_point_release --spec AGE2/packaging/releases/point/tm-BETA-0.3.1.json --published <上一版正式ZIP> --output <新目录>
python -m unittest discover -s AGE2/tests -p "test_*.py" -v
```

`localized_images` 中的图片取自本作 `images/zh-Hans` 目录。`align_gui_locale_slots`
会检查 `data_spec*/gui/layers` 下的每个布局，把指向共用 `data/gui/textures` 的中文图槽
改回日文图所在的本作目录；目标图不存在时构建失败。运行脚本、原版程序差分和其他资源
都不变。构建会核对安装器成员和手动 ZIP 文件列表与基线一致，运行安装器 `--verify`，
并把新安装器写进手动 ZIP 后逐一核对替换过的文件。
