# PF 篇章标题出图

以下工具从自己游戏副本提取的日文 PNG 和单独保存的审核无字底复现《光子之花》的成稿。建议先按 [rUGP 工作流](../../../docs/workflow.md) 核对 ICI/RIO，再用 [图像解码工具](../../../formats/images/README.md) 从对应记录无损导出。下页的 G 编号用于文件命名。配方里的 `member` 是中文交付角色的包内路径。

- [《继承》《赎罪》全屏与缩略图](chronicles.md)
- [樱花篇选篇横幅](sakura-banners.md)
- [樱花篇全屏大标题](sakura-titles.md)

在仓库根目录安装依赖。复现使用 Python 3.12、Pillow 12.3.0（樱花篇需启用 RAQM）、NumPy 2.5.0 和 SciPy 1.18.1。

```powershell
python -m pip install -r rUGP/requirements.txt scipy==1.18.1
```

无字底按[图片制作流程](../../../../Localization-MakeGamesSpeak/Images-MakeItLookNative/README.md)预先准备，原尺寸和 Alpha 要与原图一致，旧字、描边和投影应同时清除。精确复现需要同一份审核无字底。本组工具负责排字合成，输出本地 PNG。
