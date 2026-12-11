"""The ESP32 C++ codec and adsbproto.py agree byte for byte, both ways.

Needs the helper built from esp32-fw/test/crosscheck.cpp; `make test` builds it
and passes its path in CROSSCHECK. Skipped when run without it."""
import os
import subprocess
import unittest

import adsbproto as p

BIN = os.environ.get("CROSSCHECK")


@unittest.skipUnless(BIN, "CROSSCHECK not set (run via make test)")
class CrossCheck(unittest.TestCase):
    def test_esp32_aircraft_frame_decodes(self):
        out = subprocess.run([BIN, "emit"], check=True, capture_output=True).stdout
        [(t, pl)] = p.Parser().feed(out)
        self.assertEqual(t, p.AIRCRAFT)
        age, (a, b) = p.decode_aircraft(pl)
        self.assertEqual(age, 7)
        self.assertEqual((a.icao, a.callsign, a.actype), (0x4ACA12, "SAS1432", "A20N"))
        self.assertEqual((a.alt_ft, a.gs_kt, a.vrate_fpm), (36000, 452, -1200))
        self.assertEqual(a.flags, p.MLAT | p.DESCEND)
        # Same projection on both sides
        self.assertEqual((a.x, a.y), p.project(59.3293, 18.0686, 59.65, 17.95))
        self.assertEqual((b.callsign, b.actype, b.x, b.y), ("", "C172", 0, 0))
        self.assertEqual(b.flags, p.GROUND | p.EMERGENCY)
        # And the Python encoder produces the identical record
        same = p.Aircraft(0x4ACA12, "SAS1432", a.x, a.y, 36000, 270, 450, p.MLAT, -1200, "A20N")
        self.assertEqual(same.encode(), pl[3:3 + p.RECORD_SIZE])

    def test_esp32_aircraft2_part_decodes(self):
        out = subprocess.run([BIN, "emit2"], check=True, capture_output=True).stdout
        [(t, pl)] = p.Parser().feed(out)
        self.assertEqual(t, p.AIRCRAFT2)
        part, parts, update, age, (a, b) = p.decode_aircraft2(pl)
        self.assertEqual((part, parts, update, age), (0, 1, 42, 3))
        self.assertEqual((a.icao, a.callsign, a.lat6, a.lon6), (0x4ACA12, "SAS1432", 59648490, 17928829))
        self.assertEqual((b.lat6, b.lon6, b.flags), (-33900000, -70800000, p.GROUND))
        same = p.Aircraft2(0x4ACA12, "SAS1432", 59648490, 17928829, 36000, 270, 450, p.MLAT, -1200, "A20N",
                           "SE-ROH", 1234)
        self.assertEqual(same.encode(), pl[7:7 + p.RECORD2_SIZE])

    def test_python_commands_parse_on_esp32(self):
        frames = (b"\x00junk" + p.connect_cmd("Hemma", "hunter22")
                  + p.setcenter_cmd(59329300, -18068600, 20000) + p.frame(p.CMD_SCAN))
        out = subprocess.run([BIN, "parse"], input=frames, check=True,
                             capture_output=True).stdout.decode().split("\n")
        self.assertEqual(out[0], "82 15 " + (b"\x05Hemma\x08hunter22").hex())
        self.assertEqual(out[1], "83 10 " + (59329300).to_bytes(4, "big", signed=True).hex()
                         + (-18068600).to_bytes(4, "big", signed=True).hex() + "4e20")
        self.assertEqual(out[2], "81 0 ")


if __name__ == "__main__":
    unittest.main()
