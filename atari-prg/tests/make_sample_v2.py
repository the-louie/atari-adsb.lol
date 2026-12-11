#!/usr/bin/env python3
"""A small v2 map for the host and Hatari tests: a square island with a
lake, a border line and two named points, at both detail levels, in 100 m
units around 62 N 16 E.  usage: make_sample_v2.py OUT"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "utils" / "maps"))
import mapv2 as m  # noqa: E402

island = [(-3000, -2000), (3000, -2000), (3000, 2000), (-3000, 2000), (-3000, -2000)]
lake = [(-500, -500), (500, -500), (500, 500), (-500, 500), (-500, -500)]
coarse = [(-3000, -2000), (3000, -2000), (0, 2000), (-3000, -2000)]
sample = m.MapV2(62000000, 16000000, 100, 7700, [
    m.Section(m.LAND, m.OVERVIEW, [[coarse]]),
    m.Section(m.LAND, m.DETAIL, [[island, lake]]),
    m.Section(m.LAKE, m.EVERY, [[lake]]),
    m.Section(m.BORDER, m.EVERY, [[(0, -2000), (0, 2000)]]),
    m.Section(m.POINTS, m.EVERY, [(m.AIRPORT, 100, 200, "ARN"), (m.CITY, -700, 300, "Göteborg")]),
], "Sample")
Path(sys.argv[1]).write_bytes(m.write(sample))
