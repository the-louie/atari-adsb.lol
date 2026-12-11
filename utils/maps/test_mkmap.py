"""mkmap.py's NAME trailer: Atari character set, length limit."""
import unittest

import mkmap


class NameTrailer(unittest.TestCase):
    def test_swedish_letters_in_atari_charset(self):
        t = mkmap.name_trailer("VXO Växjö Småland")
        self.assertEqual(t[:4], b"NAME")
        self.assertEqual(t[4], len(t) - 5)
        self.assertIn(bytes([0x84]), t)   # ä
        self.assertIn(bytes([0x94]), t)   # ö
        self.assertIn(bytes([0x86]), t)   # å

    def test_limits(self):
        self.assertEqual(mkmap.name_trailer(None), b"")
        self.assertEqual(mkmap.name_trailer("x" * 60)[4], 40)


if __name__ == "__main__":
    unittest.main()
