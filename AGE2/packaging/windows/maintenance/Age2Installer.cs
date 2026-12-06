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
class Age2Installer : Form {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern uint GetFinalPathNameByHandle(Microsoft.Win32.SafeHandles.SafeFileHandle handle, StringBuilder path, uint count, uint flags);
    readonly string package, title, directory, exe;
    readonly TextBox path = new TextBox();
    readonly Label status = new Label();
    readonly Button install = new Button(), uninstall = new Button(), browse = new Button();
    readonly ProgressBar progress = new ProgressBar();
    readonly Panel body = new Panel();
    bool busy;
    static string Engine(string package, string action, string root, Action<string> report) {
        if(action == "VerifyPackage") { Age2InstallEngine.VerifyRelease(package); return "verified"; }
        var data = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        return action == "Uninstall"
            ? Age2InstallEngine.Uninstall(package, root, data, report)
            : Age2InstallEngine.Install(package, root, data, report);
    }
    Age2Installer(string content) {
        package=content;
        var doc=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(Path.Combine(package,"manifest.json"),Encoding.UTF8));
        title=(string)doc["title"];directory=(string)doc["game"];exe=(string)doc["exe"];
        string version=(string)doc["version"];
        if(!version.StartsWith("BETA ",StringComparison.Ordinal))version+=" 验收版";
        SuspendLayout();
        Text=title+" 汉化补丁 · "+version;FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        Font=new Font("Microsoft YaHei UI",10);BackColor=Color.FromArgb(248,249,251);
        var layout=new FlowLayoutPanel {
            FlowDirection=FlowDirection.TopDown, WrapContents=false,
            AutoSize=true, AutoSizeMode=AutoSizeMode.GrowAndShrink
        };
        var heading=new FlowLayoutPanel {
            FlowDirection=FlowDirection.TopDown, WrapContents=false,
            AutoSize=true, AutoSizeMode=AutoSizeMode.GrowAndShrink,
            Margin=new Padding(25,20,25,12), Font=new Font(Font.FontFamily,15,FontStyle.Bold)
        };
        heading.Controls.Add(new Label { Text=title, AutoSize=true, Margin=Padding.Empty });
        heading.Controls.Add(new Label { Text="汉化补丁 "+version, AutoSize=true, Margin=Padding.Empty });
        layout.Controls.Add(heading);
        // Keep the controls below the title together and let the measured title push them down.
        body.Size=new Size(590,183);body.Margin=Padding.Empty;
        var label=new Label{Text="游戏目录",Location=new Point(25,0),Size=new Size(90,25)};body.Controls.Add(label);
        path.SetBounds(25,30,443,29);body.Controls.Add(path);
        browse.Text="选择…";browse.SetBounds(480,28,83,32);browse.Click+=(s,e)=>{using(var d=new FolderBrowserDialog()){d.Description="选择 "+title+" 的安装目录";if(Directory.Exists(path.Text))d.SelectedPath=path.Text;if(d.ShowDialog(this)==DialogResult.OK)path.Text=d.SelectedPath;}};body.Controls.Add(browse);
        status.SetBounds(25,71,538,27);status.Text="支持覆盖升级，按补丁清单归档旧文件，保留存档。";body.Controls.Add(status);
        progress.SetBounds(25,103,538,5);progress.Visible=false;progress.Style=ProgressBarStyle.Marquee;body.Controls.Add(progress);
        install.Text="安装汉化";install.SetBounds(430,126,133,37);install.BackColor=Color.FromArgb(37,99,235);install.ForeColor=Color.White;install.FlatStyle=FlatStyle.Flat;install.Click+=async(s,e)=>await Run("Install");body.Controls.Add(install);
        uninstall.Text="卸载汉化";uninstall.SetBounds(283,126,133,37);uninstall.Click+=async(s,e)=>await Run("Uninstall");body.Controls.Add(uninstall);
        layout.Controls.Add(body);
        Controls.Add(layout);
        AutoSize=true;AutoSizeMode=AutoSizeMode.GrowAndShrink;
        AutoScaleDimensions=new SizeF(96,96);AutoScaleMode=AutoScaleMode.Dpi;
        FormClosing+=(s,e)=>{if(busy)e.Cancel=true;};
        path.Text=FindGame();
        if(path.Text.Length==0)status.Text="请选择游戏目录，然后点击安装汉化。";
        ResumeLayout();
    }
    string FindGame() {
        var roots=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach(var hive in new[]{Registry.CurrentUser,Registry.LocalMachine}) foreach(var key in new[]{"Software\\Valve\\Steam","SOFTWARE\\WOW6432Node\\Valve\\Steam"}) using(var r=hive.OpenSubKey(key)) {
            if(r!=null)foreach(var v in new[]{"SteamPath","InstallPath"}){var value=r.GetValue(v) as string;if(!String.IsNullOrEmpty(value))roots.Add(value);}
        }
        roots.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),"Steam"));
        var libraries=new HashSet<string>(roots,StringComparer.OrdinalIgnoreCase);
        foreach(var root in roots) {var vdf=Path.Combine(root,"steamapps","libraryfolders.vdf");if(File.Exists(vdf))foreach(Match m in Regex.Matches(File.ReadAllText(vdf),"\"path\"\\s+\"([^\"]+)\""))libraries.Add(m.Groups[1].Value.Replace("\\\\","\\"));}
        foreach(var library in libraries) { var common=Path.Combine(library,"steamapps","common");if(!Directory.Exists(common))continue;foreach(var game in Directory.EnumerateDirectories(common))if(File.Exists(Path.Combine(game,exe)))return PhysicalGameDirectory(game); }
        return "";
    }
    string PhysicalGameDirectory(string game) {
        // Steam may retain D:\Steam after that directory became a junction to
        // C:\Steam. Present the physical installation, which passes preflight.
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
        bool removing=action=="Uninstall";
        if(removing && MessageBox.Show(this,"请先在游戏里切回日文或英文并退出。此操作会移出汉化文件并恢复原版程序，保留存档。继续卸载？",
            "卸载汉化",MessageBoxButtons.OKCancel,MessageBoxIcon.Question) != DialogResult.OK) return;
        busy=true;install.Enabled=uninstall.Enabled=browse.Enabled=path.Enabled=false;progress.Visible=true;
        status.Text=removing?"正在卸载，请稍候…":"正在安装，请稍候…";
        var root=path.Text;
        try {
            string receipt=await Task.Run(()=>Engine(package,action,root,line=> { if(!IsDisposed && line.Length>0)BeginInvoke((Action)(()=>{status.Text=line.Length>65?line.Substring(0,65)+"…":line;})); }));
            status.Text=removing?"卸载完成。":"安装完成。请在游戏设置中选择中文。";
            var result=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(receipt,Encoding.UTF8));
            var preserved=(System.Collections.IList)result["preserved"];
            string detail=preserved.Count==0?"":"\n有 "+preserved.Count+" 个旧路径下的文件已改动，原样保留。清单见：\n"+receipt;
            MessageBox.Show(this,status.Text+detail,"完成",MessageBoxButtons.OK,MessageBoxIcon.Information);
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
        var root=Path.GetFullPath(Path.Combine(Path.GetTempPath(),"Age2CN-"+Guid.NewGuid().ToString("N")));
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
        Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
        bool retainInspection=args.Length==2 && (args[0]=="--inspect" || args[0]=="--extract");
        try {
            string content;
            if(args.Length==2 && args[0]=="--extract") { content=Extract(); File.WriteAllText(args[1],content,Encoding.UTF8); return 0; }
            content=Extract();
            if(args.Length==2 && args[0]=="--verify") {
                Engine(content,"VerifyPackage",null,null);
                File.WriteAllText(args[1],new JavaScriptSerializer().Serialize(new {verified=true,temporaryRoot=content}),Encoding.UTF8);
                return 0;
            }
            if(args.Length==2 && args[0]=="--inspect") {
                Age2InstallEngine.VerifyRelease(content);
                using(var form=new Age2Installer(content)) {
                    File.WriteAllText(args[1],new JavaScriptSerializer().Serialize(new {title=form.Text,detectedRoot=form.path.Text,controls=form.body.Controls.Count+1,package=content}),Encoding.UTF8);
                }
                return 0;
            }
            Application.Run(new Age2Installer(content));return 0;
        } catch(Exception e){if(args.Length==2)File.WriteAllText(args[1],e.ToString(),Encoding.UTF8);else MessageBox.Show(e.Message,"补丁无法启动");return 1;}
        finally {
            if(!retainInspection)try {CleanTemporaryFiles();}
            catch(Exception e){if(args.Length!=2)MessageBox.Show(e.Message,"临时文件未能清理");}
        }
    }
}
