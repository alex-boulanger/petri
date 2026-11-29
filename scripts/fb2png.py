#!/usr/bin/env python3
"""Convert a raw 32-bit framebuffer dump from the Brick into an image.

Usage: fb2png.py <raw> <width> <height> <stride-bytes> <out.bmp>

The Brick's fb0 stores BGRA pixels top-down; this writes an uncompressed BMP,
which scripts/screenshot.sh turns into a PNG with macOS `sips`. Standard
library only.
"""
import struct
import sys


def main() -> None:
    raw_path, w, h, stride, out_path = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
    raw = open(raw_path, "rb").read()
    if len(raw) < stride * h:
        sys.exit(f"fb2png: expected {stride * h} bytes, got {len(raw)}")
    row = w * 4
    # BMP rows go bottom-up; alpha is forced opaque.
    rows = []
    for y in range(h - 1, -1, -1):
        line = bytearray(raw[y * stride : y * stride + row])
        line[3::4] = b"\xff" * w
        rows.append(bytes(line))
    data = b"".join(rows)
    header = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, w, h, 1, 32, 0, len(data), 2835, 2835, 0, 0)
    with open(out_path, "wb") as f:
        f.write(header + info + data)


if __name__ == "__main__":
    main()
