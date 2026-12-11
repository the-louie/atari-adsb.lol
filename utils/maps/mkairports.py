"""The Swedish airports with scheduled service and an IATA code, for
mksweden.py's airport points ("ARN Stockholm-Arlanda").

Airport data: OurAirports (public domain), cached in .necache/.
"""
from __future__ import annotations

import csv
import io
import urllib.request

import mkmap

URL = "https://davidmegginson.github.io/ourairports-data/airports.csv"
CACHE = mkmap.CACHE / "airports.csv"


def load(country: str = "SE", scheduled_only: bool = True) -> list[dict]:
    if not CACHE.exists():
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(URL, timeout=60) as r:
            CACHE.write_bytes(r.read())
    rows = csv.DictReader(io.StringIO(CACHE.read_text(encoding="utf-8")))
    out = [r for r in rows
           if r["iso_country"] == country and r["iata_code"]
           and r["type"] in ("large_airport", "medium_airport", "small_airport")
           and (r["scheduled_service"] == "yes" or not scheduled_only)]
    return sorted(out, key=lambda r: r["iata_code"])


def display_name(r: dict) -> str:
    """'ARN Stockholm-Arlanda': IATA code, name without 'Airport'."""
    name = r["name"].replace(" Airport", "").strip()
    return f"{r['iata_code']} {name}"
