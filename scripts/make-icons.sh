#!/bin/sh
# The app's icons from resources/icon/singularity.svg, drawn by the app itself
# (it has Qt Svg): singularity.icns (macOS), singularity.ico (Windows) and
# singularity.png 256 px (Linux, window icon). Run after building:
#   scripts/make-icons.sh build-qt/Singularity.app/Contents/MacOS/Singularity
set -e
APP="$1"
DIR="$(cd "$(dirname "$0")/.." && pwd)/resources/icon"
SVG="$DIR/singularity.svg"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
render() { QT_QPA_PLATFORM=offscreen "$APP" --render-svg "$SVG" "$1" "$2"; }

for s in 16 24 32 48 64 128 256 512 1024; do render "$WORK/$s.png" $s; done
cp "$WORK/256.png" "$DIR/singularity.png"

# macOS: an iconset, then iconutil
SET="$WORK/singularity.iconset"
mkdir "$SET"
for s in 16 32 128 256 512; do
  cp "$WORK/$s.png" "$SET/icon_${s}x${s}.png"
  cp "$WORK/$((s * 2)).png" "$SET/icon_${s}x${s}@2x.png"
done
if command -v iconutil >/dev/null; then iconutil -c icns "$SET" -o "$DIR/singularity.icns"; fi

# Windows: an .ico holding PNG images
python3 - "$WORK" "$DIR/singularity.ico" <<'PY'
import struct, sys
work, out = sys.argv[1], sys.argv[2]
sizes = [16, 24, 32, 48, 64, 128, 256]
data = [open(f"{work}/{s}.png", "rb").read() for s in sizes]
head = struct.pack("<HHH", 0, 1, len(sizes))
offset = 6 + 16 * len(sizes)
entries = b""
for s, d in zip(sizes, data):
    entries += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(d), offset)
    offset += len(d)
open(out, "wb").write(head + entries + b"".join(data))
PY
echo "icons written in $DIR"
