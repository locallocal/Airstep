"""Synthetic PCM and placeholder binaries only, no devices, network or installs."""
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from desktop.installers import deb_tree, architecture
from desktop.package import stage
from desktop.src.alsa_transcribe import transcribe


class NativeTests(unittest.TestCase):
    def test_multipart_mono_pcm(self):
        with patch("desktop.src.alsa_transcribe.post", return_value={"text": "下一页"}) as post:
            self.assertEqual(transcribe(bytes(192000), 8123, "local"), "下一页")
            port, path, body, mime = post.call_args.args
            self.assertEqual((port, path), (8123, "/v1/audio/transcriptions"))
            self.assertIn(b"RIFF", body)
            self.assertIn(b"audio/wav", body)
            self.assertIn("boundary=", mime)
            for invalid in [b"", b"x", bytes(192002)]:
                with self.assertRaises(ValueError):
                    transcribe(invalid, 8123, "local")
            self.assertEqual(post.call_count, 1)
            # A short utterance may now be sent before the six-second cap.
            self.assertEqual(transcribe(bytes(80*640),8123,"local"),"下一页")
            self.assertLess(len(post.call_args.args[2]),len(body))
            post.return_value = {"text": "click\nconfirm"}
            with self.assertRaises(ValueError):
                transcribe(bytes(12), 8123, "local")

    def test_deb_tree(self):
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            binary = work / "placeholder"
            binary.write_bytes(b"not a real executable")
            app = stage(binary, work, "Linux")
            root = deb_tree(app, work, "x86_64")
            self.assertIn("Architecture: amd64", (root / "DEBIAN/control").read_text())
            self.assertIn("Icon=airstep", (root / "usr/share/applications/airstep.desktop").read_text())
            self.assertTrue((root / "usr/share/icons/hicolor/256x256/apps/airstep.png").is_file())
            self.assertEqual(architecture("ARM64"), "arm64")
            self.assertEqual((root / "usr/lib/airstep/airstep-desktop").read_bytes(), binary.read_bytes())
