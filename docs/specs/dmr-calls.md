<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DMR calls: whom PTT calls, and when

`core/dmr_call.c`, `rtx/OpMode_DMR.cpp`, `ui/default/ui_dmr_call.c`, branch
`dmr-calls`. The behaviour is our own; other firmwares were only looked at
for the list of features.

## Whom

The first of these that there is:

1. **The call heard last**, for the time of `dmr_reply` after its end: the
   caller of a private call to us, else the talkgroup. Our own answer begins
   the time again. It counts only on the frequency and timeslot of the call. The
   link layer has this target only during the answer, so the call filter
   stays that of the channel. The main screen shows `Re`.
2. **The target typed in**: Menu > Tools > DMR call (`*` switches between
   talkgroup and private, Enter sets it, an empty number goes back), or Enter
   on a DMR contact in Menu > Contacts. It is used only on that receive
   frequency with that contact, until another one is typed in or the radio is
   switched off. The call filter, data and messages
   follow it. The main screen shows `>`.
3. **The contact of the channel.**

The main screen shows `TG` for a talkgroup and `ID` for a private call.
Host link: SET_DMR with a target, `rtxctl.py dmr-call [ID] [--private]`.
STATUS carries the ID PTT calls now.

## When

`dmr_admit` refuses PTT during a call on the timeslot, or while any DMR
signal is received. A refused press stays refused until PTT is released. A
recording to send waits for the channel. An emergency that is on is never
refused. This is not the channel access of a repeater, and `txDisable` is
not touched. A signal of another kind on the channel is not noticed.

## Tones

`dmr_tones`, played by the UI thread: 700 Hz at the end of a call heard,
330 Hz when PTT is refused, and with All 1200 Hz when the transmission
starts.

All three are off by default. Settings > DMR Extras has them.

## Monitor

Key action "DMR listen all" (`KEY_ACTION_DMR_MONITOR`, F1 short or long, not
assigned as delivered), DMR and DMR2: every call of the frequency is played, as
with TG filter None and Any CC, and in either timeslot. Long: while the key is
held. Short: on and off. The second line shows "listen all" without a call.

- With calls in both timeslots the one heard first is played until it ends.
- PTT still calls the target of the channel in its timeslot and colour code.
- Not stored; off after power-on. The filters of the settings are not changed.

`state.dmrMonitor` to `rtxStatus_t.dmrAnySlot` to `struct dmrConfig.anySlot`;
the timeslot is held in `dmr_UV3x0.cpp`. **Not tried on the radio.**
