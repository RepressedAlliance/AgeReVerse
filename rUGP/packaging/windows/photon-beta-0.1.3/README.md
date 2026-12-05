# Photon BETA 0.1.3 正式安装器

`PhotonInstaller.cs` 是正式安装器的 Windows 界面源码，其中关于目录联接的说明已去掉本机路径。安装、升级、校验和卸载由 `Install-PhotonCN.ps1` 执行。这份脚本与两部正式安装器内嵌的版本逐字节一致。

每作的 `*.patch_owned_files.20260910.json` 汇总了旧公开版的补丁文件路径、类别及字节校验信息。选用对应作品的清单，作为载荷中的 `patch_owned_files.20260910.json`，并在载荷清单中写入该文件的路径、长度及 SHA-256。校验清单后，升级和卸载只会清相关的旧补丁文件。完整载荷还需要单独保管的发行数据。

正式安装器使用 Windows .NET Framework 4 的 `csc.exe`。将含清单及安装脚本的 ZIP 内嵌为 `payload.zip`，编译选项为 `/target:winexe /platform:anycpu /optimize+`，引用 `System.Windows.Forms`、`System.Drawing`、`System.Web.Extensions`、`System.IO.Compression`、`System.IO.Compression.FileSystem`。

运行库复现入口见 [Photon BETA 0.1.3 运行库](../../../runtime/releases/photon-beta-0.1.3/README.md)。

## BETA 0.2.0 存档栏候选包

完成篇章名 DLL 构建后，从仓库根目录运行：

```powershell
python -m rUGP.packaging.build_photon_slot_candidate --game pm --release-zip <原正式PM-ZIP> --runtime <新版Ages3ResT.dll> --work <新临时目录> --output <候选EXE> --csc <csc.exe> --build-id 2026.12.05-r54-slot
```

PF 传入对应 ZIP 和 DLL，使用 `--game pf`。脚本沿用正式安装器源码及补丁归属清单，将旧 DLL 加入候选的升级识别列表。它逐个核对其余载荷文件的 SHA-256，执行候选安装器的离线 `--verify`，并在输出旁写入对包结果。
