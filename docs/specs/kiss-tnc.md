<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# KISS TNC for APRS / AX.25

Direwolf, Xastir, APRSdroid and similar programs talk KISS to a TNC. The
radio's USB descriptors stay as they are (no new CDC port): the AX.25 frames
cross the existing host link (`core/hostlink.h`, SLIP + CRC), and
`scripts/rtxctl.py kiss` turns them into a KISS pseudo-terminal and/or a TCP
KISS port on the PC. With the setting `kiss_serial` a KISS program may also
open the serial port itself, see [KISS on the serial port](#kiss-on-the-serial-port).

```
APRS program <-- KISS --> rtxctl.py kiss <-- host link (USB) --> OpMode_APRS
```

## Host link

Command `HOSTLINK_CMD_KISS` (0x6C), first payload byte the operation:

| op | name   | payload            | response (after the status)                      |
|----|--------|--------------------|--------------------------------------------------|
| 0  | START  | -                  | -                                                |
| 1  | STOP   | -                  | -                                                |
| 2  | SEND   | AX.25 frame        | -                                                |
| 3  | STATUS | -                  | flags u8, received u32, dropped u32, sent u32    |

* START allocates the queues (about 1 KB of heap) and starts the delivery of
  received frames; STOP frees them. A failed write to the port (the PC went
  away) also stops it. START again clears the queues and the counters.
* SEND takes one AX.25 frame as KISS port 0 carries it: destination, source,
  up to 8 digipeater addresses (7 bytes each, callsign characters shifted
  left by one, SSID byte `CRRSSID0` with the H bit in bit 7 and the end
  marker in bit 0), control 0x03, PID 0xF0, then the information field of up
  to 256 bytes; no flags and no FCS. Other frame types (connected mode,
  other PIDs) are answered -EINVAL: the radio sends UI frames only.
* SEND answers -EPERM unless the KISS bridge was started, the setting
  `kiss_tx` is on, the mode is APRS and `txDisable` is clear; -EBUSY while two
  previous frames wait for the rtx thread (the PC sends the next one after
  the response); -EINVAL for a bad frame. The
  response only says the frame is queued: OpMode_APRS sends it when it is
  not transmitting, with the same checks again. `txDisable` is never
  overridden.
* STATUS flags: bit 0 started, bit 1 a SEND would be accepted now (setting,
  mode, txDisable). Counters since START: frames received and queued for the
  PC, dropped (queue full), sent (taken by OpMode_APRS).

Event `HOSTLINK_EVT_KISS` (0x4E): payload one received AX.25 frame in the
same layout. Sent while the bridge is started, whatever the event mask (the
PC may keep the mask at 0). The decoder checks the FCS, so only good UI
frames arrive; digipeated copies are delivered too. Up to 2 frames queue for
the host link thread; a third is dropped and counted.

## KISS on the serial port

KISS and the host link have the same framing (SLIP: 0xC0 delimits, 0xDB
escapes), and no frame of the host link has the type 0x00, the first byte of a
KISS data frame of port 0. So with `kiss_serial` on both share the port:

* From the PC: a frame of type 0x00 is an AX.25 frame to send, with the rules
  of SEND. Nobody answers it: a refused frame, or a third one while two wait,
  is lost. TXDELAY, P, SlotTime, TXtail, FullDuplex and Return are shorter
  than a frame of the host link, and SetHardware fails its CRC: all ignored.
* To the PC: each received frame as a KISS data frame of port 0, without the
  host link's sequence number and CRC. While `rtxctl.py kiss` runs (START to
  STOP) they go as events to it instead.
* `rtxctl.py` works as before, but not at the same time as a KISS program:
  two programs reading one port take each other's bytes. Debug text and the
  host link's own events (recorder, SSTV) also reach the KISS program, which
  drops them: their type is a KISS command it does not know.
* The queues (about 1.4 KB of heap) stay while the setting is on.

Frames waiting to be sent are dropped when sending is no longer allowed, so
none goes out when APRS is chosen again later.

## Settings

`kiss_serial`: a bit beside `kiss_tx`; Settings > APRS > KISS serial, default
off.

`kiss_tx` (settings_t, appended at the end; Settings > APRS > KISS TX), default
off. Received frames reach the PC whatever it says; only transmission needs it.

## rtxctl.py kiss

`rtxctl.py kiss [--pty] [--tcp [HOST:]PORT] [--aprs]`: with neither option
both a pty (path printed) and TCP port 8001 on 127.0.0.1 are opened.

* KISS framing: FEND 0xC0 delimits; FESC 0xDB escapes FEND (FESC TFEND 0xDC)
  and FESC (FESC TFESC 0xDD). The first byte of a frame is port (high
  nibble) and command (low nibble). Command 0 on port 0 is a data frame and
  goes to SEND; other ports are dropped. TXDELAY, P, SlotTime, TXtail,
  FullDuplex (commands 1 to 5), SetHardware (6) and Return (0xFF) are
  accepted and ignored: the radio's modulator adds its own preamble, and has
  no carrier detect to persist on (open: CSMA).
* Received frames are written to every client as KISS data frames, port 0.
  TCP clients get all of them; the pty gets them while something has it
  open.
* A frame the radio refuses (-EPERM) is dropped with a one line message on
  stderr, once per second at most.
* `--aprs` switches the radio to the APRS mode first.
* The bridge sends START on opening and STOP on exit.

## Tests

* Python: KISS escaping and unescaping, split and merged frames, command and
  port handling, and the bridge against a fake host link (test_rtxctl.py).
* Catch2: packing and unpacking of AX.25 addresses and frames, rejection of
  non-UI frames and malformed frames, queue limits, the transmit permission
  rule, the queues with `kiss_serial` (tests/unit/hostlink_kiss.cpp).
* Emulator built with `CONFIG_APRS` (2026-12-30, by hand): two KISS frames
  written to the port after KISS parameters are sent, and their audio, played
  back into the receiver, arrives as the same KISS frames; `rtxctl.py`
  answers in between; nothing is sent with either setting off.

## To check on the radio

* On a dummy load with `kiss_tx` on: a frame from Direwolf's `kissutil` or
  `rtxctl.py kiss` + `nc` goes out as 1200 baud AFSK and decodes in another
  receiver. Needs TX approval.
* Receive: stations heard by the radio appear in Direwolf as KISS input and
  in the APRS stations list.
