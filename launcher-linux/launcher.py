#!/usr/bin/env python3
"""Dorfplatformer Timetravel desktop launcher for Linux."""
import json
import os
from pathlib import Path
import queue
import re
import secrets
import shutil
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import df_packages as packages
import desktop_install

DATA_HOME = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
DATA = DATA_HOME / "Benno111"
APP_DIR = Path(sys.executable if getattr(sys, "frozen", False) else __file__).resolve().parent
BUNDLES = APP_DIR / "packages"
PANEL = DATA / "DFLauncherPanelLinux"
CHANNELS = ("stable", "prerelease", "nightly")
EDITIONS = {"Full game": "full", "Lite edition": "lite"}
BUILD_ID = ((APP_DIR / "launcher-build.txt").read_text().strip()
            if (APP_DIR / "launcher-build.txt").is_file() else "development")


def verify_bundles():
    indexes = [packages.bundled_index(BUNDLES / edition, edition, verify=True)
               for edition in EDITIONS.values()]
    if len({(i["version"], str(i["version_id"])) for i in indexes}) != 1:
        raise ValueError("Full and Lite bundles must come from the same game build.")
    return indexes[0]


def storage(edition):
    return "DorfplatformerTimetravel" + ("Lite" if edition == "lite" else "")


def prefs(edition):
    return DATA / storage(edition)


def read(path, default=""):
    try:
        return path.read_text().strip() or default
    except OSError:
        return default


def save(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    packages.atomic_text(path, text + "\n")


def rollout_bucket(edition):
    path = prefs(edition) / "update-rollout-bucket.txt"
    try:
        try:
            bucket = int(path.read_text().strip())
            if 0 <= bucket < 10000:
                return bucket
        except (OSError, ValueError):
            pass
        bucket = secrets.randbelow(10000)
        save(path, str(bucket))
        return bucket
    except OSError:
        return 10000


def staged_candidate(stable, edition, bucket):
    try:
        rollout = stable["channels"]["stable"]["rollout"]
        percent = rollout["percentage"]
        if rollout["schema"] != 1 or type(percent) is not int or not 0 < percent < 100 or not 0 <= bucket < percent * 100:
            return None
        candidate = rollout["candidates"][edition]
        if (candidate["channel"] != "stable" or candidate["edition"] != edition or
            candidate["source_release"] != rollout["source_release"] or
            int(candidate["version_id"]) <= int(stable["version_id"]) or
            not candidate["installer_urls"]["linux"]["x64"]):
            return None
        return candidate
    except (KeyError, TypeError, ValueError, AttributeError):
        return None


def check(channel, edition):
    if channel not in CHANNELS:
        raise ValueError("Invalid channel")
    source = packages.PREFIX + f"{channel}-linux-x64-{edition}/update-manifest.json"
    if channel == "stable":
        stable = packages.read_json("https://benno111.github.io/Dorfplatformer-API/update-manifest.json")
        pin = stable.get("channels", {}).get("stable", {}).get("manifest_urls", {}).get(edition, {}).get("linux", {}).get("x64")
        rollout = stable.get("channels", {}).get("stable", {}).get("rollout")
        candidate = staged_candidate(stable, edition, rollout_bucket(edition)) if rollout else None
        if candidate is not None:
            manifest = candidate
        elif pin:
            if pin != source:
                raise ValueError("Unexpected stable manifest URL")
            manifest = packages.read_json(source)
        elif edition == "lite":
            raise ValueError("Stable Lite is not published yet. Select pre-release or nightly.")
        else:
            manifest = stable
    else:
        manifest = packages.read_json(source)
    if manifest.get("edition", edition) != edition or manifest.get("target", "linux-x64") != "linux-x64":
        raise ValueError("Manifest edition or architecture mismatch")
    url = manifest.get("installer_urls", {}).get("linux", {}).get("x64", "")
    filename = "platformer-x64-linux" + ("-lite" if edition == "lite" else "") + ".zip"
    tag = r"(?:draft-main-\d+|build-\d+-\d+-linux-x64-" + edition + ")"
    if not re.fullmatch(re.escape(packages.PREFIX) + tag + "/" + re.escape(filename), url):
        raise ValueError("No compatible official Linux archive on this channel")
    build_id = str(manifest["version_id"])
    if not packages.BUILD.fullmatch(build_id):
        raise ValueError("Invalid build ID")
    packages.verify_release_asset(url)
    return str(manifest["version"]), build_id, url


def installed(root, edition):
    result = []
    versions = root / "versions"
    if not versions.is_dir() or versions.is_symlink():
        return result
    for path in versions.iterdir():
        if not path.is_dir() or path.is_symlink() or not packages.BUILD.fullmatch(path.name):
            continue
        try:
            config = json.loads((path / "assets/config.json").read_text())
            if ((path / "platformer").is_file() and str(config["version_id"]) == path.name and
                config.get("update_edition", edition) == edition):
                result.append((path.name, str(config["version"])))
        except (OSError, KeyError, ValueError):
            continue
    return sorted(result, key=lambda item: int(item[0]), reverse=True)


def game_running(root):
    root = root.resolve()
    for process in Path("/proc").iterdir():
        if not process.name.isdecimal():
            continue
        try:
            binary = (process / "exe").resolve(strict=True)
            if binary.name == "platformer" and root in binary.parents:
                return True
        except (OSError, RuntimeError):
            pass
    return False


class Launcher(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Dorfplatformer Timetravel Launcher")
        self.geometry("780x850")
        self.minsize(630, 640)
        self.edition = tk.StringVar(value="Full game")
        self.root_dir = tk.StringVar()
        self.build = tk.StringVar()
        self.channel = tk.StringVar(value="stable")
        self.channel_status = tk.StringVar(value="Channel not checked.")
        self.status = tk.StringVar()
        self.bundle_status = tk.StringVar()
        self.save_path = tk.StringVar()
        self.busy = False
        self.events = queue.Queue()
        self.controls = []
        style = ttk.Style(self)
        if "clam" in style.theme_names():
            style.theme_use("clam")
        style.configure("TButton", padding=(11, 6))
        canvas = tk.Canvas(self, highlightthickness=0, borderwidth=0)
        scrollbar = ttk.Scrollbar(self, orient="vertical", command=canvas.yview)
        canvas.configure(yscrollcommand=scrollbar.set)
        scrollbar.pack(side="right", fill="y")
        canvas.pack(side="left", fill="both", expand=True)
        page = ttk.Frame(canvas, padding=26)
        window = canvas.create_window((0, 0), window=page, anchor="nw")
        page.bind("<Configure>", lambda _: canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.bind("<Configure>", lambda e: canvas.itemconfigure(window, width=e.width))
        self.page = page
        ttk.Label(page, text="Dorfplatformer Timetravel Launcher", font=("TkDefaultFont", 23)).pack(anchor="w")
        ttk.Label(page, text=f"Launcher build {BUILD_ID} (UTC)").pack(anchor="w", pady=(3, 10))
        ttk.Label(page, text="Manage Full and Lite independently.", wraplength=670).pack(anchor="w", pady=(0, 12))
        self.combo("Game edition", self.edition, tuple(EDITIONS), self.refresh_edition)
        ttk.Label(page, text="Installation folder").pack(anchor="w")
        entry = ttk.Entry(page, textvariable=self.root_dir, state="readonly")
        entry.pack(fill="x", pady=(4, 6))
        self.buttons(("Browse…", self.browse), ("Detect / refresh", self.refresh))
        self.build_combo = self.combo("Installed build", self.build, ())
        self.buttons(("Set launcher default", self.set_default), ("Launch selected build", self.launch))
        self.buttons(("Uninstall selected version", lambda: self.remove(False)), ("Uninstall edition", lambda: self.remove(True)))
        self.combo("Update channel", self.channel, CHANNELS, lambda: self.channel_status.set("Channel not checked."))
        self.buttons(("Validate and save channel", lambda: self.update("save")),)
        ttk.Label(page, textvariable=self.channel_status, wraplength=650).pack(anchor="w", pady=(2, 8))
        ttk.Label(page, text="Package architecture").pack(anchor="w")
        ttk.Label(page, text="x64 (Linux)").pack(anchor="w", pady=(4, 8))
        self.buttons(("Check for updates", lambda: self.update("check")), ("Install / update", lambda: self.update("install")))
        if BUNDLES.is_dir():
            ttk.Label(page, textvariable=self.bundle_status, wraplength=650).pack(anchor="w", pady=(2, 4))
            self.buttons(("Install bundled build (offline)", lambda: self.update("bundled")),)
        self.buttons(("Clean package cache", self.clean_packages),)
        ttk.Separator(page).pack(fill="x", pady=12)
        ttk.Label(page, text="Save directory", font=("TkDefaultFont", 15)).pack(anchor="w")
        ttk.Label(page, textvariable=self.save_path, wraplength=650).pack(anchor="w", pady=6)
        self.buttons(("Choose save folder", self.choose_save), ("Use default saves", self.reset_save))
        ttk.Label(page, textvariable=self.status, wraplength=650).pack(anchor="w", pady=12)
        self.refresh_edition()
        self.after(100, self.poll)

    def combo(self, title, var, values, callback=None):
        ttk.Label(self.page, text=title).pack(anchor="w", pady=(5, 0))
        box = ttk.Combobox(self.page, textvariable=var, values=values, state="readonly")
        box.pack(fill="x", pady=(4, 7))
        self.controls.append((box, "readonly"))
        if callback:
            box.bind("<<ComboboxSelected>>", lambda _: callback())
        return box

    def buttons(self, *buttons):
        row = ttk.Frame(self.page)
        row.pack(fill="x", pady=(0, 7))
        for label, fn in buttons:
            button = ttk.Button(row, text=label, command=lambda f=fn: self.guard(f))
            button.pack(side="left", padx=(0, 8))
            self.controls.append((button, "normal"))

    def guard(self, fn):
        if self.busy:
            return
        try:
            fn()
        except Exception as error:
            self.status.set(str(error))

    def selection(self):
        return EDITIONS[self.edition.get()], Path(self.root_dir.get()).resolve()

    def refresh_edition(self):
        edition = EDITIONS[self.edition.get()]
        default = DATA / "DFLauncherGames" / edition
        self.root_dir.set(read(PANEL / f"{edition}-root.txt", str(default)))
        saved = read(prefs(edition) / "update-channel.txt", "stable")
        self.channel.set(saved if saved in CHANNELS else "stable")
        self.channel_status.set("Channel not checked.")
        if BUNDLES.is_dir():
            try:
                index = packages.bundled_index(BUNDLES / edition, edition)
                self.bundle_status.set(f"Bundled: {index['version']} (build {index['version_id']})")
            except Exception:
                self.bundle_status.set("Bundled package index missing or invalid.")
        self.refresh()

    def refresh(self):
        edition, root = self.selection()
        builds = installed(root, edition)
        current = read(root / "current_version.txt")
        choices = [f"{i} — {label}" + (" (default)" if i == current else "") for i, label in builds]
        self.build_combo.configure(values=choices)
        self.build.set(next((x for x in choices if x.startswith(current + " —")), choices[0] if choices else ""))
        self.save_path.set(read(prefs(edition) / "save-directory.txt", str(prefs(edition))))

    def browse(self):
        folder = filedialog.askdirectory()
        if folder:
            edition, _ = self.selection()
            candidate = Path(folder).resolve()
            other = "lite" if edition == "full" else "full"
            other_root = Path(read(PANEL / f"{other}-root.txt", str(DATA / "DFLauncherGames" / other))).resolve()
            if candidate == other_root or candidate in other_root.parents or other_root in candidate.parents:
                raise ValueError("Full and Lite need separate installation folders")
            if candidate == prefs(edition).resolve() or candidate in prefs(edition).resolve().parents or prefs(edition).resolve() in candidate.parents:
                raise ValueError("Game installation must be separate from saves")
            save(PANEL / f"{edition}-root.txt", str(candidate))
            self.refresh_edition()

    def selected(self):
        value = self.build.get().split(" — ", 1)[0]
        if not packages.BUILD.fullmatch(value):
            raise ValueError("Select an installed build.")
        edition, root = self.selection()
        if value not in dict(installed(root, edition)):
            raise ValueError("Invalid installed build")
        return value

    def set_default(self):
        _, root = self.selection()
        save(root / "current_version.txt", self.selected())
        self.refresh()

    def launch(self):
        _, root = self.selection()
        directory = root / "versions" / self.selected()
        env = os.environ.copy()
        if getattr(sys, "frozen", False):
            # The frozen Python runtime injects its own library path. Do not
            # let those libraries override the game's native graphics/audio stack.
            original = env.pop("LD_LIBRARY_PATH_ORIG", None)
            if original is None:
                env.pop("LD_LIBRARY_PATH", None)
            else:
                env["LD_LIBRARY_PATH"] = original
        subprocess.Popen([str(directory / "platformer")], cwd=directory, env=env, start_new_session=True)
        self.status.set("Started selected build.")

    def remove(self, all_builds):
        edition, root = self.selection()
        if game_running(root) or (root / ".df-package-update.lock").exists():
            raise ValueError("Close the game and stop any update before uninstalling")
        ids = list(dict(installed(root, edition))) if all_builds else [self.selected()]
        if not ids or not messagebox.askyesno("Uninstall", "Remove selected game version(s)? Save files are not deleted."):
            return
        for build in ids:
            shutil.rmtree(root / "versions" / build)
        remaining = installed(root, edition)
        if read(root / "current_version.txt") in ids:
            if remaining:
                save(root / "current_version.txt", remaining[0][0])
            else:
                (root / "current_version.txt").unlink(missing_ok=True)
        self.refresh()

    def clean_packages(self):
        _, root = self.selection()
        cache = root / "packages"
        if not messagebox.askyesno("Clean package cache",
                f"Delete cached packages from {cache}?\n\nInstalled games and saves are kept. The next update will download all packages again."):
            return
        removed = packages.clear_cache(root)
        self.status.set(f"Freed {removed:,} bytes. The next update will download all packages.")

    def choose_save(self):
        edition, root = self.selection()
        if game_running(root):
            raise ValueError("Close the game before changing its save directory")
        folder = filedialog.askdirectory()
        if not folder:
            return
        dest = (Path(folder) / storage(edition)).resolve()
        if dest == root or root in dest.parents or dest in root.parents:
            raise ValueError("Save files must be separate from game installations")
        dest.mkdir(parents=True, exist_ok=True)
        save(prefs(edition) / "save-directory.txt", str(dest))
        self.refresh()

    def reset_save(self):
        edition, root = self.selection()
        if game_running(root):
            raise ValueError("Close the game before changing its save directory")
        save(prefs(edition) / "save-directory.txt", "")
        self.refresh()

    def update(self, action):
        edition, root = self.selection()
        channel = self.channel.get()
        if action in ("install", "bundled") and game_running(root):
            raise ValueError("Close the game before installing an update")
        self.busy = True
        for control, _ in self.controls:
            control.configure(state="disabled")
        self.status.set("Verifying bundled game packages…" if action == "bundled" else "Checking published update channel…")

        def progress(message):
            self.events.put(("progress", message))

        def work():
            try:
                if action == "bundled":
                    directory = BUNDLES / edition
                    final = packages.install_bundled(directory, root, edition, progress)
                    progress(f"Installed bundled build {final.name} offline.")
                    return
                version, build, url = check(channel, edition)
                self.events.put(("channel", f"{channel}: {version} (build {build})"))
                if action == "save":
                    save(prefs(edition) / "update-channel.txt", channel)
                    progress("Validated and saved channel.")
                elif action == "install":
                    current = packages.current_build(root)
                    if current and int(current.name) > int(build):
                        config = json.loads((current / "assets/config.json").read_text(encoding="utf-8-sig"))
                        if not packages.is_build_id_correction(config, version, build):
                            raise ValueError("Selected channel is older than the installed build")
                    if current and current.name == build:
                        progress("Already on this build.")
                    else:
                        try:
                            packages.install_url(url, root, build, progress=progress)
                        except packages.Unavailable:
                            packages.install_linux_zip(url, root, build, edition, progress)
                        save(prefs(edition) / "update-channel.txt", channel)
                        progress(f"Installed {version} (build {build}).")
                else:
                    progress(f"Available: {version} (build {build}).")
            except Exception as error:
                progress(str(error))
            finally:
                self.events.put(("done", ""))

        threading.Thread(target=work, daemon=True).start()

    def poll(self):
        try:
            while True:
                field, value = self.events.get_nowait()
                if field == "done":
                    self.busy = False
                    for control, state in self.controls:
                        control.configure(state=state)
                    self.refresh()
                elif field == "channel":
                    self.channel_status.set(value)
                else:
                    self.status.set(value)
        except queue.Empty:
            pass
        self.after(100, self.poll)


def main():
    args = sys.argv[1:]
    try:
        if args == ["--verify-bundle"]:
            index = verify_bundles()
            print(f"Verified both editions: {index['version']} (build {index['version_id']})")
        elif args == ["--install-launcher"]:
            verify_bundles()
            destination = desktop_install.install(APP_DIR, DATA_HOME)
            print(f"Launcher installed in {destination}. Open Dorfplatformer Timetravel Launcher from your application menu.")
        elif args == ["--uninstall-launcher"]:
            desktop_install.uninstall(DATA_HOME)
            print("Launcher removed. Installed game versions and saves were kept.")
        elif args == ["--smoke-test"]:
            app = Launcher()
            app.update_idletasks()
            app.destroy()
        elif not args:
            Launcher().mainloop()
        else:
            raise ValueError("Unknown launcher option.")
        return 0
    except Exception as error:
        print(f"Launcher error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
