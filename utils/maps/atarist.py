"""The Atari ST character set for names in .MAP files (what TOS and EmuTOS
fonts draw): ASCII, then 0x80-0xAF as in code page 437 (Ç ü é ... å ä ö
æ Æ, but ß at 0x9E), and 0xB0-0xB8 the Atari's own: ã õ Ø ø œ Œ À Ã Õ.
Code page 437 lacks ø, so "Tromsø" and "København" came out with "?".
Letters it does not have fall back to their unaccented letter (ń -> n)."""
from __future__ import annotations

import unicodedata

_HIGH = {b: bytes([b]).decode("cp437") for b in range(0x80, 0xB0)}
_HIGH[0x9E] = "ß"
_HIGH.update(zip(range(0xB0, 0xB9), "ãõØøœŒÀÃÕ"))
_ENCODE = {ch: b for b, ch in _HIGH.items()}


def encode(text: str) -> bytes:
    out = bytearray()
    for ch in text:
        if ord(ch) < 0x80:
            out.append(ord(ch))
        elif ch in _ENCODE:
            out.append(_ENCODE[ch])
        else:
            base = unicodedata.normalize("NFKD", ch)[0]
            out.append(ord(base) if ord(base) < 0x80 else ord("?"))
    return bytes(out)


def decode(raw: bytes) -> str:
    return "".join(chr(b) if b < 0x80 else _HIGH.get(b, "?") for b in raw)
