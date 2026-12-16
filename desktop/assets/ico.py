"""Wrap the same high-density PNG renderings in a multi-resolution Windows icon."""
import struct
from pathlib import Path

base = Path(__file__).resolve().parent
icons = base.parents[1] / "build/brand/Airstep.iconset"
layers = [(size, (icons / f"icon_{name}.png").read_bytes())
          for size, name in [(16, "16x16"), (32, "32x32"), (64, "32x32@2x"),
                             (128, "128x128"), (256, "256x256")]]
offset = 6 + 16 * len(layers)
out = bytearray(struct.pack("<HHH", 0, 1, len(layers)))
for size, data in layers:
    assert struct.unpack(">II", data[16:24]) == (size, size)
    out.extend(struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset))
    offset += len(data)
(base / "Airstep.ico").write_bytes(out + b"".join(data for _, data in layers))
