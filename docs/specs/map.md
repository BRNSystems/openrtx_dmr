<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Offline map

Menu > Tools > More tools > Map (`CONFIG_MAP`): roads, water and place names
from a file on the volume, with the own position, the APRS stations heard and
the waypoints. Without the file the points alone are shown. It never
transmits.

## Screen
North is up. The view is 160 by 112 pixels at 2 m to 2 km per pixel in steps
1, 2, 5. The bar at the bottom left tells the scale, "(c) OpenStreetMap" at the
bottom right where the data is from, as its licence asks (ODbL 1.0, 4.3).

| Mark | |
|---|---|
| large filled square, accent colour | own position |
| filled square, warning colour | APRS station |
| open square, likewise | waypoint |
| larger open square | the one selected, named in the title with distance and bearing |

| Key | |
|---|---|
| Up, Down | closer, further |
| 2, 4, 6, 8 | move by a third of the screen |
| Left, Right, knob | select another point |
| Enter | go to it |
| 0 | back to the own position, which the view then follows |

## File `/gps/area.map`
Made on the PC by `scripts/make_map.py`. Little endian. Coordinates are
millionths of a degree.

| Offset | Size | |
|---|---|---|
| 0 | 4 | `OMAP` |
| 4 | 1 | version, 1 |
| 5 | 1 | levels, 1 to 4 |
| 6 | 2 | 0 |
| 8 | 24 each | the levels, the finest first |

A level is a grid of cells: south edge and west edge (s32), height and width of
a cell (u32), rows and columns (u16), place of its index (u32). The index has
rows * columns + 1 places (u32) from the start of the file: cell n is from place
n to place n + 1, the rows from the south, in a row from the west.

A cell is a list of items of a kind (u8), a count (u8) and the data:

| Kind | Count | Data |
|---|---|---|
| 1 minor road, 2 main road, 3 water | points | x, y (u8) each: 0 is the west or south edge of the cell, 255 the other one |
| 4 place name | bytes of the name | x, y (u8), then the name, ASCII |

Each level has the data for a scale; the radio takes the first one of which at
most 5 cells fit across the screen, else the last. With cells of 0.02, 0.16
and 1.28 degrees a point of the finest level is right within 5 m.

## On the radio
The lines go into a picture of 2 bits a pixel, 4.5 KB on the heap while the page
is open, made again only when the view changes. The file is read in pieces of
128 bytes and opened only for that. Damaged files: coordinates cannot leave
their cell, places beyond the file end the cell, the size of a cell and the
number of cells read are limited.

## On the PC
`make_map.py <place> <km>` asks the Overpass API for the roads, water and places
around a position, or takes a file in OSM XML (`--osm`). It simplifies the
lines for each level, cuts them at the cells and writes the file.
`rtxctl.py mkdir /gps`, if it is missing, and
`rtxctl.py put area.map /gps/area.map` copy it, or MTP. 12 by 12 km in the middle of
a city took 160 KB. Roads without a name class
that matters on foot or by car (service roads) are left out unless asked for
with `--all`.

Sources: OpenStreetMap wiki, "Key:highway", "Overpass API", "OSM XML".

## Tests
`tests/unit/map.cpp`, `scripts/test_make_map.py`, emulator. **Not tested on the
radio.**
