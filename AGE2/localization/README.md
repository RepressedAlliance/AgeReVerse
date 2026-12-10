# AGE2 界面文字表

[返回 AGE2](../README.md) · [UI 字符串替换工具](../tools/uistring/README.md) · [游戏与汉化资产](../games/README.md)

这里只有 `ui/` 一个子目录，保存 TDA00—03 已审核的界面文字译文。剧情正文、选项和说话人在各作的 `games/<游戏>/translations/`，不在这里。

| 文件 | 内容 |
| --- | --- |
| `ui/tda00-uistring.zh-Hans.json` … `ui/tda03-uistring.zh-Hans.json` | 各作原版 `assets/data/epk/uistring.epk` 里的按钮、菜单、成就等界面文字。每行有 `id`、`label`、日文 `ja` 和中文 `zh_hans`；行数依次为 82、90、205、196 |
| `ui/credit-name-corrections.json` | 片尾职员表的更正记录（人名与职位标题）：作品、条目、原文哈希、改前、改后和理由 |

使用时注意：

- 文件开头的 `notes` 说明复用规则：拿到其他作品之前，先核对日文原句是否一致；成就标识不改。
- [`tools/uistring/patch_uistring.py`](../tools/uistring/README.md) 读取的是 TSV（`id`、`jp` 和目标列），用这里的表之前要按它的要求转换列名。它只处理已解密的数据，外层 EPK 加解密需要另外的工具。
- 帝都燃烧篇的界面文字不在这里，而在 [`games/imperial-capital-burns/translations/ui-strings.ja-zh-Hans.tsv`](../games/imperial-capital-burns/translations/ui-strings.ja-zh-Hans.tsv)。
