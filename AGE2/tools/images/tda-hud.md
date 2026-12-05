# TDA 驾驶舱 HUD

用日文原图复现 TDA01、TDA02、TDA03 和《帝都燃烧》的中文驾驶舱 HUD。配方记录每作的资源成员、文案、文字区域、四组共享字号与字重。原图的色板与透明层参与合成，指定区域之外保留原像素。

## 输入

- 从自己的日版游戏提取 [tda-hud.json](tda-hud.json) 的 `source_members` 所列成员。TDA01–03 可用 [FPD 工具](../fpd/README.md) 解包 `pack.bin`。按各作的成员表，解码 PNG 或 AVIF 为原尺寸 RGBA PNG，命名为 `01.png`、`02.png` 等。每作用自己的原图，保留原色值及 Alpha。
- 使用 Noto Sans SC 可变字体 `NotoSansSC-VF.ttf`（OFL 1.1），配方会核对字体文件哈希。[字体来源](https://github.com/notofonts/noto-cjk)
- 从仓库根目录安装依赖。下列命令是本次验收使用的版本组合。

```powershell
python -m pip install -r AGE2/requirements.txt numpy==2.5.0 scipy==1.18.1
```

## 出图

```powershell
python -m AGE2.tools.images.render_tda_hud --game tda03 --source "X:/tda03/hud-ja" --font "X:/fonts/NotoSansSC-VF.ttf" --output "X:/out/tda03-hud"
```

`--game` 支持 `tda01`、`tda02`、`tda03` 和 `teito`。用 `--ids 02 03` 可仅生成该作的指定图。用 `--recipe` 可传入同结构的自定义 JSON。输出目录须为空或尚未创建。

结果为对应编号的本地 PNG，以及记录各行原点和基线的 `layout.json`。三作清单中的 `01.png` 本来就沿用日版，工具直接复制。调用者按成员表自行处理部署。

| 样式 | 字号（像素） | 字重 | 整行横向比例 |
| --- | ---: | ---: | ---: |
| 武器 | 35 | 370 | 0.49 |
| 状态栏 | 28 | 900 | 0.90 |
| 武器选择 | 24.5 | 340 | 1.00 |
| 挂架与导弹 | 16 | 450 | 0.87 |

同组共用字号、字重和横向比例。每行按字体前进宽度排在同一基线上，使用日文区域确定原点和基线，8 倍绘制并做整行横向压缩，然后按像素面积缩回原尺寸。配方依赖指定原图的区域、颜色和透明度。其他版式须重新取样。本工具只负责静态 PNG 出图。
