"""Render the approved horizontal or vertical AGE2 boot notice (v3)."""

import argparse
import sys
from pathlib import Path

SHARED_IMAGES = (Path(__file__).resolve().parents[3] / "Localization-MakeGamesSpeak"
                 / "Tools-LetToolsHandleRepetition" / "images")
sys.path.insert(0, str(SHARED_IMAGES))
from chrome_notice import font_face, screenshot_notice


TEMPLATE = """<!doctype html><html><head><meta charset="utf-8"><style>
@FONTS@

body{margin:0}
.page{position:relative;width:@WIDTH@px;height:@HEIGHT@px;background:#f0f0f0;overflow:hidden}
.safe{position:absolute;@SAFE@;display:flex;align-items:center;justify-content:center}
.inner{display:flex;flex-direction:column;align-items:center;transform:translateY(@LIFT@px)}
.warn{font:700 38px/48px RHR;color:#141414;text-align:center;text-shadow:3px 3px 5px rgba(60,60,60,.6)}
.warn p{margin:0} .warn p+p{margin-top:48px}
.cr{display:flex;align-items:stretch;gap:44px;}
.k{font-family:SHH;font-weight:900;font-feature-settings:'palt';white-space:nowrap;line-height:1;color:#141414}
.L{position:relative}
.L .g{position:absolute;left:0;top:0;transform-origin:0 0;color:#141414}
.L .s{position:absolute;transform-origin:100% 100%;text-align:right;color:#141414}
.W{position:relative}
.W .ln{position:absolute;left:0;transform-origin:0 0;font-weight:700}
.a1{color:#d4232a} .a2{color:#d4232a}
</style></head>
<body><div class="page"><div class="safe"><div class="inner" id="inner"><div class="warn">@WARNING@</div><div style="height:@GAP@px"></div><div class="cr" id="cr">
<div class="k L" id="L"><div class="g" id="g0">由</div><div class="g" id="g1">压</div><div class="g" id="g2">抑同盟</div>
<div class="s" id="s1">进行 AI</div><div class="s" id="s2">辅助汉化</div></div>
<div class="k W" id="W">
<div class="ln"><span class="a0">补丁仅供学习交流使用，禁止用于商业用途</span></div>
<div class="ln"><span class="a0">补丁完全免费，不参与任何盈利活动</span></div>
<div class="ln"><span class="a0">特别鸣谢</span><span class="a1">「主任保护协会」</span></div>
<div class="ln"><span class="a0">启发本项目采用 AGE2 引擎的松散文件资源覆盖方式。</span></div>
<div class="ln"><span class="a0">TDA00 审核与校对：</span><span class="a2">ScRm</span></div>
<div class="ln"><span class="a0">各篇文本纠错与修订：</span><span class="a2">ScRm · 骁飞 · Tsubaki-G</span></div>
<div class="ln"><span class="a0">感谢所有参与测试、截图反馈和术语讨论的玩家。</span></div>
<div class="ln"><span class="a0">欢迎加入反馈群：</span><span class="a1">273626767</span>
</div></div></div></div></div></div>
<script>
const CREDIT_SCALE = 0.8;
const LOGO_SCALE = 0.86;
const WIDTH_FACTOR = @WIDTH_FACTOR@;
const FIXED_WIDTH = @FIXED_WIDTH@;

function measureWidth(element, size) {
  element.style.fontSize = size + 'px';
  element.style.transform = 'none';
  return element.scrollWidth;
}

function layout() {
  const warning = document.querySelector('.warn');
  let warningWidth = 0;
  for (const paragraph of warning.querySelectorAll('p')) {
    const range = document.createRange();
    range.selectNodeContents(paragraph);
    warningWidth = Math.max(warningWidth, range.getBoundingClientRect().width);
  }
  const blockWidth = FIXED_WIDTH > 0 ? FIXED_WIDTH : Math.round(warningWidth * WIDTH_FACTOR);
  const gap = Math.round(blockWidth * 0.036);
  const signature = document.getElementById('L');
  const by = document.getElementById('g0');
  const first = document.getElementById('g1');
  const second = document.getElementById('g2');
  const creditWall = document.getElementById('W');
  const lines = [...creditWall.querySelectorAll('.ln')];
  const lineWidths = lines.map(line => measureWidth(line, 100) / 100);
  const heightPerWallPixel = lineWidths.reduce((sum, width) => sum + 1.0 / (width * CREDIT_SCALE), 0);

  // Both columns share one height. Solve for the large type size using their widths.
  const prefixRatio = 0.36;
  const heightPerEm = prefixRatio + 1.88;
  const widthPerEm = measureWidth(second, 100) / 100 * LOGO_SCALE;
  const large = (blockWidth - gap) * heightPerWallPixel / (heightPerEm + widthPerEm * heightPerWallPixel);
  const signatureWidth = Math.round(large * widthPerEm);
  const blockHeight = Math.round(large * heightPerEm);
  const creditWidth = blockWidth - gap - signatureWidth;

  by.style.fontSize = (large * prefixRatio) + 'px';
  by.style.transform = `scaleX(${LOGO_SCALE})`;
  by.style.top = (-large * prefixRatio * 0.06) + 'px';
  first.style.fontSize = large + 'px';
  first.style.transform = `scaleX(${LOGO_SCALE})`;
  first.style.top = (large * prefixRatio) + 'px';
  second.style.fontSize = large + 'px';
  second.style.transform = `scaleX(${LOGO_SCALE})`;
  second.style.top = (large * prefixRatio + large * 0.94) + 'px';

  // Fill the notch beside 压 with two right-aligned lines.
  const firstWidth = measureWidth(first, large);
  const notchWidth = signatureWidth - firstWidth * LOGO_SCALE - large * 0.10;
  const notchBottom = large * prefixRatio + large * 0.94 - large * 0.02;
  const topNotchLine = document.getElementById('s1');
  const bottomNotchLine = document.getElementById('s2');
  let notchSize = 60;
  for (let iteration = 0; iteration < 4; iteration++) {
    const topWidth = measureWidth(topNotchLine, notchSize);
    const bottomWidth = measureWidth(bottomNotchLine, notchSize);
    notchSize = notchSize * notchWidth / (Math.max(topWidth, bottomWidth) * CREDIT_SCALE);
  }
  [bottomNotchLine, topNotchLine].forEach((line, index) => {
    const width = measureWidth(line, notchSize);
    line.style.transform = `scaleX(${notchWidth / width})`;
    line.style.right = '0px';
    line.style.top = (notchBottom - (index + 1) * notchSize * 0.98) + 'px';
    line.style.width = width + 'px';
  });

  signature.style.width = signatureWidth + 'px';
  signature.style.height = blockHeight + 'px';
  creditWall.style.width = creditWidth + 'px';
  creditWall.style.height = blockHeight + 'px';
  let y = 0;
  lines.forEach((line, index) => {
    const size = creditWidth / (lineWidths[index] * CREDIT_SCALE);
    line.style.fontSize = size + 'px';
    line.style.transform = `scaleX(${CREDIT_SCALE})`;
    line.style.top = y + 'px';
    y += size;
  });
}
document.fonts.ready.then(layout);
</script></body></html>
"""

WARNINGS = {
    "horizontal": """<p>本故事纯属虚构，其中登场的人物、团体、组织及现象等均为架空设定，<br>与现实中的任何事物均无关联。</p>
<p>为完整体验部分演出效果，建议游玩时不要关闭语音、画面效果、音乐及音效。</p>
<p>游玩时请保持室内光线充足，并请每隔几小时稍作休息，注意身体健康。</p>""",
    "vertical": """<p>本故事纯属虚构，<br>其中登场的人物、团体、<br>组织及现象等均为架空设定，<br>与现实中的任何事物均无关联。</p>
<p>为完整体验部分演出效果，<br>建议游玩时不要关闭语音、<br>画面效果、音乐及音效。</p>
<p>游玩时请保持室内光线充足，<br>并请每隔几小时稍作休息，<br>注意身体健康。</p>""",
}

LAYOUTS = {
    "horizontal": {
        "size": (1920, 1440), "safe": "left:0;top:180px;width:1920px;height:1080px",
        "lift": -44, "gap": 76, "width_factor": 0.72, "fixed_width": 0,
    },
    "vertical": {
        "size": (1440, 1920), "safe": "left:180px;top:0;width:1080px;height:1920px",
        "lift": -40, "gap": 88, "width_factor": 1, "fixed_width": 800,
    },
}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("orientation", choices=LAYOUTS)
    parser.add_argument("--chrome", type=Path, required=True)
    parser.add_argument("--fonts", type=Path, required=True, help="directory of input font files")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    layout = LAYOUTS[args.orientation]
    width, height = layout["size"]
    fonts = "\n".join([
        font_face("RHR", 700, args.fonts / "ResourceHanRoundedCN-Bold.ttf"),
        font_face("SHH", 700, args.fonts / "SourceHanSerifCN-Bold.otf"),
        font_face("SHH", 900, args.fonts / "SourceHanSerifCN-Heavy.otf"),
    ])
    values = {
        "fonts": fonts, "width": width, "height": height, "warning": WARNINGS[args.orientation],
        **{key: value for key, value in layout.items() if key != "size"},
    }
    html = TEMPLATE
    for key, value in values.items():
        html = html.replace(f"@{key.upper()}@", str(value))
    image = screenshot_notice(args.chrome, html, (width, height), "RGB")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    image.save(args.output)


if __name__ == "__main__":
    main()
