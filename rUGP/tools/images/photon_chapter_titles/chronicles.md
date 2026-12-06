# PF《继承》《赎罪》篇章标题

从日文原图及审核无字底重排全屏整行和缩略图大字。左侧小标题从同一份全屏成稿缩小取得。字体为 `NotoSerifSC-VF.ttf`，Noto Serif SC 可变字体字重 900，OFL 1.1。所用版本文件的 SHA-256、排字与阴影参数、中文包成员和成稿哈希见 [chronicles.json](chronicles.json)。[字体来源](https://github.com/notofonts/noto-cjk)

| 篇章 | 全屏 1280×750 | 缩略图 194×116 |
| --- | --- | --- |
| 继承 | G1277 · `rio000` / `0x7ea5d1ec` | G458 · `rio000` / `0x1d3a73ac` |
| 赎罪 | G1274 · `rio000` / `0x7e7d6300` | G454 · `rio000` / `0x1d37cd64` |

Steam 日版的这些记录位于 `photonflowers11.rio`（原提取文件名使用 `rio000`）。各记录的长度见配方。把提取的日文图命名为 `<ID>-ja.png`，审核无字底命名为 `<ID>-textless.png`，均为 RGBA。无字底保留全图 Alpha 和相应标题蒙版以外的像素。从仓库根目录运行。依赖与提取入口见[总览](README.md)。

```powershell
python rUGP/tools/images/photon_chapter_titles/render_chronicles.py inheritance --source "X:/pf/originals" --plates "X:/pf/plates" --font "X:/fonts/NotoSerifSC-VF.ttf" --output "X:/out/inheritance"
python rUGP/tools/images/photon_chapter_titles/render_chronicles.py atonement --source "X:/pf/originals" --plates "X:/pf/plates" --font "X:/fonts/NotoSerifSC-VF.ttf" --output "X:/out/atonement"
```

每条命令生成该篇两张 `<ID>.png`。换用其他底图或字体文件会影响成稿一致性。
