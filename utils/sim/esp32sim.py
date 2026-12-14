#!/usr/bin/env python3
"""ESP32 stand-in: speaks PROTOCOL.md to the Atari (or Hatari) so the Atari
program can be developed without the hardware.

    # Hatari on this machine, through a FIFO pair
    ./esp32sim.py --fifo-in /tmp/rs232-in --fifo-out /tmp/rs232-out
    # a real serial port (pyserial if installed, else termios on POSIX)
    ./esp32sim.py --serial /dev/ttyUSB0
    # a pseudo-terminal; prints the slave path to hand to an emulator
    ./esp32sim.py --pty

Traffic comes from a recorded adsb.lol response (--fixture, the default),
advanced by dead reckoning so it moves, or from the live API (--live).
The aircraft are decoded, projected and capped exactly as the firmware
does (esp32-fw/src/feed.cpp).

WiFi setup is simulated too, so the Atari's setup screens can be driven:
start with --no-wifi, and the fake networks below answer CMD_SCAN and
CMD_CONNECT (see NETWORKS for the passwords; "FarAway" always times out).
"""
from __future__ import annotations

import argparse
import json
import math
import os
import select
import struct
import sys
import tempfile
import threading
import time
import urllib.error
import zlib
import urllib.request
from pathlib import Path

import adsbproto as p

HERE = Path(__file__).resolve().parent
DEFAULT_FIXTURE = HERE / "fixtures" / "sthlm.json"
POLL_S = 10.0
WIDE_POLL_S = 60.0   # areas wider than one query (overview): adsb.lol rate-limits
WIDE_KM = 460        # one 250 nm query covers this radius
QUERY_GAP_S = 4.0    # between the queries of one wide update, as the firmware
RATE_LIMITED_S = 120.0  # wait after an HTTP 429, as the firmware
BAUD_CONFIRM_S, BAUD_JUNK = 2.0, 16   # as esp32-fw/src/baud.h
# A new area (a zoom, a pan) is fetched soon, but not sooner than this
# after the last fetch ended: zooming through several steps started a
# wide fetch (7-13 queries) for each and adsb.lol answered 429 (2026-09-30).
# esp32-fw/src/feed.cpp keeps the same gaps.
KICK_GAP_S, KICK_GAP_WIDE_S = 10.0, 30.0
MAX_RANGE_NM = 250

# name: (rssi, password or None for open, unsupported auth)
NETWORKS = {
    "Hemma": (-48, "hunter22", False),
    "Grannen 5G": (-71, "secret123", False),
    "Office-WPA3": (-66, "whatever1", True),
    "Cafe Gratis": (-80, None, False),
    "FarAway": (-92, "farfaraway", False),
}
SCAN_S = 2.0        # the firmware's blocking scan takes 2-4 s
CONNECT_S = 3.0
CONNECT_TIMEOUT_S = 20.0


# --- adsb.lol JSON -> Aircraft (mirrors esp32-fw/src/feed.cpp decode) ---------

def _num(v) -> float | None:
    return float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else None


def decode_json(ac: dict, lat0: float, lon0: float, v1: bool = True
                ) -> tuple[p.Aircraft, float, float] | None:
    """One adsb.lol aircraft -> (Aircraft, lat, lon), or None without a
    position, or (v1 only) outside the +/-327 km a v1 record can hold."""
    lat, lon = _num(ac.get("lat")), _num(ac.get("lon"))
    if lat is None or lon is None:
        return None
    xy = p.project(lat0, lon0, lat, lon)
    if xy is None:
        if v1:
            return None
        xy = (0, 0)   # v2 records carry lat/lon; x/y is unused
    flags = 0
    alt = 0
    baro = ac.get("alt_baro")
    if baro == "ground":
        flags |= p.GROUND
    elif _num(baro) is not None:
        alt = p.lround(_num(baro))
    elif _num(ac.get("alt_geom")) is not None:
        alt = p.lround(_num(ac.get("alt_geom")))
        flags |= p.ALT_GEOM
    track = _num(ac.get("track"))
    if track is None:
        track = _num(ac.get("true_heading"))
    vr = _num(ac.get("baro_rate"))
    if vr is None:
        vr = _num(ac.get("geom_rate"))
    em, sq = ac.get("emergency"), ac.get("squawk")
    if (em and em != "none") or sq in ("7500", "7600", "7700"):
        flags |= p.EMERGENCY
    if ac.get("mlat"):
        flags |= p.MLAT
    hexid = str(ac.get("hex", "0")).lstrip("~")
    try:
        icao = int(hexid[:6], 16) & 0xFFFFFF
    except ValueError:
        icao = 0
    a = p.Aircraft(icao, (ac.get("flight") or ac.get("r") or "").rstrip(), xy[0], xy[1],
                   alt, track or 0.0, _num(ac.get("gs")) or 0.0, flags,
                   p.lround(vr) if vr is not None else 0, ac.get("t") or "")
    return a, lat, lon


def to_v2(a: p.Aircraft, lat: float, lon: float, ac: dict) -> p.Aircraft2:
    """ac: the adsb.lol object, for the registration and squawk"""
    sq = str(ac.get("squawk") or "")
    squawk = int(sq) if len(sq) == 4 and all(c in "01234567" for c in sq) else 0xFFFF
    return p.Aircraft2(a.icao, a.callsign, round(lat * 1e6), round(lon * 1e6), a.alt_ft,
                       a.track_deg, a.gs_kt, a.flags, a.vrate_fpm, a.actype,
                       str(ac.get("r") or ""), squawk)


def within(lat0: float, lon0: float, lat: float, lon: float, radius_km: float) -> bool:
    """Equirectangular distance, good to well under 1% at these ranges."""
    dy = (lat - lat0) * 110.574
    dx = (lon - lon0) * 111.320 * math.cos(math.radians(lat0))
    return dx * dx + dy * dy <= radius_km * radius_km


def query_points(lat0: float, lon0: float, radius_km: float) -> list[tuple[float, float]]:
    """adsb.lol point queries (250 nm = 463 km each) covering the circle: one
    when it fits, else a hexagonal layout with 440 km spacing (a little
    under 463, since degrees of longitude shrink northwards), keeping the
    centres whose query circle reaches the area. 7 queries up to 700 km,
    13 for 900-1000 km. esp32-fw/src/area.cpp does the same."""
    if radius_km <= WIDE_KM:
        return [(lat0, lon0)]
    r = 440.0
    dx, dy = r * math.sqrt(3), r * 1.5
    n = math.ceil(radius_km / dy) + 1
    out = []
    for i in range(-n, n + 1):
        lat = lat0 + i * dy / 110.574
        km_lon = 111.320 * math.cos(math.radians(lat))   # each row at its own latitude
        for j in range(-n - 2, n + 3):
            x = j * dx + (dx / 2 if i % 2 else 0)
            if math.hypot(x, i * dy) <= radius_km + r:
                out.append((lat, lon0 + x / km_lon))
    return out


def select_nearest(planes: list[p.Aircraft]) -> list[p.Aircraft]:
    """Nearest first, capped at 80, like the firmware."""
    return sorted(planes, key=lambda a: a.x * a.x + a.y * a.y)[:p.MAX_AIRCRAFT]


# --- traffic sources ---------------------------------------------------------

# Route lookups (CMD_ROUTE): adsb.lol's service first, adsb.im's (the same
# API) when adsb.lol answers nothing; verified 2026-09-26, when adsb.lol's
# answered 201 with no body and adsb.im's gave routes.
ROUTE_URLS = ("https://api.adsb.lol/api/0/routeset", "https://adsb.im/api/0/routeset")


NO_ROUTE = ("", "", False, (0.0, 0.0), (0.0, 0.0))


# How much more careful after the n-th 429 in a row: 1x, then towards 5x,
# levelling off (user, 2026-09-30): 1 + 4 * (1 - e^-((n - 1) / 2)), in
# hundredths, as esp32-fw/src/ratelimit.h has it; beyond the table, 5x
BACKOFF_100 = (100, 257, 353, 411, 446, 467, 480, 488, 493, 496, 497, 498)


def backoff(strikes: int) -> float:
    if strikes <= 0:
        return 1.0
    return (BACKOFF_100[strikes - 1] if strikes <= len(BACKOFF_100) else 500) / 100


class RateGate:
    """Every request to one host goes through here (user, 2026-09-30:
    never get throttled; if it happens anyway, stop at once and wait).
    Requests are a gap apart: an early one waits its turn, or is refused
    when it may not wait that long. A 429 closes the gate for backoff(n)
    times the pause asked (Retry-After) or expected, n the 429s in a row,
    and widens the gap by the same factor; each request that works takes
    one off n. Thread-safe: the fetch thread and the serial loop share
    it. esp32-fw/src/ratelimit.h is the same."""

    def __init__(self, gap_s: float, clock=time.monotonic, sleep=time.sleep):
        self.base_gap, self.clock, self.sleep = gap_s, clock, sleep
        self.next_ok = float("-inf")
        self.strikes = 0
        self.lock = threading.Lock()

    @property
    def gap(self) -> float:
        return self.base_gap * backoff(self.strikes)

    def wait_s(self) -> float:
        with self.lock:
            return max(0.0, self.next_ok - self.clock())

    def acquire(self, max_wait: float | None = None) -> bool:
        """A slot for one request: waits for it (up to max_wait, by default
        a gap), False if it is further off than that"""
        with self.lock:
            now = self.clock()
            wait = max(0.0, self.next_ok - now)
            if wait > (self.gap if max_wait is None else max_wait):
                return False
            self.next_ok = now + wait + self.gap   # the slot after this one
        if wait:
            self.sleep(wait)
        return True

    def worked(self) -> None:
        """A request that was answered: one strike less"""
        with self.lock:
            self.strikes = max(0, self.strikes - 1)

    def throttled(self, expected_s: float) -> float:
        """A 429: nothing more for backoff(n) * expected_s; returns it"""
        with self.lock:
            self.strikes += 1
            pause = backoff(self.strikes) * expected_s
            self.next_ok = max(self.next_ok, self.clock() + pause)
        return pause

    def restore(self, left_s: float, strikes: int) -> None:
        """An earlier run's pause and strikes"""
        with self.lock:
            self.strikes = strikes
            self.next_ok = max(self.next_ok, self.clock() + left_s)


def retry_after(e: urllib.error.HTTPError) -> float:
    """The pause a 429 asks for (Retry-After, seconds), else ours"""
    try:
        return float(e.headers.get("Retry-After", ""))
    except (TypeError, ValueError, AttributeError):
        return RATE_LIMITED_S


class Throttled(Exception):
    """adsb.lol said 429, or its gate is still closed after one"""

    def __init__(self, pause_s: float):
        super().__init__(f"HTTP 429, rate-limited: quiet for {pause_s:.0f} s")
        self.pause_s = pause_s


# A 429's pause outlives the simulator: restarting it within the pause
# asked adsb.lol again at once and drew another 429 (2026-09-30)
GATE_FILE = Path(tempfile.gettempdir()) / "esp32sim-adsblol-quiet-until"


def remembered_pause() -> tuple[float, int]:
    """(seconds still to wait, 429s in a row) from an earlier run"""
    try:
        until, strikes = GATE_FILE.read_text().split()
        return max(0.0, float(until) - time.time()), int(strikes)
    except (OSError, ValueError):
        return 0.0, 0


def remember_pause(pause_s: float, strikes: int) -> None:
    try:
        GATE_FILE.write_text(f"{time.time() + pause_s:.0f} {strikes}")
    except OSError:
        pass


ADSB_LOL = RateGate(QUERY_GAP_S)   # api.adsb.lol: point queries and routeset alike
ADSB_IM = RateGate(QUERY_GAP_S)    # adsb.im's routeset, the fallback


def gated_get(gate: RateGate, req) -> bytes:
    """One request through its host's gate (waiting a gap at most); raises
    Throttled on a 429, or when the gate is closed further off than that"""
    if not gate.acquire():
        raise Throttled(gate.wait_s())
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            data = r.read()
    except urllib.error.HTTPError as e:
        if e.code == 429:
            pause = gate.throttled(retry_after(e))
            if gate is ADSB_LOL:
                remember_pause(pause, gate.strikes)
            raise Throttled(pause) from e
        raise
    gate.worked()
    if gate is ADSB_LOL and gate.strikes == 0:
        remember_pause(0, 0)
    return data


# routeset takes many planes at once: the airport filter asks for up to
# this many callsigns a request
ROUTE_BATCH = 100


def lookup_routes(planes: list[tuple[str, float, float]]) -> dict:
    """{callsign: (from IATA, to IATA, plausible, from (lat, lon), to (lat, lon))}
    for (callsign, lat, lon) planes, one request per ROUTE_BATCH; unknown
    callsigns map to NO_ROUTE"""
    got = {cs: NO_ROUTE for cs, _, _ in planes}
    for i in range(0, len(planes), ROUTE_BATCH):
        batch = planes[i:i + ROUTE_BATCH]
        body = json.dumps({"planes": [{"callsign": cs, "lat": lat, "lng": lon}
                                      for cs, lat, lon in batch]}).encode()
        for url, gate in zip(ROUTE_URLS, (ADSB_LOL, ADSB_IM)):
            req = urllib.request.Request(url, data=body, headers={
                "Content-Type": "application/json", "User-Agent": "atari-adsb-esp32sim/0.3"})
            try:   # a lookup waits a gap at most, else that host is skipped
                raw = gated_get(gate, req)
            except (OSError, Throttled):
                continue
            if not raw.strip():
                continue
            for e in json.loads(raw):
                ports = e.get("_airports") or []
                if e.get("callsign") in got and len(ports) >= 2:
                    got[e["callsign"]] = (ports[0]["iata"], ports[-1]["iata"], bool(e.get("plausible")),
                                          (ports[0]["lat"], ports[0]["lon"]),
                                          (ports[-1]["lat"], ports[-1]["lon"]))
            break
    return got


def lookup_route(callsign: str, lat: float, lon: float):
    """(from IATA, to IATA, plausible, from (lat, lon), to (lat, lon)), or
    NO_ROUTE when unknown"""
    return lookup_routes([(callsign, lat, lon)])[callsign]


# A recording is replayed from its start every 10 minutes: moved on along
# their tracks for longer, its aircraft drift out of the area and thin out.
REPLAY_S = 600.0


class FixtureFeed:
    """A recorded response, moved along each aircraft's track at its ground
    speed, so the display animates without a network. Routes come from
    routes.json beside it, looked up once for its callsigns."""

    def __init__(self, path: Path, clock=time.monotonic):
        self.ac = json.loads(Path(path).read_text())["ac"]
        routes, ports = Path(path).with_name("routes.json"), Path(path).with_name("airports.json")
        self.known = json.loads(routes.read_text())["routes"] if routes.exists() else {}
        self.airports = json.loads(ports.read_text())["airports"] if ports.exists() else {}
        self.clock = clock
        self.t0 = clock()
        self.describe = (f"recorded data: {Path(path).name}, {len(self.ac)} aircraft, replayed every "
                         f"{REPLAY_S / 60:g} min (--live for adsb.lol)")

    def route(self, callsign: str, lat: float, lon: float):
        r = self.known.get(callsign)
        if not r:
            return NO_ROUTE
        return (r["from"], r["to"], r["plausible"], tuple(self.airports.get(r["from"], (0.0, 0.0))),
                tuple(self.airports.get(r["to"], (0.0, 0.0))))

    def routes(self, planes: list[tuple[str, float, float]]) -> dict:
        return {cs: self.route(cs, lat, lon) for cs, lat, lon in planes}

    def moved(self):
        """The recorded aircraft, each moved along its track."""
        dt_h = ((self.clock() - self.t0) % REPLAY_S) / 3600.0
        for ac in self.ac:
            ac = dict(ac)
            gs, trk = _num(ac.get("gs")), _num(ac.get("track"))
            lat, lon = _num(ac.get("lat")), _num(ac.get("lon"))
            if None not in (gs, trk, lat, lon) and ac.get("alt_baro") != "ground":
                d_nm = gs * dt_h
                ac["lat"] = lat + d_nm * math.cos(math.radians(trk)) / 60.0
                ac["lon"] = lon + d_nm * math.sin(math.radians(trk)) / (
                    60.0 * math.cos(math.radians(lat)))
            yield ac

    def snapshot2(self, lat0: float, lon0: float, radius_km: float) -> list[p.Aircraft2]:
        out = []
        for ac in self.moved():
            got = decode_json(ac, lat0, lon0, v1=False)
            if got and within(lat0, lon0, got[1], got[2], radius_km):
                out.append(to_v2(*got, ac))
        return out

    def snapshot(self, lat0: float, lon0: float, range_dam: int) -> list[p.Aircraft]:
        dt_h = ((self.clock() - self.t0) % REPLAY_S) / 3600.0
        out = []
        for ac in self.ac:
            ac = dict(ac)
            gs, trk = _num(ac.get("gs")), _num(ac.get("track"))
            lat, lon = _num(ac.get("lat")), _num(ac.get("lon"))
            if None not in (gs, trk, lat, lon) and ac.get("alt_baro") != "ground":
                d_nm = gs * dt_h
                ac["lat"] = lat + d_nm * math.cos(math.radians(trk)) / 60.0
                ac["lon"] = lon + d_nm * math.sin(math.radians(trk)) / (
                    60.0 * math.cos(math.radians(lat)))
            got = decode_json(ac, lat0, lon0)
            if got and got[0].x ** 2 + got[0].y ** 2 <= range_dam ** 2:
                out.append(got[0])
        return select_nearest(out)


def feed_error(e: Exception) -> str:
    """The Atari's status line text for a failed fetch (docs/errors.md 2x),
    as the firmware words it"""
    if isinstance(e, Throttled):
        return "ERR: 21 Feed: HTTP 429, rate-limited"
    if isinstance(e, urllib.error.HTTPError):
        return "ERR: 21 Feed: HTTP 429, rate-limited" if e.code == 429 else f"ERR: 22 Feed: HTTP {e.code}"
    if isinstance(e, ValueError):   # json.JSONDecodeError, a missing "ac"
        return f"ERR: 24 Feed: JSON {e}"
    if isinstance(e, OSError):      # URLError, timeouts, DNS, TLS
        return f"ERR: 23 Feed: {getattr(e, 'reason', e)}"
    return f"ERR: 20 Feed: {e}"


class LiveFeed:
    describe = "live data from adsb.lol"
    threaded = True   # network waits must not hold up the serial link

    def __init__(self, record: Path | None = None):
        self.record = record

    def route(self, callsign: str, lat: float, lon: float):
        return lookup_route(callsign, lat, lon)

    def routes(self, planes: list[tuple[str, float, float]]) -> dict:
        return lookup_routes(planes)

    def snapshot2(self, lat0: float, lon0: float, radius_km: float) -> list[p.Aircraft2]:
        seen: dict[str, dict] = {}
        points = query_points(lat0, lon0, radius_km)
        for lat, lon in points:
            nm = min(max(math.ceil(radius_km / 1.852), 1), MAX_RANGE_NM)
            url = f"https://api.adsb.lol/v2/point/{lat:.4f}/{lon:.4f}/{nm}"
            req = urllib.request.Request(url, headers={"User-Agent": "atari-adsb-esp32sim/0.1"})
            # the gate spaces the queries; a 429 ends the whole update here
            for ac in json.loads(gated_get(ADSB_LOL, req))["ac"]:
                seen[ac.get("hex", "")] = ac
        out = []
        for ac in seen.values():
            got = decode_json(ac, lat0, lon0, v1=False)
            if got and within(lat0, lon0, got[1], got[2], radius_km):
                out.append(to_v2(*got, ac))
        return out

    def snapshot(self, lat0: float, lon0: float, range_dam: int) -> list[p.Aircraft]:
        nm = min(max(math.ceil(range_dam * 10 / 1852), 1), MAX_RANGE_NM)
        url = f"https://api.adsb.lol/v2/point/{lat0:.4f}/{lon0:.4f}/{nm}"
        req = urllib.request.Request(url, headers={"User-Agent": "atari-adsb-esp32sim/0.1"})
        raw = gated_get(ADSB_LOL, req)
        if self.record:
            self.record.write_bytes(raw)
        out = [g[0] for ac in json.loads(raw)["ac"] if (g := decode_json(ac, lat0, lon0))]
        return select_nearest(out)


# --- the map store (CMD_MAPLIST, CMD_GETMAP) ---------------------------------

def map_name(data: bytes, fallback: str) -> bytes:
    """The NAME trailer's text (PROTOCOL.md), else the file name"""
    tail = data[-64:]
    for i in range(len(tail) - 4):
        if tail[i:i + 4] == b"NAME" and tail[i + 4] <= 40 and i + 5 + tail[i + 4] == len(tail):
            return tail[i + 5:]
    return fallback.encode("ascii", "replace")[:40]


class MapStore:
    """.MAP files in a folder, as the ESP32's map store holds them: ids in
    name order, windows of MAPDATA frames"""

    def __init__(self, folder: Path | None):
        self.files: list[tuple[p.MapEntry, bytes]] = []
        if folder is None:
            return
        for path in sorted(folder.glob("*.[Mm][Aa][Pp]")):
            data = path.read_bytes()
            if data[:4] != b"AMAP":
                continue
            self.files.append((p.MapEntry(0, len(data), zlib.crc32(data), map_name(data, path.stem)), data))
        self.files.sort(key=lambda f: f[0].name)
        for i, (e, _) in enumerate(self.files):
            e.id = i
        self.describe = (f"maps: {len(self.files)} in {folder}: " +
                         ", ".join(e.name.decode("latin-1") for e, _ in self.files))

    def maplist(self, first: int) -> bytes:
        page = [e for e, _ in self.files[first:first + p.MAPLIST_MAX]]
        return p.maplist_frame(len(self.files), first, page)

    def window(self, mid: int, offset: int, length: int) -> list[bytes] | None:
        if mid >= len(self.files) or offset >= self.files[mid][0].size:
            return None
        data = self.files[mid][1][offset:offset + min(length, p.MAP_WINDOW)]
        return [p.mapdata_frame(mid, offset + i, data[i:i + p.MAPDATA_MAX])
                for i in range(0, len(data), p.MAPDATA_MAX)]


def default_maps() -> Path | None:
    """The map pack (dist/pack/, make mappack) or dist/ in the repository;
    esp32-fw/data/ or atari-prg/ on the share"""
    here = Path(__file__).resolve().parent
    root = here.parents[1]
    for d in (root / "dist" / "pack", root / "dist", root / "esp32-fw" / "data", root / "atari-prg"):
        if d.is_dir() and any(d.glob("*.[Mm][Aa][Pp]")):
            return d
    return None


def log_line(msg: str) -> None:
    """One log line with the time of day: "14:03:07 esp32sim: ..." """
    print(f"{time.strftime('%H:%M:%S')} esp32sim: {msg}", file=sys.stderr, flush=True)


# --- transports --------------------------------------------------------------

class FdTransport:
    """Read and write file descriptors (FIFOs, a pty master, a tty)."""

    def __init__(self, rfd: int, wfd: int):
        self.rfd, self.wfd = rfd, wfd
        os.set_blocking(rfd, False)

    def read(self, timeout: float) -> bytes:
        r, _, _ = select.select([self.rfd], [], [], timeout)
        if not r:
            return b""
        try:
            return os.read(self.rfd, 4096)
        except BlockingIOError:
            return b""

    def write(self, data: bytes) -> None:
        view = memoryview(data)
        while view:
            n = os.write(self.wfd, view)
            view = view[n:]


def fifo_transport(fifo_in: str, fifo_out: str) -> FdTransport:
    """Hatari reads rs232-in and writes rs232-out. Opening both FIFOs
    read-write means neither side blocks waiting for the other to open."""
    for f in (fifo_in, fifo_out):
        if not os.path.exists(f):
            os.mkfifo(f)
    wfd = os.open(fifo_in, os.O_RDWR)
    rfd = os.open(fifo_out, os.O_RDWR)
    return FdTransport(rfd, wfd)


class FileTransport:
    """Two plain files, for emulators that cannot open a FIFO or a COM
    port (Hatari for Windows): we append replies to the file Hatari reads
    as RS-232 input and follow the file it writes as RS-232 output. Both
    are emptied at start."""

    def __init__(self, to_atari: str, from_atari: str):
        for f in (to_atari, from_atari):
            open(f, "wb").close()
        self.w = open(to_atari, "ab", buffering=0)
        self.r = open(from_atari, "rb", buffering=0)

    def read(self, timeout: float) -> bytes:
        data = self.r.read(4096)
        if not data:
            time.sleep(timeout)
        return data or b""

    def write(self, data: bytes) -> None:
        self.w.write(data)


def pty_transport() -> FdTransport:
    import tty
    master, slave = os.openpty()
    tty.setraw(slave)
    log_line(f"pty at {os.ttyname(slave)}")
    return FdTransport(master, master)


def serial_transport(dev: str, baud: int) -> FdTransport:
    try:
        import serial  # pyserial: also works on Windows COM ports

        port = serial.Serial(dev, baud, timeout=0)

        class PySerial:
            def read(self, timeout: float) -> bytes:
                end = time.monotonic() + timeout
                while True:
                    data = port.read(4096)
                    if data or time.monotonic() >= end:
                        return data
                    time.sleep(0.01)

            def write(self, data: bytes) -> None:
                port.write(data)

            def set_baud(self, rate: int) -> None:   # CMD_SETBAUD
                port.flush()   # the BAUD answer leaves at the old rate
                port.baudrate = rate

        return PySerial()  # type: ignore[return-value]
    except ImportError:
        import termios
        import tty
        fd = os.open(dev, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(fd)
        attrs = termios.tcgetattr(fd)
        attrs[2] &= ~(termios.CRTSCTS | termios.PARENB | termios.CSTOPB)
        termios.tcsetattr(fd, termios.TCSANOW, attrs)

        class Tty(FdTransport):
            def set_baud(self, rate: int) -> None:   # CMD_SETBAUD
                termios.tcdrain(fd)   # the BAUD answer leaves at the old rate
                a = termios.tcgetattr(fd)
                a[4] = a[5] = getattr(termios, f"B{rate}")
                termios.tcsetattr(fd, termios.TCSANOW, a)

        t = Tty(fd, fd)
        t.set_baud(baud)
        return t


# --- the simulated ESP32 -----------------------------------------------------

CMD_NAMES = {p.CMD_HELLO: "HELLO", p.CMD_SCAN: "SCAN", p.CMD_CONNECT: "CONNECT",
             p.CMD_SETCENTER: "SETCENTER", p.CMD_GETCONFIG: "GETCONFIG", p.CMD_FORGET: "FORGET",
             p.CMD_SETAREA: "SETAREA", p.CMD_ROUTE: "ROUTE",
             p.CMD_FILTER: "FILTER", p.CMD_SETBAUD: "SETBAUD", p.CMD_MAPLIST: "MAPLIST",
             p.CMD_GETMAP: "GETMAP"}
FRAME_NAMES = {p.AIRCRAFT: "AIRCRAFT", p.STATUS: "STATUS", p.HELLO: "HELLO",
               p.SCAN_RESULT: "SCAN_RESULT", p.WIFI_RESULT: "WIFI_RESULT", p.CONFIG: "CONFIG",
               p.AIRCRAFT2: "AIRCRAFT2", p.ROUTE: "ROUTE", p.BAUD: "BAUD", p.MAPLIST: "MAPLIST",
               p.MAPDATA: "MAPDATA"}


def banner() -> str:
    return (f"protocol {p.VERSION} (AIRCRAFT2 records of {p.RECORD2_SIZE} bytes, up to "
            f"{p.PART_MAX} a part); ADSB.PRG must speak the same: its status line shows its "
            f"protocol at start")


class Sim:
    def __init__(self, transport, feed, config: p.Config, poll_s: float = POLL_S,
                 clock=time.monotonic, log=None, scan_s: float = SCAN_S,
                 wide_poll_s: float = WIDE_POLL_S,
                 connect_s: float = CONNECT_S, connect_timeout_s: float = CONNECT_TIMEOUT_S,
                 verbose: bool = False, maps: MapStore | None = None, bad_crc: int | None = None):
        self.t = transport
        self.bad_crc = bad_crc   # the frame (1-based) sent with a broken CRC, for tests
        self.sent = 0
        self.feed = feed
        self.cfg = config
        self.poll_s = poll_s
        self.wide_poll_s = wide_poll_s
        self.clock = clock
        self.log = log or log_line
        self.verbose = verbose
        self.maps = maps or MapStore(None)
        self.parser = p.Parser()
        self.seen = (0, 0, {})   # crc errors, skipped bytes, foreign frames already reported
        self.next_poll = 0.0
        self.update_no = 0
        self.scan_s, self.connect_s, self.connect_timeout_s = scan_s, connect_s, connect_timeout_s
        self.scan_due: float | None = None
        # (due time, ssid, password) of the connect attempt in progress
        self.attempt: tuple[float, str, str] | None = None
        # the network that worked last, restored when an attempt fails
        self.stored = (config.ssid, config.ip) if config.state != p.STATE_NO_WIFI else None
        self.filter = ""   # CMD_FILTER: an IATA code, "" for every aircraft
        self.route_cache: dict[str, tuple[str, str]] = {}   # callsign: (from, to), "" unknown
        self.baud = 19200            # CMD_SETBAUD
        self.baud_pending = None     # when the rate changed, until a frame follows
        self.baud_mark = 0           # parser.skipped at the last frame
        self.last_end, self.last_wide = float("-inf"), False   # when the last network fetch ended
        self.limited = False   # ... and whether adsb.lol answered 429
        self.feed_status = ""  # the STATUS for the feed's current error, repeated on HELLO
        self.fetching = False   # a threaded feed's fetch is running
        self.fetched = None     # ... and its (args, aircraft or exception) when done

    def send(self, data: bytes) -> None:
        if self.verbose:
            self.log(f"-> {FRAME_NAMES.get(data[3], hex(data[3]))} {len(data)} bytes: "
                     f"{data[:24].hex(' ')}{' ...' if len(data) > 24 else ''}")
        self.sent += 1
        if self.sent == self.bad_crc:   # the last byte is the CRC's low byte
            data = data[:-1] + bytes([data[-1] ^ 0xFF])
            self.log(f"-> frame {self.sent} sent with a broken CRC (--bad-crc)")
        self.t.write(data)

    def start(self) -> None:
        left, strikes = remembered_pause() if getattr(self.feed, "threaded", False) else (0.0, 0)
        ADSB_LOL.restore(left, strikes)   # the back-off carries over too
        if left:   # still inside a 429's pause from an earlier run
            self.next_poll = self.clock() + left
            self.limited = True
            self.feed_status = "ERR: 21 Feed: HTTP 429, rate-limited"
            self.cfg.state = p.STATE_FETCH_ERROR
            self.log(f"adsb.lol asked for a pause in an earlier run: {left:.0f} s left, no requests till then")
        self.log(banner())
        self.log(getattr(self.feed, "describe", "no traffic feed"))
        self.log(getattr(self.maps, "describe", "maps: none (--maps DIR)"))
        self.send(p.hello_frame(self.cfg.lat6, self.cfg.lon6, self.cfg.range_dam))

    def handle(self, ftype: int, payload: bytes) -> None:
        name = CMD_NAMES.get(ftype, f"unknown command 0x{ftype:02x}")
        detail, quiet = "", False
        if ftype in (p.CMD_SETAREA, p.CMD_SETCENTER) and len(payload) >= 10:
            lat6, lon6, r = struct.unpack_from(">iiH", payload)
            detail = f" {lat6 / 1e6:.4f} {lon6 / 1e6:.4f} " + (f"{r} km" if ftype == p.CMD_SETAREA
                                                               else f"{r / 100:g} km")
        if ftype == p.CMD_ROUTE and p.decode_route_cmd(payload):
            detail = " " + p.decode_route_cmd(payload)[0]
        if ftype == p.CMD_GETMAP and p.decode_getmap(payload):
            mid, off, n = p.decode_getmap(payload)
            detail = f" map {mid} bytes {off}-{off + n}"
            quiet = off and not self.verbose   # one line per map, not per window
        if not quiet:
            self.log(f"<- {name}{detail} ({len(payload)} bytes)")
        if ftype in (p.CMD_HELLO, p.CMD_GETCONFIG):
            self.send(self.cfg.frame())
            if self.cfg.state == p.STATE_FETCH_ERROR and self.feed_status:
                self.send(p.status_frame(self.feed_status))   # why: sent before the Atari listened
        elif ftype == p.CMD_SCAN:
            self.scan_due = self.clock() + self.scan_s
        elif ftype == p.CMD_CONNECT:
            self.cmd_connect(payload)
        elif ftype == p.CMD_SETCENTER:
            self.cmd_setcenter(payload)
        elif ftype == p.CMD_SETAREA:
            self.cmd_setarea(payload)
        elif ftype == p.CMD_ROUTE:
            self.cmd_route(payload)
        elif ftype == p.CMD_FILTER:
            self.cmd_filter(payload)
        elif ftype == p.CMD_SETBAUD:
            self.cmd_setbaud(payload)
        elif ftype == p.CMD_MAPLIST:
            self.send(self.maps.maplist(struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else 0))
        elif ftype == p.CMD_GETMAP:
            got = p.decode_getmap(payload)
            frames = self.maps.window(*got) if got else None
            if frames is None:
                self.send(p.status_frame(p.MAP_UNKNOWN))
            for f in frames or []:
                self.send(f)
        elif ftype == p.CMD_FORGET:
            self.attempt = None
            self.stored = None
            self.cfg.state, self.cfg.ssid, self.cfg.ip = p.STATE_NO_WIFI, "", "0.0.0.0"
            self.send(self.cfg.frame())
        else:
            self.send(p.status_frame(f"ERR: 44 Unknown command 0x{ftype:02X}"))

    def cmd_connect(self, payload: bytes) -> None:
        if self.attempt:
            self.send(p.wifi_result_frame(p.WIFI_OTHER, detail="Cancelled by a new request"))
            self.attempt = None
        creds = p.decode_connect(payload)
        if creds is None:
            self.send(p.wifi_result_frame(p.WIFI_OTHER, detail="Malformed connect request"))
            return
        ssid, password = creds
        if 0 < len(password) < 8:
            self.send(p.wifi_result_frame(p.WIFI_BAD_PASSWORD,
                                          detail="Password must be 8-63 characters"))
            return
        wait = self.connect_timeout_s if ssid == "FarAway" else self.connect_s
        self.attempt = (self.clock() + wait, ssid, password)
        self.cfg.state = p.STATE_CONNECTING
        self.cfg.ssid, self.cfg.ip = ssid, "0.0.0.0"

    def settle_connect(self) -> None:
        _, ssid, password = self.attempt
        self.attempt = None
        net = NETWORKS.get(ssid)
        if net is None:
            status, detail = p.WIFI_NOT_FOUND, "Network not found"
        elif ssid == "FarAway":
            status, detail = p.WIFI_TIMEOUT, "No answer from network"
        elif (net[1] or "") != password:
            status, detail = p.WIFI_BAD_PASSWORD, "Wrong password"
        else:
            status, detail = p.WIFI_OK, f"Connected to {ssid}"
        if status == p.WIFI_OK:
            self.stored = (ssid, "192.168.1.42")
        if self.stored:
            self.cfg.state = p.STATE_ONLINE
            self.cfg.ssid, self.cfg.ip = self.stored
        else:
            self.cfg.state, self.cfg.ssid, self.cfg.ip = p.STATE_NO_WIFI, "", "0.0.0.0"
        self.send(p.wifi_result_frame(status, self.cfg.ip if status == p.WIFI_OK else "0.0.0.0",
                                      detail))
        if status == p.WIFI_OK:
            self.send(p.status_frame(f"Online: {ssid} {self.cfg.ip}"))
            self.send(p.hello_frame(self.cfg.lat6, self.cfg.lon6, self.cfg.range_dam))
            self.soon()

    def cmd_setarea(self, payload: bytes) -> None:
        ok = len(payload) >= 10
        if ok:
            lat6, lon6, radius = struct.unpack_from(">iiH", payload)
            ok = -90_000_000 <= lat6 <= 90_000_000 and -180_000_000 <= lon6 <= 180_000_000 \
                and 10 <= radius <= 1000
        if ok:
            self.cfg.lat6, self.cfg.lon6, self.cfg.area_km = lat6, lon6, radius
            self.soon()
        else:
            self.send(p.status_frame("ERR: 41 Area rejected: out of range"))
        self.send(self.cfg.frame())

    def cmd_route(self, payload: bytes) -> None:
        got = p.decode_route_cmd(payload)
        if got is None:
            self.send(p.status_frame("ERR: 42 Route request malformed"))
            return
        cs, lat6, lon6 = got
        try:
            origin, dest, plausible, o_ll, d_ll = self.feed.route(cs, lat6 / 1e6, lon6 / 1e6)
        except Exception as e:  # network trouble: unknown, not a crash
            self.log(f"route lookup for {cs} failed: {e}")
            origin, dest, plausible, o_ll, d_ll = NO_ROUTE
        self.log(f"-> ROUTE {cs}: " + (f"{origin}-{dest}{'' if plausible else ' (not plausible)'}"
                                        if origin else "unknown"))
        self.send(p.route_frame(cs, origin, dest, plausible, o_ll, d_ll))

    def cmd_setbaud(self, payload: bytes) -> None:
        """Answered at the old rate, then the port switches (a serial port or
        pty; FIFOs and files have no rate). esp32-fw/src/baud.cpp's rules
        bring it back to 19200 if the Atari does not follow."""
        want = struct.unpack(">I", payload[:4])[0] if len(payload) >= 4 else 0
        got = want if want in p.BAUD_RATES else 0
        self.send(p.baud_frame(got))
        if not got or got == self.baud:
            return
        self.set_rate(got)
        self.baud_pending = self.clock()
        self.baud_mark = self.parser.skipped

    def set_rate(self, rate: int) -> None:
        self.baud = rate
        setter = getattr(self.t, "set_baud", None)
        self.log(f"link: {rate} baud" + ("" if setter else " (nominal: this transport has no rate)"))
        if setter:
            setter(rate)

    def check_baud(self) -> None:
        if self.baud == 19200:
            return
        late = self.baud_pending is not None and self.clock() - self.baud_pending > BAUD_CONFIRM_S
        if late or self.parser.skipped - self.baud_mark >= BAUD_JUNK:
            self.log("link: back to 19200 baud (" + ("no frame after the switch" if late else
                                                     "garbage: the Atari probes at 19200") + ")")
            self.set_rate(19200)
            self.baud_pending = None
            self.baud_mark = self.parser.skipped

    def cmd_filter(self, payload: bytes) -> None:
        code = p.decode_filter_cmd(payload)
        if code is None:
            self.send(p.status_frame("ERR: 43 Filter request malformed"))
            return
        self.filter = code
        self.soon()   # the filtered traffic soon, not at the next update
        self.send(p.status_frame(f"Showing {code} only" if code else "Showing all aircraft"))

    def filtered(self, planes: list) -> list:
        """The aircraft from or to the filter's airport; routes are looked up
        in batches for callsigns not seen before, and kept"""
        todo = list({a.callsign: (a.callsign, a.lat6 / 1e6, a.lon6 / 1e6) for a in planes
                     if a.callsign and a.callsign not in self.route_cache}.values())
        if todo:
            if len(self.route_cache) > 4000:   # a day of callsigns: start over
                self.route_cache.clear()
            try:
                got = self.feed.routes(todo)
            except Exception as e:  # network trouble: asked again next update
                self.log(f"route lookups failed: {e}")
                got = {}
            for cs, r in got.items():
                self.route_cache[cs] = (r[0], r[1])
            self.log(f"-> looked up {len(todo)} route(s) for the {self.filter} filter")
        return [a for a in planes if self.filter in self.route_cache.get(a.callsign, ("", ""))]

    def cmd_setcenter(self, payload: bytes) -> None:
        ok = len(payload) >= 10
        if ok:
            lat6, lon6, rng = struct.unpack_from(">iiH", payload)
            ok = -90_000_000 <= lat6 <= 90_000_000 and -180_000_000 <= lon6 <= 180_000_000 \
                and 1 <= rng <= 20000
        if ok:
            self.cfg.lat6, self.cfg.lon6, self.cfg.range_dam = lat6, lon6, rng
            self.soon()
        else:
            self.send(p.status_frame("ERR: 40 Centre rejected: out of range"))
        self.send(self.cfg.frame())

    def report_input(self) -> None:
        """What the parser could not use, said once per change"""
        pr = self.parser
        crc, skipped, foreign = self.seen
        for v, n in pr.foreign.items():
            if foreign.get(v) != n:
                self.log(f"WARNING: {n} frame(s) from the Atari in protocol {v}; this simulator "
                         f"speaks {p.VERSION}. Use the ADSB.PRG and esp32sim.py from one build.")
        if pr.crc_errors != crc:
            self.log(f"WARNING: {pr.crc_errors} frame(s) from the Atari with a bad CRC")
        if pr.skipped - skipped >= 64:   # a few stray bytes are normal at start
            self.log(f"WARNING: {pr.skipped} bytes from the Atari that are not frames")
            skipped = pr.skipped
        self.seen = (pr.crc_errors, skipped, dict(pr.foreign))

    def step(self, timeout: float = 0.1) -> None:
        for ftype, payload in self.parser.feed(self.t.read(timeout)):
            self.baud_pending, self.baud_mark = None, self.parser.skipped
            self.handle(ftype, payload)
        self.check_baud()
        self.take_fetched()
        self.report_input()
        now = self.clock()
        if self.scan_due is not None and now >= self.scan_due:
            self.scan_due = None
            self.send(p.scan_frame([p.Network(n, rssi, pw is not None, bad)
                                    for n, (rssi, pw, bad) in NETWORKS.items()]))
        if self.attempt and now >= self.attempt[0]:
            self.settle_connect()
        if self.cfg.state in (p.STATE_ONLINE, p.STATE_FETCH_ERROR) and now >= self.next_poll:
            wide = self.cfg.area_km > WIDE_KM
            self.next_poll = now + (self.wide_poll_s if wide else self.poll_s)
            self.poll()

    def soon(self) -> None:
        """Fetch for a new area or filter: now, or once the gap after the
        last network fetch has passed (a recording has no gap)"""
        if not getattr(self.feed, "threaded", False):
            self.next_poll = 0.0
            return
        if self.limited:   # after a 429 the full pause holds
            return
        gap = KICK_GAP_WIDE_S if self.last_wide else KICK_GAP_S
        self.next_poll = min(self.next_poll, max(self.clock(), self.last_end + gap))

    def fetch(self, area_km: int, lat6: int, lon6: int, range_dam: int):
        """The aircraft (filtered, when a filter is set: its route lookups
        run here too, off the serial loop for a live feed)"""
        if area_km:
            planes = self.feed.snapshot2(lat6 / 1e6, lon6 / 1e6, area_km)
            return self.filtered(planes) if self.filter else planes
        return self.feed.snapshot(lat6 / 1e6, lon6 / 1e6, range_dam)

    def poll(self) -> None:
        args = (self.cfg.area_km, self.cfg.lat6, self.cfg.lon6, self.cfg.range_dam)
        if not getattr(self.feed, "threaded", False):
            try:
                self.deliver(args, self.fetch(*args))
            except Exception as e:  # network trouble must not kill the sim
                self.deliver(args, e)
            return
        if self.fetching:
            return

        def run():
            try:
                got = self.fetch(*args)
            except Exception as e:
                got = e
            self.fetched = (args, got)
        self.fetching = True
        threading.Thread(target=run, daemon=True).start()

    def take_fetched(self) -> None:
        if self.fetched is None:
            return
        args, got = self.fetched
        self.fetched = None
        self.fetching = False
        # the pause counts from the end of a fetch: a wide one takes ~40 s
        wide = args[0] > WIDE_KM
        self.last_end, self.last_wide = self.clock(), wide
        self.limited = isinstance(got, Throttled)
        self.next_poll = self.clock() + (self.wide_poll_s if wide else self.poll_s)
        self.deliver(args, got)

    def deliver(self, args, planes) -> None:
        if isinstance(planes, Exception):
            e = planes
            self.log(f"feed error: {e}")
            if isinstance(e, Throttled):   # nothing until the gate opens again
                self.next_poll = self.clock() + e.pause_s
                self.log(f"adsb.lol rate limit: next try in {e.pause_s:.0f} s")
            status = feed_error(e)[:64]
            if self.cfg.state != p.STATE_FETCH_ERROR or status != self.feed_status:
                self.send(p.status_frame(status))
            self.feed_status = status
            self.cfg.state = p.STATE_FETCH_ERROR
            return
        if args != (self.cfg.area_km, self.cfg.lat6, self.cfg.lon6, self.cfg.range_dam):
            # The view moved while fetching: send these anyway (positions are
            # lat/lon, the Atari places them), and fetch the new area soon.
            # Dropping them left the Atari without traffic while zooming.
            self.soon()
        if self.cfg.state == p.STATE_FETCH_ERROR:
            self.send(p.status_frame("Feed restored"))
        self.feed_status = ""
        self.cfg.state = p.STATE_ONLINE
        if args[0]:   # v2: every aircraft in the area, in parts (filtered in fetch)
            frames = p.aircraft2_frames(planes, self.update_no)
            for f in frames:
                self.send(f)
            self.log(f"-> update {self.update_no}: {len(planes)} aircraft"
                     f"{' from or to ' + self.filter if self.filter else ''} within {args[0]} km "
                     f"of {args[1] / 1e6:.4f} {args[2] / 1e6:.4f}, {len(frames)} AIRCRAFT2 "
                     f"part(s), {sum(map(len, frames))} bytes, protocol {p.VERSION}")
            self.update_no = (self.update_no + 1) & 0xFFFF
        else:
            f = p.aircraft_frame(planes)
            self.send(f)
            self.log(f"-> {len(planes)} aircraft as v1 AIRCRAFT ({len(f)} bytes): no SETAREA from "
                     f"the Atari yet")

    def restart(self) -> None:
        """As a feed that restarts in mid-session (the Pi's flightradar, or an
        ESP32 after a reset): back to the area it started with, then HELLO."""
        self.cfg.lat6, self.cfg.lon6, self.cfg.area_km = self.boot_area
        self.log("restart: back to the start-up area, HELLO")
        self.send(p.hello_frame(self.cfg.lat6, self.cfg.lon6, self.cfg.range_dam))

    def run(self, duration: float | None = None, restart_after: float | None = None) -> None:
        self.boot_area = (self.cfg.lat6, self.cfg.lon6, self.cfg.area_km)
        self.start()
        restart_at = None if restart_after is None else self.clock() + restart_after
        end = None if duration is None else self.clock() + duration
        while end is None or self.clock() < end:
            self.step()
            if restart_at is not None and self.clock() >= restart_at:
                restart_at = None
                self.restart()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    how = ap.add_mutually_exclusive_group(required=True)
    how.add_argument("--serial", metavar="DEV", help="serial device, e.g. /dev/ttyUSB0 or COM3")
    how.add_argument("--pty", action="store_true", help="create a pseudo-terminal")
    how.add_argument("--fifo-in", metavar="PATH", help="FIFO Hatari reads (its --rs232-in)")
    how.add_argument("--file-in", metavar="PATH",
                     help="plain file Hatari reads (its RS-232 input), e.g. on Windows")
    ap.add_argument("--fifo-out", metavar="PATH", help="FIFO Hatari writes (its --rs232-out)")
    ap.add_argument("--file-out", metavar="PATH", help="plain file Hatari writes (its RS-232 output)")
    ap.add_argument("--baud", type=int, default=19200)
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--fixture", type=Path, default=DEFAULT_FIXTURE,
                     help="recorded adsb.lol JSON to replay (default: %(default)s)")
    src.add_argument("--live", action="store_true", help="poll the live adsb.lol API")
    ap.add_argument("--record", type=Path, help="with --live, save each response here")
    ap.add_argument("--lat", type=float, default=59.3293)
    ap.add_argument("--lon", type=float, default=18.0686)
    ap.add_argument("--range-km", type=float, default=200.0)
    ap.add_argument("--area", type=int, metavar="KM",
                    help="start in v2 area mode: every aircraft within KM of --lat/--lon")
    ap.add_argument("--interval", type=float, default=POLL_S, help="seconds between frames")
    ap.add_argument("--wide-interval", type=float, default=WIDE_POLL_S,
                    help=f"seconds between updates for areas wider than {WIDE_KM} km")
    ap.add_argument("--duration", type=float, help="exit after this many seconds")
    ap.add_argument("--restart-after", type=float, metavar="S",
                    help="act as a feed that restarts after S seconds: back to the start-up area, HELLO")
    ap.add_argument("-v", "--verbose", action="store_true",
                    help="log every frame sent, with its first bytes in hex")
    ap.add_argument("--maps", type=Path, default=default_maps(),
                    help=".MAP files the Atari can download (default: %(default)s)")
    ap.add_argument("--time-scale", type=float, default=1.0, metavar="X",
                    help="move the recorded aircraft X times faster than real time (tests)")
    ap.add_argument("--bad-crc", type=int, metavar="N",
                    help="send the Nth frame (from 1) with a broken CRC, for the Atari's link counters")
    ap.add_argument("--no-wifi", action="store_true",
                    help="start unconfigured, as a fresh ESP32 would, for the setup screens")
    a = ap.parse_args(argv)

    if a.fifo_in and not a.fifo_out:
        ap.error("--fifo-in needs --fifo-out")
    if a.serial:
        t = serial_transport(a.serial, a.baud)
    elif a.file_in:
        if not a.file_out:
            ap.error("--file-in needs --file-out")
        t = FileTransport(a.file_in, a.file_out)
    elif a.pty:
        t = pty_transport()
    else:
        t = fifo_transport(a.fifo_in, a.fifo_out)
    scale = a.time_scale
    feed = LiveFeed(a.record) if a.live else FixtureFeed(a.fixture, clock=lambda: time.monotonic() * scale)
    if a.no_wifi:
        cfg = p.Config(p.STATE_NO_WIFI, round(a.lat * 1e6), round(a.lon * 1e6),
                       min(round(a.range_km * 100), 20000))
    else:
        cfg = p.Config(p.STATE_ONLINE, round(a.lat * 1e6), round(a.lon * 1e6),
                       min(round(a.range_km * 100), 20000), "192.168.1.42", "Hemma")
    cfg.area_km = a.area or 0
    Sim(t, feed, cfg, a.interval, wide_poll_s=a.wide_interval, verbose=a.verbose,
        maps=MapStore(a.maps), bad_crc=a.bad_crc).run(a.duration, a.restart_after)
    return 0


if __name__ == "__main__":
    sys.exit(main())
