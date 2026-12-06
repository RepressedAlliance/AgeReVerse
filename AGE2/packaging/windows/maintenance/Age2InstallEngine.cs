using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

// Used by the per-game Windows installer. All game data is version checked
// before mutation; previous loose resources remain in a recoverable archive.
public sealed class Age2PackageFile { public string path; public long size; public string sha256; }
public sealed class Age2Native { public string original_sha256; public string patched_sha256; }
public sealed class Age2Manifest {
    public string format, game, title, version, exe;
    public Age2Native native;
    public Age2PackageFile[] files;
    public string[] foundation;
}
public sealed class Age2Edit { public int offset; public string data; }
public sealed class Age2Delta {
    public string format, original_sha256, patched_sha256;
    public int output_size;
    public Age2Edit[] edits;
}
public sealed class Age2HistoryFile { public string path; public string[] hashes; }
public sealed class Age2History {
    public string format, game;
    public string[] versions, patched_exes;
    public Age2HistoryFile[] files;
}
public static class Age2InstallEngine {
    static readonly JavaScriptSerializer Json = new JavaScriptSerializer { MaxJsonLength = 64 * 1024 * 1024 };
    static readonly string[] Games = { "tm", "tda00", "tda01", "tda02", "tda03" };
    static readonly string[] RuntimeFiles = { "FridaGadget.dll", "FridaGadget.config", "COPYING-frida.txt", "age2-cn.js" };
    static readonly string[] Foundation = { "readme.txt", "resident.list", "data/hiscore.conf" };
    static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
    static readonly Regex Sha256 = new Regex(@"\A[0-9a-f]{64}\z", RegexOptions.CultureInvariant);
    public static string Hash(byte[] data) {
        using (var sha = SHA256.Create()) return BitConverter.ToString(sha.ComputeHash(data)).Replace("-", "").ToLowerInvariant();
    }
    static T ReadJson<T>(string path) { return Json.Deserialize<T>(File.ReadAllText(path, Encoding.UTF8)); }
    static void WriteJson(string path, object value) { File.WriteAllText(path, Json.Serialize(value), new UTF8Encoding(false)); }
    public static string Child(string root, string relative) {
        if (String.IsNullOrWhiteSpace(relative) || Path.IsPathRooted(relative) || relative.Contains(":")) throw new IOException("补丁含无效路径。");
        var parts = relative.Replace('\\', '/').Split('/');
        if (parts.Any(p => p.Length == 0 || p == "." || p == ".." || p.EndsWith(".") || p.EndsWith(" "))) throw new IOException("补丁含无效路径。");
        string prefix = Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
        string path = Path.GetFullPath(Path.Combine(prefix, relative.Replace('/', Path.DirectorySeparatorChar)));
        if (!path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) throw new IOException("补丁路径超出安装目录。");
        return path;
    }
    public static void NoLinks(string path, bool tree) {
        string current = Path.GetFullPath(path);
        while (current != null) {
            try {
                if ((File.GetAttributes(current) & FileAttributes.ReparsePoint) != 0)
                    throw new IOException("目录包含链接，请选择实际目录：" + current);
            } catch (FileNotFoundException) { }
            catch (DirectoryNotFoundException) { }
            current = Path.GetDirectoryName(current);
        }
        if (!tree || !Directory.Exists(path)) return;
        foreach (var item in Directory.EnumerateFileSystemEntries(path)) {
            if ((File.GetAttributes(item) & FileAttributes.ReparsePoint) != 0) throw new IOException("资源目录包含链接：" + item);
            if (Directory.Exists(item)) NoLinks(item, true);
        }
    }
    public static Age2Manifest Verify(string package) {
        NoLinks(package, true);
        var manifest = ReadJson<Age2Manifest>(Child(package, "manifest.json"));
        if (manifest.format != "age2-cn-package-1" || !Games.Contains(manifest.game) || manifest.exe != manifest.game + "-win64vc14-release.exe")
            throw new IOException("补丁作品信息无效。");
        if (manifest.files == null || manifest.files.Length == 0 || manifest.native == null || manifest.foundation == null ||
            !new HashSet<string>(manifest.foundation).SetEquals(Foundation)) throw new IOException("补丁清单不完整。");
        var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in manifest.files) {
            if (entry == null || entry.path == null || !names.Add(entry.path)) throw new IOException("补丁含重复资源。");
            if (!entry.path.StartsWith("root/", StringComparison.Ordinal) && !RuntimeFiles.Select(f => "game/" + f).Contains(entry.path))
                throw new IOException("补丁含未知安装目标。");
            string file = Child(package, entry.path);
            if (!File.Exists(file) || new FileInfo(file).Length != entry.size || Hash(File.ReadAllBytes(file)) != entry.sha256)
                throw new IOException("补丁文件损坏：" + entry.path);
        }
        if (Foundation.Any(f => !names.Contains("root/" + f)) || RuntimeFiles.Any(f => !names.Contains("game/" + f))) throw new IOException("补丁基础文件缺失。");
        var delta = ReadJson<Age2Delta>(Child(package, "exe.delta.json"));
        if (delta.original_sha256 != manifest.native.original_sha256 || delta.patched_sha256 != manifest.native.patched_sha256)
            throw new IOException("程序差分与补丁清单不一致。");
        return manifest;
    }
    static bool IsHash(string value) { return value != null && Sha256.IsMatch(value); }
    static bool IsPatchPath(string path) {
        return path.StartsWith("root/assets/", StringComparison.Ordinal) ||
            Foundation.Any(name => Paths.Equals("root/" + name, path)) ||
            RuntimeFiles.Any(name => Paths.Equals("game/" + name, path));
    }
    static Age2History ReadHistory(string package, Age2Manifest m) {
        var history = ReadJson<Age2History>(Child(package, "upgrade-history.json"));
        if (history == null || history.format != "age2-cn-history-1" || history.game != m.game ||
            history.versions == null || history.versions.Length == 0 || history.files == null ||
            history.patched_exes == null || !history.patched_exes.All(IsHash))
            throw new IOException("旧版补丁清单无效。");
        var names = new HashSet<string>(Paths);
        foreach (var entry in history.files) {
            if (entry == null || String.IsNullOrEmpty(entry.path) || entry.path.Contains("\\") ||
                !IsPatchPath(entry.path) || !names.Add(entry.path) || entry.hashes == null ||
                entry.hashes.Length == 0 || !entry.hashes.All(IsHash))
                throw new IOException("旧版补丁清单包含无效条目。");
            Child(package, entry.path);
        }
        return history;
    }
    public static void VerifyRelease(string package) { ReadHistory(package, Verify(package)); }
    public static byte[] ApplyDelta(byte[] original, Age2Delta delta) {
        if (delta.format != "age2-exe-delta-1" || Hash(original) != delta.original_sha256 || delta.output_size < 1 || delta.output_size > 256 * 1024 * 1024 || delta.edits == null)
            throw new IOException("游戏版本不符合补丁要求。");
        byte[] result = new byte[delta.output_size];
        Buffer.BlockCopy(original, 0, result, 0, Math.Min(original.Length, result.Length));
        long previousEnd = 0;
        foreach (var edit in delta.edits) {
            byte[] bytes = Convert.FromBase64String(edit.data);
            if (edit.offset < previousEnd || (long)edit.offset + bytes.Length > result.Length) throw new IOException("程序差分范围无效。");
            Buffer.BlockCopy(bytes, 0, result, edit.offset, bytes.Length); previousEnd = (long)edit.offset + bytes.Length;
        }
        if (Hash(result) != delta.patched_sha256) throw new IOException("程序差分校验失败。");
        return result;
    }
    static void CopyFile(string source, string target) {
        Directory.CreateDirectory(Path.GetDirectoryName(target)); File.Copy(source, target, false);
    }
    // An uninitialized TDA00 profile otherwise writes ck during startup and
    // ends the first Steam process before it can reach the title screen.
    static bool InitializeTda00Locale(string locale, string staging) {
        if (File.Exists(locale)) return false;
        File.WriteAllBytes(staging, Encoding.ASCII.GetBytes("ck"));
        try {
            // A concurrent owner may have created a preference. Move cannot
            // replace that file, and the user's selected value takes priority.
            File.Move(staging, locale);
            return true;
        } catch (IOException) {
            if (File.Exists(locale)) return false;
            throw;
        }
    }
    static void RequireStopped(string exe) {
        foreach (var game in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(exe))) {
            using (game) {
                try {
                    if (Paths.Equals(Path.GetFullPath(game.MainModule.FileName), exe))
                        throw new IOException("请先退出游戏，再维护补丁。");
                } catch (InvalidOperationException) {
                    if (!game.HasExited) throw;
                } catch (System.ComponentModel.Win32Exception) {
                    if (!game.HasExited) throw new IOException("无法确认游戏是否已退出。");
                }
            }
        }
        using (var stream = new FileStream(exe, FileMode.Open, FileAccess.Read, FileShare.None)) { }
    }
    static string HashFile(string path) {
        using (var file = File.OpenRead(path))
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(file)).Replace("-", "").ToLowerInvariant();
    }
    static string ActiveFile(string data, string gameRoot, string path) {
        return path.StartsWith("root/", StringComparison.Ordinal)
            ? Child(data, path) : Child(gameRoot, path.Substring(5));
    }
    static FileStream MaintenanceLock(string dir) {
        string path = Child(dir, "maintenance.lock");
        NoLinks(path, false);
        Directory.CreateDirectory(dir);
        return new FileStream(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
    }
    sealed class Change {
        public string path, active, oldHash, newFile, previous;
        public bool applied;
        public void Apply() {
            NoLinks(active, false);
            if ((File.Exists(active) ? HashFile(active) : null) != oldHash || Directory.Exists(active))
                throw new IOException("安装期间文件发生变化：" + path);
            if (newFile == null) File.Move(active, previous);
            else if (oldHash == null) {
                Directory.CreateDirectory(Path.GetDirectoryName(active));
                File.Move(newFile, active);
            } else File.Replace(newFile, active, previous);
            applied = true;
        }
        public void Revert() {
            if (!applied) return;
            if (newFile == null) File.Move(previous, active);
            else if (oldHash == null) File.Move(active, newFile);
            else File.Replace(previous, active, newFile);
        }
    }
    static Change NewChange(string path, string active, string oldHash, string packageSource,
                            byte[] contents, string work, int index) {
        string staged = packageSource == null && contents == null ? null : Child(work, "new-" + index);
        if (packageSource != null) CopyFile(packageSource, staged);
        if (contents != null) File.WriteAllBytes(staged, contents);
        return new Change { path = path, active = active, oldHash = oldHash, newFile = staged,
                            previous = Child(work, "old-" + index) };
    }
    // localAppData is supplied by the Windows GUI; fixture tests supply an isolated profile.
    public static string Install(string package, string gameRoot, string localAppData, Action<string> report) {
        return Maintain(package, gameRoot, localAppData, false, report);
    }
    public static string Uninstall(string package, string gameRoot, string localAppData, Action<string> report) {
        return Maintain(package, gameRoot, localAppData, true, report);
    }
    static string Maintain(string package, string gameRoot, string localAppData, bool uninstall, Action<string> report) {
        if (report == null) report = delegate { };
        report("正在检查补丁清单与游戏版本…");
        var m = Verify(package);
        var history = ReadHistory(package, m);
        gameRoot = Path.GetFullPath(gameRoot);
        string exe = Child(gameRoot, m.exe), storage = Child(gameRoot, ".age2-cn");
        string data = Child(localAppData, "ancr/" + m.game + "/data"), profileWork = Child(data, ".age2-cn-work");
        NoLinks(exe, false);
        if (!File.Exists(exe)) throw new IOException("所选目录没有对应游戏程序。");
        RequireStopped(exe);
        using (MaintenanceLock(storage))
        using (MaintenanceLock(profileWork))
            return ApplyMaintenance(package, gameRoot, data, storage, profileWork, m, history, uninstall, report);
    }
    static string ApplyMaintenance(string package, string gameRoot, string data, string storage, string profileWork,
                                   Age2Manifest m, Age2History history, bool uninstall, Action<string> report) {
        string exe = Child(gameRoot, m.exe), savedExe = Child(storage, "original.exe");
        NoLinks(savedExe, false);
        string exeHash = HashFile(exe);
        bool exeIsOriginal = exeHash == m.native.original_sha256;
        var knownPatched = new HashSet<string>(history.patched_exes) { m.native.patched_sha256 };
        if (!exeIsOriginal && !knownPatched.Contains(exeHash))
            throw new IOException("游戏程序版本不匹配。请通过 Steam 验证游戏文件后重试。");
        if (File.Exists(savedExe) && HashFile(savedExe) != m.native.original_sha256)
            throw new IOException("保存的原版程序校验失败，已停止维护。");
        if (!exeIsOriginal && !File.Exists(savedExe))
            throw new IOException("缺少原版程序备份。请先通过 Steam 验证游戏文件，再重新运行本安装器。");
        var newFiles = m.files.ToDictionary(f => f.path, Paths);
        var oldFiles = history.files.ToDictionary(f => f.path, f => new HashSet<string>(f.hashes), Paths);
        foreach (var f in m.files) {
            if (!IsPatchPath(f.path)) throw new IOException("补丁含未知安装目标。");
            if (!oldFiles.ContainsKey(f.path)) oldFiles.Add(f.path, new HashSet<string>());
            oldFiles[f.path].Add(f.sha256);
        }
        var receiptChanges = new List<Change>();
        var preserved = new List<string>();
        string id = DateTime.UtcNow.ToString("yyyyMMddHHmmss") + "-" + Guid.NewGuid().ToString("N");
        string gameWork = Child(storage, "transactions/" + id), dataWork = Child(profileWork, id);
        string receipt = Child(gameWork, "receipt.json"), locale = Child(data, ".locale");
        Directory.CreateDirectory(gameWork);
        Directory.CreateDirectory(dataWork);
        foreach (var item in oldFiles.OrderBy(entry => entry.Key, Paths)) {
            Age2PackageFile current;
            newFiles.TryGetValue(item.Key, out current);
            string path = current == null ? item.Key : current.path;
            string active = ActiveFile(data, gameRoot, path);
            bool required = !uninstall && current != null;
            if (required && path.StartsWith("root/") && active.Length >= 256)
                throw new IOException("本机用户数据路径过长，游戏无法读取部分资源。");
            NoLinks(active, false);
            string actual = File.Exists(active) ? HashFile(active) : null;
            if (required && (Directory.Exists(active) || (actual != null && !item.Value.Contains(actual))))
                throw new IOException("以下路径有来源不明或已改动的文件，请先备份并移开：" + path);
            if (!required && actual == null) continue;
            if (!required && !item.Value.Contains(actual)) { preserved.Add(path); continue; }
            if (required && actual == current.sha256) continue;
            string localWork = path.StartsWith("root/") ? dataWork : gameWork;
            receiptChanges.Add(NewChange(path, active, actual, required ? Child(package, path) : null,
                                         null, localWork, receiptChanges.Count));
        }
        string targetExeHash = uninstall ? m.native.original_sha256 : m.native.patched_sha256;
        if (targetExeHash != exeHash) {
            byte[] target = uninstall ? File.ReadAllBytes(savedExe) :
                ApplyDelta(File.ReadAllBytes(exeIsOriginal ? exe : savedExe),
                           ReadJson<Age2Delta>(Child(package, "exe.delta.json")));
            receiptChanges.Add(NewChange("game/" + m.exe, exe, exeHash, null, target, gameWork, receiptChanges.Count));
        }
        if (!uninstall && !File.Exists(savedExe)) {
            string backupStage = Child(gameWork, "original-stage");
            CopyFile(exe, backupStage);
            if (HashFile(backupStage) != m.native.original_sha256) throw new IOException("原版程序在维护期间发生变化。");
            File.Move(backupStage, savedExe);
        }
        if (!uninstall && m.game == "tda00") NoLinks(locale, false);
        RequireStopped(exe);
        bool initializedLocale = false;
        string action = uninstall ? "卸载" : "安装";
        var backupMap = receiptChanges.Where(change => change.oldHash != null)
            .ToDictionary(change => change.path, change => change.previous, Paths);
        try {
            WriteJson(receipt, new { game = m.game, version = m.version, gameRoot, dataRoot = data,
                status = "prepared", action, backups = backupMap });
            report(uninstall ? "正在移出已确认的汉化文件…" : "正在更新补丁与归档已确认的旧文件…");
            foreach (var change in receiptChanges) change.Apply();
            if (!uninstall && m.game == "tda00")
                initializedLocale = InitializeTda00Locale(locale, Child(dataWork, "initial-locale"));
            WriteJson(receipt, new { game = m.game, version = m.version, gameRoot, dataRoot = data,
                backups = backupMap, preserved, initializedLocale = initializedLocale ? "ck" : null,
                status = uninstall ? "uninstalled" : "installed" });
        } catch (Exception error) {
            try {
                foreach (var change in receiptChanges.AsEnumerable().Reverse()) change.Revert();
                if (initializedLocale && File.Exists(locale) && File.ReadAllBytes(locale).SequenceEqual(Encoding.ASCII.GetBytes("ck")))
                    File.Move(locale, Child(dataWork, "failed-locale"));
                WriteJson(receipt, new { status = "rolled-back", error = error.Message });
            } catch (Exception rollback) {
                throw new IOException("维护中断且自动恢复未完成。请保留此目录以便恢复：" + gameWork + "\n" + rollback.Message, error);
            }
            throw new IOException(action + "未完成，已恢复维护前状态。" + error.Message, error);
        }
        return receipt;
    }
}
