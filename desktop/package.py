"""Stage a local Rust desktop build for the current OS. Never install or publish."""
import argparse
import platform
import plistlib
import shutil
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def stage(binary, output, system):
    if not binary.is_file():
        raise SystemExit(f"Build the desktop binary first: {binary}")
    if system == "Darwin":
        app = output / "Airstep.app"
        data = app / "Contents/Resources"
        target = app / "Contents/MacOS/Airstep"
        target.parent.mkdir(parents=True, exist_ok=True)
        info = dict(CFBundleName="Airstep", CFBundleIdentifier="local.airstep.rust.desktop",
                    CFBundleVersion="0.3.0", CFBundleShortVersionString="0.3.0",
                    CFBundleExecutable="Airstep", CFBundlePackageType="APPL",
                    LSMinimumSystemVersion="12.0", LSUIElement=True, NSHighResolutionCapable=True)
        (app / "Contents/Info.plist").write_bytes(plistlib.dumps(info))
    else:
        app = data = output / "Airstep"
        target = data / ("Airstep.exe" if system == "Windows" else "airstep-desktop")
    (data / "airstep/web").mkdir(parents=True, exist_ok=True)
    # Copy the service and full panel only. No environment, Python interpreter,
    # test logs, private configuration, local toolchain or legacy tray helpers.
    for source in [*(ROOT / "airstep").glob("*.py"), *(ROOT / "airstep/web").glob("*")]:
        if source.suffix in {".py", ".js", ".html", ".css"}:
            shutil.copyfile(source, data / source.relative_to(ROOT))
    if system == "Linux":
        (data / "desktop").mkdir(exist_ok=True)
        shutil.copyfile(ROOT / "desktop/airstep.svg", data / "desktop/airstep.svg")
    # Replace the executable without rewriting a running process's mapped file.
    with tempfile.TemporaryDirectory(dir=target.parent) as staging:
        new = Path(staging) / target.name
        shutil.copy2(binary, new)
        new.replace(target)
    return app


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    print(stage(args.binary, ROOT / "build/desktop", platform.system()))
