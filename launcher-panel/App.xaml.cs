using Microsoft.UI.Xaml;
namespace Dorfplatformer.LauncherPanel;
public partial class App : Application
{
    private Window? window;
    // Keep this named object alive until the process exits, so the updater
    // can wait for file locks to clear without stopping either game.
    private readonly System.Threading.Mutex running = new(false, LauncherUpdates.RunningMutexName);
    public App() => InitializeComponent();
    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        window = new PanelWindow();
        window.Activate();
        LauncherUpdates.CleanOldDownloads();
    }
}
