# 光子开机声明页 v3

在光子之花或光子旋律已提取的 1280×750 日文声明页无字底上，渲染中文底部署名。输入为对应游戏的本地审核底图，底部应已清除旧署名，保留其他区块。可由原版声明页制作，提取入口见 [rUGP 图片工具](README.md)。输出为 1280×750 RGBA PNG，对应 PF／PM 的 `0000101980_CA269F5FA246F17A.png`。

需要 Python、Pillow、Chrome，以及 Adobe [思源宋体](https://github.com/adobe-fonts/source-han-serif) 2.003 的 `SourceHanSerifCN-Bold.otf` 和 `SourceHanSerifCN-Heavy.otf`（OFL 1.1）。从仓库根目录执行。

```powershell
python rUGP/tools/images/render_boot_notice_v3.py --chrome "X:/tools/chrome.exe" --fonts "X:/fonts" --background "X:/pf/notice-textless.png" --output "X:/out/PF-0000101980.png"
```

复现环境为 Windows Chrome 158.0.8127.108、Pillow 12.3.0。分别使用 PF、PM 定稿配套底图渲染，两张与各自定稿的解码像素一致。工具仅合成第 654 行及下方，保留底图其余像素。浏览器版本、字体版本、平台和底图均会影响结果。底图修复和写入游戏包需另行完成。
