#!/usr/bin/env python3
"""Make `filter geo prefix add` CLI lines for the repeaters inside a circle.

For repeaters that judge with the geofence prefix list instead of the full
location list (nRF52 boards such as the SenseCAP Solar, ESP32 builds without
Wi-Fi). Reads repeaters.csv from meshdevelop/meshcore-repeater-locations
(columns prefix, lat, lon; prefix is 6 hex digits).

A prefix gets a suffix when a repeater outside the circle looks the same in a path:
  :2  an outside repeater shares its first 2 bytes (mixed on 2-byte paths)
  :3  an outside repeater shares all 3 bytes (mixed on 2- and 3-byte paths)

Prints `filter geo prefix clear` and the `add` lines on stdout, and a summary
with the CRC that `filter geo prefix` should report afterwards on stderr.

Usage: geo_prefix_cmds.py repeaters.csv <lat> <lon> <km> [--max 256] [--per-line 12]
"""
import argparse
import csv
import math
import sys
import zlib

MIXED2, MIXED3 = 0x01, 0x02


def km(lat1, lon1, lat2, lon2):
    p1, p2 = math.radians(lat1), math.radians(lat2)
    a = (math.sin((p2 - p1) / 2) ** 2
         + math.cos(p1) * math.cos(p2) * math.sin(math.radians(lon2 - lon1) / 2) ** 2)
    return 6371.0 * 2 * math.asin(math.sqrt(a))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("csv")
    ap.add_argument("lat", type=float)
    ap.add_argument("lon", type=float)
    ap.add_argument("km", type=float)
    ap.add_argument("--max", type=int, default=256, help="the repeater's limit (256)")
    ap.add_argument("--per-line", type=int, default=12,
                    help="entries per line; 12 keeps a line under ~150 characters for LoRa")
    a = ap.parse_args()

    inside, outside = set(), set()
    with open(a.csv, newline="") as f:
        for r in csv.DictReader(f):
            p = r["prefix"].strip().upper()
            if len(p) != 6:
                continue
            d = km(a.lat, a.lon, float(r["lat"]), float(r["lon"]))
            (inside if d <= a.km else outside).add(p)
    if len(inside) > a.max:
        sys.exit(f"{len(inside)} repeaters inside, more than --max {a.max}: use a smaller radius")

    out2 = {p[:4] for p in outside}
    items, crc = [], 0
    for p in sorted(inside):
        flags = MIXED3 if p in outside else (MIXED2 if p[:4] in out2 else 0)
        items.append(p + {0: "", MIXED2: ":2", MIXED3: ":3"}[flags])
        crc = zlib.crc32(bytes.fromhex(p) + bytes([flags]), crc)
    n2 = sum(i.endswith(":2") for i in items)
    n3 = sum(i.endswith(":3") for i in items)
    print(f"# {len(items)} prefixes ({n2} mixed on 2-byte paths, {n3} on 2- and 3-byte), "
          f"{a.km} km around {a.lat},{a.lon}; expect: prefix list {len(items)} of {a.max}, "
          f"crc {crc if items else 0:08x}", file=sys.stderr)
    print("filter geo prefix clear")
    for i in range(0, len(items), a.per_line):
        print("filter geo prefix add " + " ".join(items[i:i + a.per_line]))


if __name__ == "__main__":
    main()
