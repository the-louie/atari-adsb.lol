#!/usr/bin/env python3
"""Convert a screen dump (atari-prg/tests/atari/dump.h) to PNG, doubling rows in ST
Medium so the picture has the monitor's proportions.

    tools/scr2png.py SCREEN.BIN out.png
"""
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scrdump  # noqa: E402


def to_png(scr: scrdump.Screen) -> bytes:
    lut = [scr.rgb(i) for i in range(16)]
    rows = []
    for row in scr.pixels:
        raw = b"\x00" + b"".join(bytes(lut[i]) for i in row)
        rows += [raw, raw] if scr.rez == 1 else [raw]

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))
    ihdr = struct.pack(">IIBBBBB", scr.width, len(rows), 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    Path(sys.argv[2]).write_bytes(to_png(scrdump.load(sys.argv[1])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
