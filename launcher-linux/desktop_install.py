"""Freedesktop per-user installation of the relocatable Linux launcher."""
import os
from pathlib import Path
import shutil
import tempfile

APP_ID = "com.benno111.DorfplatformerTimetravelLauncher"


def app_home(data):
    return data / "Benno111" / "DFLauncherApplication"


def desktop_path(data):
    return data / "applications" / (APP_ID + ".desktop")


def desktop_value(value):
    return str(value).replace("\\", "\\\\").replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t")


def exec_value(path):
    # Exec has its own quoting rules, applied after desktop-entry string escaping.
    value = str(path).replace("%", "%%")
    for character in ('\\', '"', '$', chr(96)):
        value = value.replace(character, '\\' + character)
    return desktop_value('"' + value + '"')


def register(data, destination):
    entry = desktop_path(data)
    entry.parent.mkdir(parents=True, exist_ok=True)
    contents = (
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Dorfplatformer Timetravel Launcher\n"
        "Comment=Install, update and launch Dorfplatformer Timetravel\n"
        f"Exec={exec_value(destination / 'df-launcher')}\n"
        f"Icon={desktop_value(destination / 'launcher.png')}\n"
        "Terminal=false\n"
        "Categories=Game;\n"
        "StartupNotify=true\n"
    )
    with tempfile.NamedTemporaryFile(dir=entry.parent, mode="w", encoding="utf-8", delete=False) as file:
        temporary = Path(file.name)
        file.write(contents)
    try:
        temporary.chmod(0o644)
        os.replace(temporary, entry)
    finally:
        temporary.unlink(missing_ok=True)


def install(source, data):
    source, data = source.resolve(), data.resolve()
    destination = app_home(data)
    if not (source / "df-launcher").is_file() or not (source / "launcher.png").is_file():
        raise ValueError("Extract the entire launcher archive before installing.")
    if source == destination:
        register(data, destination)
        return destination
    if destination in source.parents or source in destination.parents:
        raise ValueError("Extract the archive outside the launcher installation folder.")
    if destination.is_symlink() or (destination.exists() and not destination.is_dir()):
        raise ValueError("Invalid launcher installation folder.")
    destination.parent.mkdir(parents=True, exist_ok=True)
    # Stage beside the destination so replacement is on the same filesystem.
    with tempfile.TemporaryDirectory(prefix=".launcher-install-", dir=destination.parent) as work:
        stage, backup = Path(work) / "new", Path(work) / "old"
        shutil.copytree(source, stage, symlinks=True)
        if destination.exists():
            destination.rename(backup)
        try:
            stage.rename(destination)
            register(data, destination)
        except Exception:
            if destination.exists():
                shutil.rmtree(destination)
            if backup.exists():
                backup.rename(destination)
            raise
    return destination


def uninstall(data):
    data = data.resolve()
    destination = app_home(data)
    if destination.is_symlink():
        raise ValueError("Refusing to remove a linked launcher folder.")
    if destination.is_dir():
        shutil.rmtree(destination)
    desktop_path(data).unlink(missing_ok=True)
