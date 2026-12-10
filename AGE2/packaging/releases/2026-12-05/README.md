# AGE2 独立安装器复现（2026-12-05）

这批包含 TDA00 BETA 0.2.2、TDA01 BETA 0.3.4、TDA02 BETA 0.2.2、TDA03 BETA
0.2.8 和帝都燃烧篇 BETA 0.2.2。发布安装器使用
[独立 Windows 安装器源码](../../windows/maintenance)。[输入清单](inputs.json)锁定候选、
对应正式文件和各历史公开附件的 SHA-256。安装器以路径和 SHA-256 确认历史文件的归属。
升级时把已退役的汉化文件归档到活动目录外。卸载时归档已确认的汉化文件并恢复原 EXE。

## 构建与核验

从仓库根目录运行。环境为 Windows x64、CPython 3.12 和 .NET Framework 4.x 自带的 x64
`csc.exe`。安装 `AGE2/tools/runtime/requirements.txt` 可从校验通过的原版 Steam EXE
重生 native delta，也可运行 PE 差异比对。

```powershell
python -m AGE2.tools.runtime.build_maintenance_release --game tda00 --candidate <候选安装器> --original <原版EXE> --output <新目录>
python -m AGE2.tests.packaging.compare_maintenance_installers --published-zip <已封正式ZIP> --rebuilt <新目录中的安装器>
python -m AGE2.tests.packaging.check_maintenance_upgrade --game tda00 --installer <新目录中的安装器> --original <原版EXE> --previous-archive <上一公开ZIP> --previous-manifest <上一公开清单>
```

其余作品将 `--game` 改为 `tda01`、`tda02`、`tda03` 或 `tm`，并换用清单中的对应输入。
构建时把固定 SHA-256 的候选 EXE 当作外部资源 ZIP 读取，使用本仓的运行脚本、正式版本标记、
安装器源码和历史清单重建；提供原版 EXE 时还重生程序差分。图片、汉化文本、字体及第三方
运行库等外部输入沿用对应候选。安装器自动跑 `--verify`。PE 比对核对资源原始字节，并将
新旧 EXE 的比较范围精确定位到 C# 编译器生成的 COFF 时间戳及 CLR 模块 ID（MVID）。

在已封包版本上修改仓库译文时，使用[小版本构建流程](../point/README.md)，按 CSV 更新正式 ZIP 里的中文槽。
升级测试使用隔离目录及真实的上一公开版，检查全量活动文件、退役文件、卸载恢复、
同名未知文件、存档和语言选择。

复制版 ZIP 需要显式提供 `--complete-readme` 指向发布用《安装说明.txt》，以及
`--original`。命令生成带预先修补程序、游戏资源及一键安装器的 `Complete.zip`。
TDA00 另带新安装目录使用的 `.locale`。ZIP 元数据和新生成 EXE 的标识可随构建变化。

## 历史清单与运行时

`history/` 收录 19 个旧版公开附件生成的路径和哈希。下载清单中标明的附件到
`<输入目录>/<发布 tag>/<附件名>` 后，可用以下命令逐作检查。生成器支持旧版 ZIP 中的
`payload/root`、TDA01 的旧式局部脚本及字体目录，以及之后公开的文件清单。

```powershell
python -m AGE2.tools.runtime.build_upgrade_history --game tda00 --candidate <候选安装器> --inputs <输入目录>
node AGE2/tests/packaging/check_gallery_routes.cjs <生成的age2-cn.js> AGE2/runtime/hooks/gallery_routes.json tda01
```

TDA01、TDA02、TDA03 的鉴赏回放使用限定路径的中文路由，TDA00 和帝都沿用已有的
运行脚本。帝都中文片尾最后的制作／版权图绑定通过
`python -m AGE2.tools.runtime.route_tm_credits <旧中文片尾XML> <新中文片尾XML>`
从 rc12 的汉化数据重生。
## AGE2 rc12 图片改版

`rc12-images.json` 锁定五部 rc11 安装器和手动包的 SHA-256，按设计套件记录采用版本。横竖声明沿用 rc11 中的 v3 定稿。待 A、B 重做的套件仍用 rc11，见清单中的 `pending_line`。帝都画廊角色按钮按复核结论回退七张，TM-18 先用 rc11。历史归属表和运行时脚本与 rc11 一致。

从仓库根目录运行。`BASELINE` 指向存放五部发布目录的位置，归档后的 `_rc11` 也可以直接读取。`OUT` 必须是新目录。

```text
python -m AGE2.tools.runtime.build_image_revision --plan AGE2/packaging/releases/2026-12-05/rc12-images.json --baseline BASELINE --output OUT
```

默认从本仓库各作 `images/zh-Hans` 读取已入库图。需要直接对照 A、B、D 工位交付时，加 `--deliveries DELIVERIES`。程序校验每张输入的 SHA-256，再从独立安装器和手动 ZIP 分别读回并比较 RGBA 像素。构建需要 Windows .NET Framework 的 C# 编译器与支持 AVIF 的 Pillow。输出包含逐图和声明页验证回执。

从三线清单重新生成整个选择表时运行以下命令。`--keep-set "B:西雅图战术地图"` 会把该套整体留在 rc11。替换待重做的 NORAD 时，用 `--adopt-set "A:NORAD 轨道作战示意图=RELATIVE-DIRECTORY"` 指定 A 线新交付目录，目录的清单必须列齐原套件的作品和路径。用生成的清单和 `--deliveries` 重建，核对后同步图片目录。

B 线接手的标题、新闻图和 TM-18 保留原选择表中的 D 套件键。使用 `--adopt-set` 时，交付目录使用 B 线的清单列和 `替换图` 子目录，套件名分别为「标题按钮」「帝都新闻画面」「画廊按钮 TM-18」。

```text
python -m AGE2.tools.runtime.plan_image_revision --baseline BASELINE --deliveries DELIVERIES --notice-dir APPROVED_PNGS --plan NEW_PLAN
```

## AGE2 rc13 图片载荷

[rc13 更换清单](rc13-images.json)锁定五部 rc12 底包和本轮通过复核的图片。总计 208 个批准输入，
其中 200 个更新字节，8 个提示或字幕与底包一致。目录内保留本轮点名延后的完整套件。

```powershell
python -m AGE2.tools.runtime.build_image_revision --plan AGE2/packaging/releases/2026-12-05/rc13-images.json --baseline <包含五作目录的rc12交付根> --output <新目录>
```

复现时留空 `--deliveries`，由仓库读取已登记图片；底包可位于各作目录或其 `_rc12` 子目录。

## AGE2 rc14 图片载荷

[rc14 更换清单](rc14-images.json)锁定五部 rc13 底包。换入 B 线第二轮 12 张、帝都夜景门头旧译 2 张和 TDA03 OSP-1400 地点字卡 2 张。NORAD #058–062 延用 rc13，开机声明延用 v3 定稿，帝都旧画廊按钮 TM-18 沿用「尊人」。

```powershell
python -m AGE2.tools.runtime.build_image_revision --plan AGE2/packaging/releases/2026-12-05/rc14-images.json --baseline <包含五作目录的rc13交付根> --output <新目录>
```

底包可位于各作目录或其 `_rc13` 子目录。默认读取仓库里的 16 张图。五部保留原有包名和版本号。

## AGE2 rc15 图片载荷

[rc15 更换清单](rc15-images.json)锁定五部 rc14 底包，只换入 TDA03 NORAD 轨道作战示意图 #058–062 的 A 线第五轮定稿。其余四部沿用 rc14 的安装器和补丁 ZIP，逐字节一致。五部继续使用开机声明 v3 定稿。

```powershell
python -m AGE2.tools.runtime.build_image_revision --plan AGE2/packaging/releases/2026-12-05/rc15-images.json --baseline <包含五作目录的rc14交付根> --output <新目录>
```

底包可位于各作目录或其 `_rc14` 子目录。默认读取仓库里的五张定稿图。

## AGE2 rc16 图片载荷

[rc16 更换清单](rc16-images.json)锁定五部 rc15 底包。TDA03 采用 A 线第六轮 NORAD #058–062，帝都换入新闻图、两个标题按钮和两张便利店夜景。帝都横竖标题布局的 `_01_bt080_zh` 和 `01_bt080_zh` 分别引用 `data_spec02` 和 `data_spec`，两处同步使用同一张定稿图。其他三部沿用 rc15 安装器和补丁 ZIP。五部保留开机声明 v3。

```powershell
python -m AGE2.tools.runtime.build_image_revision --plan AGE2/packaging/releases/2026-12-05/rc16-images.json --baseline <包含五作目录的rc15交付根> --output <新目录>
```

底包可位于各作目录或其 `_rc15` 子目录。默认读取仓库中已核验的定稿图。
