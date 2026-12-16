"""File layout checks only. The placeholder is never run."""
import plistlib
import tempfile
import unittest
from pathlib import Path

from desktop.package import stage


class DesktopPackageTests(unittest.TestCase):
    def test_staging_layouts(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            binary = root / "placeholder"
            for system, executable in [("Darwin", "Contents/MacOS/Airstep"),
                                       ("Windows", "Airstep.exe"),
                                       ("Linux", "airstep-desktop")]:
                with self.subTest(system=system):
                    output = root / system
                    binary.write_bytes(b"old")
                    stage(binary, output, system)
                    binary.write_bytes(b"new")
                    package = stage(binary, output, system)
                    self.assertEqual((package / executable).read_bytes(), b"new")
                    resources = package
                    if system == "Darwin":
                        resources = package / "Contents/Resources"
                        info = plistlib.loads((package / "Contents/Info.plist").read_bytes())
                        self.assertTrue(info["LSUIElement"])
                        self.assertEqual(info["CFBundleExecutable"], "Airstep")
                    if system == "Linux":
                        self.assertTrue((package / "desktop/airstep.svg").is_file())
                    self.assertTrue((resources / "airstep/desktop_pipe.py").is_file())
                    self.assertTrue((resources / "airstep/web/app.js").is_file())
                    self.assertFalse((resources / "airstep/native").exists())
                    self.assertFalse(any(p.name.startswith(".") for p in package.rglob("*")))
