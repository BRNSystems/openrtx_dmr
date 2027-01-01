#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make the map file of the radio (docs/specs/map.md) from OpenStreetMap data:
#   make_map.py 50.0755,14.4378 20            20 km around a place, downloaded
#   make_map.py --osm map.osm                 from a file in OSM XML
# then: rtxctl.py put area.map /gps/area.map
#
# The data is (c) OpenStreetMap contributors, under the Open Database License
# (https://www.openstreetmap.org/copyright): a map made here that is passed on
# keeps that notice and licence.

import argparse
import math
import struct
import sys
import unicodedata
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ElementTree

MINOR, MAIN, WATER, PLACE = 1, 2, 3, 4
E6 = 1_000_000
OVERPASS = "https://overpass-api.de/api/interpreter"
# A name that says what asks, and nothing about who does
USER_AGENT = "OpenRTX-make-map/1.0"

MAIN_ROADS = {"motorway", "trunk", "primary", "motorway_link", "trunk_link",
              "primary_link", "secondary"}
MINOR_ROADS = {"secondary_link", "tertiary", "tertiary_link", "unclassified",
               "residential", "living_street", "pedestrian", "road"}
SMALL_ROADS = {"service", "track", "path", "footway", "cycleway", "bridleway",
               "steps"}
RIVERS = {"river", "canal"}
STREAMS = {"stream", "drain", "ditch"}
PLACES = {"city": 0, "town": 1, "village": 2, "suburb": 2, "hamlet": 3}


class Level:
    """What a level of the file holds: cells of size millionths of a degree,
    the kinds of ways up to rank and the places up to place."""

    def __init__(self, size, rank, place):
        self.size = size
        self.rank = rank
        self.place = place


# The rank of a way: 0 motorways and rivers, 1 main roads, 2 the rest
LEVELS = [Level(20_000, 2, 3), Level(160_000, 1, 1), Level(1_280_000, 0, 0)]


def classify(tags, everything):
    """Kind and rank of a way, or None."""
    road = tags.get("highway")
    if road in MAIN_ROADS:
        return MAIN, 0 if road in ("motorway", "trunk") else 1
    if road in MINOR_ROADS or (everything and road in SMALL_ROADS):
        return MINOR, 2
    water = tags.get("waterway")
    if water in RIVERS or tags.get("natural") == "coastline":
        return WATER, 0
    if tags.get("natural") == "water" and tags.get("water") != "pond":
        return WATER, 1
    if everything and water in STREAMS:
        return WATER, 2
    return None


def ascii_name(name):
    """A name without accents, in the characters the radio has."""
    plain = unicodedata.normalize("NFKD", name)
    return plain.encode("ascii", "ignore").decode().strip()


def read_osm(source, everything):
    """Lines [(kind, rank, [(lat, lon)])] and places [(rank, name, lat, lon)]
    of OSM XML."""
    nodes, lines, places = {}, [], []
    ways, outlines = {}, set()
    for _, item in ElementTree.iterparse(source):
        if item.tag not in ("node", "way", "relation"):
            continue
        tags = {t.get("k"): t.get("v") for t in item.findall("tag")}
        if item.tag == "node" and item.get("lat") is not None:
            lat, lon = float(item.get("lat")), float(item.get("lon"))
            nodes[item.get("id")] = (lat, lon)
            rank = PLACES.get(tags.get("place"))
            name = ascii_name(tags.get("name", ""))
            if rank is not None and name:
                places.append((rank, name, lat, lon))
        elif item.tag == "way":
            points = [nodes[n.get("ref")] for n in item.findall("nd")
                      if n.get("ref") in nodes]
            ways[item.get("id")] = points
            found = classify(tags, everything)
            if found and len(points) > 1:
                lines.append((*found, points))
                outlines.add(item.get("id"))
        elif item.tag == "relation" and tags.get("natural") == "water":
            # A large lake or river: its shores are ways without tags
            for member in item.findall("member"):
                way = member.get("ref")
                if member.get("type") == "way" and way not in outlines \
                        and len(ways.get(way, [])) > 1:
                    lines.append((WATER, 1, ways[way]))
                    outlines.add(way)
        item.clear()
    return lines, places


def simplify(points, tolerance):
    """Leave out points closer than tolerance to the line between others
    (Douglas and Peucker)."""
    if len(points) < 3:
        return points
    keep = {0, len(points) - 1}
    parts = [(0, len(points) - 1)]
    while parts:
        first, last = parts.pop()
        (ax, ay), (bx, by) = points[first], points[last]
        dx, dy = bx - ax, by - ay
        length = dx * dx + dy * dy
        worst, where = tolerance * tolerance, None
        for i in range(first + 1, last):
            px, py = points[i][0] - ax, points[i][1] - ay
            t = max(0, min(1, (px * dx + py * dy) / length)) if length else 0
            off = (px - t * dx) ** 2 + (py - t * dy) ** 2
            if off > worst:
                worst, where = off, i
        if where is not None:
            keep.add(where)
            parts += [(first, where), (where, last)]
    return [points[i] for i in sorted(keep)]


def cut(points):
    """Cut a line, in units of cells, at the edges of the cells: yields
    (column, row, [(x, y)]) with x and y 0 to 255 in the cell."""
    cell, piece = None, []
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        stops = {0.0, 1.0}
        for a, b in ((ax, bx), (ay, by)):
            if a != b:
                low, high = sorted((a, b))
                for edge in range(math.ceil(low), math.floor(high) + 1):
                    stops.add((edge - a) / (b - a))
        stops = sorted(s for s in stops if 0 <= s <= 1)
        for s, e in zip(stops, stops[1:]):
            middle = (s + e) / 2
            now = (math.floor(ax + (bx - ax) * middle),
                   math.floor(ay + (by - ay) * middle))
            ends = [(ax + (bx - ax) * t, ay + (by - ay) * t) for t in (s, e)]
            ends = [tuple(max(0, min(255, round((v - o) * 255)))
                          for v, o in zip(end, now)) for end in ends]
            if now != cell:
                if len(piece) > 1:
                    yield (*cell, piece)
                cell, piece = now, [ends[0]]
            if ends[1] != piece[-1]:
                piece.append(ends[1])
    if len(piece) > 1:
        yield (*cell, piece)


def build_level(level, lines, places, box):
    """The cells of a level: bytes of each, and (south, west, rows, columns)."""
    south, west, north, east = box
    row0, col0 = math.floor(south * E6 / level.size), \
        math.floor(west * E6 / level.size)
    rows = math.floor(north * E6 / level.size) - row0 + 1
    cols = math.floor(east * E6 / level.size) - col0 + 1
    cells = [bytearray() for _ in range(rows * cols)]

    # Main roads last: they are drawn over the others, and survive a cut file
    for kind, rank, points in sorted(lines, key=lambda l: -l[1]):
        if rank > level.rank:
            continue
        scaled = [(lon * E6 / level.size - col0, lat * E6 / level.size - row0)
                  for lat, lon in points]
        for col, row, piece in cut(simplify(scaled, 1 / 255)):
            if not (0 <= col < cols and 0 <= row < rows):
                continue
            for i in range(0, len(piece) - 1, 254):
                part = piece[i:i + 255]
                cells[row * cols + col] += bytes([kind, len(part)])
                cells[row * cols + col] += bytes(v for p in part for v in p)
    for rank, name, lat, lon in sorted(places):
        x, y = lon * E6 / level.size - col0, lat * E6 / level.size - row0
        col, row = math.floor(x), math.floor(y)
        if rank > level.place or not (0 <= col < cols and 0 <= row < rows):
            continue
        text = name.encode()[:15]
        cells[row * cols + col] += bytes([
            PLACE, len(text), int((x - col) * 255), int((y - row) * 255)])
        cells[row * cols + col] += text
    return cells, (row0 * level.size, col0 * level.size, rows, cols)


def build(lines, places, box):
    """The whole file."""
    start = 8 + 24 * len(LEVELS)
    head = struct.pack("<4sBBH", b"OMAP", 1, len(LEVELS), 0)
    body = b""
    for level in LEVELS:
        cells, (south, west, rows, cols) = build_level(level, lines, places,
                                                       box)
        head += struct.pack("<iiIIHHI", south, west, level.size, level.size,
                            rows, cols, start + len(body))
        place = start + len(body) + 4 * (len(cells) + 1)
        index = []
        for cell in cells:
            index.append(place)
            place += len(cell)
        index.append(place)
        body += struct.pack(f"<{len(index)}I", *index) + b"".join(cells)
    return head + body


def box_around(lat, lon, km):
    """South, west, north, east."""
    high = km / 111.2
    wide = high / max(0.05, math.cos(math.radians(lat)))
    return lat - high, lon - wide, lat + high, lon + wide


def query(box, everything):
    """The question to Overpass."""
    roads = MAIN_ROADS | MINOR_ROADS | (SMALL_ROADS if everything else set())
    water = RIVERS | (STREAMS if everything else set())
    place = "|".join(sorted(PLACES))
    return (
        f"[out:xml][timeout:300][bbox:{','.join(f'{v:.5f}' for v in box)}];("
        f'way[highway~"^({"|".join(sorted(roads))})$"];'
        f'way[waterway~"^({"|".join(sorted(water))})$"];'
        f'way[natural~"^(water|coastline)$"];rel[natural=water];'
        f'node[place~"^({place})$"];);(._;>;);out body qt;')


def download(box, everything):
    data = urllib.parse.urlencode({"data": query(box, everything)}).encode()
    request = urllib.request.Request(OVERPASS, data,
                                     {"User-Agent": USER_AGENT})
    return urllib.request.urlopen(request, timeout=600)


def box_of(lines, places):
    points = [p for _, _, line in lines for p in line]
    points += [(lat, lon) for _, _, lat, lon in places]
    lats, lons = zip(*points)
    return min(lats), min(lons), max(lats), max(lons)


def main():
    parser = argparse.ArgumentParser(
        description="make the map file of the radio from OpenStreetMap data",
        epilog="Data (c) OpenStreetMap contributors, ODbL: "
               "https://www.openstreetmap.org/copyright")
    parser.add_argument("place", nargs="?", metavar="LAT,LON",
                        help="centre, in degrees")
    parser.add_argument("km", nargs="?", type=float, default=10,
                        help="this far to each side, default 10")
    parser.add_argument("--osm", metavar="FILE",
                        help="read OSM XML, an export of openstreetmap.org, "
                             "in place of downloading")
    parser.add_argument("--all", action="store_true",
                        help="paths, tracks, service roads and streams too")
    parser.add_argument("-o", "--out", default="area.map")
    args = parser.parse_args()
    if not args.osm and not args.place:
        parser.error("a place or --osm is needed")

    box = None
    if args.place:
        lat, lon = (float(v) for v in args.place.split(","))
        box = box_around(lat, lon, args.km)
    source = args.osm or download(box, args.all)
    lines, places = read_osm(source, args.all)
    if not lines and not places:
        sys.exit("nothing to draw there")
    data = build(lines, places, box or box_of(lines, places))
    with open(args.out, "wb") as f:
        f.write(data)
    print(f"{args.out}: {len(data)} bytes, {len(lines)} lines, "
          f"{len(places)} places\n(c) OpenStreetMap contributors, ODbL\n"
          f"rtxctl.py mkdir /gps\n"
          f"rtxctl.py put {args.out} /gps/area.map")


if __name__ == "__main__":
    main()
