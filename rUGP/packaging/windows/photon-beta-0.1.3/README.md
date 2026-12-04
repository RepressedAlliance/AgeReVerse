# Photon BETA 0.1.3 正式安装器

`PhotonInstaller.cs` 是正式安装器的 Windows 界面源码，其中关于目录联接的说明已去掉本机路径。安装、升级、校验和卸载由 `Install-PhotonCN.ps1` 执行。这份脚本与两部正式安装器内嵌的版本逐字节一致。

每作的 `*.patch_owned_files.20260910.json` 汇总了旧公开版的补丁文件路径、类别及字节校验信息。选用对应作品的清单，作为载荷中的 `patch_owned_files.20260910.json`，并在载荷清单中写入该文件的路径、长度及 SHA-256。校验清单后，升级和卸载只会清相关的旧补丁文件。完整载荷还需要单独保管的发行数据。

正式安装器使用 Windows .NET Framework 4 的 `csc.exe`。将含清单及安装脚本的 ZIP 内嵌为 `payload.zip`，编译选项为 `/target:winexe /platform:anycpu /optimize+`，引用 `System.Windows.Forms`、`System.Drawing`、`System.Web.Extensions`、`System.IO.Compression`、`System.IO.Compression.FileSystem`。

运行库复现入口见 [Photon BETA 0.1.3 运行库](../../../runtime/releases/photon-beta-0.1.3/README.md)。
