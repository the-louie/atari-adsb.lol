"""Host rendering with a font dumped by an Atari test (FONT.BIN)."""
import struct
from pathlib import Path


class Font:
    def __init__(self, path):
        raw = Path(path).read_bytes()
        self.first, self.last, self.stride, self.height, self.width = struct.unpack_from(">5h", raw)
        self.data = raw[10:]

    def draw(self, put, x, y, text, fg, bg=None, get=None):
        """bg None: transparent. get given: OR mode (text.h TEXT_OR)."""
        for ch in text.encode("latin-1"):
            if not self.first <= ch <= self.last:
                ch = ord("?")
            for r in range(self.height):
                bits = self.data[r * self.stride + ch - self.first]
                for c in range(self.width):
                    if bits & (0x80 >> c):
                        put(x + c, y + r, fg | get(x + c, y + r) if get else fg)
                    elif bg is not None:
                        put(x + c, y + r, bg)
            x += self.width
