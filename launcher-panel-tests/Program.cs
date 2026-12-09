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
    Console.WriteLine("Launcher panel storage checks passed.");
}
finally { Directory.Delete(temp, true); }
