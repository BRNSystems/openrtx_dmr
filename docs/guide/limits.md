<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Limits and what is untested

[Back to the guide](README.md)

State of 2026-12-31. All tests on a radio were made on **one modified MD-UV390
Plus (10 W)**. No 5 W radio and no unmodified radio was tried.

"On the air" means: a software radio on the other side, 433.5 MHz, about 1 mW, a
short distance. It says nothing about range.

A list of every feature with its state is in [All features](features.md).

## Tried on the air

| What | Radio sends | Radio receives |
|---|---|---|
| FM voice | yes | yes |
| DMR voice and text | yes | yes |
| DMR2 voice | yes | yes |
| M17 voice, texts, also encrypted ones | yes | yes |
| M17 pings and data, with a pager | yes | yes |
| System Fusion voice | yes | yes |
| NXDN, D-STAR | yes | yes |
| P25, who calls | not built | yes |
| APRS, RTTY, POCSAG | yes | yes |
| APRS with error correction | yes | yes, one packet of each kind |
| CW | yes | yes, 25 words a minute |
| DTMF, all 16 digits | yes | some of them |
| SSTV, Robot, Martin, Scottie, PD50, PD90, PD120 | yes | yes |
| SSTV, SC2-180 | yes | the first 95 s |
| SSTV, PD160, PD180, PD240, PD290 | not tried | the first 95 s |
| Hell | yes | not built |
| 5-tone calls | yes | yes |
| APRS beacons while in FM | yes | |
| FLEX, weather balloons, 406 MHz beacons, DSC, ATIS | | yes |
| Weather warnings (SAME), a test alert | | yes |
| OOK remotes | not tried | an EV1527 code, not from a real remote |
| Answers to confirmed DMR data, also in the dark | yes | yes |
| Status by radio in M17, asked by a pager: *Status* | yes | yes |
| Parrot in FM; gateway from POCSAG to M17 and back | yes | yes |
| Refusing the PTT on a busy channel, FM and DMR | yes | |
| PTT in menus, TX without PTT: Any screen, in M17 | yes | |
| A script that transmits, ended at its time limit, FM | yes | |
| Battery save, calls in four modes | | yes |

NXDN, D-STAR, P25, FLEX, balloons, beacons and ships were tried against our own
test programs only, written from the same documents. A misread document would not
show. No radio or transmitter of another maker was heard.

**VHF** was tried at 169.4375 MHz with FM, CTCSS, DMR, M17, System Fusion, APRS,
POCSAG, RTTY, CW, DTMF, 5-tone, MDC1200, SAME, SSTV and Hell. DMR texts were
received there in 54 of 64 tries, on UHF in 47 of 48.

**DMR and System Fusion voice** sent before the evening of 2026-12-31 was damaged
by a wrong table in the voice encoder. DMR was measured again: no wrong bit in 126
frames. System Fusion now sends the same speech data as DMR.

M17 and System Fusion voice was sent with the PTT of the PC, which sends silence.
The microphone in these modes was not tried.

## Tried on the radio without a signal

- With a Linux PC at the cable: USB Network, web page with login, files and board,
  test services, command line, chat room, browser, terminal, IRC, address list,
  `rtxctl.py --port udp`, rigctld.
- Scripts, see [there](scripts.md#what-was-tried).
- PACE plan, schedules, net control.
- Received audio measured: 300 to 3000 Hz. The tone filter runs in FM; nobody has
  judged how it sounds.
- CSV import of 395 channels, PIN and blackout menus, the settings of standby,
  chess against the computer.

## What does not work yet

- **A whole web page by M17.** The question for the login arrives at the pager that
  asked, the page after it does not.
- **DMR texts to that pager.** It cannot read them; a software radio could.

The packets of the radio were measured and are good in M17. The fault is being
looked for in the pager. With a second radio neither was tried.

## Not tried on a real radio or not on the air

| Area | Open |
|---|---|
| FM | 1750 Hz tone, DTMF keys, tone search for DCS, FleetSync, VOX, noise squelch with weak signals, PTT toggle |
| DMR | repeaters, call alert, radio check, **emergency**, CC finder, search for repeaters, radios of other makers |
| M17 | microphone, reflectors and hotspots, BERT, fast speeds, confirmed packets |
| Data | receiving SSTV in all modes but Robot 36, sending PD160 to PD290, Hell, sending OOK codes, sensors, KISS, digipeater, APRS beacons and acknowledgements, APRS from real stations, weather balloons, calls of ships, distress beacons, FLEX pagers |
| Between radios | file transfer, mesh, radio games, *All* of status by radio, encrypted texts in DMR, repeated texts |
| Network | IP and pings in DMR between two radios; IP of the PC by radio; browser, terminal, command line and `rtxctl.py` by radio; Windows and macOS; pages by scripts; second ID and *Own* addresses; name search |
| Transmitting | TX without PTT: Also when dark |
| Recorder | sending a recording, recording your own FM |
| More tools | satellites, radar, locator, fixed position, converter, missed calls, Morse trainer, one-time codes, battery time left, QR codes, audio spectrum; the parrot in DMR and M17 |
| GPS | waypoints, trip, signal log, nearest repeaters outdoors |
| Scope | Auto listen with real signals |
| Standby | how long the battery lasts, what Battery save saves; safe power-on; power off when idle |
| Power | the levels Min to 25 mW were never measured. They are estimates |

These features were tested by automatic tests and mostly in an emulator on a PC.
They may work. Try them with a dummy load or low power before you count on them.

## Limits that stay

- One receiver. Scan, dual watch and the scope share it.
- M17, System Fusion, NXDN, D-STAR, P25, weather balloons and hearing OOK remotes
  need the hardware modification.
- P25 shows who calls, but has no voice.
- No SSB, air band AM or broadcast FM. More in
  [Not built](features.md#not-built).
- Voice is never encrypted. Only [texts](messages.md#encrypted-texts) over M17 and
  DMR can be, between radios with this firmware.
- Data is slow: about 200 bytes a second in DMR.
- File transfer up to 64 KB. DMR and M17 texts up to 64 characters.
- System Fusion and D-STAR are not recorded. DMR, M17 and the recorder share the voice codec,
  so not every format can be recorded in every mode.
- Nothing proves who sent a digital message. Anybody can use any callsign or ID.
- The serial port asks for no password. UDP and the web page do, but do not
  encrypt. The password is kept as text on the radio.
- The PIN does not protect the files, nor the keys of the one-time codes in them.
- Factory programming software does not work.
- The 16 MB flash is shared by all files. With voice files and a user list about
  3.5 MB were free.

## Small faults you may notice

- `#` shows no help on entries that do something or belong to the channel, for
  example Tone search and Offset.
- The mode OOK does not read pulses shorter than 0.25 ms. Many weather stations
  and all tyre sensors send another kind of signal, which it does not hear.
- In the mode CW the screen shows the first 52 characters it read and no more after
  them, until you change the frequency or the mode.
- Some settings can be changed but have no effect any more. They are listed
  under [Unused](settings.md#unused).
- In `settings.ini` the settings of mesh, standby, scripts, KISS and receiving
  files are in the section `[radio]`. They stay there, so that saved files
  still load.
