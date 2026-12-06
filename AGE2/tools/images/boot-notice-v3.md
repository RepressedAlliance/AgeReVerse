# AGE2 开机声明页 v3

用定稿的 HTML 版式生成横版 1920×1440 或竖版 1440×1920 的 RGB PNG。画面由工具生成，需要 Python、Pillow、可执行的 Chrome 和下列本地字体。渲染时用临时 Chrome 配置，字体和输出路径由调用者指定。

| 字体文件 | 样式与版本 | 来源 |
| --- | --- | --- |
| `ResourceHanRoundedCN-Bold.ttf` | 资源圆体 CN Bold 0.990 | [Cyano Hao](https://github.com/CyanoHao/Resource-Han-Rounded) |
| `SourceHanSerifCN-Bold.otf` | 思源宋体 CN Bold 2.003 | [Adobe](https://github.com/adobe-fonts/source-han-serif) |
| `SourceHanSerifCN-Heavy.otf` | 思源宋体 CN Heavy 2.003 | [Adobe](https://github.com/adobe-fonts/source-han-serif) |

三份字体均为 OFL 1.1。把文件放在同一目录。以下命令从仓库根目录执行。

```powershell
python AGE2/tools/images/render_boot_notice_v3.py horizontal --chrome "X:/tools/chrome.exe" --fonts "X:/fonts" --output "X:/out/age2-horizontal.png"
python AGE2/tools/images/render_boot_notice_v3.py vertical --chrome "X:/tools/chrome.exe" --fonts "X:/fonts" --output "X:/out/age2-vertical.png"
```

使用 Windows Chrome 158.0.8127.108、Pillow 12.3.0 复现时，两张与定稿的解码像素逐像素一致。其他浏览器版本、字体版本和平台可能改变字形栅格化。生成后可用 Pillow 解码，与定稿比对 RGB 像素。本工具只出图。安装包组装见 [AGE2 工具](../README.md)。
