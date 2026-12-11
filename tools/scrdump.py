"""Decode screen dumps written by atari-prg/tests/atari/dump.h.

    SCR1, u16 rez, u16 palette[16], 32000 bytes of framebuffer

The framebuffer is interleaved bitplanes: every 16 pixels are `planes`
consecutive big-endian words, one per plane, leftmost pixel in bit 15.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path

GEOMETRY = {0: (320, 200, 4), 1: (640, 200, 2), 2: (640, 400, 1)}


@dataclass
class Screen:
    rez: int
    width: int
    height: int
    planes: int
    palette: list[int]          # ST colour words 0x0RGB
    pixels: list[list[int]]     # [y][x] colour index

    def rgb(self, index: int) -> tuple[int, int, int]:
        if self.planes == 1:     # mono: bit 0 of colour 0 set = white paper
            white = self.palette[0] & 1
            return (255,) * 3 if (index == 0) == bool(white) else (0,) * 3
        c = self.palette[index]
        # 3 bits per gun on the ST; the STE's fourth bit sits above them
        def gun(v):
            v = ((v & 7) << 1) | ((v >> 3) & 1)
            return v * 17
        return gun(c >> 8), gun(c >> 4), gun(c)

    def count(self, index: int) -> int:
        return sum(row.count(index) for row in self.pixels)


def load(path: str | Path) -> Screen:
    data = Path(path).read_bytes()
    if data[:4] != b"SCR1" or len(data) != 38 + 32000:
        raise ValueError(f"{path}: not a screen dump")
    rez = struct.unpack_from(">H", data, 4)[0]
    palette = list(struct.unpack_from(">16H", data, 6))
    w, h, planes = GEOMETRY[rez]
    fb = data[38:]
    pixels = []
    for y in range(h):
        row = []
        lb = w * planes // 8
        line = fb[y * lb:(y + 1) * lb]
        for group in range(w // 16):
            words = struct.unpack_from(f">{planes}H", line, group * planes * 2)
            for bit in range(15, -1, -1):
                v = 0
                for p, word in enumerate(words):
                    v |= ((word >> bit) & 1) << p
                row.append(v)
        pixels.append(row)
    return Screen(rez, w, h, planes, palette, pixels)
