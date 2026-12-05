"""Render the approved PF/PM boot credits (v3) on a clean notice plate."""

import argparse
import sys
from pathlib import Path

from PIL import Image

SHARED_IMAGES = (Path(__file__).resolve().parents[3] / "Localization-MakeGamesSpeak"
                 / "Tools-LetToolsHandleRepetition" / "images")
sys.path.insert(0, str(SHARED_IMAGES))
from chrome_notice import font_face, screenshot_notice


TEMPLATE = """<!doctype html><html><head><meta charset="utf-8"><style>
@FONTS@

body{margin:0}
.page{position:relative;width:1280px;height:750px;background:url("@BACKGROUND@") 0 0/1280px 750px no-repeat}
.k{font-family:SHH;font-weight:900;font-feature-settings:'palt';white-space:nowrap;line-height:1;color:#141414}
#blk{position:absolute;left:0;top:0}
#blk .p{position:absolute;transform-origin:0 0}
.w{font-weight:700}
.a1{color:#d4232a}
</style></head><body><div class="page"><div class="k" id="blk">
<div class="p" id="n0">补丁由</div><div class="p" id="n1">压抑同盟</div><div class="p" id="n2">进行 AI</div><div class="p" id="n3">辅助汉化</div>
<div class="p w" id="w0">部分文本由<span class="a1">红桃皇后假说</span>提供</div>
<div class="p w" id="w1">免费发布　仅作学习交流使用</div>
<div class="p w" id="w2">反馈群<span class="a1">273626767</span></div></div></div><script>
function measureWidth(element, size) {
  element.style.fontSize = size + 'px';
  element.style.transform = 'none';
  return element.scrollWidth;
}

function layout() {
  const height = 56;
  const creditScale = 0.8;
  const signatureScale = 0.86;
  const prefixRatio = 0.34;
  const gap = Math.round(height * 0.30);
  const large = height / (prefixRatio + 0.94);
  const small = large * prefixRatio;
  const by = document.getElementById('n0');
  const team = document.getElementById('n1');
  const topNote = document.getElementById('n2');
  const bottomNote = document.getElementById('n3');
  const teamWidth = measureWidth(team, large) * signatureScale;
  by.style.fontSize = small + 'px';
  by.style.transform = `scaleX(${signatureScale})`;
  by.style.left = '0px';
  by.style.top = (-small * 0.04) + 'px';
  team.style.fontSize = large + 'px';
  team.style.transform = `scaleX(${signatureScale})`;
  team.style.left = '0px';
  team.style.top = (height - large * 0.94) + 'px';

  const bottomWidth = measureWidth(bottomNote, small) * signatureScale;
  const topWidth = measureWidth(topNote, small) * signatureScale;
  const noteWidth = Math.max(topWidth, bottomWidth);
  const noteLeft = teamWidth + small * 0.14;
  for (const [line, width, row] of [[topNote, topWidth, 2], [bottomNote, bottomWidth, 1]]) {
    line.style.fontSize = small + 'px';
    line.style.transform = `scaleX(${signatureScale * noteWidth / width})`;
    line.style.left = noteLeft + 'px';
    line.style.top = (height - row * small * 0.98) + 'px';
  }
  const signatureWidth = noteLeft + noteWidth;
  const credits = [...document.querySelectorAll('.w')];
  const lineWidths = credits.map(line => measureWidth(line, 100) / 100);
  const creditWidth = height * creditScale / lineWidths.reduce((sum, width) => sum + 1 / width, 0);
  let y = 0;
  credits.forEach((line, index) => {
    const size = creditWidth / (lineWidths[index] * creditScale);
    line.style.fontSize = size + 'px';
    line.style.transform = `scaleX(${creditScale})`;
    line.style.left = (signatureWidth + gap) + 'px';
    line.style.top = y + 'px';
    y += size;
  });
  const blockWidth = signatureWidth + gap + creditWidth;
  const block = document.getElementById('blk');
  block.style.left = Math.round((1280 - blockWidth) / 2) + 'px';
  block.style.top = Math.round(699 - height / 2) + 'px';
}
document.fonts.ready.then(layout);
</script></body></html>
"""

SIZE = (1280, 750)
CREDITS_TOP = 654


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chrome", type=Path, required=True)
    parser.add_argument("--fonts", type=Path, required=True)
    parser.add_argument("--background", type=Path, required=True, help="1280x750 clean notice plate")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    background = args.background.resolve(strict=True)
    with Image.open(background) as source:
        base = source.convert("RGBA")
    if base.size != SIZE:
        parser.error(f"the background must be {SIZE[0]}x{SIZE[1]}, got {base.size}")
    fonts = "\n".join([
        font_face("SHH", 700, args.fonts / "SourceHanSerifCN-Bold.otf"),
        font_face("SHH", 900, args.fonts / "SourceHanSerifCN-Heavy.otf"),
    ])
    html = TEMPLATE.replace("@FONTS@", fonts).replace("@BACKGROUND@", background.as_uri())
    raster = screenshot_notice(args.chrome, html, SIZE, "RGBA", local_background=True)
    base.paste(raster.crop((0, CREDITS_TOP, *SIZE)), (0, CREDITS_TOP))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    base.save(args.output)


if __name__ == "__main__":
    main()
