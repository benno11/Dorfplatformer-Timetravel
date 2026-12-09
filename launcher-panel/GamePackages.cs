using System.Diagnostics;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Dorfplatformer.LauncherPanel;

public sealed record AvailableBuild(string Version, string Id, Uri Installer);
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
        if (!TryPath(manifest, out var url, "installer_urls", "windows", arch))
            throw new InvalidDataException("No installer is available for this edition and architecture.");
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
    public static async Task<AvailableBuild> CheckAsync(Edition edition, string channel, string arch)
    {
        if (!LauncherStore.Channels.Contains(channel) || arch is not ("x86" or "x64"))
            throw new ArgumentException("Invalid update selection.");
        string source = ManifestUri(channel, edition, arch);
        if (channel == "stable")
        {
            using var index = JsonDocument.Parse(await Http.GetStringAsync("https://benno111.github.io/Dorfplatformer-API/update-manifest.json"));
            if (TryPath(index.RootElement, out var pin, "channels", "stable", "manifest_urls", edition.Key, "windows", arch))
            {
                if (!string.Equals(pin.GetString(), source, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Unexpected stable manifest URL.");
            }
            else
            {
                if (edition == Edition.Lite)
                    throw new InvalidOperationException("Stable Lite is not published yet. Select pre-release or nightly.");
                return ParseManifest(index.RootElement, edition, arch);
            }
        }
        using var doc = JsonDocument.Parse(await Http.GetStringAsync(source));
        return ParseManifest(doc.RootElement, edition, arch);
    }
    public static async Task InstallAsync(AvailableBuild build, string root, bool updating, IProgress<string> progress)
    {
        LauncherStore.EnsureGamesClosed();
        var relative = build.Installer.AbsoluteUri[Prefix.Length..].Split('/');
        if (relative.Length != 2) throw new InvalidDataException("Invalid package URL.");
        using var metadata = JsonDocument.Parse(await Http.GetStringAsync(
            $"https://api.github.com/repos/{Repo}/releases/tags/{Uri.EscapeDataString(relative[0])}"));
        var release = metadata.RootElement;
        if (release.GetProperty("draft").GetBoolean()) throw new InvalidDataException("Release is not published.");
        var asset = release.GetProperty("assets").EnumerateArray().FirstOrDefault(a => a.GetProperty("name").GetString() == relative[1]);
        if (asset.ValueKind == JsonValueKind.Undefined ||
            !asset.TryGetProperty("digest", out var digestValue) ||
            digestValue.ValueKind != JsonValueKind.String ||
            digestValue.GetString() is not string digest || !Regex.IsMatch(digest, "^sha256:[a-fA-F0-9]{64}$"))
            throw new InvalidDataException("No verified release asset checksum is available.");
        var expectedSize = asset.GetProperty("size").GetInt64();
        if (expectedSize <= 0 || !string.Equals(asset.GetProperty("browser_download_url").GetString(), build.Installer.AbsoluteUri, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Release metadata does not match the selected package.");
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
