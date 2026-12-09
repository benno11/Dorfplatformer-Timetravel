using System.Diagnostics;
using System.Text;
using System.Text.Json;
using Microsoft.Win32;

namespace Dorfplatformer.LauncherPanel;

public sealed record Edition(string Key, string Name, string Storage, string AppId)
{
    public static readonly Edition Full = new("full", "Dorfplatformer Timetravel", "DorfplatformerTimetravel", "{D1BE0AE1-0D76-4A53-B02D-1CC6C36AB3AB}");
    public static readonly Edition Lite = new("lite", "Dorfplatformer Timetravel Lite", "DorfplatformerTimetravelLite", "{FD7B2C71-3EF8-4876-9272-5F151BBAD567}");
}
public sealed record InstalledBuild(string Id, string Label)
{
    public override string ToString() => $"{Label} · Build {Id}";
}

public sealed class LauncherStore(string roaming, string local)
{
    public static LauncherStore ForUser() => new(
        Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    public static readonly string[] Channels = ["stable", "prerelease", "nightly"];
    private string PanelRoot => Path.Combine(local, "Benno111", "DFLauncherPanel");
    private string Preference(Edition edition) => Path.Combine(roaming, "Benno111", edition.Storage, "update-channel.txt");
    private string SavePreference(Edition edition) => Path.Combine(roaming, "Benno111", edition.Storage, "save-directory.txt");
    public string SaveDirectory(Edition edition) => Read(SavePreference(edition));
    public string DefaultInstallRoot(Edition edition) => Path.Combine(local, "Programs", edition.Name);
    private string RootFile(Edition edition) => Path.Combine(PanelRoot, edition.Key + "-root.txt");
    private static string Read(string path) => File.Exists(path) ? File.ReadAllText(path).Trim() : "";
    private static void WriteAtomic(string path, string value)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        string temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            File.WriteAllText(temporary, value, new UTF8Encoding(false));
            File.Move(temporary, path, true);
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }

    private static bool ValidId(string id) =>
        id.Length > 0 && id.All(c => c >= '0' && c <= '9');
    private static string ConfigValue(string root, string id, string key)
    {
        foreach (var path in new[] { Path.Combine(root, "versions", id, "assets", "config.json"),
                                    Path.Combine(root, "versions", id, "config.json") })
        {
            if (!File.Exists(path)) continue;
            try
            {
                using var doc = JsonDocument.Parse(File.ReadAllText(path));
                if (doc.RootElement.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String)
                    return value.GetString() ?? "";
            }
            catch (JsonException) { }
        }
        return "";
    }

    public static IReadOnlyList<InstalledBuild> Builds(string root)
    {
        var dir = Path.Combine(root, "versions");
        if (!Directory.Exists(dir)) return [];
        return Directory.EnumerateDirectories(dir).Select(Path.GetFileName)
            .OfType<string>().Where(id => ValidId(id) && File.Exists(Path.Combine(dir, id, "platformer.exe")))
            .OrderByDescending(id => id.TrimStart('0').Length)
            .ThenByDescending(id => id.TrimStart('0'), StringComparer.Ordinal)
            .ThenByDescending(id => id, StringComparer.Ordinal)
            .Select(id => new InstalledBuild(id, ConfigValue(root, id, "version") is { Length: > 0 } label ? label : "Installed version"))
            .ToArray();
    }
    public static bool IsInstallation(string root, Edition edition)
    {
        if (string.IsNullOrWhiteSpace(root) || !File.Exists(Path.Combine(root, "df-launcher.exe"))) return false;
        var builds = Builds(root);
        return builds.Count > 0 && builds.All(b =>
            ConfigValue(root, b.Id, "update_edition") is var marker && (marker == "" || marker == edition.Key));
    }

    public static string DefaultBuild(string root)
    {
        var builds = Builds(root);
        var current = Read(Path.Combine(root, "current_version.txt"));
        return builds.Any(b => b.Id == current) ? current : builds.FirstOrDefault()?.Id ?? "";
    }
    public static void SetDefault(string root, Edition edition, string id)
    {
        ValidateBuild(root, edition, id);
        WriteAtomic(Path.Combine(root, "current_version.txt"), id);
    }
    public string Channel(Edition edition, string? root = null)
    {
        var saved = Read(Preference(edition));
        if (Channels.Contains(saved)) return saved;
        var configured = string.IsNullOrWhiteSpace(root) ? "" : ConfigValue(root, DefaultBuild(root), "update_channel");
        return Channels.Contains(configured) ? configured : "stable";
    }
    public void SetChannel(Edition edition, string channel)
    {
        if (!Channels.Contains(channel)) throw new ArgumentException("Unknown update channel.");
        WriteAtomic(Preference(edition), channel + "\n");
    }
    public static ProcessStartInfo LaunchInfo(string root, Edition edition, string id)
    {
        ValidateBuild(root, edition, id);
        var start = new ProcessStartInfo(Path.Combine(root, "df-launcher.exe"))
        { WorkingDirectory = root, UseShellExecute = false };
        start.ArgumentList.Add("--version-id");
        start.ArgumentList.Add(id);
        return start;
    }
    public static bool Within(string parent, string child)
    {
        var p = Path.TrimEndingDirectorySeparator(Path.GetFullPath(parent));
        var c = Path.TrimEndingDirectorySeparator(Path.GetFullPath(child));
        return string.Equals(p, c, StringComparison.OrdinalIgnoreCase) ||
            c.StartsWith(Path.EndsInDirectorySeparator(p) ? p : p + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);
    }
    private static void RequireNoLinks(string path)
    {
        if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new InvalidOperationException("Linked folders are not supported for managed deletion or saves.");
    }
    private static void RequirePlainTree(string path)
    {
        RequireNoLinks(path);
        foreach (var item in Directory.EnumerateFileSystemEntries(path))
        {
            RequireNoLinks(item);
            if (Directory.Exists(item)) RequirePlainTree(item);
        }
    }
    public string SetSaveDirectory(Edition edition, string parent)
    {
        var target = Path.GetFullPath(Path.Combine(parent, edition.Storage));
        foreach (var e in new[] { Edition.Full, Edition.Lite })
        {
            var root = Discover(e);
            if (root == "") root = DefaultInstallRoot(e);
            if (Within(root, target) || Within(target, root))
                throw new InvalidOperationException("Save folders must be separate from game installations.");
        }
        Directory.CreateDirectory(target);
        for (var ancestor = new DirectoryInfo(target); ancestor != null; ancestor = ancestor.Parent)
            RequireNoLinks(ancestor.FullName);
        RequirePlainTree(target);
        WriteAtomic(SavePreference(edition), target);
        return target;
    }
    public void ResetSaveDirectory(Edition edition) => WriteAtomic(SavePreference(edition), "");
    public static void EnsureGamesClosed()
    {
        foreach (var name in new[] { "platformer", "platformer-lite", "df-launcher", "df-updater", "df-tray" })
        {
            var processes = Process.GetProcessesByName(name);
            try
            {
                if (processes.Length > 0)
                    throw new InvalidOperationException("Close both game editions, their tray companion and any updater before making installation changes.");
            }
            finally { foreach (var process in processes) process.Dispose(); }
        }
    }
    public static void RemoveBuild(string root, Edition edition, string id)
    {
        ValidateBuild(root, edition, id);
        EnsureGamesClosed();
        var remaining = Builds(root).Where(b => b.Id != id).ToArray();
        if (remaining.Length == 0)
            throw new InvalidOperationException("Use the edition's uninstaller to remove its last build.");
        var versions = Path.Combine(root, "versions");
        var target = Path.Combine(versions, id);
        RequireNoLinks(root);
        RequireNoLinks(versions);
        RequirePlainTree(target);
        var previous = DefaultBuild(root);
        var quarantine = Path.Combine(versions, ".removed-" + Guid.NewGuid().ToString("N"));
        // Switch the default before removing its directory; rename prevents partial
        // removal from being mistaken for a valid installed build.
        if (previous == id) WriteAtomic(Path.Combine(root, "current_version.txt"), remaining[0].Id);
        try { Directory.Move(target, quarantine); }
        catch
        {
            if (previous == id) WriteAtomic(Path.Combine(root, "current_version.txt"), previous);
            throw;
        }
        Directory.Delete(quarantine, true);
    }
    public static ProcessStartInfo UninstallInfo(string root, Edition edition)
    {
        if (!IsInstallation(root, edition)) throw new InvalidOperationException("Installation not found.");
        EnsureGamesClosed();
        var exe = Path.Combine(root, "unins000.exe");
        if (!File.Exists(exe)) throw new InvalidOperationException("Use Windows Installed apps to uninstall this edition.");
        RequireNoLinks(exe);
        return new ProcessStartInfo(exe) { UseShellExecute = true, WorkingDirectory = root };
    }
    private static void ValidateBuild(string root, Edition edition, string id)
    {
        if (!ValidId(id) || !IsInstallation(root, edition) ||
            !Builds(root).Any(build => build.Id == id))
            throw new InvalidOperationException("The selected build is no longer installed for this edition.");
    }
    private static IEnumerable<string> RegistryRoots(Edition edition)
    {
        foreach (var hive in new[] { RegistryHive.CurrentUser, RegistryHive.LocalMachine })
        foreach (var view in new[] { RegistryView.Registry64, RegistryView.Registry32 })
        {
            string? path = null;
            try
            {
                using var key = RegistryKey.OpenBaseKey(hive, view);
                using var app = key.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\" + edition.AppId + "_is1");
                path = app?.GetValue("InstallLocation") as string;
            }
            catch (Exception e) when (e is UnauthorizedAccessException or IOException or System.Security.SecurityException) { }
            if (!string.IsNullOrWhiteSpace(path)) yield return path;
        }
    }
    public string Discover(Edition edition)
    {
        var candidates = new List<string> { Read(RootFile(edition)) };
        candidates.AddRange(RegistryRoots(edition));
        candidates.AddRange(new[] { Path.Combine(local, "Programs", edition.Name),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), edition.Name),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), edition.Name) });
        foreach (var root in candidates.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            try { if (IsInstallation(root, edition)) return Path.GetFullPath(root); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { }
        }
        return "";
    }
    public void RememberRoot(Edition edition, string root)
    {
        root = Path.GetFullPath(root);
        if (!IsInstallation(root, edition))
            throw new InvalidOperationException("Select the edition's installation folder containing df-launcher.exe and versions.");
        var other = Discover(edition == Edition.Full ? Edition.Lite : Edition.Full);
        if (other.Length > 0 && string.Equals(Path.TrimEndingDirectorySeparator(other), Path.TrimEndingDirectorySeparator(root), StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("Full and Lite must use separate installation folders.");
        WriteAtomic(RootFile(edition), root);
    }
}
