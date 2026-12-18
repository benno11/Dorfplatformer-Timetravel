# Dorfplatformer Timetravel Launcher — Linux

Extract the archive, then run `python3 launcher.py` from its folder (or make the script executable). Requires Python 3.10+ and Tkinter (on Debian/Ubuntu: `sudo apt install python3 python3-tk`). Linux game builds currently support x64. No Wine is required.

The launcher follows the Windows panel's controls: Full/Lite, install directory, version selection/default, launch, uninstall, update channel, verify/install updates, and save-directory selection. It shares the game's Linux SDL preference directory for update channel and save-directory settings. Installations are under `$XDG_DATA_HOME/Benno111/DFLauncherGames` by default, separate from saves. A missing package index falls back to the complete verified ZIP. An invalid or corrupted package aborts without switching the default version. Linux launcher updates themselves are distributed as new launcher archives.

The launcher stores verified archives under `<installation folder>/packages/`. Use **Clean package cache** to remove cached archives without touching installed builds or saves. The next update will download the full package payload.
