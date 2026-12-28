#!/usr/bin/env python3
# MSO-19 for Linux - build native or ARM64 Debian binary packages
# Author: Paul Duke
# Copyright (c) 2026 Paul Duke
# SPDX-License-Identifier: MIT

import argparse
import os
from pathlib import Path
import re
import shutil
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PACKAGE = "mso19"
APP_ID = "org.mso19.Scope"
ELF_MACHINE = {"amd64": 62, "arm64": 183}


def command(*args, cwd=None, env=None):
    return subprocess.check_output(args, cwd=cwd, text=True,
                                   env={**(os.environ if env is None else env), "LC_ALL": "C"}).strip()


def check_binary(path, arch):
    if not path.is_file() or not os.access(path, os.X_OK):
        raise ValueError(f"Missing executable: {path}; run make dist")
    with path.open("rb") as source:
        head = source.read(20)
    if (len(head) != 20 or head[:4] != b"\x7fELF" or head[4:6] != b"\x02\x01"
            or int.from_bytes(head[18:20], "little") != ELF_MACHINE[arch]):
        raise ValueError(f"{path.name} is not a {arch} ELF executable")


def install(source, dest, mode=0o644):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, dest)
    dest.chmod(mode)


def write(path, content, mode=0o644):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")
    path.chmod(mode)


def stage_package(root, stage, binaries=None):
    binaries = root if binaries is None else binaries
    for binary in ("mso19", "mso19ctl"):
        install(binaries / binary, stage / "usr/bin" / binary, 0o755)
    install(root / "packaging" / f"{APP_ID}.desktop",
            stage / "usr/share/applications" / f"{APP_ID}.desktop")
    install(root / "gui/icon.png",
            stage / "usr/share/icons/hicolor/256x256/apps" / f"{APP_ID}.png")
    install(root / "packaging/70-mso19.rules",
            stage / "usr/lib/udev/rules.d/70-mso19.rules")
    doc = stage / "usr/share/doc" / PACKAGE
    install(root / "LICENSE", doc / "copyright")
    install(root / "README.md", doc / "README.md")
    # Keep Markdown links between the shipped docs and public C header intact.
    for name in ("USER-GUIDE.md", "protocol.md"):
        install(root / "docs" / name, doc / "docs" / name)
    for name in ("mso19.h", "mso19.c"):
        install(root / "lib" / name, doc / "lib" / name)
    install(root / "LICENSE", doc / "LICENSE")

    # Reload rules if udev is running; a reconnect applies the rule to an
    # already attached instrument. Never edit home directories or user groups.
    for name in ("postinst", "postrm"):
        write(stage / "DEBIAN" / name, """#!/bin/sh
set -e
if [ -d /run/udev ] && command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules >/dev/null 2>&1 || true
fi
exit 0
""", 0o755)


def cross_build(root, build, sysroot):
    """Compile in a disposable tree, never reusing native objects."""
    compiler = "aarch64-linux-gnu-gcc"
    archiver = "aarch64-linux-gnu-ar"
    for tool in (compiler, archiver, "pkg-config", "glib-compile-resources",
                 "make", "sudo"):
        if not shutil.which(tool):
            raise ValueError(f"Missing ARM64 build tool: {tool}")
    pkgdir = sysroot / "usr/lib/aarch64-linux-gnu/pkgconfig"
    if not (sysroot / "var/lib/dpkg/status").is_file() or not pkgdir.is_dir():
        raise ValueError(f"ARM64 sysroot not initialized: {sysroot}")
    env = dict(os.environ)
    # Do not leak interactive host flags or parent make overrides into the target.
    for key in ("PKG_CONFIG_PATH", "PKG_CONFIG_LIBDIR", "PKG_CONFIG_SYSROOT_DIR",
                "MAKEFLAGS", "MFLAGS", "MAKEOVERRIDES", "CFLAGS", "CPPFLAGS",
                "LDFLAGS", "LDLIBS", "CPATH", "C_INCLUDE_PATH", "LIBRARY_PATH"):
        env.pop(key, None)
    env.update(PKG_CONFIG_SYSROOT_DIR=str(sysroot),
               PKG_CONFIG_LIBDIR=f"{pkgdir}:{sysroot / 'usr/share/pkgconfig'}",
               LC_ALL="C")
    if subprocess.run(["pkg-config", "--atleast-version=4.8", "gtk4"],
                      env=env).returncode:
        raise ValueError("GTK 4.8+ development files required in ARM64 sysroot")
    build.mkdir()
    shutil.copyfile(root / "Makefile", build / "Makefile")
    for directory in ("lib", "cli", "gui"):
        shutil.copytree(root / directory, build / directory,
                        ignore=shutil.ignore_patterns("*.o", "*.a", "resources.c",
                                                      "__pycache__"))
    subprocess.run(["make", "-C", str(build), "-B", "gui", "mso19ctl",
                    f"CC={compiler} --sysroot={shlex.quote(str(sysroot))}",
                    f"AR={archiver}", "MATH_LIBS=-l:libm.so.6"], env=env, check=True)


def target_dependencies(sysroot, work, stage, version):
    """Use the target's own package database and tools, not the host's."""
    target = command("sudo", "chroot", str(sysroot), "mktemp", "-d",
                     "/tmp/mso19-package.XXXXXXXX")
    if not re.fullmatch(r"/tmp/mso19-package\.[A-Za-z0-9]{8}", target):
        raise ValueError("Unexpected target temporary directory")
    target_host = sysroot / target.lstrip("/")
    try:
        subprocess.run(["sudo", "install", "-D", "-m644",
                        str(work / "debian/control"),
                        str(target_host / "debian/control")], check=True)
        subprocess.run(["sudo", "install", "-d",
                        str(target_host / "debian/mso19/DEBIAN")], check=True)
        for binary in ("mso19", "mso19ctl"):
            relative = f"debian/mso19/usr/bin/{binary}"
            subprocess.run(["sudo", "install", "-D", "-m755",
                            str(stage / "usr/bin" / binary),
                            str(target_host / relative)], check=True)
        if command("sudo", "chroot", str(sysroot),
                   target + "/debian/mso19/usr/bin/mso19ctl", "--version") != version:
            raise ValueError("ARM64 CLI version does not match source")
        return command("sudo", "chroot", str(sysroot), "/bin/sh", "-c",
                       'cd "$1" && LC_ALL=C dpkg-shlibdeps -O '
                       '-edebian/mso19/usr/bin/mso19 -edebian/mso19/usr/bin/mso19ctl',
                       "sh", target)
    finally:
        subprocess.run(["sudo", "chroot", str(sysroot), "rm", "-rf", "--", target],
                       check=True)


def build_package(root=ROOT, requested_arch=None):
    for tool in ("dpkg", "dpkg-deb", "dpkg-shlibdeps"):
        if not shutil.which(tool):
            raise ValueError(f"Missing {tool}; install dpkg-dev")
    native = command("dpkg", "--print-architecture")
    arch = requested_arch or native
    cross = arch != native
    if cross and (native, arch) != ("amd64", "arm64"):
        raise ValueError(f"Unsupported cross-build: {native} to {arch}")
    sysroot = (Path(os.environ.get("ARM64_SYSROOT", str(Path.home() / "Toolchains/arm64-bookworm")))
               .expanduser().resolve() if cross else None)
    if arch not in ELF_MACHINE:
        raise ValueError(f"Unsupported package architecture: {arch}")
    header = (root / "lib/mso19.h").read_text(encoding="utf-8")
    match = re.search(r'^#define MSO19_VERSION "([0-9]+\.[0-9]+\.[0-9]+)"$', header, re.M)
    if not match:
        raise ValueError("Could not read MSO19_VERSION")
    version = match.group(1)

    # A public contact address can be supplied explicitly at release time.
    maintainer = os.environ.get("MSO19_MAINTAINER", "Paul Duke")
    if not maintainer.strip() or "\n" in maintainer or "\r" in maintainer:
        raise ValueError("Invalid MSO19_MAINTAINER")
    deb_version = version + "-1"
    dist = root / "dist"
    dist.mkdir(exist_ok=True)
    output = dist / f"{PACKAGE}_{deb_version}_{arch}.deb"
    # The temporary package root stays separate from existing builds.
    with tempfile.TemporaryDirectory(prefix="mso19-deb-", dir=dist) as tmp:
        work = Path(tmp)
        stage = work / "debian" / PACKAGE
        binaries = root
        if cross:
            binaries = work / "build"
            cross_build(root, binaries, sysroot)
        elif requested_arch:
            # Allow the explicit ARM64 target on native ARM64 as well.
            subprocess.run(["make", "-C", str(root), "gui", "mso19ctl"], check=True)
        for binary in ("mso19", "mso19ctl"):
            check_binary(binaries / binary, arch)
        if not cross and command(str(binaries / "mso19ctl"), "--version") != version:
            raise ValueError("CLI version does not match source; rebuild with make clean && make dist")
        stage_package(root, stage, binaries)
        write(work / "debian/control", f"""Source: {PACKAGE}
Section: science
Priority: optional
Maintainer: {maintainer}
Standards-Version: 4.6.2

Package: {PACKAGE}
Architecture: any
Depends: ${{shlibs:Depends}}
Description: MSO-19.2 mixed-signal instrument for Linux
""")
        if cross:
            deps = target_dependencies(sysroot, work, stage, version)
        else:
            deps = command("dpkg-shlibdeps", "-O",
                           "-e" + str(stage / "usr/bin/mso19"),
                           "-e" + str(stage / "usr/bin/mso19ctl"), cwd=work)
        dependency = next((line.partition("=")[2] for line in deps.splitlines()
                           if line.startswith("shlibs:Depends=")), "")
        if not dependency:
            raise ValueError("No shared-library dependencies returned by dpkg-shlibdeps")
        disk_kib = (sum(p.stat().st_size for p in stage.rglob("*") if p.is_file()) + 1023) // 1024
        write(stage / "DEBIAN/control", f"""Package: {PACKAGE}
Version: {deb_version}
Architecture: {arch}
Maintainer: {maintainer}
Section: science
Priority: optional
Installed-Size: {disk_kib}
Depends: {dependency}
Homepage: https://github.com/pduke/mso19
Description: MSO-19.2 mixed-signal instrument for Linux
 Native oscilloscope and logic analyzer with GTK4 GUI, analog and digital
 triggering, cursors, measurements, SPI and I2C decoders and CLI captures.
""")
        validator = shutil.which("desktop-file-validate")
        if validator:
            subprocess.run([validator, str(stage / "usr/share/applications" / f"{APP_ID}.desktop")],
                           check=True)
        # Normalize directories regardless of the build user's umask.
        for directory in [stage, *stage.rglob("*")]:
            if directory.is_dir():
                directory.chmod(0o755)
        package = work / output.name
        subprocess.run(["dpkg-deb", "--root-owner-group", "--build", str(stage), str(package)],
                       check=True)
        package.replace(output)
    print(f"Package: {output.relative_to(root)}")
    return output


if __name__ == "__main__":
    try:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument('--arch', choices=ELF_MACHINE, help='target package architecture')
        build_package(requested_arch=parser.parse_args().arch)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        raise SystemExit(f"Package build failed: {exc}")
