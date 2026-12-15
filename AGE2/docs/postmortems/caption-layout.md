# 图片字幕排版：把字排正，也放对位置

[AGE2 技术案例](README.md) · [图片本地化流程](../../../localization/images/README.md)

图片字幕的最终显示由图片内部布局与脚本放置坐标共同决定。下面以帝都燃烧和 TDA 的 AGE2 字幕为例，说明怎样避免偏移、裁切和正文遮挡。

## 保留原版演出位置

原版既有单独显示的字幕，也有与正文同时出现的抬高字幕。将帝都的 `0,-2145,723`、`0,-2170,723` 统一改成普通字幕的 `0,-1550,723`，会消除演出为正文预留的空间。

[#89](https://github.com/RepressedAlliance/AgeReVerse/issues/89) 暴露了另一个问题。琵琶湖舰队场景中，英文一行的字幕在中文里排成两行。0.3.1 沿用原坐标时，第一行超出顶边，宽窗口还会进一步裁掉第二行。0.3.2 的[小版本构建](../../tools/runtime/imperial_telops.py)保留底部字幕的位置，按中文图片实际可见上沿计算抬高字幕的位置。在 1280×720 画面中，第一行从距顶约 96 像素处开始。检查时还要把窗口拉宽，确认上下裁切后仍能读全。

山城和唯依的面部特写互相叠化时，第 95、96 号字幕按上方位置排会挡住眼睛。这两句放在脸下方、正文上方，复查时要看叠化过程和停稳后的画面。

日文字幕图也可能只是 1×1 透明占位。此时从配对素材和脚本确定画布与调用，不能把占位图当作最终图片尺寸。文案依据对应日语语音听译并独立复核；适用的英文版字幕图可以提供实际画布与版式模板，其语言标记也不排除它作为中文写回目标。英文译文不代替日语原意判断。

这体现[通用本地化原则](../../../localization/principles.md)：先确认同一原作内容，再分别选择中文呈现、制作底稿和实际目标。原作已有语音与其他版本新增字幕载体可以关联成一项中文任务，无须补造同形式日文图片。

## 对齐实际可见的字形

字体测量框包含侧边距与标点留白，按测量框居中，实际文字仍可能偏移。先渲染文字和描边，再量取透明通道的非透明边界，按可见字形完成水平对齐并保持底边。

多行字幕另需固定基线距离。逐行继承不同字形中心、或按首行字体度量计算行距，都会让短行与长行看起来不齐。共享工具 [caption_layout.py](../../tools/images/caption_layout.py) 按可见字形排每一行；带小字注音的字卡保留原作字号层级与相对位置。

| 素材 | 实现参数示例 |
| --- | --- |
| 帝都字幕 | 1280×720 画布，24px 字号，2px 描边，32px 基线距离，可见底边 y=673 |
| TDA 普通开篇字卡 | 20px 字号，28px 基线距离；特殊小注音单独排版 |

这些是对应素材的参数。其他游戏应根据原画布、场景坐标与显示空间重新确定，不能照搬为统一标准。

## 控制字幕与正文共同占用的空间

中文增加一行可能超出抬高字幕的空间。帝都生成器统一字号并限制可见字高，超限时调整断行，不逐句缩字。对应英文字幕的可见高度用于空间参照；它不取代日语文案依据。

字幕中心左偏的修正也不能只改脚本坐标。TDA 附加字幕曾因字体测量框留下约 5.5–6px 偏差，后续候选改为最终可见字形对齐。候选图的静态修正与某个安装包的采用、实际剧情显示应分别确认。

## 复用时检查什么

- 保留原画布和可见字形底边，结合场景坐标检查裁切、中心和抬高字幕的高度。
- 对照脚本的实际调用，区分单独字幕、与正文同显的字幕及未调用记录。
- 回到对应剧情检查同显、清除时机与语言切换。图片和脚本静态检查不能代替这些实机行为。

实现见[帝都生成器](../../games/imperial-capital-burns/tools/build_phase1.py)的 `render_telop`、`patch_telop_positions` 及共享排版工具。

## English

Meaning evidence, authoring base and delivery target need not be the same asset.
A Japanese 1×1 transparent placeholder does not constrain the final subtitle
canvas. Translate and independently review the Japanese speech; an appropriate
English-edition subtitle image may supply the actual canvas/layout template and
target path.

Preserve verified scene-specific coordinates and fit Chinese lettering to the
available space. Center the rendered alpha bounds rather than font advance
boxes, use consistent line pitch, and fit raised captions into the space shared
with dialogue. The numerical recipes above are specific to Imperial and
ordinary TDA cards. Check actual calls and display/clear timing in game. Static
layout, package adoption and in-game behavior are separate checks.
