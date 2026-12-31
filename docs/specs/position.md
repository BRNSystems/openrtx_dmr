<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Locator and sun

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

Code: `core/locator.h`, `core/sun.h`, `ui_place.c`. Tests:
`tests/unit/sun_locator.cpp`, with the examples of the book. **Not tested on the
radio.**
