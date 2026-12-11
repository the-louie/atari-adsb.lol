"""Unit tests for adsbproto.py:  python3 -m unittest discover -s proxy"""
import struct
import unittest

import adsbproto as p


class Codec(unittest.TestCase):
    def test_crc_check_value(self):
        self.assertEqual(p.crc16(b"123456789"), 0x29B1)

    def test_fixed_getconfig_frame(self):
        # Same vector as atari-prg/tests/host/test_proto.c
        self.assertEqual(p.frame(p.CMD_GETCONFIG), bytes([0x41, 0x44, 3, 0x84, 0, 0, 0x2B, 0x06]))

    def test_map_frames(self):
        entries = [p.MapEntry(0, 432881, 0xDEADBEEF, b"Europe"), p.MapEntry(1, 320009, 7, b"Sweden")]
        (ft, pl), = p.Parser().feed(p.maplist_frame(2, 0, entries))
        self.assertEqual(ft, p.MAPLIST)
        self.assertEqual(p.decode_maplist(pl), (2, 0, entries))
        (ft, pl), = p.Parser().feed(p.getmap_cmd(1, 8192, 4096))
        self.assertEqual((ft, p.decode_getmap(pl)), (p.CMD_GETMAP, (1, 8192, 4096)))
        (ft, pl), = p.Parser().feed(p.mapdata_frame(1, 8192, b"AMAP" * 256))
        self.assertEqual((ft, p.decode_mapdata(pl)), (p.MAPDATA, (1, 8192, b"AMAP" * 256)))
        self.assertLessEqual(len(p.mapdata_frame(1, 0, bytes(p.MAPDATA_MAX))), p.MAX_FRAME)
        big = [p.MapEntry(i, 1, 2, b"x" * 40) for i in range(p.MAPLIST_MAX)]
        self.assertLessEqual(len(p.maplist_frame(200, 0, big)), p.MAX_FRAME)

    def test_route_frames(self):
        [(t, pl)] = p.Parser().feed(p.route_cmd("SAS579", 58903931, 16698486))
        self.assertEqual((t, len(pl)), (p.CMD_ROUTE, 16))
        self.assertEqual(p.decode_route_cmd(pl), ("SAS579", 58903931, 16698486))
        [(t, pl)] = p.Parser().feed(p.route_frame("SAS579", "ARN", "CDG", True, (59.6519, 17.9186),
                                                  (49.0128, 2.55)))
        self.assertEqual((t, pl[:17]), (p.ROUTE, b"SAS579  ARN CDG \x03"))
        self.assertEqual(struct.unpack(">iiii", pl[17:]), (59651900, 17918600, 49012800, 2550000))

    def test_foreign_version_counted_not_returned(self):
        old = bytearray(p.frame(p.CMD_GETCONFIG))
        old[2] = 1   # the CRC does not cover the version byte
        par = p.Parser()
        self.assertEqual(par.feed(bytes(old) + p.frame(p.CMD_HELLO)), [(p.CMD_HELLO, b"")])
        self.assertEqual((par.foreign, par.crc_errors), ({1: 1}, 0))

    def test_resync(self):
        good = p.setcenter_cmd(59329300, -18068600, 20000)
        bad = bytearray(good)
        bad[-1] ^= 1
        par = p.Parser()
        self.assertEqual(par.feed(b"\x00AAD\x01" + bytes(bad)), [])
        got = par.feed(good + good[:5])
        self.assertEqual(len(got), 1)
        self.assertEqual(got[0][0], p.CMD_SETCENTER)
        self.assertEqual(par.crc_errors, 1)
        self.assertEqual(par.feed(good[5:]), [(p.CMD_SETCENTER, good[6:-2])])

    def test_oversize_rejected(self):
        with self.assertRaises(ValueError):
            p.frame(p.AIRCRAFT, bytes(2041))
        self.assertEqual(len(p.frame(p.AIRCRAFT, bytes(2040))), 2048)


class Aircraft(unittest.TestCase):
    def test_record_layout(self):
        a = p.Aircraft(0x4ACA12, "SAS1432", -1234, 5678, 36000, 270, 450, p.MLAT, -1200, "A20N")
        rec = a.encode()
        self.assertEqual(len(rec), p.RECORD_SIZE)
        # Same bytes as esp32-fw/test/test_host.cpp checks
        self.assertEqual(rec[:3], bytes([0x4A, 0xCA, 0x12]))
        self.assertEqual(rec[3:11], b"SAS1432 ")
        self.assertEqual(rec[15:17], (1440).to_bytes(2, "big"))
        self.assertEqual(rec[17], 192)
        self.assertEqual(rec[18], 113)
        self.assertEqual(rec[19], p.MLAT | p.DESCEND)
        self.assertEqual(rec[20], 256 - 12)
        self.assertEqual(rec[21:], b"A20N")

    def test_frame_round_trip(self):
        planes = [p.Aircraft(i, f"T{i}", i * 10, -i * 10, i * 1000, i, i * 4, 0, 0, "B738")
                  for i in range(80)]
        f = p.aircraft_frame(planes + planes, age_s=3)
        self.assertEqual(len(f), 6 + 3 + 80 * 25 + 2)
        [(t, pl)] = p.Parser().feed(f)
        age, got = p.decode_aircraft(pl)
        self.assertEqual((t, age, len(got)), (p.AIRCRAFT, 3, 80))
        self.assertEqual(got[5].callsign, "T5")
        self.assertEqual(got[5].x, 50)


class V2(unittest.TestCase):
    def test_record_layout(self):
        a = p.Aircraft2(0x4ACA12, "SAS1432", 59648490, 17928829, 36000, 270, 450, p.MLAT, -1200, "A20N",
                        "SE-ROH", 1234)
        rec = a.encode()
        self.assertEqual(len(rec), p.RECORD2_SIZE)
        self.assertEqual(rec[11:15], (59648490).to_bytes(4, "big"))
        self.assertEqual(rec[15:19], (17928829).to_bytes(4, "big"))
        self.assertEqual(rec[19:21], (1440).to_bytes(2, "big"))
        self.assertEqual(rec[21:25], bytes([192, 113, p.MLAT | p.DESCEND, 256 - 12]))
        self.assertEqual(rec[25:29], b"A20N")
        self.assertEqual(rec[29:], b"SE-ROH  " + (1234).to_bytes(2, "big"))
        self.assertEqual((p.Aircraft2.decode(rec).reg, p.Aircraft2.decode(rec).squawk), ("SE-ROH", 1234))
        self.assertEqual(p.Aircraft2(1).encode()[37:], b"\xff\xff")   # no squawk
        self.assertEqual(p.Aircraft2.decode(rec).lat6, 59648490)
        west = p.Aircraft2(1, lat6=-1, lon6=-20000000).encode()
        self.assertEqual(p.Aircraft2.decode(west).lon6, -20000000)

    def test_multipart_update(self):
        planes = [p.Aircraft2(i + 1, f"T{i}", 55000000 + i * 1000, 12000000) for i in range(150)]
        frames = p.aircraft2_frames(planes, update=7, age_s=2)
        self.assertEqual(len(frames), 3)
        self.assertLessEqual(max(len(f) for f in frames), p.MAX_FRAME)
        self.assertEqual(len(frames[0]), 1965)
        got = []
        for n, (t, pl) in enumerate(p.Parser().feed(b"".join(frames))):
            part, parts, update, age, recs = p.decode_aircraft2(pl)
            self.assertEqual((t, part, parts, update, age), (p.AIRCRAFT2, n, 3, 7, 2))
            got += recs
        self.assertEqual([a.icao for a in got], list(range(1, 151)))

    def test_empty_update_is_one_part(self):
        [f] = p.aircraft2_frames([], update=65536 + 3)
        [(_, pl)] = p.Parser().feed(f)
        self.assertEqual(p.decode_aircraft2(pl)[:4], (0, 1, 3, 0))

    def test_setarea_and_config_area(self):
        [(t, pl)] = p.Parser().feed(p.setarea_cmd(62000000, 16000000, 900))
        self.assertEqual((t, pl), (p.CMD_SETAREA, bytes.fromhex("03b20b8000f42400") + (900).to_bytes(2, "big")))
        c = p.Config(p.STATE_ONLINE, 62000000, 16000000, 20000, "10.0.0.2", "Hemma", 900)
        self.assertEqual(p.Config.decode(p.Parser().feed(c.frame())[0][1]).area_km, 900)
        # A v1 CONFIG without the trailer decodes with area 0
        v1 = c.frame()
        [(_, pl)] = p.Parser().feed(p.frame(p.CONFIG, p.Parser().feed(v1)[0][1][:-2]))
        self.assertEqual(p.Config.decode(pl).area_km, 0)


class Projection(unittest.TestCase):
    def test_matches_mkmap_constants(self):
        self.assertEqual(p.project(59.3293, 18.0686, 60.3293, 18.0686), (0, 11057))
        x, y = p.project(59.3293, 18.0686, 59.3293, 19.0686)
        self.assertEqual(y, 0)
        self.assertEqual(x, 5678)
        self.assertIsNone(p.project(59.3293, 18.0686, 65.0, 18.0))

    def test_antimeridian(self):
        x, _ = p.project(0, 179.9, 0, -179.9)
        self.assertEqual(x, 2226)


class Other(unittest.TestCase):
    def test_config_round_trip(self):
        c = p.Config(p.STATE_ONLINE, 59329300, 18068600, 20000, "192.168.1.42", "Hemma")
        [(t, pl)] = p.Parser().feed(c.frame())
        self.assertEqual(t, p.CONFIG)
        self.assertEqual(p.Config.decode(pl), c)

    def test_scan_sorted_and_flags(self):
        f = p.scan_frame([p.Network("weak", -80), p.Network("open", -40, False),
                          p.Network("wpa3", -60, True, True)])
        [(_, pl)] = p.Parser().feed(f)
        nets = p.decode_scan(pl)
        self.assertEqual([n.ssid for n in nets], ["open", "wpa3", "weak"])
        self.assertFalse(nets[0].encrypted)
        self.assertTrue(nets[1].unsupported)

    def test_connect(self):
        [(t, pl)] = p.Parser().feed(p.connect_cmd("Hemma", "hunter22"))
        self.assertEqual(t, p.CMD_CONNECT)
        self.assertEqual(p.decode_connect(pl), ("Hemma", "hunter22"))
        self.assertIsNone(p.decode_connect(b"\x05ab"))
        self.assertIsNone(p.decode_connect(b""))

    def test_wifi_result(self):
        [(t, pl)] = p.Parser().feed(p.wifi_result_frame(p.WIFI_OK, "10.0.0.2", "Connected"))
        self.assertEqual(pl[:5], bytes([0, 10, 0, 0, 2]))
        self.assertEqual(pl[5:], b"Connected")


if __name__ == "__main__":
    unittest.main()
