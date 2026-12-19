using Dorfplatformer.LauncherPanel;

static void Check(bool success, string reason) { if (!success) throw new Exception(reason); }
var temp = Path.Combine(Path.GetTempPath(), "df-panel-tests-" + Guid.NewGuid().ToString("N"));
try
{
    var store = new LauncherStore(Path.Combine(temp, "roaming"), Path.Combine(temp, "local"));
    var full = Path.Combine(temp, "full");
    var lite = Path.Combine(temp, "lite");
    void Build(string root, string edition, string id)
    {
        var version = Path.Combine(root, "versions", id);
        Directory.CreateDirectory(Path.Combine(version, "assets"));
        File.WriteAllText(Path.Combine(root, "df-launcher.exe"), "");
        File.WriteAllText(Path.Combine(version, "platformer.exe"), "");
        File.WriteAllText(Path.Combine(version, "assets", "config.json"),
            System.Text.Json.JsonSerializer.Serialize(new { version = "3.0.0 RC2", update_edition = edition, update_channel = "prerelease" }));
    }
    Build(full, "full", "499"); Build(full, "full", "1000");
    Build(lite, "lite", "499");
    Check(LauncherStore.DefaultBuild(full) == "1000", "Numeric sorting");
    LauncherStore.SetDefault(full, Edition.Full, "499");
    Check(LauncherStore.DefaultBuild(full) == "499", "Saved launcher default");
    Check(LauncherStore.IsInstallation(full, Edition.Full) && !LauncherStore.IsInstallation(full, Edition.Lite), "Edition validation");
    Check(store.Channel(Edition.Full, full) == "prerelease", "Config channel fallback");
    store.SetChannel(Edition.Full, "nightly"); store.SetChannel(Edition.Lite, "stable");
    Check(store.Channel(Edition.Full) == "nightly" && store.Channel(Edition.Lite) == "stable", "Separate preferences");
    var launch = LauncherStore.LaunchInfo(lite, Edition.Lite, "499");
    Check(launch.FileName == Path.Combine(lite, "df-launcher.exe") &&
          launch.ArgumentList.SequenceEqual(new[] { "--version-id", "499" }), "Use original launcher");
    foreach (var bad in new[] { "../499", "404", "499/.." })
    {
        try { LauncherStore.SetDefault(full, Edition.Full, bad); throw new Exception("Invalid build accepted"); }
        catch (InvalidOperationException) { }
    }
    try { store.SetChannel(Edition.Full, "unknown"); throw new Exception("Invalid channel accepted"); }
    catch (ArgumentException) { }
    Check(store.Channel(Edition.Full) == "nightly" && LauncherStore.DefaultBuild(full) == "499", "Invalid writes preserve previous values");
    var parent = Path.Combine(temp, "custom-saves");
    var fullSave = store.SetSaveDirectory(Edition.Full, parent);
    var liteSave = store.SetSaveDirectory(Edition.Lite, parent);
    Check(fullSave != liteSave && store.SaveDirectory(Edition.Full) == fullSave, "Separate custom save directories");
    File.WriteAllText(Path.Combine(fullSave, "save.dat"), "keep");
    store.ResetSaveDirectory(Edition.Full);
    Check(store.SaveDirectory(Edition.Full) == "" && File.Exists(Path.Combine(fullSave, "save.dat")), "Reset preserves saves");
    LauncherStore.RemoveBuild(full, Edition.Full, "499");
    Check(LauncherStore.DefaultBuild(full) == "1000" && !Directory.Exists(Path.Combine(full, "versions", "499")), "Uninstall switches default and deletes only selected build");
    Check(Directory.Exists(Path.Combine(lite, "versions", "499")) && File.Exists(Path.Combine(fullSave, "save.dat")), "Other edition and saves preserved");
    try { LauncherStore.RemoveBuild(full, Edition.Full, "1000"); throw new Exception("Last version removed"); }
    catch (InvalidOperationException) { }
    var json = System.Text.Json.JsonSerializer.Serialize(new { version = "3.0.0 RC2", version_id = 499,
        edition = "lite", installer_urls = new { windows = new { x64 = "https://github.com/benno11/Dorfplatformer-Timetravel/releases/download/draft-main-499/platformer-x64-windows-lite-installer.exe" } } });
    using var manifest = System.Text.Json.JsonDocument.Parse(json);
    Check(GamePackages.ParseManifest(manifest.RootElement, Edition.Lite, "x64").Id == "499", "Lite package selection");
    try { GamePackages.ParseManifest(manifest.RootElement, Edition.Full, "x64"); throw new Exception("Cross-edition installer accepted"); }
    catch (InvalidDataException) { }
    var wrongUrl = json.Replace("draft-main-499", "..");
    using var invalidManifest = System.Text.Json.JsonDocument.Parse(wrongUrl);
    try { GamePackages.ParseManifest(invalidManifest.RootElement, Edition.Lite, "x64"); throw new Exception("Path traversal accepted"); }
    catch (InvalidDataException) { }
    var goodUrl = "https://github.com/benno11/Dorfplatformer-Timetravel/releases/download/draft-main-499/platformer-x64-windows-lite-installer.exe";
    string Release(bool draft = false, bool missing = false, string? digest = null) =>
        System.Text.Json.JsonSerializer.Serialize(new { draft, assets = missing ? Array.Empty<object>() :
            new object[] { new { name = "platformer-x64-windows-lite-installer.exe", digest = digest ?? ("sha256:" + new string('a',64)), size = 123L, browser_download_url = goodUrl } } });
    using var good = new HttpClient(new ChannelFixture(json, Release()));
    var verified = await GamePackages.SaveValidatedChannelAsync(store, Edition.Lite, "nightly", "x64", good);
    Check(verified.Id == "499" && store.Channel(Edition.Lite) == "nightly", "Verified channel saved");
    foreach (var scenario in new[] {
        new ChannelFixture(json, Release(), System.Net.HttpStatusCode.NotFound),
        new ChannelFixture(json, Release(draft:true)),
        new ChannelFixture(json, Release(missing:true)),
        new ChannelFixture(json, Release(digest:"bad")),
        new ChannelFixture(json.Replace("\"edition\":\"lite\"","\"edition\":\"full\""), Release()),
        new ChannelFixture(json, Release(), System.Net.HttpStatusCode.ServiceUnavailable)
    })
    {
        using var client = new HttpClient(scenario);
        bool failed = false;
        try { await GamePackages.SaveValidatedChannelAsync(store, Edition.Lite, "prerelease", "x64", client); }
        catch (Exception ex) when (ex is ChannelUnavailableException or InvalidDataException or HttpRequestException) { failed = true; }
        Check(failed && store.Channel(Edition.Lite) == "nightly", "Unavailable channel must preserve saved preference");
    }
    using var wrongTarget = System.Text.Json.JsonDocument.Parse(json.Replace("\"edition\":\"lite\"","\"edition\":\"lite\",\"target\":\"windows-x86\""));
    try { GamePackages.ParseManifest(wrongTarget.RootElement, Edition.Lite, "x64"); throw new Exception("Wrong target accepted"); }
    catch (InvalidDataException) { }
    // Independent launcher feed: timestamps, same-architecture packages,
    // monotonic comparisons, GitHub metadata and byte verification.
    var payload = System.Text.Encoding.UTF8.GetBytes("test installer bytes");
    var launcherDigest = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(payload)).ToLowerInvariant();
    const string newer = "202612170905", older = "202612170904";
    var asset = $"df-launcher-panel-x86-{newer}-setup.exe";
    var launcherJson = System.Text.Json.JsonSerializer.Serialize(new { schema_version = 1, build_id = newer,
        packages = new { x86 = new { asset, size = payload.LongLength, sha256 = launcherDigest } } });
    using var launcherManifest = System.Text.Json.JsonDocument.Parse(launcherJson);
    var launcherUpdate = LauncherUpdates.ParseManifest(launcherManifest.RootElement, older, "x86");
    Check(launcherUpdate is not null && launcherUpdate.BuildId == newer, "Newer launcher update");
    Check(LauncherUpdates.ParseManifest(launcherManifest.RootElement, newer, "x86") is null, "No same-build reinstall");
    Check(LauncherUpdates.ParseManifest(launcherManifest.RootElement, "202612170906", "x86") is null, "No downgrade");
    Check(!LauncherUpdates.ValidBuildId("202612322359") && !LauncherUpdates.ValidBuildId("499") &&
          LauncherUpdates.ValidBuildId("202802290905"), "Calendar build ID validation");
    using var wrongAsset = System.Text.Json.JsonDocument.Parse(launcherJson.Replace("panel-x86-", "panel-x64-"));
    try { LauncherUpdates.ParseManifest(wrongAsset.RootElement, older, "x86"); throw new Exception("Wrong architecture accepted"); }
    catch (InvalidDataException) { }
    var releaseJson = System.Text.Json.JsonSerializer.Serialize(new { draft = false, tag_name = "launcher-updates", assets = new[] {
        new { name = asset, size = payload.LongLength, digest = "sha256:" + launcherDigest,
              browser_download_url = launcherUpdate!.Installer.AbsoluteUri } } });
    using var launcherRelease = System.Text.Json.JsonDocument.Parse(releaseJson);
    LauncherUpdates.ValidateRelease(launcherRelease.RootElement, launcherUpdate!);
    using var badRelease = System.Text.Json.JsonDocument.Parse(releaseJson.Replace(launcherDigest, new string('a',64)));
    try { LauncherUpdates.ValidateRelease(badRelease.RootElement, launcherUpdate!); throw new Exception("Bad launcher checksum metadata accepted"); }
    catch (InvalidDataException) { }
    using var installerClient = new HttpClient(new InstallerFixture(payload));
    var stagedInstaller = Path.Combine(temp, "verified-setup.exe");
    await LauncherUpdates.DownloadVerifiedAsync(launcherUpdate!, stagedInstaller, client: installerClient);
    Check(File.ReadAllBytes(stagedInstaller).SequenceEqual(payload), "Correct launcher installer verified");
    using var corruptClient = new HttpClient(new InstallerFixture(new byte[payload.Length]));
    try { await LauncherUpdates.DownloadVerifiedAsync(launcherUpdate!, Path.Combine(temp, "corrupt.exe"), client: corruptClient); throw new Exception("Corrupt launcher installer accepted"); }
    catch (InvalidDataException) { }
    using var rolloutDocument = System.Text.Json.JsonDocument.Parse("""
    {"version":"3.0.0","version_id":500,"channels":{"stable":{"rollout":{
      "schema":1,"percentage":5,"source_release":"draft-main-570","candidates":{"full":{
      "version":"3.0.1","version_id":1797701292,"channel":"stable","edition":"full","source_release":"draft-main-570",
      "installer_urls":{"windows":{"x64":"https://github.com/benno11/Dorfplatformer-Timetravel/releases/download/draft-main-570/platformer-x64-windows-installer.exe"}}
    }}}}}}
    """);
    var rolloutRoot=rolloutDocument.RootElement;
    Check(GamePackages.StagedCandidate(rolloutRoot, Edition.Full, "x64", 0)?.Id == "1797701292", "First rollout cohort");
    Check(GamePackages.StagedCandidate(rolloutRoot, Edition.Full, "x64", 499)?.Id == "1797701292", "Last 5% cohort");
    Check(GamePackages.StagedCandidate(rolloutRoot, Edition.Full, "x64", 500) == null, "Excluded rollout cohort");
    Check(GamePackages.StagedCandidate(rolloutRoot, Edition.Lite, "x64", 0) == null, "Missing candidate edition");
    Check(GamePackages.StagedCandidate(rolloutRoot, Edition.Full, "x86", 0) == null, "Missing candidate architecture");
    Console.WriteLine("Launcher panel storage, channel validation and self-update checks passed.");
}
finally { Directory.Delete(temp, true); }

sealed class ChannelFixture(string manifest, string release, System.Net.HttpStatusCode status = System.Net.HttpStatusCode.OK) : HttpMessageHandler
{
    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
    {
        var isRelease = request.RequestUri!.Host == "api.github.com";
        return Task.FromResult(new HttpResponseMessage(isRelease ? System.Net.HttpStatusCode.OK : status)
        {
            Content = new StringContent(isRelease ? release : manifest)
        });
    }
}

sealed class InstallerFixture(byte[] payload) : HttpMessageHandler
{
    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken) =>
        Task.FromResult(new HttpResponseMessage(System.Net.HttpStatusCode.OK) { Content = new ByteArrayContent(payload) });
}
