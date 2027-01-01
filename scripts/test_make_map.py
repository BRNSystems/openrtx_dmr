#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Tests of make_map.py: python3 scripts/test_make_map.py

import io
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_map

OSM = b"""<osm version="0.6">
<node id="1" lat="50.001" lon="14.001"/>
<node id="2" lat="50.001" lon="14.045"/>
<node id="3" lat="50.030" lon="14.010"><tag k="place" v="village"/>
<tag k="name" v="Kr&#225;lovice"/></node>
<node id="4" lat="50.010" lon="14.030"/>
<way id="1"><nd ref="1"/><nd ref="2"/><tag k="highway" v="primary"/></way>
<way id="2"><nd ref="1"/><nd ref="4"/><tag k="highway" v="service"/></way>
<way id="3"><nd ref="2"/><nd ref="4"/><nd ref="99"/></way>
<relation id="1"><member type="way" ref="3" role="outer"/>
<tag k="natural" v="water"/></relation>
</osm>"""


def items(data, level, row, col):
    """The items of a cell, as the radio reads them."""
    south, west, high, wide, rows, cols, index = struct.unpack_from(
        "<iiIIHHI", data, 8 + 24 * level)
    at, end = struct.unpack_from("<II", data, index + 4 * (row * cols + col))
    found = []
    while at < end:
        kind, count = data[at], data[at + 1]
        size = 2 + count if kind == make_map.PLACE else 2 * count
        found.append((kind, data[at + 2:at + 2 + size]))
        at += 2 + size
    return found


class MakeMap(unittest.TestCase):
    def setUp(self):
        self.lines, self.places = make_map.read_osm(io.BytesIO(OSM), False)

    def test_read(self):
        kinds = sorted(kind for kind, _, _ in self.lines)
        self.assertEqual(kinds, [make_map.MAIN, make_map.WATER])
        self.assertEqual(self.places[0][1], "Kralovice")
        lines, _ = make_map.read_osm(io.BytesIO(OSM), True)
        self.assertEqual(len(lines), 3)

    def test_cut(self):
        pieces = list(make_map.cut([(0.5, 0.5), (2.5, 0.5)]))
        self.assertEqual(pieces, [
            (0, 0, [(128, 128), (255, 128)]), (1, 0, [(0, 128), (255, 128)]),
            (2, 0, [(0, 128), (128, 128)])])
        # Down through a corner
        pieces = list(make_map.cut([(1.5, 1.5), (0.5, 0.5)]))
        self.assertEqual([p[:2] for p in pieces], [(1, 1), (0, 0)])

    def test_simplify(self):
        line = [(0, 0), (1, 0.001), (2, 0), (3, 1)]
        self.assertEqual(make_map.simplify(line, 0.01),
                         [(0, 0), (2, 0), (3, 1)])
        closed = [(0, 0), (1, 0), (1, 1), (0, 0)]
        self.assertEqual(len(make_map.simplify(closed, 0.01)), 4)

    def test_file(self):
        box = (50.0, 14.0, 50.0399, 14.0599)
        data = make_map.build(self.lines, self.places, box)
        self.assertEqual(data[:8], b"OMAP\x01\x03\x00\x00")
        south, west, high, wide, rows, cols, _ = struct.unpack_from(
            "<iiIIHHI", data, 8)
        self.assertEqual((south, west, high, wide, rows, cols),
                         (50_000_000, 14_000_000, 20_000, 20_000, 2, 3))
        road = [i for i in items(data, 0, 0, 1) if i[0] == make_map.MAIN]
        self.assertEqual(road, [(make_map.MAIN, bytes([0, 13, 255, 13]))])
        self.assertEqual(items(data, 0, 1, 0)[-1],
                         (make_map.PLACE, bytes([127, 127]) + b"Kralovice"))
        # Villages are not in the level for a large area
        kinds = [k for k, _ in items(data, 1, 0, 0)]
        self.assertNotIn(make_map.PLACE, kinds)

    def test_long_line(self):
        zigzag = [(50.001 + 0.00016 * (i % 2), 14 + i / 30000)
                  for i in range(590)]
        data = make_map.build([(make_map.MINOR, 2, zigzag)], [],
                              (50, 14, 50.01, 14.01))
        found = items(data, 0, 0, 0)
        self.assertGreater(len(found), 1)
        # The pieces go on where the one before ends
        self.assertEqual(found[0][1][-2:], found[1][1][:2])

    def test_query(self):
        text = make_map.query(make_map.box_around(50, 14, 10), False)
        self.assertIn("[bbox:49.91007,", text)
        self.assertNotIn("footway", text)


if __name__ == "__main__":
    unittest.main()
