<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# APRS iGate on the PC

`scripts/rtxctl_igate.py` passes the APRS packets the radio hears on to the
internet service APRS-IS. One way only: it reads what the server says to know
whether the login was accepted, drops the rest, and never gives the radio
anything to transmit. No firmware is involved but the frames of the
[KISS bridge](kiss-tnc.md) (KISS START, `HOSTLINK_EVT_KISS`, KISS STOP).

## Connecting
- Without `--server` it is a dry run: it prints what it would send. So it is
  with `--dry-run`, whatever else is given.
- With `--server` it needs `--callsign` and `--passcode` too; if one is missing
  it ends with an error and connects to nothing. There is no default server, and
  the program does not compute a passcode. -1 is refused: with it a server takes
  no packets.
- The passcode may be in the variable `OPENRTX_APRS_PASSCODE`.
- It sends nothing before the server has answered `verified`. After
  `unverified` it ends.
- A lost connection, or a server silent for 2 minutes, is tried again after 10,
  30, 60, 120, then every 300 s. What is heard meanwhile is not kept.

## What is passed on
All UI frames with control 0x03 and PID 0xF0, as
`SOURCE>DESTINATION,PATH,qAO,CALLSIGN:information`; `qAO` marks a gate that only
receives. Kept off:
- TCPIP, TCPXX, NOGATE or RFONLY in the path, or in that of a third-party packet;
- general queries (`?`), and packets without information;
- the same packet again within 30 s, which a digipeater sent once more;
- lines over 512 bytes with their end.

A third-party packet (`}`) loses its outer header. The information ends at the
first CR, LF or NUL, so that nobody on the air can write a second line in the name
of somebody else.

## Sources
- <http://www.aprs-is.net/IGateDetails.aspx>: what a gate passes on, `qAO`,
  third-party packets.
- <http://www.aprs-is.net/Connecting.aspx>: login, length of a line, comments.
- The 30 s for repeats and the cut at the end of the line are our choice.

## Tests
`scripts/test_rtxctl_igate.py`: frames, all reasons to keep one off, a server on
the same PC, and that nothing is connected in a dry run or without all three
options. Not tried: a real server, the radio.
