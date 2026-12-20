"""Build a separate ad hoc Mac acceptance bundle, never install it or grant access."""
import argparse
import plistlib
import shutil
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser()
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--fullscreen", action="store_true")
mode.add_argument("--address", action="store_true")
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
kind = "Address" if args.address else "Fullscreen" if args.fullscreen else "Input"
folder = root/f"build/{kind.lower()}-check"
checker = folder/f"Airstep {kind} Check.app"
fixture = checker/"Contents/Helpers/Fixture.app"
bundles = [(checker,"InputCheck","")]
if not args.address:
    bundles.append((fixture,"Fixture",".fixture"))
for bundle, name, suffix in bundles:
    (bundle/"Contents/MacOS").mkdir(parents=True, exist_ok=True)
    (bundle/"Contents/Info.plist").write_bytes(plistlib.dumps(dict(
        CFBundleName=bundle.stem, CFBundleDisplayName=bundle.stem, CFBundleExecutable=name,
        CFBundleIdentifier=f"local.airstep.{kind.lower()}check{suffix}", CFBundlePackageType="APPL",
        CFBundleVersion="1", LSUIElement=not suffix)))
binary=checker/"Contents/MacOS/InputCheck"
subprocess.run(["clang",f"-DCHECK_FULLSCREEN={int(args.fullscreen)}","-fobjc-arc","-fmodules","-framework","AppKit","-framework","Carbon",
                "-framework","ApplicationServices",str(root/"desktop/tests"/("address_check.m" if args.address else "input_check.m")),"-o",str(binary)],check=True)
if not args.address:
    shutil.copy2(binary,fixture/"Contents/MacOS/Fixture")
for bundle, _, _ in reversed(bundles):
    subprocess.run(["codesign","--force","--sign","-","--timestamp=none",bundle],check=True)
subprocess.run(["codesign","--verify","--deep","--strict",checker],check=True)
print(checker)
