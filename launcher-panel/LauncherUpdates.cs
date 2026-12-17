using System.Diagnostics;
using System.Globalization;
using System.Net;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Dorfplatformer.LauncherPanel;

public sealed record LauncherUpdate(string BuildId, string Architecture, string Asset, long Size, string Digest)
{
    public Uri Installer => new(LauncherUpdates.ReleaseUrl + Asset);
}

public static class LauncherUpdates
{
    internal const string ReleaseUrl = "https://github.com/benno11/Dorfplatformer-Timetravel/releases/download/launcher-updates/";
    private const string ReleaseApi = "https://api.github.com/repos/benno11/Dorfplatformer-Timetravel/releases/tags/launcher-updates";
    public const string RunningMutexName = @"Local\DFLauncherPanelRunning";
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromMinutes(30), MaxResponseContentBufferSize = 1024 * 1024 };
    static LauncherUpdates() => Http.DefaultRequestHeaders.UserAgent.ParseAdd("DorfplatformerLauncherUpdater/1");
    public static string CurrentBuild => typeof(LauncherUpdates).Assembly
        .GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion ?? "";
    public static string ProcessArch => RuntimeInformation.ProcessArchitecture switch
    {
        Architecture.X86 => "x86",
        Architecture.X64 => "x64",
        _ => throw new PlatformNotSupportedException("No launcher update package for this process architecture.")
    };
    public static bool ValidBuildId(string? id) =>
        id is not null && Regex.IsMatch(id, "^[0-9]{12}$") &&
        DateTime.TryParseExact(id, "yyyyMMddHHmm", CultureInfo.InvariantCulture, DateTimeStyles.None, out _);

    public static LauncherUpdate? ParseManifest(JsonElement manifest, string current, string arch)
    {
        if (!ValidBuildId(current) || arch is not ("x86" or "x64"))
            throw new InvalidDataException("This launcher build or architecture does not support self-updates.");
        if (manifest.GetProperty("schema_version").GetInt32() != 1)
            throw new InvalidDataException("Unsupported launcher update manifest.");
        var id = manifest.GetProperty("build_id").GetString();
        if (!ValidBuildId(id)) throw new InvalidDataException("Invalid launcher build ID.");
        // Fixed-width UTC IDs sort chronologically; never reinstall or downgrade.
        if (string.CompareOrdinal(id, current) <= 0) return null;
        var package = manifest.GetProperty("packages").GetProperty(arch);
        var asset = package.GetProperty("asset").GetString();
        var size = package.GetProperty("size").GetInt64();
        var sha = package.GetProperty("sha256").GetString();
        if (asset != $"df-launcher-panel-{arch}-{id}-setup.exe" ||
            size <= 0 || size > 2L * 1024 * 1024 * 1024 ||
            sha is null || !Regex.IsMatch(sha, "^[a-fA-F0-9]{64}$"))
            throw new InvalidDataException("Invalid launcher installer metadata.");
        return new(id!, arch, asset!, size, sha.ToLowerInvariant());
    }
    public static void ValidateRelease(JsonElement release, LauncherUpdate update)
    {
        if (release.GetProperty("draft").GetBoolean() ||
            release.GetProperty("tag_name").GetString() != "launcher-updates")
            throw new InvalidDataException("Launcher update release is not published.");
        var asset = release.GetProperty("assets").EnumerateArray()
            .FirstOrDefault(a => a.GetProperty("name").GetString() == update.Asset);
        if (asset.ValueKind == JsonValueKind.Undefined ||
            asset.GetProperty("size").GetInt64() != update.Size ||
            asset.GetProperty("browser_download_url").GetString() != update.Installer.AbsoluteUri ||
            !asset.TryGetProperty("digest", out var digest) ||
            !string.Equals(digest.GetString(), "sha256:" + update.Digest, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Launcher installer does not match published GitHub metadata.");
    }
    public static async Task<LauncherUpdate?> CheckAsync(string current, string arch, HttpClient? client = null)
    {
        client ??= Http;
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(25));
        try
        {
            using var response = await client.GetAsync(ReleaseUrl + "launcher-update.json", timeout.Token);
            if (response.StatusCode is HttpStatusCode.NotFound or HttpStatusCode.Gone)
                throw new ChannelUnavailableException("The independent launcher update feed is not published yet.");
            response.EnsureSuccessStatusCode();
            using var manifest = JsonDocument.Parse(await response.Content.ReadAsStringAsync(timeout.Token));
            var update = ParseManifest(manifest.RootElement, current, arch);
            if (update is null) return null;
            using var releaseResponse = await client.GetAsync(ReleaseApi, timeout.Token);
            releaseResponse.EnsureSuccessStatusCode();
            using var release = JsonDocument.Parse(await releaseResponse.Content.ReadAsStringAsync(timeout.Token));
            ValidateRelease(release.RootElement, update);
            return update;
        }
        catch (OperationCanceledException ex) { throw new TimeoutException("Launcher update check timed out.", ex); }
        catch (Exception ex) when (ex is JsonException or KeyNotFoundException or FormatException or InvalidOperationException && ex is not ChannelUnavailableException)
        { throw new InvalidDataException("Invalid launcher update manifest or release data.", ex); }
    }

    // Only the installed panel can self-update. Do not overwrite an arbitrary
    // development or portable directory just because the program is running there.
    public static string InstallRoot()
    {
        var root = Path.TrimEndingDirectorySeparator(AppContext.BaseDirectory);
        if (!File.Exists(Path.Combine(root, "DFLauncherPanel.exe")) ||
            !Directory.EnumerateFiles(root, "unins*.exe").Any())
            throw new InvalidOperationException("Install the standalone launcher with its official installer before using self-updates.");
        return root;
    }

    public static async Task DownloadVerifiedAsync(LauncherUpdate update, string destination,
        IProgress<int>? progress = null, HttpClient? client = null, CancellationToken token = default)
    {
        if (!ValidBuildId(update.BuildId) || update.Architecture is not ("x86" or "x64") ||
            update.Asset != $"df-launcher-panel-{update.Architecture}-{update.BuildId}-setup.exe" ||
            update.Size <= 0 || update.Size > 2L * 1024 * 1024 * 1024 ||
            !Regex.IsMatch(update.Digest, "^[a-fA-F0-9]{64}$"))
            throw new InvalidDataException("Invalid launcher installer metadata.");
        client ??= Http;
        using var response = await client.GetAsync(update.Installer, HttpCompletionOption.ResponseHeadersRead, token);
        response.EnsureSuccessStatusCode();
        await using var input = await response.Content.ReadAsStreamAsync(token);
        await using var output = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var buffer = new byte[128 * 1024];
        long received = 0;
        int previous = -1;
        for (int count; (count = await input.ReadAsync(buffer, token)) > 0;)
        {
            received += count;
            if (received > update.Size) throw new InvalidDataException("Launcher installer size mismatch.");
            hash.AppendData(buffer, 0, count);
            await output.WriteAsync(buffer.AsMemory(0, count), token);
            int percent = (int)(received * 100 / update.Size);
            if (percent != previous) { progress?.Report(percent); previous = percent; }
        }
        if (received != update.Size || !string.Equals(Convert.ToHexString(hash.GetHashAndReset()), update.Digest, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Launcher installer checksum or size mismatch.");
    }

    private static string CacheRoot => Path.Combine(Path.GetTempPath(), "df-launcher-self-update");
    public static void CleanOldDownloads()
    {
        try
        {
            if (!Directory.Exists(CacheRoot) || File.GetAttributes(CacheRoot).HasFlag(FileAttributes.ReparsePoint)) return;
            foreach (var file in Directory.EnumerateFiles(CacheRoot, "*.exe"))
                if (Regex.IsMatch(Path.GetFileName(file), "^[a-f0-9]{32}\\.exe$") &&
                    !File.GetAttributes(file).HasFlag(FileAttributes.ReparsePoint) &&
                    File.GetLastWriteTimeUtc(file) < DateTime.UtcNow.AddDays(-1))
                    try { File.Delete(file); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    public static async Task StartInstallerAsync(LauncherUpdate update, IProgress<int> progress)
    {
        var root = InstallRoot();
        if (!ValidBuildId(CurrentBuild) || string.CompareOrdinal(update.BuildId, CurrentBuild) <= 0 ||
            update.Architecture != ProcessArch)
            throw new InvalidOperationException("This is not a newer matching launcher build.");
        Directory.CreateDirectory(CacheRoot);
        if (File.GetAttributes(CacheRoot).HasFlag(FileAttributes.ReparsePoint))
            throw new InvalidOperationException("The update cache must not be a linked directory.");
        var path = Path.Combine(CacheRoot, Guid.NewGuid().ToString("N") + ".exe");
        try
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromMinutes(30));
            await DownloadVerifiedAsync(update, path, progress, token: timeout.Token);
            // Inno Setup pads resource strings. Validate the actual executable's
            // build ID as well as the downloaded bytes before invoking it.
            if (FileVersionInfo.GetVersionInfo(path).ProductVersion?.Trim() != update.BuildId)
                throw new InvalidDataException("Downloaded installer has the wrong launcher build number.");
            var start = new ProcessStartInfo(path) { UseShellExecute = false, WorkingDirectory = CacheRoot };
            foreach (var arg in new[] { "/SILENT", "/NORESTART", "/SP-", "/NORESTARTAPPLICATIONS",
                                         "/DIR=" + root, "/LAUNCHERSELFUPDATE=1" })
                start.ArgumentList.Add(arg);
            using var process = Process.Start(start) ?? throw new InvalidOperationException("Unable to start the launcher update installer.");
            // The caller must now exit so Setup can replace the running files.
        }
        catch
        {
            try { File.Delete(path); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            throw;
        }
    }
}
