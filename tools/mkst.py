#!/usr/bin/env python3
"""Write a 720 KB Atari floppy image (.ST: raw sectors, FAT12, double
sided, 80 tracks of 9 sectors) holding the given files in its root.

    tools/mkst.py -o dist/ADSB.ST dist/ADSB.PRG dist/SWEDEN.MAP

No mtools needed. The layout is TOS's own for this format: 2 sectors per
cluster, 5 per FAT, 112 root entries. Boot sector fields are little-endian
(FAT), with a random serial and a checksum that keeps it non-executable.
"""
from __future__ import annotations

import argparse
import os
import struct
import sys
from pathlib import Path

BPS, SPC, RES, NFATS, NDIRS, NSECTS, MEDIA, SPF, SPT, SIDES = 512, 2, 1, 2, 112, 1440, 0xF9, 5, 9, 2


def dos_name(name: str) -> bytes:
    base, _, ext = name.upper().partition(".")
    if not base or len(base) > 8 or len(ext) > 3:
        raise ValueError(f"{name}: not an 8.3 name")
    return base.ljust(8).encode("ascii") + ext.ljust(3).encode("ascii")


def image(files: list[Path]) -> bytes:
    img = bytearray(BPS * NSECTS)
    boot = bytearray(BPS)
    boot[0:2] = b"\xe9\x00"                       # not a 68000 BRA: never executed
    boot[2:8] = b"ADSB  "
    boot[8:11] = os.urandom(3)                    # serial: TOS spots disk changes by it
    struct.pack_into("<HBHBHHBHHHH", boot, 11, BPS, SPC, RES, NFATS, NDIRS, NSECTS, MEDIA, SPF,
                     SPT, SIDES, 0)
    img[0:BPS] = boot
    fat = [0xFF9, 0xFFF]                          # media byte, end marker
    root = bytearray(NDIRS * 32)
    data0 = RES + NFATS * SPF + NDIRS * 32 // BPS  # first data sector (cluster 2)
    clusters = (NSECTS - data0) // SPC
    cl = 2
    for i, f in enumerate(files):
        raw = f.read_bytes()
        n = max(1, -(-len(raw) // (BPS * SPC)))
        if cl + n - 2 > clusters:
            raise ValueError("the files do not fit a 720 KB disk")
        first = cl if raw else 0
        for k in range(n if raw else 0):
            off = (data0 + (cl - 2) * SPC) * BPS
            chunk = raw[k * BPS * SPC:(k + 1) * BPS * SPC]
            img[off:off + len(chunk)] = chunk
            fat.append(cl + 1 if k < n - 1 else 0xFFF)
            cl += 1
        struct.pack_into("<11sB10xHHHI", root, 32 * i, dos_name(f.name), 0x20, 0, 0x5921, first,
                         len(raw))                # 1 Sep 2024, a fixed date
    fat += [0] * (clusters + 2 - len(fat))
    packed = bytearray()
    for a, b in zip(fat[0::2], fat[1::2] + [0]):
        packed += bytes([a & 0xFF, (a >> 8) | ((b & 0xF) << 4), b >> 4])
    for k in range(NFATS):
        off = (RES + k * SPF) * BPS
        img[off:off + len(packed[:SPF * BPS])] = packed[:SPF * BPS]
    off = (RES + NFATS * SPF) * BPS
    img[off:off + len(root)] = root
    return bytes(img)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-o", "--out", type=Path, required=True)
    ap.add_argument("files", type=Path, nargs="+")
    a = ap.parse_args(argv)
    a.out.write_bytes(image(a.files))
    used = sum(-(-f.stat().st_size // 1024) for f in a.files)   # 1 KB clusters
    print(f"wrote {a.out}: {used} of {(NSECTS - 1 - NFATS * SPF - 7) // 2} KB used", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
