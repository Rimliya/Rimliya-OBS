// SPDX-License-Identifier: GPL-2.0-only
// Local, offline 0.1.2 <-> 0.1.3 update. Both versions are embedded at build time.
// This program has no writable configuration, download URL, external payload or target argument.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("Rimliya Studio 离线更新")]
[assembly: AssemblyProduct("Rimliya Studio")]
[assembly: AssemblyVersion("0.1.3.0")]
[assembly: AssemblyFileVersion("0.1.3.0")]

internal static class StudioUpdate
{
    const string Title = "Rimliya Studio  ·  0.1.3";
    const string Busy = "OBS 仍在运行。请在下播后完全退出 OBS，再双击此程序。\n更新程序不会停止直播或关闭 OBS。";
    // The only changed file is the DLL. Replace it atomically after validation.
    internal static readonly string[] Targets = { "rimliya-obs.dll" };
    internal enum State { Original, Updated }

    static Stream Resource(string name)
    {
        Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        if (stream == null) throw new InvalidDataException("更新包不完整。");
        return stream;
    }

    static string Digest(byte[] data)
    {
        using (SHA256 sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(data)).Replace("-", "").ToLowerInvariant();
    }

    static void RequirePlain(string path)
    {
        if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("检测到链接，已取消更新。\n" + path);
    }

    static string CheckedPath(string root, string relative)
    {
        string basePath = Path.GetFullPath(root).TrimEnd('\\') + "\\";
        string path = Path.GetFullPath(Path.Combine(basePath, relative));
        if (!path.StartsWith(basePath, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("目标文件超出插件目录。");
        for (var dir = new DirectoryInfo(Path.GetDirectoryName(path)); dir != null; dir = dir.Parent)
            RequirePlain(dir.FullName);
        RequirePlain(path);
        return path;
    }

    // A full installation is checked. Only the DLL can be written.
    internal static State Inspect(string root, bool forward, Dictionary<string, byte[]> pending,
        Dictionary<string, byte[]> previous = null)
    {
        int newer = 0, total = 0, changed = 0;
        using (var input = new StreamReader(Resource("manifest")))
        {
            string line;
            while ((line = input.ReadLine()) != null)
            {
                string[] fields = line.Split(new[] { ' ' }, 3);
                string relative = fields[2];
                string path = CheckedPath(root, relative);
                byte[] snapshot = File.ReadAllBytes(path);
                string installed = Digest(snapshot);
                if (installed != fields[0] && installed != fields[1])
                    throw new InvalidDataException("当前文件与 0.1.2、0.1.3 均不匹配，已停止更新。\n" + relative);
                total++;
                if (fields[0] == fields[1]) continue;
                changed++;
                int index = Array.IndexOf(Targets, relative);
                if (index < 0) throw new InvalidDataException("更新清单异常。");
                if (installed == fields[1]) newer++;
                string expected = fields[forward ? 1 : 0];
                if (pending == null || installed == expected) continue;
                using (var packed = Resource((forward ? "new" : "old") + index))
                using (var zip = new GZipStream(packed, CompressionMode.Decompress))
                using (var memory = new MemoryStream())
                {
                    zip.CopyTo(memory);
                    byte[] bytes = memory.ToArray();
                    if (Digest(bytes) != expected) throw new InvalidDataException("更新包校验失败。");
                    pending.Add(relative, bytes);
                    if (previous != null) previous.Add(relative, snapshot);
                }
            }
        }
        if (total != 36 || changed != Targets.Length) throw new InvalidDataException("更新清单不完整。");
        return newer == 0 ? State.Original : State.Updated;
    }

    static void ReplaceFile(string path, byte[] expected, byte[] bytes)
    {
        string temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        bool created = false;
        try
        {
            using (var output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                created = true;
                output.Write(bytes, 0, bytes.Length);
                output.Flush(true);
            }
            RequirePlain(path);
            if (Digest(File.ReadAllBytes(path)) != Digest(expected))
                throw new IOException("安装期间文件发生变化，停止覆盖。\n" + path);
            File.Replace(temp, path, null);
            created = false;
        }
        finally { if (created) File.Delete(temp); }
    }

    internal static void Apply(string root, bool forward, Func<bool> running)
    {
        if (running()) throw new InvalidOperationException(Busy);
        var pending = new Dictionary<string, byte[]>();
        var previous = new Dictionary<string, byte[]>();
        Inspect(root, forward, pending, previous);
        var changed = new Stack<string>();
        try
        {
            foreach (string name in Targets)
            {
                if (!pending.ContainsKey(name)) continue;
                if (running()) throw new InvalidOperationException(Busy);
                ReplaceFile(CheckedPath(root, name), previous[name], pending[name]);
                changed.Push(name);
            }
            if (Inspect(root, forward, null) != (forward ? State.Updated : State.Original))
                throw new IOException("安装后校验失败。");
        }
        catch (Exception error)
        {
            try
            {
                foreach (string name in changed)
                    ReplaceFile(CheckedPath(root, name), pending[name], previous[name]);
            }
            catch (Exception restore)
            {
                throw new IOException("恢复未完成，请退出 OBS 后重新运行更新程序。\n" + restore.Message, error);
            }
            throw;
        }
    }

    static bool ObsRunning()
    {
        foreach (var name in new[] { "obs64", "obs32" })
        {
            var programs = Process.GetProcessesByName(name);
            foreach (var p in programs) p.Dispose();
            if (programs.Length != 0) return true;
        }
        return false;
    }

    static void Notice(string text, MessageBoxIcon icon)
    {
        MessageBox.Show(text, Title, MessageBoxButtons.OK, icon);
    }

    [STAThread]
    public static int Main(string[] args)
    {
        bool checkOnly = args.Length == 1 && args[0] == "--check";
        try
        {
            string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData),
                @"obs-studio\plugins\rimliya-obs");
            if (checkOnly)
            {
                State state = Inspect(root, true, null);
                if (ObsRunning()) return 10;
                return state == State.Original ? 0 : 11;
            }
            if (args.Length > 1 || (args.Length == 1 && args[0] != "--update" && args[0] != "--restore")) return 2;
            Application.EnableVisualStyles();
            if (ObsRunning()) { Notice(Busy, MessageBoxIcon.Information); return 10; }
            State installed = Inspect(root, true, null);
            bool forward = args.Length == 0 ? installed != State.Updated : args[0] == "--update";
            if (!forward && args.Length == 0 &&
                MessageBox.Show("已安装 0.1.3。要回退到 0.1.2 吗？\n登录、弹幕偏好和 OBS 场景会保留。",
                    Title, MessageBoxButtons.YesNo, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2)
                != DialogResult.Yes) return 0;
            using (var user = WindowsIdentity.GetCurrent())
            {
                if (!new WindowsPrincipal(user).IsInRole(WindowsBuiltInRole.Administrator))
                {
                    var launch = new ProcessStartInfo(Assembly.GetExecutingAssembly().Location,
                        forward ? "--update" : "--restore") { Verb = "runas", UseShellExecute = true };
                    using (Process child = Process.Start(launch)) { child.WaitForExit(); return child.ExitCode; }
                }
            }
            bool acquired;
            // Share the original 0.1.1 mutex with every updater that writes this DLL.
            using (var mutex = new Mutex(true, @"Local\RimliyaStudioUpdate011", out acquired))
            {
                if (!acquired) throw new InvalidOperationException("另一个更新程序正在运行。");
                try { Apply(root, forward, ObsRunning); }
                finally { mutex.ReleaseMutex(); }
            }
            Notice(forward
                ? "已更新到 0.1.3，文件校验通过。现在可以打开 OBS。\n\n标题会按字体宽度排列，工作台文字已优化抗锯齿。原有配置保持不变。\n再次运行本程序可回退到 0.1.2。"
                : "已恢复到 0.1.2，文件校验通过。现在可以打开 OBS。", MessageBoxIcon.Information);
            return 0;
        }
        catch (Exception error)
        {
            var native = error as Win32Exception;
            if (native != null && native.NativeErrorCode == 1223) return 3;
            if (!checkOnly) Notice("未能完成操作。\n\n" + error.Message, MessageBoxIcon.Warning);
            return 1;
        }
    }
}
