<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# APRS: what is sent without the PTT

Acknowledgements of messages, position beacons by time and by movement, and an
SOS beacon started by hand. All are off by default, work in the APRS mode only,
and every TX inhibit stops them: a receive-only channel, an open menu, locked
keys with "Lock PTT", standby. "Stay on, TX: Answers" lets acknowledgements
through, not beacons.

## Settings (Settings > APRS)
| Key | Menu | Values | Default |
|---|---|---|---|
| `aprs_beacon` | Beacon | Off, 1, 2, 5, 10, 15, 30, 60 min | Off |
| `aprs_move` | Beacon after move | Off, 100 to 3000 m | Off |
| `aprs_ack` | Acknowledge | Off, On | Off |
| `aprs_path` | Path | Direct; WIDE1-1; WIDE1-1, WIDE2-1 | Direct |

The SOS beacon is the F1 action "APRS emergency" and is not a setting: it is
off after power-on.

## Behaviour
- The channel must be quiet at two looks 250 ms apart (`rtx_channelQuiet()`).
- **Beacon**: `!` position report, symbol car, no comment, with a GPS fix only.
  The first one 10 s after the mode was entered, so that a scan passing by
  sends nothing. With both settings on, whichever is due first; then both start
  again. At most one in 30 s. Leaving the mode does not start the time again.
- **Acknowledgement**: `:SENDER   :ackNNN` for a message to the own callsign
  that has a number (`{NNN`). Messages to `ALL` are not acknowledged. It is
  given up after 30 s on a busy channel. The same message is acknowledged again
  when it comes 30 s after the last acknowledgement or later.
- A message with a number that comes again within 10 minutes is not stored
  again, whatever the settings.
- **SOS**: at once and then every minute until the key is pressed again, or the
  radio is switched off. Position report with the symbol Emergency (`\!`) and
  the comment `!EMERGENCY! SOS`; without a fix a status report with the same
  text. On a busy channel it waits 10 s at most, then it is sent anyway. It can
  be started in the APRS mode only; the screen shows "SOS beacon on".

Not done: speed dependent and corner beacons. Own messages and their
acknowledgements: [message-delivery.md](message-delivery.md).

Sources: APRS Protocol Reference 1.0.1, chapters 6, 8, 14 and 16 and appendix 2
(https://hamwaves.com/prs/doc/2000.aprs.1.01.pdf);
http://www.aprs.org/aprs12/EmergencyCode.txt.

## Interfaces
- `core/aprs_auto.h`: decides and writes the information field, no hardware,
  unit tested.
- `OpMode_APRS::sendAutomatic()` sends it.
- `state.aprsSos`, set by the UI.
- `CONFIG_APRS_AUTO`: MD-UV3x0.
