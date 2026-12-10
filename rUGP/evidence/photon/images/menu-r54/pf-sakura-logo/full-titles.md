# PF 樱花篇全屏标题

G1272「其名为武」与 G1273「我名为冥夜」沿用已审定横幅 G449、G452（提交 a3a80e6）的字形组合和大小起伏。日版横幅和大标题的白字轮廓先按单一比例配准，两篇比例分别为 2.2866 和 2.2902。原版叠图见《大小一套》。小图压缩和原图描边带来少量边缘差异。

## 底图和字形

- G1272 的日文原图为 0713 工作树 `title_background_native_v1/native/pf_rio000_0x7e63c420_retail.png`，G1273 为同目录 `pf_rio000_0x7e706ad4_retail.png`。
- 现行中文取自《光子之花》BETA 0.2.0 候选 r58 安装器。每篇的两个资源成员在 r58 中逐字节相同。交接成员及替换前后 SHA-256 见 [PF-sakura-full-titles.json](../PF-sakura-full-titles.json)。
- 无字底用 ImageGen 分别生成全图参考和标题局部参考，再在原图上沿旧字面、浅蓝描边和向右下的阴影取蒙版。生成内容按原有发丝、外墙、窗台和雪景的可见边缘配准，边缘色差随局部过渡融合。局部参考框为 `(576, 72, 1280, 424)`。制作输入留在同任务的 `work/大标题`。
- 「其」「名」「我」「冥」「夜」从对应日文大图白字提取。G1272「为」「武」使用 Glow Sans SC Normal ExtraBold，G1273「为」使用同系列 Normal Heavy。字体为 v0.93，SIL Open Font License 1.1，文件在 `字体比对/fonts/GlowSansSC`。 [官方 v0.93 发布页](https://github.com/welai/glow-sans/releases/tag/v0.93)
- G1273 按 G452 定稿字面的高低关系和带粉边的视觉间距排字，进一步收紧「名」「为」「冥」之间的两处空档。「我」「名」「冥」「夜」保留日文全屏图的字面尺寸，「为」按横幅比例等比放大。对比整组居中和左对齐后采用左对齐，标题到冥夜发梢的距离最接近日文画面。
- 《大小一套》把两版中文沿整行等比对齐后叠图，白色为重合位置。横幅的「我」「名」字面更宽，保留日版大图字形后，叠图仍能看到这部分差异。
- 两篇共用 6 倍排字后一次缩回。字面 RGB 254/254/254，浅蓝边 RGB 124/200/254，宽 1.45 px。阴影 RGB 44/75/221，最高不透明度 78%，柔化半径 1.9 px，向右 1.75 px、向下 2.70 px，均以 1280×750 原尺寸计。

## 交接检查

两张成品和两张无字底均为 1280×750 RGBA。按整图原尺寸检查画面关系，按 3 倍检查字边、投影和间距，按 4 倍检查无字底上的发丝、街景、窗台及雪景。逐像素核对整张透明度，以及 `G1272-mask.png`、`G1273-mask.png` 外的 RGBA，均与日文原图一致。C 线可按 JSON 用每张成品替换对应的两个成员。

G1273 上一版 `80857cd` 的 SHA-256 为 `740376178D7B9E72F5E1ADDD921423ADBFD85F43583BA31F9A6FC6F62CF29ED7`。若合包方已导入上一版，只替换 G1273 指向的两个成员。JSON 的 `before_sha256` 继续对应 r58 基线。G1272 和两张无字底与上次交付逐字节一致。

当时的 `render_sakura_titles.py` 已于 2026-12-09 移出主分支，最后版本见[提交 `4309290`](https://github.com/RepressedAlliance/AgeReVerse/blob/4309290513a766701d35b7c60f792832f031ef23/rUGP/evidence/photon/images/menu-r54/pf-sakura-logo/render_sakura_titles.py)；现行配方在 [PF 篇章标题配方](../../../../../tools/images/photon_chapter_titles/README.md)。复现时将日版、`-imagegen.png` 全图参考及 `-imagegen-crop.png` 局部参考放在同一输入目录，运行 `python render_sakura_titles.py INPUT OUTPUT --fonts GLOW_SANS_DIRECTORY`。脚本依赖 Pillow、NumPy、SciPy，复用同目录横幅脚本里的轮廓排版参数。

ImageGen 两轮都指定只擦除日文整行以及蓝边、投影，延续原有明暗。G1272 明确要求接好冥夜的发丝、街道透视和窗台边线，G1273 明确要求接好雪地、远山和虚焦树枝。第一轮使用全图保持整体关系，第二轮使用标题位置的日文原图裁块补充局部细节。
