#!/usr/bin/env python3
# MSO-19 for Linux - install or remove the per-user desktop launcher
# Author: Paul Duke
# Copyright (c) 2026 Paul Duke
# SPDX-License-Identifier: MIT
# See LICENSE in the repository root.

import argparse
import os
from pathlib import Path
import shutil
import subprocess

APP_ID = "org.mso19.Scope"
ROOT = Path(__file__).resolve().parent.parent


def desktop_directory():
    """Use the desktop environment's actual desktop directory when known."""
    command = shutil.which("xdg-user-dir")
    if command:
        result = subprocess.run([command, "DESKTOP"], text=True,
                                capture_output=True, check=False)
        path = Path(result.stdout.strip())
        if result.returncode == 0 and path.is_absolute():
            # XDG uses HOME to indicate that a desktop location is disabled.
            return None if path == Path.home() else path
    return Path.home() / "Desktop"


def desktop_value(value):
    """Escape a desktop-entry string value."""
    return (str(value).replace("\\", "\\\\").replace("\n", "\\n")
            .replace("\r", "\\r").replace("\t", "\\t"))


def exec_value(path):
    """Quote a literal executable path; desktop Exec is NOT a shell command."""
    escaped = "".join("\\" + ch if ch in '\\"$`' else ch for ch in str(path))
    return desktop_value('"' + escaped.replace("%", "%%") + '"')


def launcher_text(binary, icon):
    return (
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=MSO-19 Linux Edition\n"
        "Comment=Mixed signal oscilloscope and logic analyzer\n"
        f"Exec={exec_value(binary)}\n"
        f"TryExec={desktop_value(binary)}\n"
        f"Path={desktop_value(ROOT)}\n"
        f"Icon={desktop_value(icon)}\n"
        "Terminal=false\n"
        "StartupNotify=true\n"
        "Categories=Science;Electronics;\n"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--remove", action="store_true",
                        help="Remove our per-user launcher and icon")
    args = parser.parse_args()

    data = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
    if not data.is_absolute():
        data = Path.home() / ".local/share"
    applications = data / "applications" / (APP_ID + ".desktop")
    icon = data / "icons/hicolor/256x256/apps" / (APP_ID + ".png")
    desktop_dir = desktop_directory()
    desktop = desktop_dir / applications.name if desktop_dir else None
    launchers = [applications]
    if desktop and desktop != applications:
        launchers.append(desktop)

    if args.remove:
        for path in [*launchers, icon]:
            if path.is_file() or path.is_symlink():
                path.unlink()
                print(f"Removed {path}")
        return

    binary = ROOT / "mso19"
    if not binary.is_file() or not os.access(binary, os.X_OK):
        parser.error("Build the GUI first with make gui")
    source = ROOT / "gui/icon.png"
    if not source.is_file():
        parser.error(f"Missing icon: {source}")

    icon.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, icon)
    text = launcher_text(binary, icon)
    for path in launchers:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        path.chmod(0o755 if path == desktop else 0o644)
        print(f"Installed {path}")
    print(f"Installed {icon}")
    if not desktop:
        print("No separate desktop directory is configured; use the application menu.")
    else:
        print("If your desktop asks, mark MSO-19 Linux Edition as trusted / Allow Launching.")


if __name__ == "__main__":
    main()
