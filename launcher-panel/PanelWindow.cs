using System.Diagnostics;
using System.Reflection;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI;
using Windows.Storage.Pickers;

namespace Dorfplatformer.LauncherPanel;

public sealed class PanelWindow : Window
{
    private readonly LauncherStore store = LauncherStore.ForUser();
    private readonly ComboBox editionBox = new() { Header = "Game edition", MinWidth = 250 };
    private readonly TextBox rootBox = new() { Header = "Installation folder", IsReadOnly = true };
    private readonly ComboBox buildBox = new() { Header = "Installed build", HorizontalAlignment = HorizontalAlignment.Stretch };
    private readonly ComboBox channelBox = new() { Header = "Update channel", MinWidth = 200 };
    private readonly Button saveChannel = new() { Content = "Validate and save channel" };
    private readonly TextBlock channelStatus = new() { TextWrapping = TextWrapping.Wrap, Text = "Channel not checked." };
    private readonly TextBlock launcherUpdateStatus = new() { TextWrapping = TextWrapping.Wrap };
    private readonly Button launcherUpdateButton = new() { Content = "Check launcher updates" };
    private bool checkingLauncherUpdate;
    private readonly TextBlock status = new() { TextWrapping = TextWrapping.Wrap };
    private readonly Button setDefault = new() { Content = "Set launcher default" };
    private readonly Button launch = new() { Content = "Launch selected build" };
    private readonly TextBlock savePath = new() { TextWrapping = TextWrapping.Wrap };
    private readonly Button removeBuild = new() { Content = "Uninstall selected version" };
    private readonly Button uninstallEdition = new() { Content = "Uninstall edition" };
    private readonly Button check = new() { Content = "Check for updates" };
    private readonly Button install = new() { Content = "Install / update" };
    private readonly Button cleanPackages = new() { Content = "Clean package cache" };
    private readonly ComboBox archBox = new() { Header = "Package architecture", MinWidth = 180 };
    private bool ready;
    private bool busy;
    private Edition CurrentEdition => editionBox.SelectedIndex == 1 ? Edition.Lite : Edition.Full;

    public PanelWindow()
    {
        Title = "Dorfplatformer Timetravel Launcher";
        // Unpackaged WinUI windows need an explicit icon for their AppWindow.
        var icon = Path.Combine(AppContext.BaseDirectory, "launcher.ico");
        if (File.Exists(icon)) AppWindow.SetIcon(icon);
        AppWindow.Resize(new Windows.Graphics.SizeInt32(780, 650));
        var page = new StackPanel { Padding = new Thickness(26), Spacing = 14 };
        page.Children.Add(new TextBlock { Text = "Dorfplatformer Timetravel Launcher", FontSize = 30 });
        var launcherBuild = typeof(PanelWindow).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion ?? "Unknown";
        page.Children.Add(new TextBlock { Text = $"Launcher build {launcherBuild} (UTC)", TextWrapping = TextWrapping.Wrap });
        launcherUpdateButton.Click += async (_, _) => await CheckLauncherUpdate(true);
        page.Children.Add(launcherUpdateButton);
        page.Children.Add(launcherUpdateStatus);
        page.Children.Add(new TextBlock { Text = "Manage Full and Lite independently. The original game launcher remains installed.", TextWrapping = TextWrapping.Wrap });
        editionBox.Items.Add("Full game");
        editionBox.Items.Add("Lite edition");
        editionBox.SelectedIndex = 0;
        page.Children.Add(editionBox);
        page.Children.Add(rootBox);
        var folders = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        var browse = new Button { Content = "Browse…" };
        browse.Click += async (_, _) =>
        {
            try
            {
                if (busy) return;
                var edition = CurrentEdition;
                var picker = new FolderPicker();
                picker.FileTypeFilter.Add("*");
                WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
                var folder = await picker.PickSingleFolderAsync();
                if (folder != null)
                {
                    store.RememberRoot(edition, folder.Path);
                    Refresh();
                }
            }
            catch (Exception ex) { status.Text = ex.Message; }
        };
        var refresh = new Button { Content = "Detect / refresh" };
        refresh.Click += (_, _) => { if (!busy) Refresh(); };
        folders.Children.Add(browse); folders.Children.Add(refresh);
        page.Children.Add(folders);
        page.Children.Add(buildBox);
        var versionActions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        setDefault.Click += (_, _) => Perform(() =>
        {
            LauncherStore.SetDefault(rootBox.Text, CurrentEdition, Selected().Id);
            status.Text = "Default build updated for " + CurrentEdition.Name + ".";
        });
        launch.Click += (_, _) => Perform(() =>
        {
            using var process = Process.Start(LauncherStore.LaunchInfo(rootBox.Text, CurrentEdition, Selected().Id));
            status.Text = "Started original launcher.";
        });
        versionActions.Children.Add(setDefault); versionActions.Children.Add(launch);
        page.Children.Add(versionActions);
        var removal = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        removeBuild.Click += async (_, _) =>
        {
            try
            {
                if (busy) return;
                var edition = CurrentEdition; var root = rootBox.Text; var id = Selected().Id;
                if (!await Confirm("Uninstall build " + id + "?", "Only this installed version will be removed. Save files are not deleted.")) return;
                LauncherStore.RemoveBuild(root, edition, id);
                Refresh();
            }
            catch (Exception ex) { status.Text = ex.Message; }
        };
        uninstallEdition.Click += async (_, _) =>
        {
            try
            {
                var edition = CurrentEdition; var root = rootBox.Text;
                if (busy) return;
                if (!await Confirm("Uninstall " + edition.Name + "?", "The game's own uninstaller will open. Existing save directories are left intact.")) return;
                using var process = Process.Start(LauncherStore.UninstallInfo(root, edition));
                if (process != null) await process.WaitForExitAsync();
                Refresh();
            }
            catch (Exception ex) { status.Text = ex.Message; }
        };
        removal.Children.Add(removeBuild); removal.Children.Add(uninstallEdition);
        page.Children.Add(removal);
        channelBox.ItemsSource = LauncherStore.Channels;
        page.Children.Add(channelBox);
        saveChannel.Click += async (_, _) => await RunPackageAction(false, true);
        page.Children.Add(saveChannel);
        page.Children.Add(channelStatus);
        archBox.ItemsSource = new[] { "x64", "x86" };
        archBox.SelectedItem = GamePackages.Architecture;
        page.Children.Add(archBox);
        var updates = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        check.Click += async (_, _) => await RunPackageAction(false);
        install.Click += async (_, _) => await RunPackageAction(true);
        updates.Children.Add(check); updates.Children.Add(install);
        page.Children.Add(updates);
        cleanPackages.Click += async (_, _) => await CleanPackagesAsync();
        page.Children.Add(cleanPackages);
        page.Children.Add(new TextBlock { Text = "Save directory", FontSize = 20 });
        page.Children.Add(savePath);
        var saveActions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        var chooseSave = new Button { Content = "Choose save folder" };
        chooseSave.Click += async (_, _) =>
        {
            try
            {
                if (busy) return;
                var edition = CurrentEdition;
                LauncherStore.EnsureGamesClosed();
                var picker = new FolderPicker();
                picker.FileTypeFilter.Add("*");
                WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
                var folder = await picker.PickSingleFolderAsync();
                if (folder == null) return;
                if (!await Confirm("Change save directory?", "A dedicated edition folder will be created inside your selection. Existing saves stay in their original location; no files are copied.")) return;
                store.SetSaveDirectory(edition, folder.Path);
                Refresh();
            }
            catch (Exception ex) { status.Text = ex.Message; }
        };
        var resetSave = new Button { Content = "Use default saves" };
        resetSave.Click += (_, _) => Perform(() => { LauncherStore.EnsureGamesClosed(); store.ResetSaveDirectory(CurrentEdition); Refresh(); });
        saveActions.Children.Add(chooseSave); saveActions.Children.Add(resetSave);
        page.Children.Add(saveActions);
        page.Children.Add(new TextBlock { Text = "Version selection changes the native launcher's default. Update channel settings are shared with the game's updater for the selected edition only.", TextWrapping = TextWrapping.Wrap });
        page.Children.Add(status);
        Content = new ScrollViewer { Content = page };
        editionBox.SelectionChanged += (_, _) => { if (ready) Refresh(); };
        channelBox.SelectionChanged += (_, _) => { if (ready && !busy) channelStatus.Text = "Channel not checked."; };
        archBox.SelectionChanged += (_, _) => { if (ready && !busy) channelStatus.Text = "Channel not checked."; };
        ready = true;
        Refresh();
        _ = CheckLauncherUpdate(false);
    }

    private async Task CheckLauncherUpdate(bool installRequested)
    {
        if (checkingLauncherUpdate || busy) return;
        checkingLauncherUpdate = true;
        bool ownsBusy = false, handedOff = false;
        launcherUpdateButton.IsEnabled = false;
        launcherUpdateStatus.Text = "Checking launcher…";
        try
        {
            var update = await LauncherUpdates.CheckAsync(LauncherUpdates.CurrentBuild, LauncherUpdates.ProcessArch);
            if (update is null)
            {
                launcherUpdateStatus.Text = "Launcher is up to date.";
                launcherUpdateButton.Content = "Check launcher updates";
                return;
            }
            launcherUpdateButton.Content = "Update launcher";
            launcherUpdateStatus.Text = $"Build {update.BuildId} available";
            if (!installRequested || busy) return;
            // Do not install while the game installation manager is doing work.
            busy = ownsBusy = true;
            check.IsEnabled = install.IsEnabled = saveChannel.IsEnabled = editionBox.IsEnabled = channelBox.IsEnabled = archBox.IsEnabled = false;
            setDefault.IsEnabled = launch.IsEnabled = removeBuild.IsEnabled = uninstallEdition.IsEnabled = false;
            if (!await Confirm("Update the launcher?", $"Install launcher build {update.BuildId} and reopen it? Game builds and save files remain unchanged.")) return;
            launcherUpdateStatus.Text = "Downloading launcher…";
            await LauncherUpdates.StartInstallerAsync(update, new Progress<int>(p => launcherUpdateStatus.Text = $"Downloading launcher: {p}%"));
            launcherUpdateStatus.Text = "Installing launcher update…";
            handedOff = true;
            Close();
        }
        catch (Exception ex) { handedOff = false; launcherUpdateStatus.Text = "Launcher update: " + ex.Message; }
        finally
        {
            checkingLauncherUpdate = false;
            if (!handedOff) launcherUpdateButton.IsEnabled = true;
            if (ownsBusy && !handedOff)
            {
                busy = false;
                check.IsEnabled = install.IsEnabled = saveChannel.IsEnabled = cleanPackages.IsEnabled = editionBox.IsEnabled = channelBox.IsEnabled = archBox.IsEnabled = true;
                var present = buildBox.ItemsSource is IReadOnlyList<InstalledBuild> list && list.Count > 0;
                setDefault.IsEnabled = launch.IsEnabled = uninstallEdition.IsEnabled = present;
                removeBuild.IsEnabled = present && ((IReadOnlyList<InstalledBuild>)buildBox.ItemsSource).Count > 1;
            }
        }
    }

    private async Task<bool> Confirm(string title, string message)
    {
        var dialog = new ContentDialog { XamlRoot = ((FrameworkElement)Content).XamlRoot, Title = title,
            Content = message, PrimaryButtonText = "Continue", CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Close };
        return await dialog.ShowAsync() == ContentDialogResult.Primary;
    }

    private async Task CleanPackagesAsync()
    {
        if (busy) return;
        busy = true;
        cleanPackages.IsEnabled = editionBox.IsEnabled = false;
        try
        {
            var root = store.Discover(CurrentEdition);
            if (string.IsNullOrWhiteSpace(root))
                throw new InvalidOperationException("Select an installed game edition.");
            if (!await Confirm("Clean package cache?",
                $"Delete cached packages from {Path.Combine(root, "packages")}?\nInstalled games and saves are kept. The next update will download all packages again.")) return;
            status.Text = "Cleaning cached packages…";
            status.Text = await GamePackages.ClearPackageCacheAsync(root);
        }
        catch (Exception ex) { status.Text = ex.Message; }
        finally
        {
            busy = false;
            cleanPackages.IsEnabled = editionBox.IsEnabled = true;
        }
    }

    private async Task RunPackageAction(bool apply, bool saveOnly = false)
    {
        if (busy) return;
        busy = true;
        try
        {
            var edition = CurrentEdition;
            var channel = channelBox.SelectedItem as string ?? "stable";
            var arch = archBox.SelectedItem as string ?? GamePackages.Architecture;
            check.IsEnabled = install.IsEnabled = saveChannel.IsEnabled = cleanPackages.IsEnabled = false;
            editionBox.IsEnabled = channelBox.IsEnabled = archBox.IsEnabled = false;
            setDefault.IsEnabled = launch.IsEnabled = removeBuild.IsEnabled = uninstallEdition.IsEnabled = false;
            channelStatus.Text = $"Checking {channel} for {edition.Name} ({arch})…";
            status.Text = "Checking official update manifest and release metadata…";
            var package = saveOnly
                ? await GamePackages.SaveValidatedChannelAsync(store, edition, channel, arch)
                : await GamePackages.CheckAsync(edition, channel, arch);
            channelStatus.Text = $"Available: {channel} · {edition.Name} · {arch} · build {package.Id}.";
            if (saveOnly)
            {
                status.Text = "Verified channel saved. Restart the game or tray app to reload it.";
                return;
            }
            var root = store.Discover(edition);
            var installed = root != "" && LauncherStore.Builds(root).Any(b => b.Id == package.Id);
            status.Text = installed ? $"Build {package.Id} is already installed." :
                $"{package.Version} · Build {package.Id} is available for {edition.Name}.";
            if (!apply || installed) return;
            var updating = root != "";
            if (!updating) root = store.DefaultInstallRoot(edition);
            if (!await Confirm(updating ? "Install another build?" : "Install game edition?",
                $"{package.Version} · {edition.Name} · {arch}\n{root}\nExisting builds and saves are retained.")) return;
            // Do not install into unrelated existing folders.
            if (!updating && Directory.Exists(root) && Directory.EnumerateFileSystemEntries(root).Any())
                throw new InvalidOperationException("The default installation folder is not empty. Browse to an existing installation or clear the conflict manually.");
            LauncherStore.EnsureGamesClosed();
            await GamePackages.InstallAsync(package, root, updating, new Progress<string>(message => status.Text = message));
            if (!LauncherStore.IsInstallation(root, edition) || !LauncherStore.Builds(root).Any(b => b.Id == package.Id))
                throw new InvalidOperationException("Installer completed but the expected build was not detected. Refresh the installation list.");
            store.RememberRoot(edition, root);
            store.SetChannel(edition, channel);
            LauncherStore.SetDefault(root, edition, package.Id);
            busy = false;
            Refresh();
            channelStatus.Text = $"Available and saved: {channel} · {edition.Name} · {arch}.";
            status.Text = $"Installed build {package.Id}.";
        }
        catch (ChannelUnavailableException ex) { channelStatus.Text = "Unavailable: " + ex.Message; status.Text = "Channel preference unchanged."; }
        catch (InvalidDataException ex) { channelStatus.Text = "Invalid or unverifiable package: " + ex.Message; status.Text = ex.Message; }
        catch (HttpRequestException ex) { channelStatus.Text = "Unable to verify (network/server error). Retry when connected."; status.Text = ex.Message; }
        catch (TimeoutException ex) { channelStatus.Text = "Unable to verify (timeout). Retry."; status.Text = ex.Message; }
        catch (Exception ex) { status.Text = ex.Message; }
        finally
        {
            busy = false;
            check.IsEnabled = install.IsEnabled = saveChannel.IsEnabled = editionBox.IsEnabled = channelBox.IsEnabled = archBox.IsEnabled = true;
            var present = buildBox.ItemsSource is IReadOnlyList<InstalledBuild> list && list.Count > 0;
            setDefault.IsEnabled = launch.IsEnabled = uninstallEdition.IsEnabled = present;
            removeBuild.IsEnabled = present && ((IReadOnlyList<InstalledBuild>)buildBox.ItemsSource).Count > 1;
        }
    }

    private InstalledBuild Selected() => buildBox.SelectedItem as InstalledBuild
        ?? throw new InvalidOperationException("Select an installed build first.");

    private void Perform(Action action)
    {
        if (busy) return;
        try { action(); }
        catch (Exception ex) { status.Text = ex.Message; }
    }

    private void Refresh()
    {
        rootBox.Text = "";
        buildBox.ItemsSource = null;
        setDefault.IsEnabled = launch.IsEnabled = removeBuild.IsEnabled = uninstallEdition.IsEnabled = false;
        Perform(() =>
        {
            var edition = CurrentEdition;
            var root = store.Discover(edition);
            rootBox.Text = root;
            channelBox.SelectedItem = store.Channel(edition, root);
            channelStatus.Text = $"Saved channel: {store.Channel(edition, root)} (not checked).";
            var customSave = store.SaveDirectory(edition);
            savePath.Text = customSave == "" ? "Default per-edition save folder" : customSave;
            if (root == "")
            {
                status.Text = "Installation not detected. Browse to the game's installation folder, or install the game first.";
                return;
            }
            var builds = LauncherStore.Builds(root);
            buildBox.ItemsSource = builds;
            buildBox.SelectedItem = builds.FirstOrDefault(b => b.Id == LauncherStore.DefaultBuild(root));
            setDefault.IsEnabled = launch.IsEnabled = uninstallEdition.IsEnabled = builds.Count > 0;
            removeBuild.IsEnabled = builds.Count > 1;
            status.Text = $"{builds.Count} installed build(s) detected.";
        });
    }
}
