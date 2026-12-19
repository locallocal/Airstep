"""Stage a local Rust desktop build for the current OS. Never install or publish."""
import os
import argparse
import platform
import plistlib
import shutil
import tempfile
import subprocess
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
        info = dict(CFBundleName="Airstep", CFBundleDisplayName="Airstep",
                    CFBundleIconFile="Airstep.icns", CFBundleIdentifier="local.airstep.rust.desktop",
                    CFBundleVersion="0.7.0", CFBundleShortVersionString="0.7.0",
                    CFBundleExecutable="Airstep", CFBundlePackageType="APPL",
                    NSMicrophoneUsageDescription="启动后监听语音。直接说话模式无需唤醒。单独启用实时音画会将语音及最多 0.6 秒前置音频发送至所选服务。右键点菜单栏阶梯图标停止。",
                    NSSpeechRecognitionUsageDescription="设备端实时转写。选择外部模型会发送唤醒指令的转写和画面。",
                    LSMinimumSystemVersion="12.0", LSUIElement=True, NSHighResolutionCapable=True)
        (app / "Contents/Info.plist").write_bytes(plistlib.dumps(info))
    else:
        app = data = output / "Airstep"
        target = data / ("Airstep.exe" if system == "Windows" else "airstep-desktop")
    (data / "airstep").mkdir(parents=True, exist_ok=True)
    # Remove only the web assets shipped by earlier staging runs.
    legacy = data / "airstep/web"
    if legacy.is_dir() and not legacy.is_symlink():
        for name in ("index.html","app.js","screen.js","style.css"):
            (legacy/name).unlink(missing_ok=True)
        if not any(legacy.iterdir()):
            legacy.rmdir()
    shutil.copyfile(ROOT / "desktop/assets/Airstep.png", data / "Airstep.png")
    if system == "Darwin":
        shutil.copyfile(ROOT / "desktop/assets/Airstep.icns", data / "Airstep.icns")
    # Copy the service only. No environment, Python interpreter,
    # test logs, private configuration, local toolchain or legacy tray helpers.
    for source in (ROOT / "airstep").glob("*.py"):
        shutil.copyfile(source, data / source.relative_to(ROOT))
    if system == "Linux":
        (data / "desktop").mkdir(exist_ok=True)
        shutil.copyfile(ROOT / "desktop/airstep.svg", data / "desktop/airstep.svg")
    # Replace the executable without rewriting a running process's mapped file.
    with tempfile.TemporaryDirectory(dir=target.parent) as staging:
        new = Path(staging) / target.name
        shutil.copy2(binary, new)
        new.replace(target)
    # Finder keys its app icon cache on the outer bundle as well as the
    # resources. Replacing Contents alone can leave the old placeholder cached.
    if system == "Darwin":
        os.utime(app, None)
    return app


def sign_local(app):
    # Ad hoc seal only. No keychain identity and no notarization.
    subprocess.run(["codesign", "--force", "--sign", "-", "--timestamp=none", app], check=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    app = stage(args.binary, ROOT / "build/desktop", platform.system())
    if platform.system() == "Darwin":
        sign_local(app)
    print(app)
