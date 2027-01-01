<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MMDVM hotspot over USB

The radio is the modem of a hotspot program on the PC: what it receives goes to
the program, what the program sends goes on the air.

Source: "MMDVM Specification", 2015-09-22
(https://www.f5uii.net/wp-content/uploads/2016/08/MMDVM-Specification-20150922.pdf),
the only public description of the serial protocol found. No program source was
read for this. What later programs added to the protocol is therefore **not
known here**: a program that insists on it will not start with this modem.

```
hotspot program <-- MMDVM, pty --> rtxctl.py mmdvm <-- host link --> OpMode_*
```

The framing is done on the PC, as for [KISS](kiss-tnc.md): the radio only
carries the bytes of the frames, so that little flash is needed.

## What works as a modem

| Mode | | Why |
|---|---|---|
| System Fusion | both ways | frames of 120 bytes, as received and sent |
| D-STAR | both ways | header of 41 bytes, frames of 9 + 3, end |
| DMR | no | the HR_C6000 gives decoded voice and link control, not the 33 bytes of a burst, and a hotspot program sends bursts with their sync and embedded data |

It needs the audio modification, as both modes do. One mode at a time: the one
the radio is in. It is announced as the only one enabled.

## Host link

Command `HOSTLINK_CMD_HOTSPOT` (0x74), first payload byte the operation:

| op | name | payload | response (after the status) |
|----|------|---------|-----------------------------|
| 0 | START | - | - |
| 1 | STOP | - | - |
| 2 | SEND | type u8, data | - |
| 3 | STATUS | - | flags u8, mode u8, free u16, received u32, dropped u32, sent u32 |

Event `HOSTLINK_EVT_HOTSPOT` (0x4F): type u8, data. The types are those of the
MMDVM protocol, so that the PC only adds the start and the length:

| type | | data |
|------|---|------|
| 0x10 | D-STAR header | 41, with its check, without coding |
| 0x11 | D-STAR frame | 9 voice, 3 slow data, as on the air |
| 0x12 | D-STAR lost (event only) | - |
| 0x13 | D-STAR end | - |
| 0x20 | System Fusion frame | 120, with the sync word |
| 0x22 | System Fusion lost (event only) | - |

* START allocates two queues (1.2 kB of heap), STOP frees them, as does a failed
  write to the port. While started, receiving all modes and APRS beacons on
  another channel rest.
* `free` is what fits in the queue for the air, in bytes; each frame needs its
  type and its data.
* SEND: -EPERM without START, without the setting, in another mode or where the
  radio may not transmit; -EBUSY with a full queue; -EINVAL for a wrong type or
  length, and for a D-STAR frame without a header before it.
* STATUS flags: bit 0 started, bit 1 a SEND would be accepted now, bit 2
  transmitting for the PC.

## Transmitting

Setting `hotspot_tx` (Tools > More tools > Relay > Hotspot TX), **off** by
default. It is a transmission that no PTT started: the rules are those of the
[parrot](parrot.md), with the same settings for the longest transmission
(`relay_time`) and the share of time (`relay_share`), and one account for all
that relays. TX disable, receive only channels, the band limits and standby are
checked as for everything the radio sends by itself. The PTT comes first: it
ends the transmission for the PC.

A transmission starts with 200 ms queued, or with the end of a short one, once
the channel was quiet for 0.3 s. What could not start within 2 s is dropped, not
sent late. If the PC falls behind, the transmission ends; the rest of a D-STAR
call is then refused, for its header is gone.

## rtxctl.py mmdvm

Opens a pseudo-terminal for the program, at any speed.

| Frame | Answer |
|---|---|
| 0x00 version | protocol 1, a text |
| 0x01 status | the mode of the radio, its state, TX, free frames per mode, 0 for DMR |
| 0x02 config | ACK if the mode of the radio is among those wanted, else NAK 4. Levels, inversion and TX delay stay the radio's own |
| 0x03 mode | ACK for idle and the mode of the radio, else NAK 2 |
| 0x10 to 0x13, 0x20 | sent; NAK 2 not now, 4 wrong, 5 no room |
| 0x21 end | nothing more of this call goes to the program |
| others | NAK 1 |

## Tests

`tests/unit/hotspot.cpp`: queues, limits, age, refusals. `test_rtxctl.py`: the
protocol, with the bytes of the specification. Not tried: any hotspot program,
and the air.
