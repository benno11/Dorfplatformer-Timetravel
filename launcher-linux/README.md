# Dorfplatformer Timetravel Launcher — Linux

Extract `df-launcher-linux-x64.tar.gz` and open the extracted `DorfplatformerLauncher` folder. Run:

```sh
./install.sh
```

Open **Dorfplatformer Timetravel Launcher** from the desktop application menu (Games). No administrator access, Python or Tkinter installation is required. The installer copies the self-contained launcher, its icon, its Python/Tk runtime and both editions' game packages to `$XDG_DATA_HOME/Benno111/DFLauncherApplication` (defaults to `~/.local/share/Benno111/DFLauncherApplication`). The original extracted folder can then be removed. Re-running the installer replaces the launcher, not your existing game versions or saves. The archive can also be used portably by running `./df-launcher`.

Select Full or Lite and choose **Install bundled build (offline)**. Both sets of content-addressed game packages are already in the adjacent `packages/full` and `packages/lite` folders; each package and every reconstructed file is checked before the installed version is switched. A corrupt or incomplete bundle fails without downloading replacements. The launcher retains normal online channel validation and incremental updates through **Install / update**. The offline action does not change your selected online update channel or downgrade a newer installed build.

Game installations default to `$XDG_DATA_HOME/Benno111/DFLauncherGames`, separate from saves and launcher settings. The verified game package cache is under each game's installation folder. **Clean package cache** deletes that cache, not the bundled offline installation media.

To uninstall the launcher, run `~/.local/share/Benno111/DFLauncherApplication/uninstall.sh` (use your XDG data directory if customized). The launcher and application-menu entry are removed; installed game versions, settings and saves are kept.

Linux x86-64, glibc 2.31 or newer. The game uses its normal system graphics, audio and display drivers. The Tk launcher requires X11 or XWayland; the game itself retains native Wayland and X11 support. No Wine is required.
