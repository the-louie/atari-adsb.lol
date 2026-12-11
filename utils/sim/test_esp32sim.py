"""esp32sim.py: JSON decoding like the firmware, the feed cap, dead
reckoning, and the command/poll loop over a fake transport."""
import math
import os
import tempfile
import threading
import struct
import time
import unittest
from pathlib import Path

import adsbproto as p
import esp32sim as sim

FIX = Path(__file__).resolve().parent / "fixtures"


# 429 pauses are remembered in a file across runs: never the real one here
import tempfile as _tempfile  # noqa: E402
sim.GATE_FILE = Path(_tempfile.mkdtemp()) / "quiet-until"


class FakeTransport:
    def __init__(self):
        self.inbox = b""
        self.out = b""

    def read(self, timeout):
        data, self.inbox = self.inbox, b""
        return data

    def write(self, data):
        self.out += data


class Clock:
    def __init__(self):
        self.t = 1000.0

    def __call__(self):
        return self.t


class Decode(unittest.TestCase):
    def test_fields_like_firmware(self):
        ac = {"hex": "~4ca7b2", "flight": "SAS1432 ", "t": "A20N", "lat": 59.65, "lon": 17.95,
              "alt_baro": 36000, "gs": 450.0, "track": 270.0, "baro_rate": -1200,
              "emergency": "none", "squawk": "7700", "mlat": ["lat"]}
        a, _, _ = sim.decode_json(ac, 59.3293, 18.0686)
        self.assertEqual((a.icao, a.callsign, a.actype), (0x4CA7B2, "SAS1432", "A20N"))
        self.assertEqual(a.flags, p.EMERGENCY | p.MLAT)
        self.assertEqual((a.x, a.y), p.project(59.3293, 18.0686, 59.65, 17.95))

    def test_ground_geom_and_fallbacks(self):
        a, _, _ = sim.decode_json({"hex": "1", "r": "SE-ROM", "lat": 59.3, "lon": 18.0,
                                   "alt_baro": "ground"}, 59.3293, 18.0686)
        self.assertEqual((a.callsign, a.flags, a.alt_ft), ("SE-ROM", p.GROUND, 0))
        a, _, _ = sim.decode_json({"hex": "1", "lat": 59.3, "lon": 18.0, "alt_geom": 5000,
                                   "true_heading": 90, "geom_rate": 800}, 59.3293, 18.0686)
        self.assertEqual((a.alt_ft, a.flags, a.track_deg, a.vrate_fpm),
                         (5000, p.ALT_GEOM, 90, 800))
        self.assertIsNone(sim.decode_json({"hex": "1"}, 59.3293, 18.0686))


class Feed(unittest.TestCase):
    def test_cap_nearest_80(self):
        planes = [p.Aircraft(i, x=(i * 37) % 200 - 100, y=i * 3) for i in range(120)]
        got = sim.select_nearest(planes)
        self.assertEqual(len(got), 80)
        d = [a.x * a.x + a.y * a.y for a in got]
        self.assertEqual(d, sorted(d))
        self.assertLessEqual(max(d), min(a.x * a.x + a.y * a.y for a in planes if a not in got))

    def test_projection_limit_drops_far_aircraft(self):
        # 250 nm reaches beyond the +/-327 km an int16 in decametres can hold
        f = sim.FixtureFeed(FIX / "sthlm-250nm.json", Clock())
        planes = f.snapshot(59.3293, 18.0686, 32767)
        self.assertLess(len(planes), 88)
        self.assertTrue(all(abs(a.x) <= 32767 and abs(a.y) <= 32767 for a in planes))

    def test_dead_reckoning_moves_along_track(self):
        clock = Clock()
        f = sim.FixtureFeed(FIX / "sthlm.json", clock)
        before = {a.icao: a for a in f.snapshot(59.3293, 18.0686, 32767)}
        clock.t += 60
        after = {a.icao: a for a in f.snapshot(59.3293, 18.0686, 32767)}
        moved = [i for i in before if i in after and before[i].gs_kt > 100
                 and (before[i].x, before[i].y) != (after[i].x, after[i].y)]
        self.assertTrue(moved)
        i = moved[0]
        dist_m = 10 * ((after[i].x - before[i].x) ** 2 + (after[i].y - before[i].y) ** 2) ** 0.5
        want_m = before[i].gs_kt * 1852 / 60
        self.assertAlmostEqual(dist_m / want_m, 1.0, delta=0.05)


class Loop(unittest.TestCase):
    def make(self):
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sthlm.json", clock), p.Config(p.STATE_ONLINE),
                    poll_s=6, clock=clock, log=lambda m: None)
        return s, t, clock

    def test_hello_config_and_polling(self):
        s, t, clock = self.make()
        s.start()
        t.inbox = b"\x00" + p.frame(p.CMD_HELLO)
        s.step()
        frames = p.Parser().feed(t.out)
        self.assertEqual([f[0] for f in frames], [p.HELLO, p.CONFIG, p.AIRCRAFT])
        self.assertEqual(p.Config.decode(frames[1][1]).state, p.STATE_ONLINE)
        t.out = b""
        clock.t += 3
        s.step()
        self.assertEqual(t.out, b"")          # not yet
        clock.t += 3
        s.step()
        self.assertEqual([f[0] for f in p.Parser().feed(t.out)], [p.AIRCRAFT])

    def test_restart_goes_back_to_the_start_area_and_says_hello(self):
        s, t, clock = self.make()
        s.boot_area = (s.cfg.lat6, s.cfg.lon6, s.cfg.area_km)
        s.start()
        area = struct.pack(">iiH", 57708870, 11974560, 150)
        t.inbox = b"\x00" + p.frame(p.CMD_SETAREA, area)
        s.step()
        self.assertEqual((s.cfg.lat6, s.cfg.area_km), (57708870, 150))
        t.out = b""
        s.restart()
        self.assertEqual((s.cfg.lat6, s.cfg.lon6, s.cfg.area_km), s.boot_area)
        self.assertEqual([f[0] for f in p.Parser().feed(t.out)], [p.HELLO])

    def test_unknown_command_answered(self):
        s, t, _ = self.make()
        s.cfg.state = p.STATE_NO_WIFI          # no polling noise
        t.inbox = p.frame(0x9F)
        s.step()
        [(ft, pl)] = p.Parser().feed(t.out)
        self.assertEqual((ft, pl), (p.STATUS, b"ERR: 44 Unknown command 0x9F"))

    def test_feed_error_and_recovery(self):
        s, t, clock = self.make()

        class Broken:
            fail = True

            def snapshot(self, *a):
                if self.fail:
                    raise OSError("no route")
                return []
        s.feed = Broken()
        s.step()
        self.assertEqual(s.cfg.state, p.STATE_FETCH_ERROR)
        self.assertIn(b"no route", t.out)
        s.feed.fail = False
        clock.t += 6
        t.out = b""
        s.step()
        self.assertEqual([f[0] for f in p.Parser().feed(t.out)], [p.STATUS, p.AIRCRAFT])
        self.assertEqual(s.cfg.state, p.STATE_ONLINE)


class Setup(unittest.TestCase):
    def make(self, state=p.STATE_NO_WIFI):
        t, clock = FakeTransport(), Clock()
        cfg = p.Config(state, ssid="Hemma" if state else "", ip="192.168.1.42" if state else "0.0.0.0")
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sthlm.json", clock), cfg, clock=clock,
                    log=lambda m: None)
        return s, t, clock

    def send(self, s, t, data):
        t.out = b""
        t.inbox = data
        s.step()

    def frames(self, t):
        return p.Parser().feed(t.out)

    def test_scan_after_delay_sorted(self):
        s, t, clock = self.make()
        self.send(s, t, p.frame(p.CMD_SCAN))
        self.assertEqual(t.out, b"")
        clock.t += sim.SCAN_S
        s.step()
        [(ft, pl)] = self.frames(t)
        nets = p.decode_scan(pl)
        self.assertEqual(ft, p.SCAN_RESULT)
        self.assertEqual(nets[0].ssid, "Hemma")
        self.assertEqual([n.rssi for n in nets], sorted((n.rssi for n in nets), reverse=True))
        self.assertTrue(next(n for n in nets if n.ssid == "Office-WPA3").unsupported)
        self.assertFalse(next(n for n in nets if n.ssid == "Cafe Gratis").encrypted)

    def test_connect_ok_goes_online_and_polls(self):
        s, t, clock = self.make()
        self.send(s, t, p.connect_cmd("Hemma", "hunter22"))
        self.assertEqual(s.cfg.state, p.STATE_CONNECTING)
        self.send(s, t, p.frame(p.CMD_GETCONFIG))
        self.assertEqual(p.Config.decode(self.frames(t)[0][1]).state, p.STATE_CONNECTING)
        clock.t += sim.CONNECT_S
        t.out = b""
        s.step()
        types = [f[0] for f in self.frames(t)]
        self.assertEqual(types, [p.WIFI_RESULT, p.STATUS, p.HELLO, p.AIRCRAFT])
        res = self.frames(t)[0][1]
        self.assertEqual(res[:5], bytes([p.WIFI_OK, 192, 168, 1, 42]))
        self.assertEqual((s.cfg.state, s.cfg.ssid), (p.STATE_ONLINE, "Hemma"))

    def test_connect_failures(self):
        for ssid, pw, want in [("Hemma", "wrongpass", p.WIFI_BAD_PASSWORD),
                               ("Nowhere", "whatever1", p.WIFI_NOT_FOUND),
                               ("FarAway", "farfaraway", p.WIFI_TIMEOUT)]:
            s, t, clock = self.make()
            self.send(s, t, p.connect_cmd(ssid, pw))
            clock.t += sim.CONNECT_TIMEOUT_S
            t.out = b""
            s.step()
            [(ft, pl)] = self.frames(t)
            self.assertEqual((ft, pl[0]), (p.WIFI_RESULT, want), ssid)
            self.assertEqual(s.cfg.state, p.STATE_NO_WIFI)

    def test_failure_keeps_working_network(self):
        s, t, clock = self.make(p.STATE_ONLINE)
        self.send(s, t, p.connect_cmd("Hemma", "wrongpass"))
        clock.t += sim.CONNECT_S
        s.step()
        self.assertEqual((s.cfg.state, s.cfg.ssid), (p.STATE_ONLINE, "Hemma"))

    def test_short_password_and_malformed_rejected_at_once(self):
        s, t, _ = self.make()
        self.send(s, t, p.connect_cmd("Hemma", "short"))
        self.assertEqual(self.frames(t)[0][1][0], p.WIFI_BAD_PASSWORD)
        self.send(s, t, p.frame(p.CMD_CONNECT, b"\x05ab"))
        self.assertEqual(self.frames(t)[0][1][0], p.WIFI_OTHER)

    def test_open_network_and_superseded_attempt(self):
        s, t, clock = self.make()
        self.send(s, t, p.connect_cmd("Hemma", "hunter22"))
        self.send(s, t, p.connect_cmd("Cafe Gratis", ""))
        self.assertEqual(self.frames(t)[0][1][0], p.WIFI_OTHER)   # first one cancelled
        clock.t += sim.CONNECT_S
        t.out = b""
        s.step()
        self.assertEqual(self.frames(t)[0][1][0], p.WIFI_OK)

    def test_setcenter_and_forget(self):
        s, t, _ = self.make(p.STATE_ONLINE)
        self.send(s, t, p.setcenter_cmd(57_708_870, 11_974_560, 15000))
        types = [f[0] for f in self.frames(t)]
        self.assertIn(p.CONFIG, types)
        self.assertEqual((s.cfg.lat6, s.cfg.range_dam), (57_708_870, 15000))
        self.send(s, t, p.setcenter_cmd(91_000_000, 0, 100))
        self.assertEqual([f[0] for f in self.frames(t)], [p.STATUS, p.CONFIG])
        self.assertEqual(s.cfg.lat6, 57_708_870)
        self.send(s, t, p.frame(p.CMD_FORGET))
        c = p.Config.decode(self.frames(t)[0][1])
        self.assertEqual((c.state, c.ssid), (p.STATE_NO_WIFI, ""))


class Area(unittest.TestCase):
    def test_fixture_replays_every_ten_minutes(self):
        clock = Clock()
        f = sim.FixtureFeed(FIX / "sweden.json", clock)
        start = [(a["lat"], a["lon"]) for a in f.moved()]
        clock.t += 300
        self.assertNotEqual([(a["lat"], a["lon"]) for a in f.moved()], start)
        clock.t += sim.REPLAY_S - 300
        self.assertEqual([(a["lat"], a["lon"]) for a in f.moved()], start)
        self.assertIn("recorded data", f.describe)

    def test_route_from_the_fixture(self):
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sweden.json", clock), p.Config(p.STATE_ONLINE),
                    clock=clock, log=lambda m: None)
        s.next_poll = 1e9   # no traffic in the way
        t.inbox = p.route_cmd("KLM59U", 58687000, 14700000) + p.route_cmd("NOSUCH1", 0, 0)
        s.step()
        got = [pl for ft, pl in p.Parser().feed(t.out) if ft == p.ROUTE]
        self.assertEqual(got[0][:17], b"KLM59U  AMS ARN " + bytes([p.ROUTE_KNOWN | p.ROUTE_PLAUSIBLE]))
        ams_lat, ams_lon, arn_lat, arn_lon = struct.unpack(">iiii", got[0][17:])
        self.assertTrue(52 < ams_lat / 1e6 < 53 and 4 < ams_lon / 1e6 < 5)          # Schiphol
        self.assertTrue(59 < arn_lat / 1e6 < 60 and 17 < arn_lon / 1e6 < 18)        # Arlanda
        self.assertEqual(got[1], b"NOSUCH1 " + b" " * 8 + b"\x00" + bytes(16))

    def test_airport_filter(self):
        t, clock = FakeTransport(), Clock()
        feed = sim.FixtureFeed(FIX / "sweden.json", clock)
        asked = []
        routes = feed.routes
        feed.routes = lambda planes: asked.append(len(planes)) or routes(planes)
        s = sim.Sim(t, feed, p.Config(p.STATE_ONLINE), clock=clock, log=lambda m: None)

        def update(cmd):
            t.out = b""
            t.inbox = cmd
            s.step()
            frames = p.Parser().feed(t.out)
            planes = [a for ft, pl in frames if ft == p.AIRCRAFT2 for a in p.decode_aircraft2(pl)[4]]
            return [pl for ft, pl in frames if ft == p.STATUS], planes

        _, every = update(p.setarea_cmd(62000000, 16000000, 900))
        status, arn = update(p.filter_cmd("ARN"))
        self.assertEqual(status, [b"Showing ARN only"])
        self.assertTrue(0 < len(arn) < len(every))
        self.assertTrue(all("ARN" in feed.route(a.callsign, 0, 0)[:2] for a in arn))
        self.assertEqual(asked, [len({a.callsign for a in every if a.callsign})])   # one batch
        clock.t += 60
        update(b"")
        self.assertEqual(len(asked), 1)                                              # cached
        status, again = update(p.filter_cmd(""))
        self.assertEqual((status, len(again)), ([b"Showing all aircraft"], len(every)))

    def test_map_store(self):
        import zlib
        dist = Path(__file__).resolve().parents[2] / "dist"
        store = sim.MapStore(dist)
        names = [e.name for e, _ in store.files]
        self.assertIn(b"Sweden", names)
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sthlm.json", clock), p.Config(p.STATE_ONLINE),
                    clock=clock, log=lambda m: None, maps=store)
        s.next_poll = 1e9
        t.inbox = p.maplist_cmd(0)
        s.step()
        (ft, pl), = p.Parser().feed(t.out)
        total, first, entries = p.decode_maplist(pl)
        self.assertEqual((ft, total, first, [e.name for e in entries]), (p.MAPLIST, len(names), 0, names))
        sweden = next(e for e in entries if e.name == b"Sweden")
        # the whole file, window by window, as the Atari asks for it
        got, off = b"", 0
        while off < sweden.size:
            t.out, t.inbox = b"", p.getmap_cmd(sweden.id, off, p.MAP_WINDOW)
            s.step()
            for ft, pl in p.Parser().feed(t.out):
                mid, at, data = p.decode_mapdata(pl)
                self.assertEqual((ft, mid, at), (p.MAPDATA, sweden.id, off))
                got += data
                off += len(data)
        self.assertEqual((len(got), zlib.crc32(got)), (sweden.size, sweden.crc))
        t.out, t.inbox = b"", p.getmap_cmd(99, 0, 10)
        s.step()
        self.assertEqual(p.Parser().feed(t.out), [(p.STATUS, p.MAP_UNKNOWN.encode())])

    def test_setbaud(self):
        t, clock, logs = FakeTransport(), Clock(), []
        rates = []
        t.set_baud = rates.append
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sthlm.json", clock), p.Config(p.STATE_ONLINE),
                    clock=clock, log=logs.append)
        s.next_poll = 1e9
        t.inbox = p.setbaud_cmd(9600)
        s.step()
        self.assertEqual(p.Parser().feed(t.out), [(p.BAUD, bytes(4))])   # refused
        t.out, t.inbox = b"", p.setbaud_cmd(115200)
        s.step()
        self.assertEqual(p.Parser().feed(t.out), [(p.BAUD, (115200).to_bytes(4, "big"))])
        self.assertEqual(rates, [115200])
        clock.t += 1
        t.inbox = p.frame(p.CMD_HELLO, b"")     # the Atari follows: confirmed
        s.step()
        clock.t += 60
        s.step()
        self.assertEqual(rates, [115200])
        t.inbox = bytes(range(1, 17))           # 16 bytes of garbage: the Atari restarted
        s.step()
        self.assertEqual(rates, [115200, 19200])
        t.inbox = p.setbaud_cmd(38400)          # switched, and nothing follows
        s.step()
        clock.t += 3
        s.step()
        self.assertEqual(rates, [115200, 19200, 38400, 19200])
        self.assertTrue(any("no frame after the switch" in m for m in logs))

    def test_feed_errors_are_numbered(self):   # docs/errors.md 2x
        import json
        import urllib.error
        http = lambda c: urllib.error.HTTPError("u", c, "x", {}, None)
        self.assertTrue(sim.feed_error(http(429)).startswith("ERR: 21 "))
        self.assertEqual(sim.feed_error(http(503)), "ERR: 22 Feed: HTTP 503")
        self.assertTrue(sim.feed_error(urllib.error.URLError("no DNS")).startswith("ERR: 23 Feed: no DNS"))
        self.assertTrue(sim.feed_error(TimeoutError("timed out")).startswith("ERR: 23 "))
        try:
            json.loads("{")
        except ValueError as e:
            self.assertTrue(sim.feed_error(e).startswith("ERR: 24 "))
        self.assertTrue(sim.feed_error(KeyError("ac")).startswith("ERR: 20 "))

    def test_zooming_during_a_live_fetch(self):
        """A result for an area the Atari has left is still sent, and new
        areas wait KICK_GAP after a fetch instead of hammering adsb.lol"""
        class Slow:
            threaded = True
            starts: list = []

            def snapshot2(self, lat, lon, km):
                Slow.starts.append((clock.t, km))
                return [p.Aircraft2(icao=1, callsign="SAS1", lat6=int(lat * 1e6), lon6=int(lon * 1e6))]
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, Slow(), p.Config(p.STATE_ONLINE, area_km=900), clock=clock, log=lambda m: None)

        def settle():
            for _ in range(200):
                if s.fetched:
                    break
                time.sleep(0.005)
        s.step()                                    # the 900 km fetch starts
        t.inbox = p.setarea_cmd(59000000, 18000000, 400)
        s.step()                                    # the Atari zoomed meanwhile
        settle()
        s.step()
        self.assertTrue(any(ft == p.AIRCRAFT2 for ft, _ in p.Parser().feed(t.out)))   # sent anyway
        self.assertEqual(len(Slow.starts), 1)
        clock.t += sim.KICK_GAP_WIDE_S - 1          # the gap after a wide fetch: not yet
        s.step()
        self.assertEqual(len(Slow.starts), 1)
        clock.t += 2
        s.step()
        settle()
        self.assertEqual(Slow.starts[1][1], 400)    # then the new area
        s.step()
        for km in (300, 200, 100):                  # three zoom steps at once
            t.inbox = p.setarea_cmd(59000000, 18000000, km)
            s.step()
        self.assertEqual(len(Slow.starts), 2)       # none within KICK_GAP_S of the last
        clock.t += sim.KICK_GAP_S + 1
        s.step()
        settle()
        self.assertEqual((len(Slow.starts), Slow.starts[2][1]), (3, 100))   # one fetch, the last area

    def test_rate_limit_backs_off(self):
        pause = sim.RATE_LIMITED_S   # the first 429: 1x the expected pause

        class Limited:
            threaded = True
            calls = 0

            def snapshot2(self, *a):   # as LiveFeed does when adsb.lol says 429
                Limited.calls += 1
                raise sim.Throttled(pause)
        t, clock, logs = FakeTransport(), Clock(), []
        s = sim.Sim(t, Limited(), p.Config(p.STATE_ONLINE, area_km=1000), clock=clock, log=logs.append)
        s.step()
        for _ in range(100):   # the fetch thread
            if s.fetched:
                break
            time.sleep(0.01)
        s.step()
        self.assertEqual(s.cfg.state, p.STATE_FETCH_ERROR)
        self.assertEqual(s.next_poll, clock.t + pause)
        self.assertTrue(any("rate limit" in m for m in logs))
        self.assertIn(b"ERR: 21 Feed: HTTP 429", t.out)   # the STATUS for the Atari says why
        clock.t += 30
        s.step()
        self.assertEqual(Limited.calls, 1)   # still waiting
        t.inbox = p.setarea_cmd(59000000, 18000000, 900)   # a zoom does not cut the pause short
        s.step()
        self.assertEqual(s.next_poll, clock.t - 30 + pause)

    def test_feed_error_repeated_on_hello(self):
        """The reason for a feed error went out before ADSB.PRG listened:
        a HELLO gets it again after CONFIG"""
        class Down:
            threaded = False

            def snapshot2(self, *a):
                raise sim.Throttled(180.0)
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, Down(), p.Config(p.STATE_ONLINE, area_km=300), clock=clock, log=lambda m: None)
        s.step()
        t.out, t.inbox = b"", p.frame(p.CMD_HELLO, b"")
        s.step()
        frames = p.Parser().feed(t.out)
        self.assertEqual(frames[0][0], p.CONFIG)
        self.assertEqual(p.Config.decode(frames[0][1]).state, p.STATE_FETCH_ERROR)
        self.assertEqual(frames[1], (p.STATUS, b"ERR: 21 Feed: HTTP 429, rate-limited"))

    def test_pause_remembered_across_runs(self):
        """A 429 in one run keeps the next run quiet for what is left"""
        sim.ADSB_LOL = sim.RateGate(sim.QUERY_GAP_S)
        sim.remember_pause(100.0, 3)   # kept to the whole second, with the strikes
        try:
            class Live:
                threaded = True
                calls = 0

                def snapshot2(self, *a):
                    Live.calls += 1
                    return []
            t, clock, logs = FakeTransport(), Clock(), []
            s = sim.Sim(t, Live(), p.Config(p.STATE_ONLINE, area_km=300), clock=clock, log=logs.append)
            s.start()
            s.step()
            self.assertEqual(Live.calls, 0)
            self.assertTrue(95 < s.next_poll - clock.t <= 101 and 95 < sim.ADSB_LOL.wait_s() <= 101)
            self.assertTrue(any("earlier run" in m for m in logs))
            self.assertEqual(sim.ADSB_LOL.strikes, 3)
            t.out, t.inbox = b"", p.frame(p.CMD_HELLO, b"")
            s.step()
            self.assertIn((p.STATUS, b"ERR: 21 Feed: HTTP 429, rate-limited"), p.Parser().feed(t.out))
        finally:
            sim.GATE_FILE.unlink()
            sim.ADSB_LOL = sim.RateGate(sim.QUERY_GAP_S)

    def test_rate_gate(self):
        """Requests to a host at least a gap apart; a 429 closes the gate
        for backoff(n) times the pause (Retry-After, else ours), 1x rising
        towards 5x, and widens the gap alike; answers wind it down"""
        now, slept = [100.0], []

        def sleep(d):
            slept.append(d)
            now[0] += d
        g = sim.RateGate(4.0, clock=lambda: now[0], sleep=sleep)
        self.assertTrue(g.acquire() and g.acquire())        # the second waits its turn
        self.assertEqual(slept, [4.0])
        self.assertFalse(g.acquire(max_wait=1.0))           # 4 s off: refused, not waited for
        now[0] += 4
        self.assertEqual(g.throttled(120.0), 120.0)         # the first 429: 1x
        self.assertEqual(g.wait_s(), 120.0)
        self.assertFalse(g.acquire())                       # shut: further off than a gap
        now[0] += 120
        self.assertEqual(g.throttled(120.0), 120.0 * 2.57)  # the second in a row: 2.57x
        self.assertEqual(g.gap, 4.0 * 2.57)                 # and slower requests after
        for n in range(3, 20):
            g.throttled(120.0)
        self.assertEqual(g.throttled(120.0), 600.0)         # levels off at 5x
        self.assertEqual([sim.backoff(n) for n in (0, 1, 2, 3, 6, 12, 13, 99)],
                         [1.0, 1.0, 2.57, 3.53, 4.67, 4.98, 5.0, 5.0])
        for _ in range(19):
            g.worked()
        self.assertEqual((g.strikes, g.gap), (1, 4.0))      # one strike left: 1x
        g.worked()
        g.worked()
        self.assertEqual(g.strikes, 0)
        import urllib.error
        e = urllib.error.HTTPError("u", 429, "x", {"Retry-After": "30"}, None)
        self.assertEqual(sim.retry_after(e), 30.0)
        self.assertEqual(sim.retry_after(urllib.error.HTTPError("u", 429, "x", {}, None)), sim.RATE_LIMITED_S)

    def test_backoff_as_the_firmware(self):
        """esp32-fw/src/ratelimit.h's table is esp32sim's, and both follow
        1 + 4 * (1 - e^-((n - 1) / 2))"""
        import math
        import re
        h = (Path(__file__).resolve().parents[2] / "esp32-fw/src/ratelimit.h").read_text()
        fw = tuple(int(x) for x in re.search(r"t\[\] = \{([^}]*)\}", h).group(1).split(","))
        self.assertEqual(fw, sim.BACKOFF_100)
        self.assertEqual(sim.BACKOFF_100,
                         tuple(round(100 * (1 + 4 * (1 - math.exp(-(n - 1) / 2)))) for n in range(1, 13)))

    def test_live_feed_stops_at_the_first_429(self):
        """A 1000 km update is 13 queries: the first 429 ends it, no retries,
        and nothing more goes to adsb.lol while the gate is shut"""
        import urllib.error
        import urllib.request
        calls = []

        def urlopen(req, timeout=10):
            calls.append(req.full_url)
            raise urllib.error.HTTPError(req.full_url, 429, "Too Many Requests", {}, None)
        real, gate = urllib.request.urlopen, sim.ADSB_LOL
        urllib.request.urlopen = urlopen
        sim.ADSB_LOL = sim.RateGate(0.0)
        try:
            with self.assertRaises(sim.Throttled) as got:
                sim.LiveFeed().snapshot2(62.2, 17.5, 1000)
            self.assertEqual(len(calls), 1)
            self.assertEqual(got.exception.pause_s, sim.RATE_LIMITED_S)   # the first: 1x
            with self.assertRaises(sim.Throttled):              # the gate is shut: not even asked
                sim.LiveFeed().snapshot2(62.2, 17.5, 1000)
            self.assertEqual(len(calls), 1)
            self.assertEqual(sim.lookup_route("SAS1", 59, 18), sim.NO_ROUTE)   # lol shut: adsb.im only
            self.assertEqual([u for u in calls[1:] if "adsb.lol" in u], [])
        finally:
            urllib.request.urlopen, sim.ADSB_LOL = real, gate

    def test_setarea_switches_to_multipart_v2(self):
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sweden.json", clock), p.Config(p.STATE_ONLINE),
                    clock=clock, log=lambda m: None)
        t.inbox = p.setarea_cmd(62000000, 16000000, 900)
        s.step()
        frames = p.Parser().feed(t.out)
        self.assertEqual(frames[0][0], p.CONFIG)
        self.assertEqual(p.Config.decode(frames[0][1]).area_km, 900)
        parts = [p.decode_aircraft2(pl) for ft, pl in frames if ft == p.AIRCRAFT2]
        self.assertGreater(len(parts), 1)                     # more than 70 aircraft
        self.assertEqual({pt[1] for pt in parts}, {len(parts)})
        self.assertEqual([pt[0] for pt in parts], list(range(len(parts))))
        planes = [a for pt in parts for a in pt[4]]
        self.assertGreater(len(planes), 100)
        self.assertTrue(all(sim.within(62, 16, a.lat6 / 1e6, a.lon6 / 1e6, 900) for a in planes))
        t.out = b""
        clock.t += sim.POLL_S
        s.step()
        self.assertEqual(t.out, b"")        # 900 km is wide: every 25 s, not 6
        clock.t += sim.WIDE_POLL_S
        s.step()
        self.assertEqual(p.decode_aircraft2(p.Parser().feed(t.out)[0][1])[2], 1)   # next update

    def test_small_area_and_rejects(self):
        t, clock = FakeTransport(), Clock()
        s = sim.Sim(t, sim.FixtureFeed(FIX / "sweden.json", clock), p.Config(p.STATE_ONLINE),
                    clock=clock, log=lambda m: None)
        t.inbox = p.setarea_cmd(59329300, 18068600, 50)
        s.step()
        parts = [p.decode_aircraft2(pl) for ft, pl in p.Parser().feed(t.out) if ft == p.AIRCRAFT2]
        self.assertEqual(len(parts), 1)
        t.out = b""
        t.inbox = p.setarea_cmd(59329300, 18068600, 5)
        s.step()
        self.assertEqual(p.Parser().feed(t.out)[0][0], p.STATUS)
        self.assertEqual(s.cfg.area_km, 50)

    def test_query_points_cover_the_area(self):
        self.assertEqual(sim.query_points(59.3, 18.0, 300), [(59.3, 18.0)])
        for radius, most in ((500, 7), (700, 7), (900, 13), (1000, 13)):
            pts = sim.query_points(62.0, 16.0, radius)
            self.assertLessEqual(len(pts), most)
            # every point of the area is within 463 km of some query centre
            for i in range(-40, 41):
                for j in range(-40, 41):
                    lat = 62 + i * radius / 40 / 110.574
                    lon = 16 + j * radius / 40 / (111.32 * math.cos(math.radians(lat)))
                    if sim.within(62, 16, lat, lon, radius):
                        self.assertTrue(any(sim.within(q[0], q[1], lat, lon, 463) for q in pts),
                                        (radius, lat, lon))


class Fifo(unittest.TestCase):
    def test_fifo_pair_round_trip(self):
        d = tempfile.mkdtemp()
        fin, fout = os.path.join(d, "in"), os.path.join(d, "out")
        t = sim.fifo_transport(fin, fout)
        # Play Hatari: write a command to rs232-out, read the reply from rs232-in
        w = os.open(fout, os.O_WRONLY)
        r = os.open(fin, os.O_RDONLY | os.O_NONBLOCK)
        os.write(w, p.frame(p.CMD_GETCONFIG))
        s = sim.Sim(t, None, p.Config(p.STATE_NO_WIFI), log=lambda m: None)
        s.step(timeout=1)
        [(ft, _)] = p.Parser().feed(os.read(r, 4096))
        self.assertEqual(ft, p.CONFIG)


if __name__ == "__main__":
    unittest.main()
