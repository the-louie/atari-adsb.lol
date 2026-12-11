"""mapv2.py round trip and layout rules."""
import unittest

import mapv2 as m


def sample() -> m.MapV2:
    square = [(0, 0), (100, 0), (100, 100), (0, 100), (0, 0)]
    hole = [(40, 40), (60, 40), (60, 60), (40, 60), (40, 40)]
    return m.MapV2(62000000, 16000000, 100, 7700, [
        m.Section(m.LAND, m.OVERVIEW, [[square, hole]]),
        m.Section(m.LAKE, m.DETAIL, [[hole]]),
        m.Section(m.BORDER, m.EVERY, [[(0, 0), (-50, 20), (-60, 90)]]),
        m.Section(m.COAST, m.DETAIL, [[(0, 0), (100, 0), (100, 100)]]),
        m.Section(m.POINTS, m.EVERY, [(m.AIRPORT, 10, 20, "ARN"), (m.CITY, -5, 7, "Göteborg")]),
    ], "Sweden")


class RoundTrip(unittest.TestCase):
    def test_round_trip(self):
        raw = m.write(sample())
        back = m.read(raw)
        self.assertEqual((back.lat6, back.unit_m, back.range_units, back.name),
                         (62000000, 100, 7700, "Sweden"))
        self.assertEqual([s.kind for s in back.sections],
                         [m.LAND, m.LAKE, m.BORDER, m.COAST, m.POINTS])
        self.assertEqual(len(back.sections[0].items[0]), 2)
        self.assertEqual(back.sections[3].items[0], [(0, 0), (100, 0), (100, 100)])
        self.assertEqual(back.sections[4].items[1], (m.CITY, -5, 7, "Göteborg"))

    def test_shorts_are_even_aligned(self):
        raw = m.write(sample())
        # every section starts even, so all its 16-bit fields are even
        off = 20
        for s in m.read(raw).sections:
            self.assertEqual(off % 2, 0)
            length = int.from_bytes(raw[off + 4:off + 8], "big")
            self.assertEqual(length % 2, 0)
            off += 8 + length

    def test_picture(self):
        # 32x2 in ST Low: a sea row, then land with a speckled right half
        grid = [[0] * 32, [1] * 16 + [1, 2] * 8]
        gs = m.groups(grid, 0)
        self.assertEqual(gs[0], bytes(8))
        self.assertEqual(gs[2], bytes.fromhex("ffff000000000000"))
        self.assertEqual(gs[3], bytes.fromhex("aaaa555500000000"))
        packed = m.pack_groups(gs)
        # sea repeated twice, then two single groups as literals
        self.assertEqual(packed[:2], (-1).to_bytes(2, "big", signed=True))
        self.assertEqual(packed[10:12], (1).to_bytes(2, "big"))
        self.assertEqual(m.unpack_groups(packed, 32, 8), b"".join(gs))
        pic = m.Picture(0, 32, 2, 100, 100, packed)
        back = m.read(m.write(m.MapV2(0, 0, 100, 1, [m.Section(m.PICTURE, 0, [pic])])))
        self.assertEqual(back.sections[0].items[0], pic)

    def test_atari_characters(self):
        # the Atari ST set has o-slash where code page 437 has none
        import atarist
        self.assertEqual(atarist.encode("Tromsø København Göteborg Åre"),
                         b"Troms\xb3 K\xb3benhavn G\x94teborg \x8fre")
        self.assertEqual(atarist.encode("Gdańsk"), b"Gdansk")
        self.assertEqual(atarist.decode(b"Troms\xb3"), "Tromsø")
        m.write(m.MapV2(0, 0, 100, 1, [m.Section(m.POINTS, 0, [(m.CITY, 0, 0, "Tromsø")])]))
        back = m.read(m.write(m.MapV2(0, 0, 100, 1, [m.Section(m.POINTS, 0, [(m.CITY, 0, 0, "Tromsø")])])))
        self.assertEqual(back.sections[0].items[0][3], "Tromsø")

    def test_int16_guard(self):
        with self.assertRaises(ValueError):
            m.write(m.MapV2(0, 0, 100, 1, [m.Section(m.BORDER, 0, [[(0, 0), (40000, 0)]])]))


if __name__ == "__main__":
    unittest.main()
