<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Nearest repeater

The repeaters nearest to the GPS position, from a file made on a computer. GPS
screen, key 4.

- Enter tunes the VFO to the selected one. Nothing is transmitted.
- 1 leads to it: distance and bearing on the GPS screen, as for a waypoint.
- 4 looks again from the present position. Esc goes back.

## The file

`/gps/repeaters.csv`, by USB Files or `rtxctl.py put`. The first line names the
columns, in any order:

    name,latitude,longitude,rx_hz,tx_hz,tx_tone
    OM0ABC,48.148600,17.107700,145600000,145000000,88.5

- `latitude`, `longitude`: decimal degrees, north and east positive.
- `name` and `rx_hz` are needed; the other columns of `/config/channels.csv` may
  be given: `mode`, `tx_hz`, `bandwidth_khz`, `rx_tone`, `tx_tone`, `rx_cc`,
  `rx_can` and so on (`/config/README.txt`).
- Without `tx_hz` the TX frequency follows the band plan of the region set in the
  settings, simplex outside its repeater sub-bands.
- Without `power_mw` the power of the channel in use stays.
- Other columns are ignored; a line that is not understood is skipped and logged.
- The file may be long. The 16 nearest are shown.

The firmware brings no list: repeater lists have licences of their own. A
channel of the radio's own codeplug has no position (the factory format has no
field for it), so the file stands alone.

## Not checked

The time a long file takes on the radio, which reads it whole while the screen
waits.
