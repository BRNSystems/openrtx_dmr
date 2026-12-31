<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# APRS position beacons

When the own position goes out by itself, what is in it, and how it goes out
while the radio is in another mode. Acknowledgements and the SOS beacon are in
[aprs-auto.md](aprs-auto.md). Everything here is off as delivered.

## Settings (Settings > APRS > Beacons)
| Key | Menu | Values | Default |
|---|---|---|---|
| `aprs_beacon` | Beacon | Off, 1, 2, 5, 10, 15, 30, 60 min | Off |
| `aprs_move` | After move | Off, 100 to 3000 m | Off |
| `aprs_smart` | By speed | Off, On foot, Bicycle, Car | Off |
| `aprs_slow` | When slow | 5, 10, 15, 20, 30, 60 min | 30 min |
| `aprs_fast` | When fast | 30 s, 1, 2, 3, 5 min | 2 min |
| `aprs_decay` | Rarer standing | Off, On | Off |
| `aprs_symbol` | Symbol | two characters, table and code | `/>` |
| `aprs_comment` | Comment | 27 characters | empty |
| `aprs_data` | Send also | Nothing, Course, Altitude, Both | Both |
| `aprs_frequency` | Frequency | 0 or a frequency of the radio's bands, Hz | 0 |
| `aprs_power` | TX power | As set, or a power level | As set |
| `aprs_wide` | Width | 12.5, 25 kHz | 12.5 kHz |

`aprs_ssid` (Settings > APRS > SSID): In callsign, 0 to 15. It holds for
everything sent in APRS, and for whose messages are ours.

## The frame
`!DDMM.hhN/DDDMM.hhE>CCC/SSS/A=FFFFFFcomment`

- The PTT, the beacons of the APRS mode and those from other modes send the same.
- `CCC/SSS`: course in degrees, 001 to 360, and speed in knots, from 3 km/h up.
  Slower the GPS gives a course by chance, and nothing is sent. Not with the
  weather symbol `_`, where these seven characters mean the wind.
- `/A=FFFFFF`: feet, with a three-dimensional fix, not below the sea.
- `|` and `~` are not allowed in a comment and go out as spaces.
- A symbol that is none is sent as the car. The SOS beacon keeps its own.
- The menu steps through common symbols; `*` changes the table and `#` the code
  alone, through all of them.

## When
Only with a GPS fix. The first one at once, then the first of these:

- **Time**: `aprs_beacon`; or By speed: `aprs_slow` below the low speed,
  `aprs_fast` from the high speed up, between them `aprs_fast` x high speed /
  speed, not longer than `aprs_slow`: about the same way between two beacons.
- **Move**: `aprs_move` away from the last one.
- **Turn**, By speed only: at the low speed or faster, when the course differs
  from that of the last beacon by more than an angle + slope / speed.

| | low, km/h | high, km/h | angle | slope, deg km/h | turns at most every |
|---|---|---|---|---|---|
| On foot | 3 | 6 | 30 | 100 | 60 s |
| Bicycle | 5 | 25 | 28 | 200 | 30 s |
| Car | 8 | 100 | 25 | 400 | 15 s |

All but turns: at most one in 30 s. **Rarer standing**: a beacon sent within
100 m of the one before doubles the time to the next, up to an hour. While within
100 m after two beacons the slow time counts, not the speed, and turns do not: a
GPS in a house shows both.

Without a fix, or a fixed position that may be sent (position.md), nothing is sent, and the times go on. They are counted from the
switching on, so the clock may be set at any time. What the PTT sends counts as a
beacon.

Method: http://www.hamhud.net/hh2/smartbeacon.html (the public description of
SmartBeaconing by Arnold and Bragg). Frame: APRS Protocol Reference 1.0.1, chapters 6
and 7 and appendix 2 (https://hamwaves.com/aprs/doc/aprs101.pdf).

## From other modes
With `aprs_frequency` set, in any mode but APRS (there the beacons go out on the
channel in use, as before), and one is due:

1. **Wait** until nothing was received or sent for 5 s and no PTT was pressed.
   Not while the radio scans, sweeps, searches a tone, hunts a fox, follows a
   satellite, listens to a schedule or the other side of dual watch, roams, is
   lent to the gateway, transfers a file, records or plays by hand, plays a game by
   radio, is on the network of the PC, runs a bit error test, or has a message to
   send. Dual watch pauses meanwhile.
2. **Change** to `aprs_frequency`, simplex, APRS, and wait there until it is quiet
   at two looks 250 ms apart. After 5 s it goes back, and tries again after 30 s.
3. **Send** one frame, and go back.

**PTT first**: pressed at any moment, the radio goes back at once, a beacon being
sent is cut off and sent again 30 s later at the earliest. Held on, it transmits
on the own channel in the modes that take a PTT already down. Any new
configuration of the radio goes back too: another channel, a menu, a message.

Nothing but the beacon is sent there: no acknowledgement, digipeater, KISS frame.
Nothing is received there either. In its own mode the radio is deaf for about
1.5 s, 5 s on a busy APRS channel.

**Inhibits**: those of the channel in use, as for all the radio sends by itself
(`rtx_ownTxDisabled()`, [tx-everywhere.md](tx-everywhere.md)): on a receive-only
channel, in a menu or in the dark nothing goes out unless `tx_own` allows it.
The frequency has no default, and one outside the bands of the radio is refused, by
the setting and once more before the change.

**The channel of the user is not touched.** The rtx thread changes its own copy
of the configuration and takes the last one of the UI again to go back:
`state.channel` stays, so nothing of it can be saved, shown or sent to the PC.

## Status
Settings > APRS > Beacons > Status: the time to the next beacon or what it
waits for; Enter shows how the time was found, and when and why the last one went
out.

## Interfaces
- `core/aprs_beacon.h`: when, and the text of the frame. Time, position, course
  and speed are given to it.
- `core/aprs_away.h`: when to change the frequency and when to go back.
- Both are pure logic, `tests/unit/aprs_beacon.cpp` and `aprs_away.cpp`.
- `rtx.cpp` changes the configuration (`rtxStatus_t.aprsAway`),
  `OpMode_APRS` sends. `rtx_getBeaconStatus()` for the UI, `rtx_beaconAway()` for
  dual watch.
- `CONFIG_APRS_AUTO`.
