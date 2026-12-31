<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Zone by position

## Behaviour
A zone of the codeplug can have a place: a point and a radius around it. When
the radio comes into the area of one, it offers the zone, or goes to it.

| Key | Menu | Values | Default |
|---|---|---|---|
| `zone_auto` | More tools > Settings > Zone by place | Off, Ask, Switch | Off |

- **Ask** shows `Zone NAME?` over a main screen. Enter goes to the zone, Esc
  stays; any other key does what it always does and ends the question.
- **Switch** goes to the first channel of the zone, only from the memory
  screen, never from the VFO. It waits for 5 s without a key, a signal or a
  transmission, and until a scan, dual watch on its other side, a schedule, a
  satellite, roaming or the text repeater leave the radio alone. The name of
  the zone is shown for a moment.
- It happens on coming into an area, once. A zone chosen by hand after that
  stays, until the radio comes into another area, or leaves and comes back.
- Of areas that overlap the smallest counts. The one the radio is in counts as
  a tenth larger, so that its edge does not make it go back and forth.
- Nothing happens if the zone is in use already, or no longer in the codeplug.
- The position is that of the GPS (it must be on), or the fixed one with
  `gps_fixed`. It is looked at every 10 s and is never transmitted by this.

**Tools > More tools > Zone places** lists the zones with their radius, `in`
beside those the radio is in.

| Key | |
|---|---|
| Enter | the place of the zone is here; a new one has a radius of 10 km |
| `*`, `#` | smaller, larger: 0.5, 1, 2, 5, 10, 20, 50, 100, 200 km |
| `9` | no place |

## File
`/config/zone_places.csv`, as the other [CSV files](config-files.md), the
columns in this order after a line with their names:

    zone,lat,lon,radius_km
    Bratislava,48.148600,17.107700,20

The zone is found by its name, so moving zones in the codeplug changes nothing.
At most 32 places; a radius of 0.1 to 999 km. A line not understood is skipped,
and the file with it is kept as `.bak` when the radio writes a new one. The
file is read line by line, no list stays in memory.

`rtxctl.py zone-place` lists, sets and removes them.
