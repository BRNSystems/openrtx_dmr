<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Satellites

Menu > Tools > More tools > Satellites (`CONFIG_SATELLITES`): the next passes
of satellites over the own position, a map of the sky, and the Doppler shift
of the channel in use corrected. It only calculates: it never transmits.

## Behaviour

- **Elements.** Every `.txt` and `.tle` file in `/sat` with two-line elements,
  with or without a name line. At most 24 satellites; of one found twice the
  newer elements stay. A pair with a wrong checksum is left out.
  `scripts/tle_select.py` picks satellites out of a file already on the
  computer; nothing is downloaded by us.
- **Passes** of the next 24 hours, the earliest 24, with the start and the
  highest elevation. A satellite in sight counts from its rise.
  `sat_min_elevation` leaves the low ones out (10 degrees). They need the
  position and the clock (UTC).
- **A pass:** start, highest point and end with their directions, a map of the
  sky with north up and **east on the right**, as a map held flat, not as seen
  lying on the back; then the elevation, direction, distance and Doppler shift
  now. Elements more than 14 days old are pointed out.
- **Following** one, Enter: the main screen shows its elevation in place of the
  clock until it sets. With `sat_doppler` the receive frequency is moved by the
  shift while it is over the horizon, with RX+TX also the transmit frequency,
  the other way. Off by default. The channel shown keeps its nominal
  frequency.

## Model

SGP4 from the equations of *Spacetrack Report No. 3* (F. R. Hoots and
R. L. Roehrich, 1980), section 6, constants of section 12 (WGS72). Orbits of
225 minutes and more need SDP4, which is not here: such satellites are left
out (QO-100 stands still anyway). Look angles: WGS84 ellipsoid, sidereal time
from Meeus, *Astronomical Algorithms*, 12.4, no polar motion.

**Precision.** All in single precision came to within 1 km of double precision
over two weeks. The angles that grow with the time are kept in double, the
rest is single: within 5 m, far better than the model itself (some km). The
Cortex-M4 does single precision in hardware.

**Cost.** Estimated from the operations at 168 MHz: below 0.1 ms a position,
about 60 ms for the day of a satellite. Not measured on the radio. The
search takes at most about 10 ms of each pass of the UI thread, so the keys stay
alive.

## Doppler

shift = -f v / c, v the change of the distance. The frequencies change in steps
of 500 Hz at least, as each change interrupts the receiver for a moment. No
change during a transmission: at 435 MHz the shift moves by up to about 100 Hz
a second at the highest point. A shifted transmit frequency outside the bands of
the radio is not used. Dual watch: only the side in use.

**SSTV.** The tones of a picture sent in FM do not move with the carrier (by
0.05 Hz at most), only the middle of the receiver's filter does. At 145.8 MHz the
shift goes from +3.4 to -3.4 kHz, by up to 40 Hz a second, and each step costs
the picture a short gap, some lines of a PD120. So while a picture comes in the
steps are larger, `sat_picture`: 500 Hz, 1 kHz, 2 kHz (default) or none before its
end. 2 kHz off, the signal (about 11 kHz wide) is still inside 25 kHz.

## ISS presets

On a pass of the ISS (catalogue number 25544) `#` puts 145.800 MHz in SSTV mode
into the VFO, `*` in FM, 25 kHz, and follows it. 145.800 MHz is its voice and
picture downlink (ARISS, https://www.ariss.org/contact-the-iss.html). The VFO
is receive only with it; typing a frequency ends that. A change of the
frequency does not end a picture being received.

The event log starts a new record at each change of the frequency.

## Code

`core/sgp4.h` elements and model, `core/sat_pass.h` look angles and the search,
`core/sat_list.h` the files, `core/sat_track.h` following, `core/position.h` the
own position, `ui_satellites.c` the screens. `threads.c` corrects the
frequencies as it configures the radio. Heap: about 3 KB while the screen is
open, 0.4 KB while following.

## Tests

`tests/unit/satellites.cpp`: the vectors of the report (within 20 m of its
single precision output), an eccentric orbit, passes to the second against an
independent program, damaged elements, the files, the steps of the Doppler
correction. **Not tested on the radio or with a satellite.**
