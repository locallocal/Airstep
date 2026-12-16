#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
out=build/brand
mkdir -p "$out/Airstep.iconset"
swiftc desktop/assets/draw.swift -o "$out/draw"
"$out/draw" "$out/Airstep.iconset"
iconutil -c icns "$out/Airstep.iconset" -o desktop/assets/Airstep.icns
cp "$out/Airstep.iconset/icon_128x128@2x.png" desktop/assets/Airstep.png
python3 -B desktop/assets/ico.py
