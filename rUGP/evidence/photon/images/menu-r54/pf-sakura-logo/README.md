# PF 樱花篇选篇横幅

## 本轮定稿

- G449《其名为武》采用高位排法。保留日文原图「其」「名」的轮廓，等比放大约 6% 和 9%。「为」沿原版「は」的小字低位。「武」用字体原比例，字面顶部在 y=49，底部到 y=119，字高约 70 像素。四字整体居中，靠字距铺开。中文少两个字，内框两边比日文版略空。
- G449 同时试了齐底和舒展。齐底的「武」顶部回落，舒展的间距偏大，高位更接近原图「大字—中字—低位小字—高位大字」的节奏。Heavy 的「武」在原尺寸下比「其」「名」更重，故定稿的「为」「武」都用 Normal ExtraBold。
- G452《我名为冥夜》只把「为」换成 Normal Heavy。字面继续在原位居中，顶端和 28 像素字高与上一版一致。新字的竖画与周围四个字更相配。这张图和上一版的像素差集中在「为」及其柔边内，范围为 `[191, 233) × [83, 125)`。
- 两张保留上一版的白字和约 1.35 像素粉色硬边。外光为粉色、2.1 像素模糊、0.68 强度，向下 1 像素。右下短影为 0.4 像素模糊、0.74 强度，向右 0.45、向下 1.65 像素。两张用同一套参数。

用日文原图、上一版和新图对照，自检了原尺寸、三倍局部及同组全家福。两张均为 348 × 152 RGBA，全图 alpha 及 `[62, 331) × [44, 131)` 以外的像素与日文原图一致。同组另外四张使用现行中文图。交付的是静态成品，合包与选篇界面实机复验交接给合包方。

## 字体登记资料

未来荧黑（Glow Sans SC）v0.93，SIL Open Font License 1.1。以下两款供后续补登到 Fonts-ThatFitTheGame。原字体及许可说明在「樱花logo重做/字体比对/fonts/GlowSansSC」，字体文件随本地来源保留。 [官方 v0.93 发布页](https://github.com/welai/glow-sans/releases/tag/v0.93) · [SIL OFL 1.1](https://openfontlicense.org/open-font-license-official-text/)

| 用途 | 字体文件 | SHA-256 |
| --- | --- | --- |
| G449「为」「武」 | `GlowSansSC-Normal-ExtraBold.otf` | `9275b784cee7d885bdb5d9b1bf54b275de8caf79169b989b9f42aa84f20800fa` |
| G452「为」 | `GlowSansSC-Normal-Heavy.otf` | `6f7c4704c1ebf564cbd5fbefed3f497fc7d735521364debe2feb3b38153ec321` |

## 复现和接入

```text
python render_sakura.py <输入目录> <成品目录> --g449-font <GlowSansSC-Normal-ExtraBold.otf> --g452-font <GlowSansSC-Normal-Heavy.otf> --all-layouts
```

输入为「樱花logo重做/work」内的 `G449-ja.png`、`G452-ja.png` 及对应的 `-plate.png`。脚本依赖 Pillow（含 RAQM）、NumPy、SciPy。排字用 6 倍画布，所有本轮调整过的字形等比缩放，合成后一次缩回。

`PF-sakura-logo.json` 的 `before_sha256` 对应菜单统一批次初版，保留这一基线用于从该批次直接换图。`after_sha256` 是本轮定稿。若合包已使用本轮对照中的「上一版」，G449 旧图 SHA-256 为 `878A849E64066CDB93798ABD02CE6D3BCB24C3C071F30027EAFA4F6917152793`，G452 旧图为 `C08730E7EFD3A248B4F8BDF40E8B4216F11E3DB41F47B7606C5C4FF2AB054B92`。若从 r52 开始，以整批的 `PF.json` 为准。
