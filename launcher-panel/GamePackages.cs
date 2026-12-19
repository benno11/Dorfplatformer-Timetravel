using System.Diagnostics;
using System.Net.Http;
using System.Net;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Dorfplatformer.LauncherPanel;

public sealed record AvailableBuild(string Version, string Id, Uri Installer);
public sealed class ChannelUnavailableException(string message) : InvalidOperationException(message) { }
public sealed class GamePackages
{
    private const string Repo = "benno11/Dorfplatformer-Timetravel";
    private const string Prefix = "https://github.com/" + Repo + "/releases/download/";
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromMinutes(30) };
    static GamePackages() => Http.DefaultRequestHeaders.UserAgent.ParseAdd("DorfplatformerLauncher/3.0");
    public static string Architecture => RuntimeInformation.OSArchitecture == System.Runtime.InteropServices.Architecture.X86 ? "x86" : "x64";
    private static string ManifestUri(string channel, Edition edition, string arch) =>
        Prefix + $"{channel}-windows-{arch}-{edition.Key}/update-manifest.json";
    private static bool TryPath(JsonElement element, out JsonElement value, params string[] keys)
    {
        value = element;
        foreach (string key in keys)
        {
            if (value.ValueKind != JsonValueKind.Object || !value.TryGetProperty(key, out var next))
            { value = default; return false; }
            value = next;
        }
        return true;
    }
    public static AvailableBuild ParseManifest(JsonElement manifest, Edition edition, string arch)
    {
        if (TryPath(manifest, out var marker, "edition") && marker.GetString() != edition.Key)
            throw new InvalidDataException("Manifest edition mismatch.");
        if (TryPath(manifest, out var target, "target") && target.GetString() != $"windows-{arch}")
            throw new InvalidDataException("Manifest platform or architecture mismatch.");
        if (!TryPath(manifest, out var url, "installer_urls", "windows", arch))
            throw new ChannelUnavailableException("No installer is available for this edition and architecture.");
        string file = $"platformer-{arch}-windows{(edition == Edition.Lite ? "-lite" : "")}-installer.exe";
        string text = url.GetString() ?? "";
        if (!text.StartsWith(Prefix, StringComparison.OrdinalIgnoreCase) ||
            !Regex.IsMatch(text[Prefix.Length..], @"^(draft-main-[0-9]+|build-[0-9]+-[0-9]+-windows-" + arch + "-" + edition.Key + ")/" + Regex.Escape(file) + "$") ||
            !Uri.TryCreate(text, UriKind.Absolute, out var uri))
            throw new InvalidDataException("Installer is not the expected official edition package.");
        var id = manifest.GetProperty("version_id").ToString();
        if (!Regex.IsMatch(id, "^[0-9]+$")) throw new InvalidDataException("Invalid build ID.");
        return new(manifest.GetProperty("version").GetString() ?? id, id, uri);
    }
    private static async Task<JsonDocument> ReadMetadataAsync(HttpClient client, string url, CancellationToken token)
    {
        using var response = await client.GetAsync(url, token);
        if (response.StatusCode is HttpStatusCode.NotFound or HttpStatusCode.Gone)
            throw new ChannelUnavailableException("The update channel or its installer release has not been published.");
        response.EnsureSuccessStatusCode();
        try { return JsonDocument.Parse(await response.Content.ReadAsStringAsync(token)); }
        catch (JsonException ex) { throw new InvalidDataException("The update server returned invalid JSON.", ex); }
    }

    // Shared by validation and installation: do not advertise a channel whose
    // release is draft, asset is missing, or checksum cannot be verified.
    private static async Task<(long Size, string Digest)> VerifyAssetAsync(
        HttpClient client, AvailableBuild build, CancellationToken token)
    {
        if (!build.Installer.AbsoluteUri.StartsWith(Prefix, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Invalid package URL.");
        var relative = build.Installer.AbsoluteUri[Prefix.Length..].Split('/');
        if (relative.Length != 2) throw new InvalidDataException("Invalid package URL.");
        using var metadata = await ReadMetadataAsync(client,
            $"https://api.github.com/repos/{Repo}/releases/tags/{Uri.EscapeDataString(relative[0])}", token);
        var release = metadata.RootElement;
        if (release.GetProperty("draft").GetBoolean())
            throw new ChannelUnavailableException("Installer release is not published.");
        var asset = release.GetProperty("assets").EnumerateArray().FirstOrDefault(a => a.GetProperty("name").GetString() == relative[1]);
        if (asset.ValueKind == JsonValueKind.Undefined)
            throw new ChannelUnavailableException("The update channel's installer is missing from its release.");
        if (!asset.TryGetProperty("digest", out var digestValue) ||
            digestValue.ValueKind != JsonValueKind.String ||
            digestValue.GetString() is not string digest || !Regex.IsMatch(digest, "^sha256:[a-fA-F0-9]{64}$"))
            throw new InvalidDataException("No verified release asset checksum is available.");
        var size = asset.GetProperty("size").GetInt64();
        if (size <= 0 || !string.Equals(asset.GetProperty("browser_download_url").GetString(), build.Installer.AbsoluteUri, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Release metadata does not match the selected package.");
        return (size, digest);
    }

    private static int RolloutBucket(Edition edition)
    {
        try
        {
            string path = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
                "Benno111", edition.Storage, "update-rollout-bucket.txt");
            if (File.Exists(path) && int.TryParse(File.ReadAllText(path).Trim(), out int existing) && existing is >= 0 and < 10000)
                return existing;
            int bucket = RandomNumberGenerator.GetInt32(10000);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, bucket.ToString(System.Globalization.CultureInfo.InvariantCulture) + "\n");
            return bucket;
        }
        catch (IOException) { return 10000; }
        catch (UnauthorizedAccessException) { return 10000; }
    }

    public static AvailableBuild? StagedCandidate(JsonElement root, Edition edition, string arch, int bucket)
    {
        try
        {
            if (!TryPath(root, out var rollout, "channels", "stable", "rollout") ||
                rollout.GetProperty("schema").GetInt32() != 1 ||
                !rollout.GetProperty("percentage").TryGetInt32(out int percent) ||
                percent is <= 0 or >= 100 || bucket < 0 || bucket >= percent * 100 ||
                !TryPath(rollout, out var candidate, "candidates", edition.Key) ||
                candidate.GetProperty("channel").GetString() != "stable" ||
                candidate.GetProperty("edition").GetString() != edition.Key ||
                candidate.GetProperty("source_release").GetString() != rollout.GetProperty("source_release").GetString())
                return null;
            var build = ParseManifest(candidate, edition, arch);
            if (!long.TryParse(root.GetProperty("version_id").ToString(), out long current) ||
                !long.TryParse(build.Id, out long next) || next <= current) return null;
            return build;
        }
        catch (Exception ex) when (ex is KeyNotFoundException or JsonException or InvalidOperationException or FormatException or IOException || ex is InvalidDataException)
        { return null; }
    }

    public static async Task<AvailableBuild> CheckAsync(Edition edition, string channel, string arch, HttpClient? client = null)
    {
        if (!LauncherStore.Channels.Contains(channel) || arch is not ("x86" or "x64"))
            throw new ArgumentException("Invalid update selection.");
        client ??= Http;
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(25));
        var token = timeout.Token;
        try
        {
            string source = ManifestUri(channel, edition, arch);
            AvailableBuild? build = null;
            if (channel == "stable")
            {
                using var index = await ReadMetadataAsync(client, "https://benno111.github.io/Dorfplatformer-API/update-manifest.json", token);
                if (TryPath(index.RootElement, out _, "channels", "stable", "rollout"))
                    build = StagedCandidate(index.RootElement, edition, arch, RolloutBucket(edition));
                if (build is not null) { /* Candidate has passed edition and URL checks. */ }
                else if (TryPath(index.RootElement, out var pin, "channels", "stable", "manifest_urls", edition.Key, "windows", arch))
                {
                    if (!string.Equals(pin.GetString(), source, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("Unexpected stable manifest URL.");
                }
                else
                {
                    if (edition == Edition.Lite)
                        throw new ChannelUnavailableException("Stable Lite is not published yet. Select pre-release or nightly.");
                    build = ParseManifest(index.RootElement, edition, arch);
                }
            }
            if (build is null)
            {
                using var doc = await ReadMetadataAsync(client, source, token);
                build = ParseManifest(doc.RootElement, edition, arch);
            }
            await VerifyAssetAsync(client, build, token);
            return build;
        }
        catch (OperationCanceledException ex)
        {
            throw new TimeoutException("Update channel could not be verified: the request timed out.", ex);
        }
        catch (Exception ex) when (ex is KeyNotFoundException or JsonException or FormatException or InvalidOperationException && ex is not ChannelUnavailableException)
        {
            throw new InvalidDataException("The update channel contains invalid manifest or release metadata.", ex);
        }
    }

    public static async Task<AvailableBuild> SaveValidatedChannelAsync(
        LauncherStore store, Edition edition, string channel, string arch, HttpClient? client = null)
    {
        var build = await CheckAsync(edition, channel, arch, client);
        store.SetChannel(edition, channel);
        return build;
    }

    private static string PackageHelper(string root)
    {
        var bundled = Path.Combine(AppContext.BaseDirectory, "df-package-updater.exe");
        var installed = Path.Combine(root, "versions", LauncherStore.DefaultBuild(root), "df-package-updater.exe");
        return File.Exists(bundled) ? bundled : installed;
    }

    public static async Task<string> ClearPackageCacheAsync(string root)
    {
        if (string.IsNullOrWhiteSpace(root) || !Directory.Exists(root))
            throw new InvalidOperationException("Select an installed game edition.");
        var helper = PackageHelper(root);
        if (!File.Exists(helper))
            throw new InvalidOperationException("Package updater missing. Update the launcher first.");
        var start = new ProcessStartInfo(helper)
        {
            UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true
        };
        foreach (var arg in new[] { "clear-cache", "--root", root })
            start.ArgumentList.Add(arg);
        using var process = Process.Start(start) ?? throw new InvalidOperationException("Unable to start package cleanup.");
        var output = process.StandardOutput.ReadToEndAsync();
        var error = process.StandardError.ReadToEndAsync();
        await process.WaitForExitAsync();
        if (process.ExitCode != 0)
            throw new InvalidOperationException("Package cleanup failed: " + await error);
        return (await output).Trim();
    }

    public static async Task InstallAsync(AvailableBuild build, string root, bool updating, IProgress<string> progress)
    {
        LauncherStore.EnsureGamesClosed();
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(25));
        var (expectedSize, digest) = await VerifyAssetAsync(Http, build, timeout.Token);
        if (updating)
        {
            var helper = PackageHelper(root);
            if (File.Exists(helper))
            {
                progress.Report("Checking content-addressed game packages…");
                var packageStart = new ProcessStartInfo(helper)
                {
                    UseShellExecute = false, CreateNoWindow = true,
                    RedirectStandardOutput = true, RedirectStandardError = true
                };
                foreach (var arg in new[] { "install", "--installer-url", build.Installer.AbsoluteUri, "--root", root, "--expected-id", build.Id })
                    packageStart.ArgumentList.Add(arg);
                using var packageProcess = Process.Start(packageStart) ?? throw new InvalidOperationException("Unable to start package updater.");
                packageProcess.OutputDataReceived += (_, e) => { if (e.Data is not null) progress.Report(e.Data); };
                packageProcess.BeginOutputReadLine();
                var error = packageProcess.StandardError.ReadToEndAsync();
                await packageProcess.WaitForExitAsync();
                var details = await error;
                if (packageProcess.ExitCode == 0) return;
                if (packageProcess.ExitCode != 3)
                    throw new InvalidOperationException("Incremental update failed: " + details);
                progress.Report("No compatible package index. Using complete installer…");
            }
        }
        var relative = build.Installer.AbsoluteUri[Prefix.Length..].Split('/');
        var directory = Path.Combine(Path.GetTempPath(), "df-install-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        var file = Path.Combine(directory, relative[1]);
        try
        {
            using var response = await Http.GetAsync(build.Installer, HttpCompletionOption.ResponseHeadersRead);
            response.EnsureSuccessStatusCode();
            await using (var input = await response.Content.ReadAsStreamAsync())
            await using (var output = File.Create(file))
            {
                var buffer = new byte[128 * 1024];
                long total = 0;
                for (int count; (count = await input.ReadAsync(buffer)) > 0;)
                {
                    total += count;
                    if (total > expectedSize) throw new InvalidDataException("Installer size mismatch.");
                    await output.WriteAsync(buffer.AsMemory(0, count));
                    progress.Report($"Downloading {total * 100 / Math.Max(1, expectedSize)}%");
                }
                if (total != expectedSize) throw new InvalidDataException("Incomplete installer download.");
            }
            await using (var input = File.OpenRead(file))
            {
                var actual = Convert.ToHexString(await SHA256.HashDataAsync(input));
                if (!string.Equals("sha256:" + actual, digest, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Installer checksum mismatch.");
            }
            LauncherStore.EnsureGamesClosed();
            progress.Report("Installing verified package…");
            var start = new ProcessStartInfo(file) { UseShellExecute = false };
            foreach (var arg in new[] { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-", "/DIR=" + root, "/MERGETASKS=!startuptray" })
                start.ArgumentList.Add(arg);
            if (updating) start.ArgumentList.Add("/UPDATE=1");
            using var process = Process.Start(start) ?? throw new InvalidOperationException("Unable to start installer.");
            await process.WaitForExitAsync();
            if (process.ExitCode != 0) throw new InvalidOperationException($"Installer returned {process.ExitCode}.");
        }
        finally { Directory.Delete(directory, true); }
    }
}
