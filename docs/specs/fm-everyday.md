<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Busy channel in FM, talkaround and reverse, battery beep

Branch `fm-everyday`; the behaviour is our own. In the MD-UV3x0 and the
emulator (`CONFIG_FM_ADMIT`, `CONFIG_CHANNEL_DIR`, `CONFIG_BATTERY_WARN`).

## Busy channel

Setting `fm_admit`, Settings > FM > When busy, `OpMode_FM::checkAdmit()`:

- Always send: PTT always works, the default.
- Not on signal: not while the squelch is open.
- Only on RX tone: nor then, unless the signal has the RX tone of the channel,
  that is, it is one of our own. Without an RX tone the same as Not on signal.

The menu has no room for these names: it shows Send, Refuse and RX tone.

A refused press stays refused until the PTT is released, with a 330 Hz tone
and "busy" on the main screen. It applies to the PTT, the PTT toggle, the
host link's PTT and VOX, not to a recording that is sent. PTT pressed again
right after an over waits until the receiver is back. `txDisable` is not
touched.

## Talkaround and reverse

MONI+0 on a stored channel with different frequencies goes from as stored to
DIRECT (TX on the RX frequency) to REVERSE (frequencies and FM tones swapped)
and back; `core/channel_dir.c`. In the VFO MONI+0 stays the repeater shift.
The mark takes the place of the clock. Only the working copy of the channel
changes: choosing a channel again, or a restart, brings the stored one back.
REVERSE transmits on the output of the repeater. Over the host link:
`rtxctl.py shift set --direction simplex`, or `rtxctl.py freq RX TX`.

## Battery beep

Setting `battery_warn`, Settings > Accessibility > Battery beep, off by
default: two low beeps at 20, 10 and 5 %, once each until the charge is 10 %
above that level again. Not during a transmission and 20 s after it, when the
reading is low.
