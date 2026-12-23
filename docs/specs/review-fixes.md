<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Review Fixes (bugs found on `master..3482f4d8`)

The list and state are in `MDUV380_PROGRESS.md`, phase 4. Each fix is one
commit, with the behaviour change stated in its message. The specs of the
non-obvious ones:

- **txDisable during data TX (safety).** Every OpMode stops a transmission
  in progress and goes to OFF within one update when `txDisable` becomes 1:
  POCSAG, RTTY, APRS, SSTV, the CW audio/Hell/DTMF path and M17 packets,
  as OOK and CW carrier keying already do.
- **CW carrier keying and Hell/DTMF.** A Hell or DTMF job is audio whatever
  the CW keying setting; the radio's modulation follows the job, and the
  setting comes back when the job ends. (Work in progress stashed:
  `git stash list`, "WIP review fix: CW Hell/DTMF carrier keying".)
- **Messenger request lost.** A one-shot TX request survives any number of
  configuration syncs until the rtx thread has taken it.
- **DMR RX group race.** The rtx thread gets the group list by value under
  the configuration mutex.
- **FM tones after the mode cycle.** Entering FM from a mode that shares the
  channel union clears the FM fields (tone off, CTCSS, index 0).
- **Settings save during RX.** The delayed save waits while the squelch is
  open or a digital call is received.
- **RTTY message settings.** A messenger RTTY send uses transient state and
  leaves the RTTY mode's own text and SMS flag alone.
- **Host link burst size.** At most `DMR_DATA_MTU / 12` bursts are accepted.
- **Inbox flash region.** Before the inbox erases anything at 0xF00000 it
  checks the region is erased or holds its own records; otherwise it stays
  off and reports it (until the TYT layout question is settled).

## Tests
Host tests where the logic is pure (request latching, burst limit, inbox
region check); the rest on the radio: hold PTT into a menu during POCSAG
and check RF stops.
