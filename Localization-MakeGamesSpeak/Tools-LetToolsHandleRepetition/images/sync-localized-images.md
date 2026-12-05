# 同步各作的简体中文图片

从维护者按正式补丁导出的 `*-CN-Images-*.zip` 同步单个作品。ZIP 顶层需要有导出工具生成的 `images-index.csv` 和 `README.txt`，并保留补丁载荷里的游戏路径。请使用审核过且已排除日文原图的图片包，直接传入玩家安装包无法满足这些输入约定。

在仓库根目录安装 `requirements-dev.txt`，然后运行：

```powershell
python "Localization-MakeGamesSpeak/Tools-LetToolsHandleRepetition/images/sync_localized_images.py" --game tda00 --archive "<TDA00图片包.zip>" --archive-sha256 "<审核记录里的64位SHA-256>" --apply
python "Localization-MakeGamesSpeak/Tools-LetToolsHandleRepetition/images/sync_localized_images.py" --game tda00 --archive "<TDA00图片包.zip>" --archive-sha256 "<审核记录里的64位SHA-256>" --check
```

`--game` 可选 `tda00`、`tda01`、`tda02`、`tda03`、`imperial-capital-burns`、`photonflowers`、`photonmelodies`。默认只核对，只有 `--apply` 写文件。`--archive-sha256` 可用于绑定已审查的 ZIP。每次应用先核对全包的索引、SHA-256、格式和尺寸，再更新变动文件。重复导入同一包应写入 0 个文件。

图片保持原字节和游戏内相对路径，写入本作的 `images/zh-Hans/`。工具同时生成作品说明和仓库版 CSV，保留列名、行顺序和其它列，只给「游戏内路径」加仓库前缀。遇到旧版有而新版没有的路径会报错，维护者需按 ZIP 确认并审阅删除项，再重跑导入。同一张图的翻译、字体和权利范围需要人工审核。单图修改可直接随修订提交更新索引，之后用新审核包同步前应确认它已包含该修订。
