<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# GPS and tools

[Back to the guide](README.md)

## GPS

Turn it on with **Settings > GPS > GPS Enabled**. It needs a radio with a GPS
receiver and a view of the sky. **GPS Set Time** also sets the clock; set
**UTC Timezone** for the local time.

On the GPS screen:

| Key | Action |
|---|---|
| Up, Down | format of the position: DD, DMS, UTM, MGRS |
| Enter | start a trip here, held: clear it |
| 1 | store the position as a waypoint |
| 2 | waypoints: Enter leads you there, `*` gives another name, 9 deletes |
| 3 | trip: distance, time, average speed, climb; 9 starts again |
| 4 | nearest repeaters |
| 5 | satellites in view |
| Esc | back |

Up to 64 waypoints are kept in `/gps/waypoints.csv` with the columns
`name,latitude,longitude`.

### Nearest repeaters

The radio has no list of its own. Put one on it as `/gps/repeaters.csv`:

```
name,latitude,longitude,rx_hz,tx_hz,tx_tone
Hill,50.000000,10.000000,145600000,145000000,88.5
```

Key 4 shows the 16 nearest. Enter tunes the VFO to one, 1 leads you there, 4
measures again.

### Satellites in view

Key 5 shows the sky as a map: north is up, the ring is the horizon, each square
a satellite. A full square is used for the position. The colour is the signal:
red is weak. Enter shows a bar for each satellite with its number below and its
signal in dB-Hz above. With fewer than four used, go to a place with more sky.

### Logs

| Setting | File | Content |
|---|---|---|
| Track log | `/gpx/YYYYMMDD.gpx` | your way, for any map program |
| Signal log | `/signal/YYYYMMDD.csv` | signal strength by place, for a coverage map |

The GPS functions were tested by programs and in the emulator. Tests outdoors
are open.

## Tools

| Tool | What it does |
|---|---|
| Calculator | `*` types an operator, `#` a function, angles in degrees |
| Ciphers | Caesar, ROT13, Atbash, Vigenere, Morse, hex, base64, binary. Toys, not security |
| RF calculations | power, VSWR, wavelength, path loss, horizon, LC, attenuators, cable loss, Doppler |
| Unit conversion | length, temperature, speed, mass, pressure and more |
| Diagnostics | see below |
| Ping, Packets heard | see [Networking](networking.md#ping-and-packets-heard) |
| Web pages, Terminal, IRC | see [Networking](networking.md#the-radio-as-a-client) |
| More tools | see [More tools](more-tools.md) |
| Scripts | see [Scripts](scripts.md) |
| DMR call | type a talkgroup or ID to call, see [DMR](voice-modes.md#whom-you-call) |

In the tools Esc deletes a character; held it goes back.

### Diagnostics

Memory, free space, the threads of the firmware and the last crash. Enter reads
again, Up and Down scroll. If you report a fault, send the output of
`scripts/rtxctl.py crash`, `memory` and `stacks` with it.
