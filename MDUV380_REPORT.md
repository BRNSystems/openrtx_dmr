<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 Plus 10 W: what is done and what remains

State of 2026-12-31, `mduv3x0p` at adbaa63f, which the radio
runs. Details of each item are in
`MDUV380_PLAN.md`, the checks to run in `MDUV380_TESTS.md`.

## In short

- The planned features are built up to item 10 of 12 in the plan's "Future"
  list, except the parrot repeater,
  FleetSync sending and importing the factory codeplug's scan lists.
- The software builds for all 14 targets and its 152 tests pass. This firmware
  is on the radio and runs without a recorded crash.
- **The voice modes and most data modes work on the air, both directions**,
  tested with the USRP. Not tried: repeater DMR, private calls, SSTV, file
  transfer, and M17 and YSF with the real microphone.
- Nothing has been pushed since 2026-12-25: 422 commits exist only on this PC.

## Memory left on the radio

| | Free | Enough? |
|---|---|---|
| Flash | 137 of 848 KB | yes: most features took 2 to 15 KB |
| Working memory, FM | 69 of 88 KB | yes |
| Working memory, M17 | 39 of 88 KB | yes |
| Working memory, DMR | 27 of 88 KB | yes, with care: the tightest mode |
| Fast RAM for fixed data | 2.5 of 64 KB | **nearly full**: new features take their memory only while they run |
| Files | 3.5 of 16 MB | yes |

The RT-4D, another radio built from the same code, has 8 bytes of flash left.
What is added must leave its image as it is. Details: `docs/memory-use.md` on
`mduv3x0p`.

## Done

"PC" means checked by tests or the emulator only. "Radio" means also seen
working on the radio, without a signal on the air unless it says so.

### Since the last push of 2026-12-25, newest first

| What | Where | Checked |
|---|---|---|
| One file to many radios, with spare pieces instead of answers | Files > a file > Send to group (TX); Radio > File transfer > Group spare | PC: unit tests, two emulators with damaged signal; radio: the setting; not on the air |
| Up to six confirmed M17 packets in one transmission with one answer | USB net TX: Confirmed | PC: unit tests, two emulators; radio: memory only; not on the air |
| Shorter IP packets in M17, no needless wait before USB network packets | DMR Extras > UDP compress (off by default); the wait needs no setting | PC: unit tests, damaged data; radio: the setting, memory; not on the air |
| Automatic speed for confirmed M17 packets | Settings > M17 > IP Speed: Auto | PC: simulated channels; radio: the setting; not on the air |
| Confirmed M17 packets: only the lost frames are sent again (sending and answering off by default) | USB net TX: Confirmed; DMR Extras > Answer confirmed data | PC: answers of the emulator name the damaged frames, the whole exchange in a unit test; radio: runs; not on the air |
| Weak M17 signals decoded better, about 1 dB: 70 % of voice frames right where it was 28 % | always on | PC: simulated FM channel; radio: runs; not on the air |
| Packets with 1.3 to 5 times the data in M17, of our own and experimental; shorter preamble (both off by default) | Settings > M17 > IP Speed, Preamble | PC: simulated FM channel, ping between two emulators; radio: decoding time measured; not on the air |
| Network, ping and file transfer between radios also in M17 | main menu > USB Network, Tools > Ping | PC: ping and answer between two emulators; not on the air |
| Ping another station by DMR data, and a list of the data packets heard | Menu > Tools | PC: tests with lost and late answers; emulator screens; not on the air |
| Eight games: Breakout, Pong, Blocks (falling pieces), Snake, 2048, Mines, Chess, Four in a row. All also against another radio over APRS, M17 or DMR (off by default); Snake then has both snakes on one field, Blocks sends cleared rows to the other | Menu > Games | PC: whole games between two simulated radios; radio: chess against the computer |
| Main screen with a large frequency or channel name; callsign at power-on (both off by default) | Settings > Display | Emulator; radio: large frequency |
| APRS programs (KISS) open the radio's serial port directly, `rtxctl` still works | Settings > APRS > KISS serial | PC: sent and received in the emulator; radio: runs, nothing sent |
| Received audio measured: 300 to 3000 Hz, enough for 1200 baud data and voice | `docs/hardware-facts.md` | Radio, noise without a signal |
| Send the own MDC1200 ID at PTT press, release or both (off by default) | Settings > Selcall | PC; an independent decoder reads it |
| Show the MDC1200 or FleetSync ID of a caller | Selcall > Data IDs | PC; on the radio it runs without audio gaps |
| Show the 5-tone ID of a caller (ZVEI1, CCIR, EEA) | Selcall > Show callers | PC; on the radio it runs |
| Compressed IP headers in DMR data | DMR Extras > UDP compress | PC |
| The radio as a USB network card, IP over DMR | main menu > USB Network | Radio: address, ping, control over UDP, on Linux only |
| Confirmed DMR data with repeats, faster rates | `rtxctl.py send-data`, `tun` | PC |
| Recordings sent in another mode (WAV in M17/DMR, Codec2/AMBE in FM) | Recorder, Files | PC |
| Signal log, trip computer, waypoints | GPS screens | outdoor checks open |
| Scan lists, leaving a channel out of a scan, scope that stops and listens | scan, scope | needs a signal |
| USB sound: gives way to modes that need the audio, adjustable VOX time | Settings > FM | test in TESTS B16, B17 |
| APRS telemetry and Mic-E positions | APRS stations | PC; no station heard indoors |
| M17 contacts, RX group lists, OOK frequency edited on the radio | codeplug, OOK | entry checks open |
| Voice prompts moved out of the firmware, 118 KB of flash freed | `/voice` | files are on the radio; listening open |
| Help pages read aloud | Menu > Help | listening open |
| Keys lock by themselves, and the PTT with them (off by default) | Settings > Security | emulator; by hand on the radio open |
| VOX on the microphone in FM (off by default) | Settings > FM > VOX (TX) | emulator; levels with real speech open |
| The 16 nearest repeaters by GPS, from a file you supply | GPS screen, key 4 | emulator; outdoors open |
| Power-on PIN | Settings > Security | Radio; real power cycle open |
| Blackout of LEDs and screen | Settings > Security | checks open |
| Tone search for CTCSS and DCS | Settings > FM | Radio: menu; needs a signal |
| 5-tone ID sending, roger beeps | Selcall, Settings > FM | Radio: menus |
| Volume lock, shorter Messages menu, recorder level bar, POCSAG pages saved | various | in the firmware |
| Copying files in the PC's file manager, USB sound at the true rate, PC audio on the speaker | USB | Radio, partly |

Faults fixed in the same time: a lockup that needed the battery pulled when a
recording took over from the PC's audio, the control link dying during
recordings, SSTV and M17 getting no audio while the PC recorded, 16 kHz
recordings played at the wrong speed, and memory running short (USB sound
buffers moved, 3 KB freed). Found with the games: M17 mesh messages were
addressed so that other radios ignored them, and a file could not be sent over
DMR from the Files screen; both fixed, not yet tried on the air.

### Before that

File system and USB file access, voice recorder, band scope, themes, on-radio
help, codeplug editing, APRS station list and digipeater, KISS TNC, DMR alias,
call alert and emergency, mesh messages, file transfer between radios, SSTV,
POCSAG, OOK remotes, CW, RTTY and Hell, noise squelch, low power levels,
settings files, the companion web app and `rtxctl` with scripts, crash log and
watchdog.

## Remaining

### To build, in this order

1. What you approved on 2026-12-30: (done: compression, one file to
   many radios, automatic key lock, microphone VOX, nearest repeater, diagnostics page) satellites; APRS radar,
   voice mail, remote status, weather sensors, OOK record and replay; parrot
   repeater; message encryption, with a switch in the settings. The last two
   are off by default.
2. Bug hunt over the whole code: about half read, eight bugs fixed so far, the last one an over
   with a TX timer that could end as it began.
3. Items of the feature survey that were left out of the plan until now (item
   11b there): squelch and step on the F1 key, APRS message
   acknowledgements and a beacon frequency, frequency trim, a
   average level per over, APRS radar and satellite sky plot,
   nearest DMR repeater by GPS, OOK recording, and others.
4. Later, no order: MMDVM hotspot, scrambler, QR code, audio spectrum,
   satellites, ALL mode, NXDN, P25, D-STAR, soft-modem RX filters, qdmr support.

Also approved on 2026-12-30, after the list above (plan item 10d): weather balloons with the way to them,
APRS with error correction, US weather alerts, ships (AIS), a time server on
USB Network, a Morse trainer, one-time codes, a text gateway between modes.

Small pieces left out so far:

- FleetSync sending: no source says which command is the PTT ID, and a wrong
  one could trigger something in another radio.
- MDC1200 emergency, and own IDs with the letters A to F.
- Opening the squelch or alerting on the own 5-tone ID.
- Importing the scan lists of the factory codeplug.

### To test on the air (USRP or second radio, 433 MHz ISM, lowest power)

- FM: roger beeps, 5-tone and MDC1200 IDs both ways, tone tail, TX timer, PTT
  toggle, blackout, **deviation of everything sent through the processor**
  (recordings, MDC1200, FM TX rec).
- DMR: confirmed data, IP and compressed headers, alias, call alert, radio
  check, emergency. Unknown until then: whether the chip handles the longer
  data blocks as its documents say.
- M17: mesh messages, file transfer, a channel's contact as destination.
- IP over M17, and which of the fast speeds the radio passes at all.
- Games between two radios, over APRS, M17 and DMR.
- Data modes: OOK, POCSAG, KISS, APRS digipeater, recordings in another mode.
- Receiving: tone search, noise squelch on weak signals, scope listen, FleetSync
  from a real Kenwood and MDC1200 from a real Motorola radio.

### To test without transmitting

- Outdoors with GPS: waypoints, trip, signal log, GPX, APRS on 144.800 MHz.
- By ear: the voice prompts and the help reading.
- By hand: speed of the moving games and of chess at Hard, PIN over a real power cycle, blackout, themes, file manager editing.
- USB Network and USB sound on Windows and macOS.
- Low power levels in mW, with a dummy load and power meter.

### Tested on the air with the USRP (2026-12-31, 433.5 MHz, 1 mW)

DMR did not transmit at all on this radio until today: fixed. Both directions
work for DMR text and voice, FM, M17 text, POCSAG, APRS and RTTY; CW and DTMF
are sent correctly. Not tried: DMR through a repeater, M17 voice, SSTV, YSF.

### Waiting on you

1. Before using DMR on a repeater: your own DMR ID. The one set, 2319999, is
   made up for the tests.
2. Volume knob: is it loud right after silence, then quieter as you turn up?
   If so, the gain is encoded wrongly and I fix it.
3. Are other message screens still cluttered, such as the list of 13 modes
   after New Message?
4. Push of the 422 commits, when you want it. Before any pull request you have
   to sign off the commits yourself.

### Tidying up

- About 55 worktrees remain, and the disk is 95 % full (87 GB free). Many
  belong to merged branches, some to Copilot; none was removed.
- The main checkout has formatting changes in 8 files and several loose text
  files that are not mine; left as they are.
- Test data on the radio: OOK preset "ae", channels TEST ISM and TEST2.
