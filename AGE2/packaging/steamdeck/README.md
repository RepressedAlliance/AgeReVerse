# 《君望》Steam Deck 安装入口

## 玩家操作

1. 在 Steam 里装好游戏及要玩的追加篇。从 Steam 进入一次标题画面，退出，等按钮恢复为「开始游戏」。
2. 在桌面模式完整解压同一版补丁。保留安装器、`KimiNozo-Deck.py` 和 `Steam-Deck.desktop` 在同一目录。
3. 打开 `Steam-Deck.desktop`。如系统提示，仅在确认文件来自项目发布包后选择执行。用平时运行 Steam 的用户即可。
4. 确认窗口显示《君望》，点击「安装或更新」。完成后回到 Steam 启动游戏，在设置中选择中文。本篇和追加篇分别确认一次。

建议装完后回到游戏模式游玩。若桌面模式下追加篇的对白被任务栏挡住，在游戏右侧菜单打开「设置 → 画面」，将「全屏显示」设为 ON。若窗口没有立即铺满屏幕，正常退出游戏再从 Steam 打开。

Windows 用户直接运行包里的 `*-Setup.exe`。两个入口使用同一个安装程序。

## 迁移游戏时

补丁同时使用游戏目录和 Steam 为游戏建立的 Windows 用户目录。单独从 PC 复制游戏目录会漏掉中文资源。用桌面入口在 Deck 上安装即可让安装程序把资源放到游戏实际读取的位置。

如果从 PC 迁移过已汉化的游戏，注意隐藏目录 `.age2-cn`。提示缺少原版程序备份时，按提示从自己的同版安装补齐对应篇章的 `.age2-cn/original.exe`。Dolphin 可以用 Ctrl+H 显示隐藏文件。保留 `data/user` 内的存档，不要用另一台机器的整个 `data` 文件夹覆盖。

## 适用环境和限制

- 面向 SteamOS 自带的 Steam、官方 Proton 10 或 11 及对应 Steam Linux Runtime。入口从本机的游戏清单和现有兼容环境识别库位置。库有歧义、已有冲突的 S 盘映射、游戏正在运行或下载未完成时，入口会停下并说明原因。
- 入口复用游戏已有的兼容环境。把安装器单独添加为非 Steam 游戏会使用另一套用户目录。
- 验证记录按设备、存储位置和实际测试过的版本分别保留。模拟目录测试不代表已经在 microSD、自定义 Proton 或其他 Linux 发行版上验证。

## 构建与检查

在仓库根目录运行以下命令，暂存目录的要求见 [统一安装器说明](../windows/README.md)。

```text
python AGE2/tools/runtime/build_kiminozo_unified_installer.py --staging <完整候选资源目录> --output <新目录> --steam-deck
python AGE2/tests/packaging/run_kiminozo_deck_tests.py
```

仓库中的 [Steam-Deck.desktop.txt](Steam-Deck.desktop.txt) 是文本模板。构建时生成可执行的桌面入口 `Steam-Deck.desktop`。分发时随安装器附上两份生成的入口文件、玩家说明和许可声明。脚本模板中的文件名和 SHA-256 在构建时填入。每次重新构建安装器都需重新生成入口。ZIP 保留 UTF-8、LF 和桌面文件的可执行权限。构建报告和私有暂存目录留在本地。
