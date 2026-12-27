// SPDX-License-Identifier: GPL-2.0-only
// Built as a separate console test in a new disposable workspace by build-update.py.
using System;
using System.IO;

internal static class UpdateTests
{
    static void Verify(bool ok, string name)
    {
        if (!ok) throw new Exception(name);
        Console.WriteLine("PASS " + name);
    }

    static void ExpectFailure(Action action, string name)
    {
        try { action(); }
        catch (Exception ex)
        {
            if (ex is IOException || ex is InvalidOperationException || ex is InvalidDataException)
            { Verify(true, name); return; }
            throw;
        }
        throw new Exception("Did not block " + name);
    }

    static int Main()
    {
        string root = Path.GetFullPath("lab");
        if (!File.Exists("LAB-MARKER") || !Directory.Exists(root) ||
            (File.GetAttributes(root) & FileAttributes.ReparsePoint) != 0) return 2;
        string css = Path.Combine(root, StudioUpdate.Targets[0]);
        string dll = Path.Combine(root, StudioUpdate.Targets[1]);
        string untouched = Path.Combine(root, @"data\theme\tokens.json");
        Func<StudioUpdate.State> inspect = () => StudioUpdate.Inspect(root, true, null);
        Action install = () => StudioUpdate.Apply(root, true, () => false);
        Action restore = () => StudioUpdate.Apply(root, false, () => false);
        Verify(inspect() == StudioUpdate.State.Original, "recognize original 36-file install");
        ExpectFailure(() => StudioUpdate.Apply(root, true, () => true), "OBS running blocks before write");
        Verify(inspect() == StudioUpdate.State.Original, "blocked update leaves baseline intact");
        int count = 0;
        ExpectFailure(() => StudioUpdate.Apply(root, true, () => ++count == 3), "OBS launch between swaps");
        Verify(inspect() == StudioUpdate.State.Original, "restore CSS when OBS starts mid-update");
        using (File.Open(dll, FileMode.Open, FileAccess.Read, FileShare.Read))
            ExpectFailure(install, "locked DLL blocks replacement");
        Verify(inspect() == StudioUpdate.State.Original, "rollback on locked DLL");
        byte[] original = File.ReadAllBytes(css);
        File.AppendAllText(css, "local override");
        ExpectFailure(install, "unknown edited CSS is preserved");
        Verify(File.ReadAllText(css).EndsWith("local override"), "preserve changed file");
        File.WriteAllBytes(css, original);
        byte[] extra = File.ReadAllBytes(untouched);
        File.AppendAllText(untouched, "local tokens");
        ExpectFailure(install, "unknown unchanged resource is preserved");
        File.WriteAllBytes(untouched, extra);
        install();
        Verify(inspect() == StudioUpdate.State.Updated, "0.1.0 to 0.1.1 matches all packaged bytes");
        install();
        Verify(inspect() == StudioUpdate.State.Updated, "repeated forward apply is idempotent");
        File.WriteAllBytes(css, original);
        Verify(inspect() == StudioUpdate.State.Interrupted, "recognize interrupted update");
        install();
        Verify(inspect() == StudioUpdate.State.Updated, "finish known partial update");
        restore();
        Verify(inspect() == StudioUpdate.State.Original, "0.1.1 to 0.1.0 restores all 36 files");
        Verify(Directory.GetFiles(root, "*", SearchOption.AllDirectories).Length == 36, "no extra files remain");
        return 0;
    }
}
