using Microsoft.UI.Xaml;
namespace Dorfplatformer.LauncherPanel;
public partial class App : Application
{
    private Window? window;
    public App() => InitializeComponent();
    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        window = new PanelWindow();
        window.Activate();
    }
}
