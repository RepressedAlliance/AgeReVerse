# PF 樱花篇选篇横幅

复现 G449《其名为武》和 G452《我名为冥夜》的粉色标题字。日文原图取自 PF 篇章选择的对应横幅，按 `G449-ja.png`、`G452-ja.png` 命名。审核无字底按 `G449-plate.png`、`G452-plate.png` 命名。输入均为 348×152 RGBA。

用日文原图里保留字的字形，补字用 Glow Sans SC v0.93 Normal ExtraBold（G449 的「为」「武」）与 Normal Heavy（G452 的「为」）。两张共用硬边、外光和短影。字体许可为 OFL 1.1。[字体来源](https://github.com/welai/glow-sans/releases/tag/v0.93)

```powershell
python rUGP/tools/images/photon_chapter_titles/render_sakura.py --source "X:/pf/sakura-originals" --plates "X:/pf/sakura-plates" --g449-font "X:/fonts/GlowSansSC-Normal-ExtraBold.otf" --g452-font "X:/fonts/GlowSansSC-Normal-Heavy.otf" --output "X:/out/banners"
```

输出 `G449.png` 与 `G452.png`。需要查看备选布局时加 `--all-layouts`。[配方索引](PF-sakura-logo.json)记录日文输入 PNG 的哈希、中文成员和成稿哈希，其中 `before_sha256` 对应旧中文版本。输入位置和依赖见[总览](README.md)。版式使用这两张原图的字形轮廓和坐标，其他横幅需要重新定版。
