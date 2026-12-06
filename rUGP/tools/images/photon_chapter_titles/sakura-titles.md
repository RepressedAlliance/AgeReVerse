# PF 樱花篇全屏大标题

复现 G1272《其名为武》和 G1273《我名为冥夜》的全屏标题。保留字从全屏日文原图提取，字号起伏、间距和补字字重沿用[选篇横幅](sakura-banners.md)。全屏版统一用白字、浅蓝边和柔影。G1273 按日文左缘对齐。

| 输入日文图 | PF 来源 |
| --- | --- |
| `G1272-ja.png` | `rio000` / `0x7e63c420` |
| `G1273-ja.png` | `rio000` / `0x7e706ad4` |

另需 `G1272-textless.png` 和 `G1273-textless.png`。原图和无字底均为 1280×750 RGBA，校验标题区域外的像素和整图 Alpha。在字体目录放 Glow Sans SC v0.93 的 `GlowSansSC-Normal-ExtraBold.otf` 和 `GlowSansSC-Normal-Heavy.otf`。许可为 OFL 1.1。[字体来源](https://github.com/welai/glow-sans/releases/tag/v0.93)

```powershell
python rUGP/tools/images/photon_chapter_titles/render_sakura_titles.py --source "X:/pf/title-originals" --plates "X:/pf/title-plates" --fonts "X:/fonts" --output "X:/out/full-titles"
```

输出 `G1272.png`、`G1273.png`。[配方索引](PF-sakura-full-titles.json)记录两张图各自对应的两个包内成员和成稿哈希。运行环境见[总览](README.md)。精确复现需要指定章节的审核无字底，包括标题遮盖到的头发和街景。
