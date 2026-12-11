"""mkcountry.py: Norway (100 m units) and Russia (200 m: it does not fit
int16 at 100 m) build, parse back, stay inside the Atari's fill limit,
and carry "Region: Country" names. Needs the Natural Earth and
OurAirports caches (.necache/)."""
import unittest

import countries
import mapv2
import mkcountry
import mkmap
from mkeurope import max_edges


@unittest.skipUnless((mkmap.CACHE / "countries.dbf").exists() and (mkmap.CACHE / "land.shp").exists(),
                     "Natural Earth not cached: run countries.py and make maps once")
class Country(unittest.TestCase):
    def build(self, iso):
        c = {c.iso2: c for c in countries.countries()}[iso]
        m = mkcountry.build(c)
        return m, mapv2.read(mapv2.write(m))

    def test_norway(self):
        m, back = self.build("NO")
        self.assertEqual((back.unit_m, back.name), (100, "Europe: Norway"))
        self.assertLessEqual(max_edges(m), 512)
        pts = next(s for s in back.sections if s.kind == mapv2.POINTS).items
        names = [p[3] for p in pts]
        self.assertTrue(any(n.startswith("OSL Oslo") for n in names))
        self.assertEqual(next(p for p in pts if p[0] == mapv2.CITY)[3], "Oslo")   # the capital first

    def test_world(self):
        import mkworld
        back = mapv2.read(mapv2.write(mkworld.build()))
        self.assertEqual((back.unit_m, back.name), (1000, "World"))
        pts = next(s for s in back.sections if s.kind == mapv2.POINTS).items
        self.assertEqual(sorted(p[3] for p in pts if p[0] == mapv2.REGION), sorted(countries.REGIONS))

    def test_russia(self):
        m, back = self.build("RU")
        self.assertEqual((back.unit_m, back.name), (200, "Europe: Russia"))
        self.assertLessEqual(max_edges(m), 512)
        self.assertLessEqual(back.range_units, 32767)


if __name__ == "__main__":
    unittest.main()
