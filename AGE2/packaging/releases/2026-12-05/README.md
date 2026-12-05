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
