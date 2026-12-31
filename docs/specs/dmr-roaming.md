<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Roaming between DMR repeaters

When the repeater in use is not heard any more, the radio looks for another
one that carries the same talkgroup.

## Behaviour

- Setting `dmr_roam` (DMR Extras > Search repeater, default Off): 10 s to
  10 min. It works on the MEM screen, on a DMR channel whose transmit and
  receive frequencies differ, also in standby.
- The group: the repeater channels of the zone (without a zone, of all
  channels) with the same contact as the channel in use, 16 at most.
- "Heard" is any DMR burst with the colour code of the channel: calls of
  either timeslot, and what a repeater sends in its hang time.
- After the time without it, each other repeater is listened to for the guard
  and DMR listening times of the scan settings. The strongest one heard becomes
  the channel; with none the radio goes back. Then the time starts again.
- PTT and keys end a round at once, on the channel it began on. PTT cannot
  transmit on a repeater only being listened to.
- Off during a scan and with dual watch on.
- A repeater sleeps when nobody uses it, and then cannot be told from one out
  of range. Setting `dmr_roam_wake` (Open repeater, default Off) sends one
  wake-up burst (BS activation CSBK, ETSI TS 102 361-2) to each, the one in
  use first: if that answers, the round ends. It transmits by itself, so
  never with TX off, on a busy channel, or in standby that sends only
  answers, and at least a minute passes between rounds.

## Interfaces

- `core/dmr_roam.h`: the round. No hardware, unit tested.
- `ui/default/ui_roam.c`: the group and the tuning; `CONFIG_DMR_ROAM`.
- `SMS_TX_REQUEST_DMR_WAKE` to OpMode_DMR, `dmr_wake()` of the link layer.

## Tests

`tests/unit/dmr_roam.cpp`, `dmr_opmode.cpp`. With real repeaters: open.
