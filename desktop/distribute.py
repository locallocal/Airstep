"""Create local, unsigned artifacts for the build host. No install, upload or network."""
import argparse
import hashlib
import platform
import plistlib
import subprocess
import tarfile
import tempfile
import zipfile
from pathlib import Path

if __package__:
    from .package import ROOT, stage, sign_local
    from .installers import deb, setup, VERSION
else:
    from package import ROOT, stage, sign_local
    from installers import deb, setup, VERSION


def release(binary, output):
    system = platform.system()
    machine = platform.machine()
    output.mkdir(parents=True, exist_ok=True)
    name = f"Airstep-{VERSION}-{system}-{machine}"
    artifacts = []
    with tempfile.TemporaryDirectory(dir=output) as temp:
        work = Path(temp)
        app = stage(binary.resolve(), work / "payload", system)
        if system == "Darwin":
            sign_local(app)
            components = work / "components.plist"
            components.write_bytes(plistlib.dumps([dict(RootRelativeBundlePath="Airstep.app",
                BundleIsRelocatable=False, BundleIsVersionChecked=True,
                BundleHasStrictIdentifier=True, BundleOverwriteAction="upgrade")]))
            pkg = work / (name + ".pkg")
            subprocess.run(["pkgbuild", "--root", app.parent, "--install-location", "/Applications",
                            "--identifier", "local.airstep.rust.desktop", "--version", VERSION,
                            "--component-plist", components, "--ownership", "recommended", pkg], check=True)
            subprocess.run(["pkgutil", "--expand-full", pkg, work/"check"], check=True)
            restored = next((work/"check").rglob("Airstep.app"))
            for source in app.rglob("*"):
                if source.is_file() and source.read_bytes() != (restored/source.relative_to(app)).read_bytes():
                    raise ValueError("package content mismatch")
            artifacts.append(pkg)
        if system == "Linux":
            path = work / (name + ".tar.gz")
            with tarfile.open(path, "w:gz") as archive:
                archive.add(app, arcname=app.name)
            with tarfile.open(path, "r:gz") as archive:
                if not archive.getmember("Airstep/airstep-desktop").mode & 0o111:
                    raise ValueError("missing executable")
        else:
            path = work / (name + ".zip")
            with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
                for source in sorted(app.rglob("*")):
                    if source.is_file():
                        archive.write(source, source.relative_to(app.parent))
            with zipfile.ZipFile(path) as archive:
                if archive.testzip() is not None:
                    raise ValueError("corrupt zip")
        artifacts.append(path)
        if system == "Windows":
            artifacts.append(setup(app, work, machine))
        elif system == "Linux":
            artifacts.append(deb(app, work, machine))
        checks = []
        for artifact in artifacts:
            checksum = hashlib.sha256(artifact.read_bytes()).hexdigest()
            checks.append(f"{checksum}  {artifact.name}\n")
            artifact.replace(output / artifact.name)
        (output / (name + ".sha256")).write_text("".join(checks), encoding="ascii")
        print("".join(checks), end="")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", type=Path)
    release(parser.parse_args().binary, ROOT/"dist/desktop")
