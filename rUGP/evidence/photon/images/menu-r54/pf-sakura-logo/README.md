# PF 樱花篇选篇横幅

## 本轮定稿

- G449《其名为武》采用收紧后的高位排法。「其」「名」保留日版轮廓，「为」「武」用 Glow Sans SC Normal ExtraBold。四字均等比缩放。高位版四字字面高 73、69、35、76 像素，「为」压低放在「名」和「武」之间，相邻粉边接合，白色字心分开。
- G449 同时试了齐底。高位版的「武」更靠近上框，大字和低位小字的起伏更清楚。四字居中，保留正常字形比例后，两侧留白仍比原图多。ExtraBold 的「武」较接近日版「其」「名」的笔画粗细。
- G452《我名为冥夜》沿用已通过的 Heavy 版「为」。本轮交付前核对 G452 整张 PNG 与通过版逐字节一致。
- 两张保留上一版的白字和约 1.35 像素粉色硬边。外光为粉色、2.1 像素模糊、0.68 强度，向下 1 像素。右下短影为 0.4 像素模糊、0.74 强度，向右 0.45、向下 1.65 像素。两张用同一套参数。

把 G449 日文原图、两种收紧排法及 G452 通过版并排，核对了原尺寸、三倍放大及同组全家福。两张均为 348 × 152 RGBA，全图 alpha 及 `[62, 331) × [44, 131)` 以外的像素与日文原图一致。同组另外四张使用现行中文图。交付的是静态成品，合包与选篇界面实机复验交接给合包方。

## 字体登记资料

未来荧黑（Glow Sans SC）v0.93，SIL Open Font License 1.1。以下两款供后续补登到 fonts。原字体及许可说明在「樱花logo重做/字体比对/fonts/GlowSansSC」，字体文件随本地来源保留。 [官方 v0.93 发布页](https://github.com/welai/glow-sans/releases/tag/v0.93) · [SIL OFL 1.1](https://openfontlicense.org/open-font-license-official-text/)

| 用途 | 字体文件 | SHA-256 |
| --- | --- | --- |
| G449「为」「武」 | `GlowSansSC-Normal-ExtraBold.otf` | `9275b784cee7d885bdb5d9b1bf54b275de8caf79169b989b9f42aa84f20800fa` |
| G452「为」 | `GlowSansSC-Normal-Heavy.otf` | `6f7c4704c1ebf564cbd5fbefed3f497fc7d735521364debe2feb3b38153ec321` |

## 复现和接入

这里的 `render_sakura.py` 是当时交付用的版本，已于 2026-12-09 移出主分支，最后版本见[提交 `4309290`](https://github.com/RepressedAlliance/AgeReVerse/tree/4309290513a766701d35b7c60f792832f031ef23/rUGP/evidence/photon/images/menu-r54/pf-sakura-logo)。现行配方在 [PF 篇章标题配方](../../../../../tools/images/photon_chapter_titles/README.md)。

```text
python render_sakura.py <输入目录> <成品目录> --g449-font <GlowSansSC-Normal-ExtraBold.otf> --g452-font <GlowSansSC-Normal-Heavy.otf> --all-layouts
```

输入为「樱花logo重做/work」内的 `G449-ja.png`、`G452-ja.png` 及对应的 `-plate.png`。脚本依赖 Pillow（含 RAQM）、NumPy、SciPy。排字用 6 倍画布，所有本轮调整过的字形等比缩放，合成后一次缩回。

`PF-sakura-logo.json` 的 `before_sha256` 对应菜单统一批次初版，保留这一基线用于从该批次直接换图。`after_sha256` 是本轮定稿。若合包已使用本轮对照中的「上一版」，G449 旧图 SHA-256 为 `878A849E64066CDB93798ABD02CE6D3BCB24C3C071F30027EAFA4F6917152793`，G452 旧图为 `C08730E7EFD3A248B4F8BDF40E8B4216F11E3DB41F47B7606C5C4FF2AB054B92`。G449 此次返修前的疏排图 SHA-256 为 `22AB557D5E6EA2B04ED813E93097C08D8CF9813295EB20396511370B5BCB4FBD`，归档于「樱花logo重做/B线/旧/6f46521」。若从 r52 开始，以整批的 `PF.json` 为准。
