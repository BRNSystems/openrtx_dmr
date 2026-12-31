<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Radar view of APRS stations

Menu > Tools > More tools > Radar (`CONFIG_RADAR`, needs `CONFIG_APRS`): the
stations of the APRS list that sent a position, around the own position. Only
a view: it receives nothing itself and never transmits.

- Two rings: the range, and half of it. 500 m to 500 km in steps 1, 2, 5; at
  first the smallest that shows every station. Up and Down change it.
- A station out of range is an open square on the edge, in its direction.
- One station is selected, at first the nearest: its callsign, distance and
  bearing are shown. Left, Right and the knob go through the others.
- North up or course up, `radar_course_up`, also changed by Enter. Course up
  needs a GPS fix and at least 3 km/h; standing still north is up. N marks
  the north.
- The own position comes from `core/position.h`.

Code: `core/radar.h` the geometry, `ui_radar.c` the screen. Distances and
bearings are those of `core/gps.h`. Tests: `tests/unit/radar.cpp`. **Not tested
on the radio.**
