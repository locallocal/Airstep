"""Offline, dependency-free builders. No installer is invoked."""
import argparse
import hashlib
import io
import os
import plistlib
import shutil
import subprocess
import tarfile
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
VERSION = "0.2.0"


def run(*args, cwd=None, env=None):
    subprocess.run(args, cwd=cwd, env=env, check=True)


def stage(root, native=None):
    src = ROOT / "airstep"
    (root / "airstep/native").mkdir(parents=True)
    for path in list(src.glob("*.py")) + list((src / "web").glob("*")):
        target = root / path.relative_to(ROOT)
        target.parent.mkdir(exist_ok=True)
        shutil.copyfile(path, target)
    if native:
        shutil.copyfile(src / "native" / native, root / "airstep/native" / native)
    for name in ["README.md", "requirements-drive.txt", "docs/design.md", "docs/validation.md"]:
        (root / name).parent.mkdir(exist_ok=True)
        shutil.copyfile(ROOT / name, root / name)


def script(path, body):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(body, encoding="utf8")
    path.chmod(0o755)


def mac(work):
    app = work / "root/Applications/Airstep.app/Contents"
    resources = app / "Resources"
    stage(resources)
    info = dict(CFBundleName="Airstep", CFBundleIdentifier="local.airstep.desktop",
                CFBundleVersion=VERSION, CFBundleShortVersionString=VERSION,
                CFBundleExecutable="Airstep", CFBundlePackageType="APPL",
                LSMinimumSystemVersion="14.0", LSUIElement=True)
    (app / "Info.plist").write_bytes(plistlib.dumps(info))
    script(app / "MacOS/Airstep", """#!/bin/sh
set -eu
cd "$(dirname "$0")/../Resources"
for py in /opt/homebrew/bin/python3 /usr/local/bin/python3 /usr/bin/python3; do
    if [ -x "$py" ]; then
        if [ "$py" = /usr/bin/python3 ] && ! /usr/bin/xcode-select -p >/dev/null 2>&1; then continue; fi
        if "$py" -B -c 'import sys;sys.exit(sys.version_info < (3,9))'; then
            exec "$py" -B -m airstep --tray --open
        fi
    fi
done
/usr/bin/osascript -e 'display alert "Airstep requires an existing Python 3.9 or newer."'
exit 1
""")
    for arch in ("arm64", "x86_64"):
        run("swiftc", "-O", "-target", arch + "-apple-macosx14.0",
            ROOT / "airstep/native/Tray.swift", "-o", work / arch)
    helper = resources / "airstep/native/AirstepTray.app/Contents"
    (helper / "MacOS").mkdir(parents=True)
    (helper / "Info.plist").write_bytes(plistlib.dumps(dict(
        info, CFBundleName="AirstepTray", CFBundleExecutable="AirstepTray",
        CFBundleIdentifier="local.airstep.desktop.tray")))
    run("lipo", "-create", work / "arm64", work / "x86_64", "-output",
        helper / "MacOS/AirstepTray")
    output = DIST / f"Airstep-{VERSION}-macOS-universal.pkg"
    run("pkgbuild", "--root", work / "root", "--identifier", "local.airstep.desktop",
        "--version", VERSION, "--install-location", "/", output)
    return output


def windows(work):
    payload = work / "payload"
    stage(payload, "tray.ps1")
    cmd = (ROOT / "packaging/Airstep.cmd").read_text().replace("\n", "\r\n")
    (payload / "Airstep.cmd").write_bytes(cmd.encode("ascii"))
    with zipfile.ZipFile(work / "payload.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(payload.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(payload))
    shutil.copyfile(ROOT / "packaging/installer.go", work / "installer.go")
    output = DIST / f"Airstep-{VERSION}-Windows-x64-Setup.exe"
    env = dict(os.environ, CGO_ENABLED="0", GOOS="windows", GOARCH="amd64",
               GOPROXY="off", GOTOOLCHAIN="local", GOWORK="off")
    run("go", "build", "-trimpath", "-buildvcs=false", "-ldflags", f"-s -w -X main.version={VERSION}",
        "-o", output, "installer.go", cwd=work, env=env)
    return output


def archive(root):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz", format=tarfile.GNU_FORMAT) as out:
        for path in sorted(root.rglob("*")):
            item = out.gettarinfo(str(path), "./" + path.relative_to(root).as_posix())
            item.uid = item.gid = 0
            item.uname = item.gname = "root"
            item.mode = 0o755 if path.is_dir() or item.mode & 0o111 else 0o644
            if path.is_dir():
                out.addfile(item)
            else:
                with path.open("rb") as src:
                    out.addfile(item, src)
    return buf.getvalue()


def linux(work):
    root = work / "data"
    stage(root / "usr/lib/airstep", "tray_linux.py")
    script(root / "usr/bin/airstep", """#!/bin/sh
set -eu
cd /usr/lib/airstep
exec /usr/bin/python3 -B -m airstep "$@"
""")
    entries = root / "usr/share/applications"
    entries.mkdir(parents=True)
    (entries / "airstep.desktop").write_text("""[Desktop Entry]
Type=Application
Name=Airstep
Exec=/usr/bin/airstep --open --tray
Icon=applications-utilities
Terminal=false
Categories=Utility;
""")
    control = work / "control"
    control.mkdir()
    (control / "control").write_text(f"""Package: airstep
Version: {VERSION}
Architecture: all
Maintainer: Airstep local build <local@localhost>
Section: utils
Priority: optional
Depends: python3 (>= 3.9), libgtk-3-0 | libgtk-3-0t64
Recommends: libayatana-appindicator3-1 | libappindicator3-1
Description: Airstep local desktop assistant
""")
    output = DIST / f"airstep_{VERSION}_all.deb"
    with output.open("wb") as out:
        out.write(b"!<arch>\n")
        for name, data in (("debian-binary", b"2.0\n"), ("control.tar.gz", archive(control)),
                           ("data.tar.gz", archive(root))):
            header = f"{name:<16}{0:<12}{0:<6}{0:<6}{'100644':<8}{len(data):<10}`\n"
            out.write(header.encode("ascii") + data + (b"\n" if len(data) % 2 else b""))
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("target", nargs="?", default="all", choices=["mac", "windows", "linux", "all"])
    args = parser.parse_args()
    DIST.mkdir(exist_ok=True)
    for builder in (mac, windows, linux):
        if args.target in ("all", builder.__name__):
            with tempfile.TemporaryDirectory() as tmp:
                output = builder(Path(tmp))
                print(output.name, hashlib.sha256(output.read_bytes()).hexdigest(), flush=True)
    (DIST / "SHA256SUMS").write_text("".join(
        hashlib.sha256(path.read_bytes()).hexdigest() + "  " + path.name + "\n"
        for path in sorted(DIST.iterdir()) if path.suffix in {".pkg", ".exe", ".deb"}))
