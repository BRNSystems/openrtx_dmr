<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Position, locator and sun

## Fixed position

A position typed in, or taken once from the GPS, for a radio at home, indoors
or with the GPS off (`core/position.h`): the GPS while it has a fix, else the
fixed position if `gps_fixed` is on, else none. As delivered it is off.

- Menu > Tools > More tools > Fixed position: latitude and longitude in
  decimal degrees (`*` is the point, `#` the minus for south and west), or the
  position of the GPS taken. Both switch it on.
- Settings `gps_fixed`, `gps_fixed_lat`, `gps_fixed_lon`, the last two in
  millionths of a degree. 0, 0 counts as not set.
- Used by the satellites, the radar view, locator and sun, the distances of the
  waypoints and the APRS stations, and the nearest repeaters. Each of them says
  "fixed" then, and the GPS screen shows it in its bottom line.
- Used for what is transmitted (APRS positions, the position in DMR voice) only
  with `gps_fixed_send`, off as delivered (`position_toSend()`). Never for the
  position in M17 or in an answer to a DMR position request, for a new waypoint, the trip, the track, the signal log and the
  fox hunt: they need where the radio really is.

## Locator and sun

Menu > Tools > More tools > Locator, sun (`CONFIG_FIELD_TOOLS`), from the
position (`core/position.h`) and the clock:

- the locator with 8 characters (Maidenhead system, IARU Region 1);
- sunrise, sunset and the length of the day; dawn and dusk (civil twilight, the
  sun 6 degrees below the horizon); noon of the sun. Local time of the radio.
  Where the sun does not set it says "up all day", where it does not rise
  "none".

The sun after Meeus, *Astronomical Algorithms*, chapters 25 (low accuracy,
0.01 degrees), 28 and 15. Rise and set are for the upper edge of the sun on a
flat horizon at sea level: -0.833 degrees, 34' of it refraction. Within a
minute of the Python package ephem; hills and weather change more. The day is
the one of the local time zone; daylight saving is not known to the radio.

## Code and tests

`core/position.h`, `core/locator.h`, `core/sun.h`, `ui_place.c`, `ui_fixed.c`.
`tests/unit/position.cpp`, `tests/unit/sun_locator.cpp` with the examples of the
book. **Not tested on the radio.**
