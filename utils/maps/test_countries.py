"""countries.py: the DBF reader on a made-up file, and the Natural Earth
countries and places when the layers are cached (.necache/)."""
import struct
import unittest

import countries
import mkmap


def dbf(fields, rows):
    head = struct.pack("<BBBBIHH", 3, 126, 9, 28, len(rows), 32 + 32 * len(fields) + 1,
                       1 + sum(n for _, n in fields)) + bytes(20)
    for name, n in fields:
        head += name.encode().ljust(11, b"\0") + b"C" + bytes(4) + bytes([n]) + bytes(15)
    head += b"\x0d"
    for deleted, values in rows:
        head += (b"*" if deleted else b" ") + b"".join(v.encode().ljust(n, b"\0" if i else b" ")
                                                        for i, ((_, n), v) in enumerate(zip(fields, values)))
    return head + b"\x1a"


class Dbf(unittest.TestCase):
    def test_records(self):
        data = dbf([("ISO_A2", 3), ("NAME", 12)], [(False, ["SE", "Sverige"]), (True, ["XX", "gone"]),
                                                   (False, ["NO", "Norge"])])
        self.assertEqual(countries.read_dbf(data), [{"ISO_A2": "SE", "NAME": "Sverige"},
                                                    {"ISO_A2": "NO", "NAME": "Norge"}])


@unittest.skipUnless((mkmap.CACHE / "countries.dbf").exists() and (mkmap.CACHE / "places.dbf").exists(),
                     "Natural Earth countries/places not cached: run countries.py once")
class NaturalEarth(unittest.TestCase):
    def test_countries(self):
        cs = {c.iso2: c for c in countries.countries()}
        self.assertGreater(len(cs), 200)
        self.assertEqual((cs["SE"].name, cs["SE"].region), ("Sweden", "Europe"))
        self.assertEqual(cs["NO"].name, "Norway")      # ISO_A2 is -99 there: ISO_A2_EH
        lo0, la0, lo1, la1 = cs["SE"].bounds
        self.assertTrue(10 < lo0 < 12 and 55 < la0 < 56 and 24 < lo1 < 25 and 68 < la1 < 70)
        self.assertEqual(cs["CL"].region, "South America")
        self.assertEqual((cs["BR"].name, cs["AU"].name), ("Brazil", "Australia"))   # not their islands
        self.assertTrue(set(c.region for c in cs.values()) <= set(countries.REGIONS))

    def test_cities(self):
        self.assertEqual(countries.cities("SE", 3)[0][0], "Stockholm")   # the capital first
        self.assertEqual(countries.cities("NO", 1)[0][0], "Oslo")


if __name__ == "__main__":
    unittest.main()
