"""Inspect release candidates on macOS. No installation; no real driver calls."""
import hashlib
import io
import os
import plistlib
import struct
import subprocess
import tarfile
import tempfile
import zipfile
from pathlib import Path

from build import DIST, ROOT, VERSION


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def common(files):
    for path in list((ROOT / "airstep").glob("*.py")) + list((ROOT / "airstep/web").glob("*")):
        name = path.relative_to(ROOT).as_posix()
        require(files.get(name) == path.read_bytes(), "missing or stale file: " + name)
    require(not any(".venv" in p or "__pycache__" in p or ".env" in p for p in files), "private file")


def mac():
    pkg = DIST / f"Airstep-{VERSION}-macOS-universal.pkg"
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
        dest = Path(tmp) / "check"
        subprocess.run(["pkgutil", "--expand-full", pkg, dest], check=True)
        app = dest / "Payload/Applications/Airstep.app/Contents"
        resources = app / "Resources"
        info = plistlib.loads((app / "Info.plist").read_bytes())
        require(info["CFBundleVersion"] == VERSION, "wrong version")
        launcher = app / "MacOS" / info["CFBundleExecutable"]
        require(os.access(launcher, os.X_OK), "launcher not executable")
        subprocess.run(["/bin/sh", "-n", launcher], check=True)
        common({p.relative_to(resources).as_posix(): p.read_bytes()
                for p in resources.rglob("*") if p.is_file()})
        tray = resources / "airstep/native/AirstepTray.app/Contents/MacOS/AirstepTray"
        require(set(subprocess.check_output(["lipo", "-archs", tray]).split()) == {b"arm64", b"x86_64"}, "architectures")
        smoke = subprocess.check_output([tray, "--smoke"], timeout=10).splitlines()
        require(smoke == [b"ready", b"open", b"stop", b"quit"], "menu self-test")
        demo = subprocess.check_output(["/usr/bin/python3", "-B", "-m", "airstep", "demo"],
                                       cwd=resources, timeout=10)
        require(b"scroll -3" in demo, "packaged demo")
        print("PASS macOS package: plist, launcher, payload, universal tray, host menu callbacks, demo")


def windows():
    exe = (DIST / f"Airstep-{VERSION}-Windows-x64-Setup.exe").read_bytes()
    offset = struct.unpack_from("<I", exe, 60)[0]
    require(exe[offset:offset + 6] == b"PE\0\0\x64\x86", "expected Windows x64")
    # Locate the embedded archive rather than a standalone staging copy.
    end = exe.rindex(b"PK\x05\x06")
    size, start = struct.unpack_from("<II", exe, end + 12)
    with zipfile.ZipFile(io.BytesIO(exe[end-size-start:end+22])) as z:
        require(z.testzip() is None, "CRC failure")
        files = {name: z.read(name) for name in z.namelist()}
    common(files)
    require(b"--tray --open" in files["Airstep.cmd"], "Windows launcher")
    require(b"NotifyIcon" in files["airstep/native/tray.ps1"], "tray")
    print("PASS Windows package structure: PE x64, embedded ZIP, CRC, payload, launcher and tray script")


def linux():
    deb = DIST / f"airstep_{VERSION}_all.deb"
    def member(name):
        return subprocess.check_output(["ar", "p", deb, name])
    require(member("debian-binary") == b"2.0\n", "not a deb")
    with tarfile.open(fileobj=io.BytesIO(member("control.tar.gz"))) as control:
        require(f"Version: {VERSION}".encode() in control.extractfile("./control").read(), "version")
    with tarfile.open(fileobj=io.BytesIO(member("data.tar.gz"))) as data:
        files = {p.name[2:]: data.extractfile(p).read() for p in data if p.isfile()}
        require(data.getmember("./usr/bin/airstep").mode == 0o755, "mode")
    common({p[len("usr/lib/airstep/"):]: body for p, body in files.items()
            if p.startswith("usr/lib/airstep/")})
    require(b"Exec=/usr/bin/airstep --open --tray" in files["usr/share/applications/airstep.desktop"],
            "desktop entry")
    compile(files["usr/lib/airstep/airstep/native/tray_linux.py"], "tray_linux.py", "exec")
    subprocess.run(["/bin/sh", "-n"], input=files["usr/bin/airstep"], check=True)
    print("PASS Linux package structure: deb 2.0, control, payload, mode, launcher and desktop entry")


if __name__ == "__main__":
    for line in (DIST / "SHA256SUMS").read_text().splitlines():
        expected, name = line.split()
        require(hashlib.sha256((DIST / name).read_bytes()).hexdigest() == expected, name)
    mac()
    windows()
    linux()
