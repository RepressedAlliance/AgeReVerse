using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Win32;

// One executable per game; the release builder embeds that game's ZIP only.
class PhotonInstaller : Form {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern uint GetFinalPathNameByHandle(Microsoft.Win32.SafeHandles.SafeFileHandle handle, StringBuilder path, uint count, uint flags);
    [DllImport("user32.dll")]
    static extern bool SetProcessDPIAware();
    readonly string package, title, directory, exe;
    readonly TextBox path = new TextBox();
    readonly Label headingTitle = new Label { AutoSize=true };
    readonly Label headingVersion = new Label { AutoSize=true };
    readonly Label directoryLabel = new Label { Text="游戏目录" };
    readonly Label status = new Label();
    readonly Button install = new Button(), browse = new Button(), uninstall = new Button();
    readonly ProgressBar progress = new ProgressBar();
    bool busy;
    static string Quote(string s) { return "\"" + s.Replace("\"", "") + "\""; }
    static string Engine(string package, string action, string root, Action<string> report) {
        var info = new ProcessStartInfo(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "WindowsPowerShell\\v1.0\\powershell.exe"));
        info.Arguments = "-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + Quote(Path.Combine(package,"Install-PhotonCN.ps1")) + " -Action " + action;
        if(action == "Install" || action == "Uninstall") info.Arguments += " -Apply";
        if(root != null) info.Arguments += " -GameRoot " + Quote(root);
        info.UseShellExecute=false;info.CreateNoWindow=true;info.RedirectStandardOutput=true;info.RedirectStandardError=true;
        info.StandardOutputEncoding=Encoding.UTF8;info.StandardErrorEncoding=Encoding.UTF8;
        info.EnvironmentVariables["PSModulePath"]=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System),"WindowsPowerShell\\v1.0\\Modules")+";"+Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"WindowsPowerShell\\Modules");
        var output=new StringBuilder();var errors=new StringBuilder();
        using(var process=new Process()) {
            process.StartInfo=info;
            process.OutputDataReceived+=(s,e)=> { if(e.Data!=null) { lock(output) output.AppendLine(e.Data);if(report!=null) report(e.Data); } };
            process.ErrorDataReceived+=(s,e)=> { if(e.Data!=null) lock(errors) errors.AppendLine(e.Data); };
            process.Start();process.BeginOutputReadLine();process.BeginErrorReadLine();process.WaitForExit();
            if(process.ExitCode!=0) throw new Exception(errors.Length>0?errors.ToString():"安装未完成，请通过 Steam 重新下载游戏后再安装。");
        }
        return output.ToString();
    }
    PhotonInstaller(string content) {
        package=content;
        var doc=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(Path.Combine(package,"package_manifest.20260910.json"),Encoding.UTF8));
        title=(string)doc["game_title"];directory=(string)doc["install_directory"];exe=(string)doc["exe"];
        string version=(string)doc["version"];
        // Published packages may still carry a candidate suffix in the sealed manifest.
        const string candidateSuffix=" 候选";
        if(version.EndsWith(candidateSuffix,StringComparison.Ordinal))
            version=version.Substring(0,version.Length-candidateSuffix.Length);
        Text=title+" 汉化补丁 · "+version;FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        AutoScaleMode=AutoScaleMode.None;BackColor=Color.FromArgb(248,249,251);
        headingTitle.Text=title;headingVersion.Text="汉化补丁 "+version;
        Controls.AddRange(new Control[]{headingTitle,headingVersion,directoryLabel,path});
        browse.Text="选择…";browse.Click+=(s,e)=>{using(var d=new FolderBrowserDialog()){d.Description="选择 "+title+" 的安装目录";if(Directory.Exists(path.Text))d.SelectedPath=path.Text;if(d.ShowDialog(this)==DialogResult.OK)path.Text=d.SelectedPath;}};Controls.Add(browse);
        status.Text="安装完成即可进入游戏。";Controls.Add(status);
        progress.Visible=false;progress.Style=ProgressBarStyle.Marquee;Controls.Add(progress);
        install.Text="安装汉化";install.BackColor=Color.FromArgb(37,99,235);install.ForeColor=Color.White;install.FlatStyle=FlatStyle.Flat;install.Click+=async(s,e)=>await Run("Install");Controls.Add(install);
        uninstall.Text="移除汉化文件";Controls.Add(uninstall);
        uninstall.Click+=async(s,e)=>{
            if(MessageBox.Show(this,"移除与补丁原文件一致的汉化文件。完成后请在 Steam 验证游戏文件完整性，以恢复原版。","移除汉化文件",MessageBoxButtons.OKCancel,MessageBoxIcon.Question)==DialogResult.OK)
                await Run("Uninstall");
        };
        FormClosing+=(s,e)=>{if(busy)e.Cancel=true;};
        path.Text=FindGame();
        if(path.Text.Length==0)status.Text="请选择游戏目录，然后点击安装汉化。";
        using(var graphics=CreateGraphics()) LayoutInstaller(graphics.DpiX);
    }
    Font bodyFont, headingFont;
    void LayoutInstaller(float dpi) {
        Func<int,int> scale=value=>(int)Math.Round(value*dpi/96);
        SuspendLayout();
        var oldBodyFont=bodyFont;
        var oldHeadingFont=headingFont;
        bodyFont=new Font("Microsoft YaHei UI",10*dpi/72,GraphicsUnit.Pixel);
        headingFont=new Font(bodyFont.FontFamily,15*dpi/72,FontStyle.Bold,GraphicsUnit.Pixel);
        Font=bodyFont;
        headingTitle.Font=headingVersion.Font=headingFont;
        if(oldBodyFont!=null)oldBodyFont.Dispose();
        if(oldHeadingFont!=null)oldHeadingFont.Dispose();

        var titleSize=headingTitle.GetPreferredSize(Size.Empty);
        var versionSize=headingVersion.GetPreferredSize(Size.Empty);
        headingTitle.Location=new Point(scale(25),scale(20));
        headingVersion.Location=new Point(scale(25),headingTitle.Top+titleSize.Height+scale(3));
        // Derive the header height from the real fonts, then move the body as a unit.
        int offset=Math.Max(0,headingVersion.Top+versionSize.Height+scale(12)-scale(92));
        int width=Math.Max(scale(590),Math.Max(titleSize.Width,versionSize.Width)+scale(50));
        ClientSize=new Size(width,scale(275)+offset);
        int extraWidth=width-scale(590);
        directoryLabel.SetBounds(scale(25),scale(92)+offset,scale(90),scale(25));
        path.SetBounds(scale(25),scale(122)+offset,scale(443)+extraWidth,scale(29));
        browse.SetBounds(scale(480)+extraWidth,scale(120)+offset,scale(83),scale(32));
        status.SetBounds(scale(25),scale(163)+offset,scale(538)+extraWidth,scale(27));
        progress.SetBounds(scale(25),scale(195)+offset,scale(538)+extraWidth,scale(5));
        install.SetBounds(scale(430)+extraWidth,scale(218)+offset,scale(133),scale(37));
        uninstall.SetBounds(scale(280)+extraWidth,scale(218)+offset,scale(133),scale(37));
        ResumeLayout(true);
    }
    protected override void Dispose(bool disposing) {
        base.Dispose(disposing);
        if(!disposing)return;
        if(bodyFont!=null){bodyFont.Dispose();bodyFont=null;}
        if(headingFont!=null){headingFont.Dispose();headingFont=null;}
    }
    string FindGame() {
        var roots=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach(var hive in new[]{Registry.CurrentUser,Registry.LocalMachine}) foreach(var key in new[]{"Software\\Valve\\Steam","SOFTWARE\\WOW6432Node\\Valve\\Steam"}) using(var r=hive.OpenSubKey(key)) {
            if(r!=null)foreach(var v in new[]{"SteamPath","InstallPath"}){var value=r.GetValue(v) as string;if(!String.IsNullOrEmpty(value))roots.Add(value);}
        }
        roots.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),"Steam"));
        var libraries=new HashSet<string>(roots,StringComparer.OrdinalIgnoreCase);
        foreach(var root in roots) {var vdf=Path.Combine(root,"steamapps","libraryfolders.vdf");if(File.Exists(vdf))foreach(Match m in Regex.Matches(File.ReadAllText(vdf),"\"path\"\\s+\"([^\"]+)\""))libraries.Add(m.Groups[1].Value.Replace("\\\\","\\"));}
        foreach(var library in libraries){var game=Path.Combine(library,"steamapps","common",directory);if(File.Exists(Path.Combine(game,exe)))return PhysicalGameDirectory(game);}
        return "";
    }
    string PhysicalGameDirectory(string game) {
        // Steam may retain a Steam library path after it becomes a junction.
        // Present the physical installation, which passes preflight.
        using(var file=new FileStream(Path.Combine(game,exe),FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
            var path=new StringBuilder(32768);
            uint length=GetFinalPathNameByHandle(file.SafeFileHandle,path,(uint)path.Capacity,0);
            if(length==0 || length>=path.Capacity)throw new IOException("无法读取游戏的实际安装目录。");
            string resolved=path.ToString();
            if(resolved.StartsWith(@"\\?\UNC\",StringComparison.OrdinalIgnoreCase))resolved=@"\\"+resolved.Substring(8);
            else if(resolved.StartsWith(@"\\?\",StringComparison.Ordinal))resolved=resolved.Substring(4);
            return Path.GetDirectoryName(resolved);
        }
    }
    async Task Run(string action) {
        if(!File.Exists(Path.Combine(path.Text,exe))){MessageBox.Show(this,"请选择 "+title+" 的游戏目录。","未找到游戏");return;}
        busy=true;install.Enabled=uninstall.Enabled=browse.Enabled=path.Enabled=false;progress.Visible=true;status.Text=action=="Uninstall"?"正在移除汉化文件，请稍候…":"正在安装，请稍候…";
        var root=path.Text;
        try {
            await Task.Run(()=>Engine(package,action,root,line=> { if(!IsDisposed && line.Length>0 && !line.TrimStart().StartsWith("\"") && !line.StartsWith("{") && !line.StartsWith("}"))BeginInvoke((Action)(()=>{status.Text=line.Length>65?line.Substring(0,65)+"…":line;})); }));
            status.Text=action=="Uninstall"?"汉化文件已移除，请在 Steam 验证游戏文件完整性。":"安装完成，可以进入游戏了。";
            MessageBox.Show(this,status.Text,"完成",MessageBoxButtons.OK,MessageBoxIcon.Information);
        } catch(Exception e) {
            status.Text="未完成：请按提示处理后重试。";
            MessageBox.Show(this,e.Message,"安装提示",MessageBoxButtons.OK,MessageBoxIcon.Information);
        } finally {busy=false;install.Enabled=uninstall.Enabled=browse.Enabled=path.Enabled=true;progress.Visible=false;}
    }
    static string temporaryRoot;
    static readonly List<string> createdFiles=new List<string>(), createdDirectories=new List<string>();
    static void CreateOwnedDirectory(string directory) {
        if(Directory.Exists(directory))return;
        if(directory!=temporaryRoot)CreateOwnedDirectory(Path.GetDirectoryName(directory));
        Directory.CreateDirectory(directory);createdDirectories.Add(directory);
    }
    static void CleanTemporaryFiles() {
        if(temporaryRoot==null)return;
        // Only remove files/directories created by this process; never recurse
        // into a previous cache, game installation, or unknown directory.
        foreach(var directory in createdDirectories)
            if(Directory.Exists(directory) && (File.GetAttributes(directory)&FileAttributes.ReparsePoint)!=0)
                throw new IOException("临时目录出现链接，已停止清理："+temporaryRoot);
        foreach(var file in createdFiles) {
            if(!file.StartsWith(temporaryRoot+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new IOException("临时文件路径异常");
            if(File.Exists(file)) {
                if((File.GetAttributes(file)&FileAttributes.ReparsePoint)!=0)throw new IOException("临时文件出现链接，已停止清理");
                File.Delete(file);
            }
        }
        for(int i=createdDirectories.Count-1;i>=0;i--)if(Directory.Exists(createdDirectories[i]))Directory.Delete(createdDirectories[i],false);
    }
    static string Extract() {
        var root=Path.GetFullPath(Path.Combine(Path.GetTempPath(),"PhotonCN-"+Guid.NewGuid().ToString("N")));
        if(Directory.Exists(root)||File.Exists(root))throw new IOException("临时目录已存在，请重试。");
        temporaryRoot=root;CreateOwnedDirectory(root);
        using(var input=Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip")) {
            if(input==null)throw new Exception("补丁内容缺失，请重新下载。");
            using(var zip=new ZipArchive(input,ZipArchiveMode.Read)) foreach(var entry in zip.Entries) {
                var dest=Path.GetFullPath(Path.Combine(root,entry.FullName));
                if(!dest.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new Exception("补丁路径无效。");
                if(entry.FullName.EndsWith("/")){CreateOwnedDirectory(dest.TrimEnd(Path.DirectorySeparatorChar));continue;}
                CreateOwnedDirectory(Path.GetDirectoryName(dest));
                if(File.Exists(dest))throw new IOException("补丁含重复文件。");
                createdFiles.Add(dest);entry.ExtractToFile(dest,false);
            }
        }
        return root;
    }
    [STAThread] static int Main(string[] args) {
        bool offline=args.Length==3 && (args[0]=="--install" || args[0]=="--uninstall");
        bool retainInspection=args.Length==2 && (args[0]=="--inspect" || args[0]=="--extract");
        try {
            string content;
            if(args.Length==2 && args[0]=="--extract") { content=Extract(); File.WriteAllText(args[1],content,Encoding.UTF8); return 0; }
            content=Extract();
            if(offline) {
                string output=Engine(content,args[0]=="--install"?"Install":"Uninstall",args[2],null);
                File.WriteAllText(args[1],output,Encoding.UTF8);
                return 0;
            }
            if(args.Length==2 && args[0]=="--verify") {
                Engine(content,"VerifyPackage",null,null);
                File.WriteAllText(args[1],new JavaScriptSerializer().Serialize(new {verified=true,temporaryRoot=content}),Encoding.UTF8);
                return 0;
            }
            SetProcessDPIAware();
            Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
            if(args.Length==2 && args[0]=="--inspect") {
                using(var form=new PhotonInstaller(content)) {
                    File.WriteAllText(args[1],new JavaScriptSerializer().Serialize(new {title=form.Text,detectedRoot=form.path.Text,controls=form.Controls.Count,package=content}),Encoding.UTF8);
                }
                return 0;
            }
            Application.Run(new PhotonInstaller(content));return 0;
        } catch(Exception e){if(offline || args.Length==2)File.WriteAllText(args[1],e.ToString(),Encoding.UTF8);else MessageBox.Show(e.Message,"补丁无法启动");return 1;}
        finally {
            if(!retainInspection)try {CleanTemporaryFiles();}
            catch(Exception e){if(!offline && args.Length!=2)MessageBox.Show(e.Message,"临时文件未能清理");}
        }
    }
}
