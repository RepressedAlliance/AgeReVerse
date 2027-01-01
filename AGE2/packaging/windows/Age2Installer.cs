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

// The embedded manifest selects a single game or the KimiNozo two-part bundle.
class Age2Installer : Form {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern uint GetFinalPathNameByHandle(Microsoft.Win32.SafeHandles.SafeFileHandle handle, StringBuilder path, uint count, uint flags);
    readonly string package, title, directory, exe;
    readonly TextBox path = new TextBox();
    readonly Label status = new Label();
    readonly Button install = new Button(), browse = new Button();
    readonly ProgressBar progress = new ProgressBar();
    bool busy;
    static string Engine(string package, string action, string root, Action<string> report) {
        var doc=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(Path.Combine(package,"manifest.json"),Encoding.UTF8));
        if((string)doc["format"]=="age2-cn-variants-1") {
            if(action=="VerifyPackage"){Age2KimiUnifiedInstallEngine.Verify(package);return "verified";}
            return Age2KimiUnifiedInstallEngine.Install(package,root,Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),report);
        }
        if((string)doc["format"]=="age2-cn-bundle-1") {
            if(action=="VerifyPackage"){Age2BundleInstallEngine.Verify(package);return "verified";}
            return Age2BundleInstallEngine.Install(package,root,Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),report);
        }
        if(action == "VerifyPackage") { Age2InstallEngine.Verify(package); return "verified"; }
        return Age2InstallEngine.Install(package, root, Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), report);
    }
    Age2Installer(string content) {
        package=content;
        var doc=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(Path.Combine(package,"manifest.json"),Encoding.UTF8));
        title=(string)doc["title"];directory=(string)doc["game"];exe=(string)doc["exe"];
        if(directory=="kiminozo")exe=Path.Combine("kiminozs",exe);
        string version=(string)doc["version"];
        string channel=doc.ContainsKey("release_channel") ? (string)doc["release_channel"] : "";
        if(!version.StartsWith("BETA",StringComparison.Ordinal) && channel!="stable")version+=" 验收版";
        if(channel=="stable" && doc.ContainsKey("release_name"))version+="「"+(string)doc["release_name"]+"」";
        Text=title+" 汉化补丁 · "+version;ClientSize=new Size(590,275);FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        Font=new Font("Microsoft YaHei UI",10);BackColor=Color.FromArgb(248,249,251);
        var heading=new Label{Text=title+"\n汉化补丁 "+version,Location=new Point(25,20),Size=new Size(535,58),Font=new Font(Font.FontFamily,15,FontStyle.Bold)};Controls.Add(heading);
        var label=new Label{Text="游戏目录",Location=new Point(25,92),Size=new Size(90,25)};Controls.Add(label);
        path.SetBounds(25,122,443,29);Controls.Add(path);
        browse.Text="选择…";browse.SetBounds(480,120,83,32);browse.Click+=(s,e)=>{using(var d=new FolderBrowserDialog()){d.Description="选择 "+title+" 的安装目录";if(Directory.Exists(path.Text))d.SelectedPath=path.Text;if(d.ShowDialog(this)==DialogResult.OK)path.Text=d.SelectedPath;}};Controls.Add(browse);
        status.SetBounds(25,163,538,27);status.Text="保留日英原文，新增中文；安装时会保留旧资源副本。";Controls.Add(status);
        progress.SetBounds(25,195,538,5);progress.Visible=false;progress.Style=ProgressBarStyle.Marquee;Controls.Add(progress);
        install.Text="安装汉化";install.SetBounds(430,218,133,37);install.BackColor=Color.FromArgb(37,99,235);install.ForeColor=Color.White;install.FlatStyle=FlatStyle.Flat;install.Click+=async(s,e)=>await Run("Install");Controls.Add(install);
        FormClosing+=(s,e)=>{if(busy)e.Cancel=true;};
        if(directory=="kiminozo" && Environment.GetEnvironmentVariable("KIMINOZO_DECK_SETUP")=="1") {
            // Proton 10 maps the library and Proton 11 maps steamapps.
            var found=new List<string>();
            foreach(string dir in new[]{@"S:\steamapps\common\Kimi ga Nozomu Eien", @"S:\common\Kimi ga Nozomu Eien"}) {
                if(File.Exists(Path.Combine(dir,exe)))found.Add(dir);
            }
            if(found.Count!=1)throw new IOException("未能唯一定位 Steam 库中的君望，请先从 Steam 运行一次游戏。");
            Age2InstallEngine.NoLinks(found[0],false);
            path.Text=found[0];path.ReadOnly=true;browse.Enabled=false;
            status.Text="已找到 Steam 版。安装或升级时会保留旧资源和存档。";
            install.Text="安装或更新";
        } else {
            path.Text=FindGame();
        }
        if(path.Text.Length==0)status.Text="请选择游戏目录，然后点击安装汉化。";
    }
    string FindGame() {
        var roots=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach(var hive in new[]{Registry.CurrentUser,Registry.LocalMachine}) foreach(var key in new[]{"Software\\Valve\\Steam","SOFTWARE\\WOW6432Node\\Valve\\Steam"}) using(var r=hive.OpenSubKey(key)) {
            if(r!=null)foreach(var v in new[]{"SteamPath","InstallPath"}){var value=r.GetValue(v) as string;if(!String.IsNullOrEmpty(value))roots.Add(value);}
        }
        roots.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),"Steam"));
        var libraries=new HashSet<string>(roots,StringComparer.OrdinalIgnoreCase);
        foreach(var root in roots) {var vdf=Path.Combine(root,"steamapps","libraryfolders.vdf");if(File.Exists(vdf))foreach(Match m in Regex.Matches(File.ReadAllText(vdf),"\"path\"\\s+\"([^\"]+)\""))libraries.Add(m.Groups[1].Value.Replace("\\\\","\\"));}
        foreach(var library in libraries) {
            var common=Path.Combine(library,"steamapps","common");if(!Directory.Exists(common))continue;
            foreach(var game in Directory.EnumerateDirectories(common)) {
                if(File.Exists(Path.Combine(game,exe)))return PhysicalGameDirectory(game);
                if(directory=="kiminozs" || directory=="kiminoaz") {
                    var component=Path.Combine(game,directory);
                    if(File.Exists(Path.Combine(component,exe)))return PhysicalGameDirectory(component);
                }
            }
        }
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
            return directory=="kiminozo" ? Path.GetDirectoryName(Path.GetDirectoryName(resolved)) : Path.GetDirectoryName(resolved);
        }
    }
    async Task Run(string action) {
        if(directory=="kiminozo" && !String.IsNullOrWhiteSpace(path.Text))path.Text=Age2BundleInstallEngine.NormalizeRoot(path.Text);
        if(!File.Exists(Path.Combine(path.Text,exe))){MessageBox.Show(this,"请选择 "+title+" 的游戏目录。","未找到游戏");return;}
        busy=true;install.Enabled=browse.Enabled=path.Enabled=false;progress.Visible=true;status.Text="正在安装，请稍候…";
        var root=path.Text;
        try {
            string result=await Task.Run(()=>Engine(package,action,root,line=> { if(!IsDisposed && line.Length>0 && !line.TrimStart().StartsWith("\"") && !line.StartsWith("{") && !line.StartsWith("}"))BeginInvoke((Action)(()=>{status.Text=line.Length>65?line.Substring(0,65)+"…":line;})); }));
            status.Text=directory=="kiminozo" ? result : "安装完成。请在游戏设置中选择中文。";
            MessageBox.Show(this,status.Text,"完成",MessageBoxButtons.OK,MessageBoxIcon.Information);
        } catch(Exception e) {
            status.Text="未完成：请按提示处理后重试。";
            MessageBox.Show(this,e.Message,"安装提示",MessageBoxButtons.OK,MessageBoxIcon.Information);
        } finally {busy=false;install.Enabled=path.Enabled=true;browse.Enabled=!path.ReadOnly;progress.Visible=false;}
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
                Engine(content,"VerifyPackage",null,null);
                using(var form=new Age2Installer(content)) {
                    File.WriteAllText(args[1],new JavaScriptSerializer().Serialize(new {title=form.Text,detectedRoot=form.path.Text,controls=form.Controls.Count,package=content}),Encoding.UTF8);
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
