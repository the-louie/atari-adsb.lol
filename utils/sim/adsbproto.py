"""PROTOCOL.md frames in Python: the ESP32 simulator's codec and a
reference decoder for cross-checking the C implementations.

All multi-byte fields are big-endian. Frame:
    'A' 'D' version type len16 payload crc16
with CRC-16/CCITT-FALSE over type, len and payload.
"""
from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field

VERSION = 3   # PROTOCOL.md "Protocol versions": 3 has 39-byte AIRCRAFT2 records
MAX_FRAME = 2048
HEADER = 6
TRAILER = 2

AIRCRAFT, STATUS, HELLO, SCAN_RESULT, WIFI_RESULT, CONFIG, AIRCRAFT2, ROUTE, BAUD, MAPLIST, \
    MAPDATA = range(0x01, 0x0C)
CMD_HELLO, CMD_SCAN, CMD_CONNECT, CMD_SETCENTER, CMD_GETCONFIG, CMD_FORGET, CMD_SETAREA, CMD_ROUTE, \
    CMD_FILTER, CMD_SETBAUD, CMD_MAPLIST, CMD_GETMAP = range(0x80, 0x8C)
MAPLIST_MAX = 16      # entries per MAPLIST frame
MAP_WINDOW = 4096     # CMD_GETMAP: the most one request asks for
MAPDATA_MAX = 1024    # data bytes per MAPDATA frame
MAP_UNKNOWN = "ERR: 45 Map not found"   # STATUS for a CMD_GETMAP that cannot be served
BAUD_RATES = (19200, 38400, 57600, 115200)   # CMD_SETBAUD: what the ESP32 accepts
ROUTE_KNOWN, ROUTE_PLAUSIBLE = 1, 2

RECORD_SIZE = 25
MAX_AIRCRAFT = 80
TYPE_WIDTH = 4
RECORD2_SIZE = 39
PART_MAX = 50          # v2 records per AIRCRAFT2 part

# Aircraft flags
GROUND, EMERGENCY, MLAT, CLIMB, DESCEND, ALT_GEOM = (1 << i for i in range(6))

# WIFI_RESULT status and CONFIG state
WIFI_OK, WIFI_BAD_PASSWORD, WIFI_NOT_FOUND, WIFI_TIMEOUT, WIFI_OTHER = range(5)
STATE_NO_WIFI, STATE_CONNECTING, STATE_ONLINE, STATE_FETCH_ERROR = range(4)

# Projection constants, shared with utils/maps/mkmap.py and esp32-fw/src/aircraft.h.
M_PER_DEG_LAT = 110574.0
M_PER_DEG_LON_EQ = 111320.0


def lround(v: float) -> int:
    """C lround(): halves away from zero. Python's round() rounds halves to
    even, which would make the simulator disagree with the ESP32."""
    return int(math.floor(abs(v) + 0.5)) * (1 if v >= 0 else -1)


def crc16(data: bytes, crc: int = 0xFFFF) -> int:
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def frame(ftype: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_FRAME - HEADER - TRAILER:
        raise ValueError(f"payload of {len(payload)} bytes exceeds the frame limit")
    body = struct.pack(">BH", ftype, len(payload)) + payload
    return b"AD" + bytes([VERSION]) + body + struct.pack(">H", crc16(body))


class Parser:
    """Incremental decoder with the PROTOCOL.md resync rule."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.crc_errors = 0
        self.skipped = 0              # bytes dropped while looking for a frame
        self.foreign: dict[int, int] = {}   # frames per other protocol version

    def feed(self, data: bytes) -> list[tuple[int, bytes]]:
        self.buf += data
        out = []
        while True:
            b = self.buf
            if len(b) >= 1 and b[0] != 0x41 or len(b) >= 2 and b[1] != 0x44:
                del b[0]
                self.skipped += 1
                continue
            if len(b) < HEADER:
                return out
            total = HEADER + struct.unpack_from(">H", b, 4)[0] + TRAILER
            if total > MAX_FRAME:
                del b[0]
                self.skipped += 1
                continue
            if len(b) < total:
                return out
            if crc16(bytes(b[3:total - 2])) != struct.unpack_from(">H", b, total - 2)[0]:
                self.crc_errors += 1
                del b[0]
                self.skipped += 1
                continue
            if b[2] == VERSION:
                out.append((b[3], bytes(b[HEADER:total - 2])))
            else:   # framed, but not ours to act on
                self.foreign[b[2]] = self.foreign.get(b[2], 0) + 1
            del b[:total]


# --- projection ------------------------------------------------------------

def project(lat0: float, lon0: float, lat: float, lon: float) -> tuple[int, int] | None:
    """Decametres east/north of the centre, exactly as mkmap.py and the ESP32
    compute them; None if outside int16."""
    dlon = lon - lon0
    if dlon > 180:
        dlon -= 360
    if dlon < -180:
        dlon += 360
    x = lround(dlon * M_PER_DEG_LON_EQ * math.cos(math.radians(lat0)) / 10.0)
    y = lround((lat - lat0) * M_PER_DEG_LAT / 10.0)
    if not (-32768 <= x <= 32767 and -32768 <= y <= 32767):
        return None
    return x, y


# --- aircraft --------------------------------------------------------------

@dataclass
class Aircraft:
    icao: int
    callsign: str = ""
    x: int = 0
    y: int = 0
    alt_ft: int = 0          # rounded to 25 ft on the wire
    track_deg: float = 0.0   # 360/256 units on the wire
    gs_kt: float = 0.0       # 4 kt units
    flags: int = 0
    vrate_fpm: int = 0       # 100 ft/min units
    actype: str = ""

    def encode(self) -> bytes:
        def clamp(v: int, lo: int, hi: int) -> int:
            return max(lo, min(hi, v))
        flags = self.flags
        if self.vrate_fpm >= 300:
            flags |= CLIMB
        if self.vrate_fpm <= -300:
            flags |= DESCEND
        return struct.pack(
            ">3s8shhhBBBb4s",
            self.icao.to_bytes(3, "big"),
            self.callsign.encode("ascii", "replace")[:8].ljust(8),
            self.x, self.y,
            clamp(lround(self.alt_ft / 25), -32768, 32767),
            lround(self.track_deg * 256 / 360) & 0xFF,
            clamp(lround(self.gs_kt / 4), 0, 255),
            flags,
            clamp(lround(self.vrate_fpm / 100), -128, 127),
            self.actype.encode("ascii", "replace")[:TYPE_WIDTH].ljust(TYPE_WIDTH),
        )

    @classmethod
    def decode(cls, rec: bytes) -> "Aircraft":
        icao, cs, x, y, alt, trk, gs, flags, vr, t = struct.unpack(">3s8shhhBBBb4s", rec)
        return cls(int.from_bytes(icao, "big"), cs.decode("ascii").rstrip(), x, y,
                   alt * 25, trk * 360 / 256, gs * 4, flags, vr * 100,
                   t.decode("ascii").rstrip())


def aircraft_frame(aircraft: list[Aircraft], age_s: int = 0) -> bytes:
    aircraft = aircraft[:MAX_AIRCRAFT]
    return frame(AIRCRAFT, struct.pack(">BH", len(aircraft), min(age_s, 0xFFFF))
                 + b"".join(a.encode() for a in aircraft))


def decode_aircraft(payload: bytes) -> tuple[int, list[Aircraft]]:
    count, age = struct.unpack_from(">BH", payload)
    if len(payload) != 3 + count * RECORD_SIZE:
        raise ValueError(f"AIRCRAFT payload is {len(payload)} bytes for {count} records")
    return age, [Aircraft.decode(payload[3 + i * RECORD_SIZE:3 + (i + 1) * RECORD_SIZE])
                 for i in range(count)]


# --- v2: lat/lon records in multi-part updates ---------------------------------

@dataclass
class Aircraft2:
    icao: int
    callsign: str = ""
    lat6: int = 0            # degrees * 1e6
    lon6: int = 0
    alt_ft: int = 0
    track_deg: float = 0.0
    gs_kt: float = 0.0
    flags: int = 0
    vrate_fpm: int = 0
    actype: str = ""
    reg: str = ""
    squawk: int = 0xFFFF     # the four digits read as decimal; 0xFFFF none

    def encode(self) -> bytes:
        def clamp(v: int, lo: int, hi: int) -> int:
            return max(lo, min(hi, v))
        flags = self.flags
        if self.vrate_fpm >= 300:
            flags |= CLIMB
        if self.vrate_fpm <= -300:
            flags |= DESCEND
        return struct.pack(
            ">3s8siihBBBb4s8sH",
            self.icao.to_bytes(3, "big"),
            self.callsign.encode("ascii", "replace")[:8].ljust(8),
            self.lat6, self.lon6,
            clamp(lround(self.alt_ft / 25), -32768, 32767),
            lround(self.track_deg * 256 / 360) & 0xFF,
            clamp(lround(self.gs_kt / 4), 0, 255),
            flags,
            clamp(lround(self.vrate_fpm / 100), -128, 127),
            self.actype.encode("ascii", "replace")[:TYPE_WIDTH].ljust(TYPE_WIDTH),
            self.reg.encode("ascii", "replace")[:8].ljust(8),
            self.squawk & 0xFFFF,
        )

    @classmethod
    def decode(cls, rec: bytes) -> "Aircraft2":
        icao, cs, lat, lon, alt, trk, gs, flags, vr, t, reg, sq = struct.unpack(">3s8siihBBBb4s8sH", rec)
        return cls(int.from_bytes(icao, "big"), cs.decode("ascii").rstrip(), lat, lon,
                   alt * 25, trk * 360 / 256, gs * 4, flags, vr * 100,
                   t.decode("ascii").rstrip(), reg.decode("ascii").rstrip(), sq)


def aircraft2_frames(aircraft: list[Aircraft2], update: int, age_s: int = 0) -> list[bytes]:
    """One update as AIRCRAFT2 parts of up to 50 records each."""
    chunks = [aircraft[i:i + PART_MAX] for i in range(0, len(aircraft), PART_MAX)] or [[]]
    return [frame(AIRCRAFT2, struct.pack(">BBHHB", n, len(chunks), update & 0xFFFF,
                                         min(age_s, 0xFFFF), len(c))
                  + b"".join(a.encode() for a in c))
            for n, c in enumerate(chunks)]


def decode_aircraft2(payload: bytes) -> tuple[int, int, int, int, list[Aircraft2]]:
    """(part, parts, update, age, records)"""
    part, parts, update, age, count = struct.unpack_from(">BBHHB", payload)
    if len(payload) != 7 + count * RECORD2_SIZE or part >= parts:
        raise ValueError("malformed AIRCRAFT2 part")
    return part, parts, update, age, [
        Aircraft2.decode(payload[7 + i * RECORD2_SIZE:7 + (i + 1) * RECORD2_SIZE])
        for i in range(count)]


def setarea_cmd(lat6: int, lon6: int, radius_km: int) -> bytes:
    return frame(CMD_SETAREA, struct.pack(">iiH", lat6, lon6, radius_km))


def route_cmd(callsign: str, lat6: int, lon6: int) -> bytes:
    return frame(CMD_ROUTE, struct.pack(">8sii", callsign.encode("ascii", "replace")[:8].ljust(8),
                                        lat6, lon6))


def decode_route_cmd(payload: bytes) -> tuple[str, int, int] | None:
    if len(payload) < 16:
        return None
    cs, lat6, lon6 = struct.unpack_from(">8sii", payload)
    return cs.decode("ascii", "replace").rstrip(), lat6, lon6


def setbaud_cmd(rate: int) -> bytes:
    return frame(CMD_SETBAUD, struct.pack(">I", rate))


def baud_frame(rate: int) -> bytes:
    """BAUD: the rate the ESP32 switches to after this frame, 0 refused"""
    return frame(BAUD, struct.pack(">I", rate))


@dataclass
class MapEntry:
    id: int
    size: int
    crc: int
    name: bytes          # Atari character set


def maplist_cmd(first: int = 0) -> bytes:
    return frame(CMD_MAPLIST, struct.pack(">H", first))


def maplist_frame(total: int, first: int, entries: list[MapEntry]) -> bytes:
    out = struct.pack(">HHB", total, first, len(entries))
    for e in entries:
        name = e.name[:40]
        out += struct.pack(">HIIB", e.id, e.size, e.crc, len(name)) + name
    return frame(MAPLIST, out)


def decode_maplist(payload: bytes) -> tuple[int, int, list[MapEntry]]:
    total, first, n = struct.unpack_from(">HHB", payload)
    i, out = 5, []
    for _ in range(n):
        mid, size, crc, ln = struct.unpack_from(">HIIB", payload, i)
        out.append(MapEntry(mid, size, crc, payload[i + 11:i + 11 + ln]))
        i += 11 + ln
    return total, first, out


def getmap_cmd(mid: int, offset: int, length: int) -> bytes:
    return frame(CMD_GETMAP, struct.pack(">HIH", mid, offset, length))


def decode_getmap(payload: bytes) -> tuple[int, int, int] | None:
    if len(payload) < 8:
        return None
    return struct.unpack_from(">HIH", payload)


def mapdata_frame(mid: int, offset: int, data: bytes) -> bytes:
    return frame(MAPDATA, struct.pack(">HI", mid, offset) + data)


def decode_mapdata(payload: bytes) -> tuple[int, int, bytes]:
    mid, offset = struct.unpack_from(">HI", payload)
    return mid, offset, payload[6:]


def filter_cmd(code: str) -> bytes:
    """CMD_FILTER: only aircraft from or to this IATA airport; "" for all"""
    return frame(CMD_FILTER, code.encode("ascii", "replace")[:4].ljust(4))


def decode_filter_cmd(payload: bytes) -> str | None:
    if len(payload) < 4:
        return None
    return payload[:4].decode("ascii", "replace").strip()


def route_frame(callsign: str, origin: str = "", dest: str = "", plausible: bool = False,
                origin_ll: tuple[float, float] = (0.0, 0.0),
                dest_ll: tuple[float, float] = (0.0, 0.0)) -> bytes:
    """ROUTE: origin/dest IATA codes (empty when unknown) and positions"""
    flags = (ROUTE_KNOWN if origin and dest else 0) | (ROUTE_PLAUSIBLE if plausible else 0)
    def code(s: str) -> bytes:
        return s.encode("ascii", "replace")[:4].ljust(4)
    return frame(ROUTE, struct.pack(">8s4s4sBiiii", callsign.encode("ascii", "replace")[:8].ljust(8),
                                    code(origin), code(dest), flags,
                                    round(origin_ll[0] * 1e6), round(origin_ll[1] * 1e6),
                                    round(dest_ll[0] * 1e6), round(dest_ll[1] * 1e6)))


# --- other ESP32 -> Atari frames ---------------------------------------------

def status_frame(text: str) -> bytes:
    return frame(STATUS, text.encode("ascii", "replace")[:64])


def hello_frame(lat6: int, lon6: int, range_dam: int) -> bytes:
    return frame(HELLO, struct.pack(">iiH", lat6, lon6, range_dam))


@dataclass
class Network:
    ssid: str
    rssi: int
    encrypted: bool = True
    unsupported: bool = False


def scan_frame(nets: list[Network]) -> bytes:
    nets = sorted(nets, key=lambda n: -n.rssi)[:32]
    out = bytearray([len(nets)])
    for n in nets:
        s = n.ssid.encode()[:32]
        out += struct.pack(">bBB", n.rssi, n.encrypted | n.unsupported << 1, len(s)) + s
    return frame(SCAN_RESULT, bytes(out))


def decode_scan(payload: bytes) -> list[Network]:
    nets, i = [], 1
    for _ in range(payload[0]):
        rssi, flags, n = struct.unpack_from(">bBB", payload, i)
        nets.append(Network(payload[i + 3:i + 3 + n].decode(errors="replace"), rssi,
                            bool(flags & 1), bool(flags & 2)))
        i += 3 + n
    return nets


def ip_to_int(ip: str) -> int:
    a, b, c, d = (int(p) for p in ip.split("."))
    return a << 24 | b << 16 | c << 8 | d


def wifi_result_frame(status: int, ip: str = "0.0.0.0", detail: str = "") -> bytes:
    return frame(WIFI_RESULT, struct.pack(">BI", status, ip_to_int(ip))
                 + detail.encode("ascii", "replace")[:64])


@dataclass
class Config:
    state: int = STATE_NO_WIFI
    lat6: int = 59329300
    lon6: int = 18068600
    range_dam: int = 20000
    ip: str = "0.0.0.0"
    ssid: str = ""
    area_km: int = 0         # v2: 0 = no area set (v1 behaviour)

    def frame(self) -> bytes:
        s = self.ssid.encode()[:32]
        return frame(CONFIG, struct.pack(">BiiHIB", self.state, self.lat6, self.lon6,
                                         self.range_dam, ip_to_int(self.ip), len(s)) + s
                     + struct.pack(">H", self.area_km))

    @classmethod
    def decode(cls, p: bytes) -> "Config":
        state, lat6, lon6, rng, ip, n = struct.unpack_from(">BiiHIB", p)
        area = struct.unpack_from(">H", p, 16 + n)[0] if len(p) >= 18 + n else 0
        return cls(state, lat6, lon6, rng, ".".join(str(ip >> s & 255) for s in (24, 16, 8, 0)),
                   p[16:16 + n].decode(errors="replace"), area)


# --- Atari -> ESP32 commands -------------------------------------------------

def connect_cmd(ssid: str, password: str) -> bytes:
    s, p = ssid.encode(), password.encode()
    return frame(CMD_CONNECT, bytes([len(s)]) + s + bytes([len(p)]) + p)


def decode_connect(payload: bytes) -> tuple[str, str] | None:
    """(ssid, password), or None if malformed."""
    if not payload:
        return None
    sl = payload[0]
    if not 1 <= sl <= 32 or len(payload) < sl + 2:
        return None
    pl = payload[1 + sl]
    if pl > 63 or len(payload) < sl + 2 + pl:
        return None
    return payload[1:1 + sl].decode(errors="replace"), payload[2 + sl:2 + sl + pl].decode(errors="replace")


def setcenter_cmd(lat6: int, lon6: int, range_dam: int) -> bytes:
    return frame(CMD_SETCENTER, struct.pack(">iiH", lat6, lon6, range_dam))
