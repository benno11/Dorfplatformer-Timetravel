using System.Diagnostics;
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
    private readonly TextBlock status = new() { TextWrapping = TextWrapping.Wrap };
    private readonly Button setDefault = new() { Content = "Set launcher default" };
    private readonly Button launch = new() { Content = "Launch selected build" };
    private bool ready;
    private Edition CurrentEdition => editionBox.SelectedIndex == 1 ? Edition.Lite : Edition.Full;

    public PanelWindow()
    {
        Title = "Dorfplatformer · Launcher Configuration";
        AppWindow.Resize(new Windows.Graphics.SizeInt32(780, 650));
        var page = new StackPanel { Padding = new Thickness(26), Spacing = 14 };
        page.Children.Add(new TextBlock { Text = "Launcher configuration", FontSize = 30 });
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
        refresh.Click += (_, _) => Refresh();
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
        channelBox.ItemsSource = LauncherStore.Channels;
        page.Children.Add(channelBox);
        var saveChannel = new Button { Content = "Save update channel" };
        saveChannel.Click += (_, _) => Perform(() =>
        {
            store.SetChannel(CurrentEdition, channelBox.SelectedItem as string ?? "");
            status.Text = "Update preference saved. Restart the game or tray app to reload it.";
        });
        page.Children.Add(saveChannel);
        page.Children.Add(new TextBlock { Text = "Version selection changes the native launcher's default. Update channel settings are shared with the game's updater for the selected edition only.", TextWrapping = TextWrapping.Wrap });
        page.Children.Add(status);
        Content = new ScrollViewer { Content = page };
        editionBox.SelectionChanged += (_, _) => { if (ready) Refresh(); };
        ready = true;
        Refresh();
    }

    private InstalledBuild Selected() => buildBox.SelectedItem as InstalledBuild
        ?? throw new InvalidOperationException("Select an installed build first.");

    private void Perform(Action action)
    {
        try { action(); }
        catch (Exception ex) { status.Text = ex.Message; }
    }

    private void Refresh()
    {
        rootBox.Text = "";
        buildBox.ItemsSource = null;
        setDefault.IsEnabled = launch.IsEnabled = false;
        Perform(() =>
        {
            var edition = CurrentEdition;
            var root = store.Discover(edition);
            rootBox.Text = root;
            channelBox.SelectedItem = store.Channel(edition, root);
            if (root == "")
            {
                status.Text = "Installation not detected. Browse to the game's installation folder, or install the game first.";
                return;
            }
            var builds = LauncherStore.Builds(root);
            buildBox.ItemsSource = builds;
            buildBox.SelectedItem = builds.FirstOrDefault(b => b.Id == LauncherStore.DefaultBuild(root));
            setDefault.IsEnabled = launch.IsEnabled = builds.Count > 0;
            status.Text = $"{builds.Count} installed build(s) detected.";
        });
    }
}
