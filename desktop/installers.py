"""Host-only packaging. Never invoke the installer from the build."""
import os
import shutil
import struct
import subprocess
import zipfile
from pathlib import Path

VERSION = "0.6.0"
ROOT = Path(__file__).resolve().parents[1]


def architecture(machine):
    arch = {"amd64": "amd64", "x86_64": "amd64", "aarch64": "arm64",
            "arm64": "arm64"}.get(machine.lower())
    if not arch:
        raise ValueError("Unsupported package architecture")
    return arch


def deb_tree(app, work, machine):
    arch = architecture(machine)
    root = work / "deb"
    desktop = root / "usr/share/applications/airstep.desktop"
    icon = root / "usr/share/icons/hicolor/256x256/apps/airstep.png"
    control = root / "DEBIAN/control"
    launcher = root / "usr/bin/airstep"
    for path in (desktop, icon, control, launcher):
        path.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(app, root / "usr/lib/airstep")
    shutil.copyfile(app / "Airstep.png", icon)
    launcher.write_bytes(b'#!/bin/sh\nexec /usr/lib/airstep/airstep-desktop "$@"\n')
    launcher.chmod(0o755)
    desktop.write_text("""[Desktop Entry]
Type=Application
Name=Airstep
Exec=/usr/bin/airstep
Icon=airstep
Terminal=false
Categories=Utility;
""", encoding="utf-8")
    control.write_text(f"""Package: airstep
Version: {VERSION}
Architecture: {arch}
Maintainer: Airstep local build <local@localhost>
Section: utils
Priority: optional
Depends: python3 (>= 3.9), libgtk-3-0 | libgtk-3-0t64, libc6
Suggests: libayatana-appindicator3-1 | libappindicator3-1, alsa-utils
Description: Airstep desktop assistant with a native GTK panel
""", encoding="ascii")
    return root


def deb(app, work, machine):
    root = deb_tree(app, work, machine)
    path = work / f"airstep_{VERSION}_{architecture(machine)}.deb"
    subprocess.run(["dpkg-deb", "--root-owner-group", "--build", root, path], check=True)
    restored = work / "restored"
    subprocess.run(["dpkg-deb", "-x", path, restored], check=True)
    binary = restored / "usr/lib/airstep/airstep-desktop"
    if not os.access(binary, os.X_OK) or binary.read_bytes() != (app / binary.name).read_bytes():
        raise ValueError("Invalid Linux binary")
    return path


def setup(app, work, machine):
    arch = architecture(machine)
    output = work.resolve() / f"Airstep-{VERSION}-Windows-{arch}-Setup.exe"
    with zipfile.ZipFile(work / "payload.zip", "w", zipfile.ZIP_DEFLATED) as archive:
        for path in sorted(app.rglob("*")):
            if path.is_file():
                archive.write(path, path.relative_to(app))
        archive.writestr("Airstep.cmd", b'@echo off\r\nstart "" "%~dp0Airstep.exe"\r\n')
    shutil.copyfile(ROOT / "packaging/installer.go", work / "installer.go")
    env = dict(os.environ, CGO_ENABLED="0", GOOS="windows", GOARCH=arch,
               GOPROXY="off", GOTOOLCHAIN="local", GOWORK="off")
    subprocess.run(["go", "build", "-trimpath", "-buildvcs=false", "-ldflags",
                    f"-s -w -X main.version={VERSION}", "-o", output, "installer.go"],
                   cwd=work, env=env, check=True)
    data = output.read_bytes()
    offset = struct.unpack_from("<I", data, 60)[0]
    if data[offset:offset+6] != b"PE\0\0" + (b"\x64\x86" if arch == "amd64" else b"\x64\xaa"):
        raise ValueError("Wrong setup architecture")
    if (work / "payload.zip").read_bytes() not in data:
        raise ValueError("Missing embedded payload")
    return output
