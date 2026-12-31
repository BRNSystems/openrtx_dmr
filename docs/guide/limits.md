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

## Tried on the air

| What | Radio sends | Radio receives |
|---|---|---|
| FM voice | yes | yes |
| DMR voice and text | yes | yes |
| DMR2 voice | yes | yes |
| M17 voice and text | yes | yes |
| System Fusion voice | yes | yes |
| APRS, RTTY, POCSAG | yes | yes |
| CW, DTMF | yes | not built |
| Refusing the PTT on a busy channel, FM and DMR | yes | |

M17 and System Fusion voice was sent with the PTT of the PC, which sends silence.
The microphone in these modes was not tried.

## Tried on the radio without a signal

- USB Network with Linux: address, ping to the radio, `rtxctl.py --port udp`.
- Scripts, see [there](scripts.md#what-was-tried).
- Received audio measured: 300 to 3000 Hz.
- CSV import of 395 channels, PIN and blackout menus, the settings of standby,
  chess against the computer.

## Not tried on a real radio or not on the air

| Area | Open |
|---|---|
| FM | 1750 Hz tone, CTCSS and DCS with signals, tone search, tone tail, roger beep, 5-tone, MDC1200, FleetSync, weather warnings, VOX, noise squelch with weak signals |
| DMR | repeaters, private calls and answers, talker alias, call alert, radio check, **emergency**, CC finder, radios of other makers |
| M17 | microphone, reflectors and hotspots, BERT, fast speeds |
| Data | SSTV in both directions, Hell, OOK remotes in both directions, KISS transmit, digipeater, APRS from real stations, APRS with error correction, weather balloons |
| Between radios | file transfer, mesh, radio games |
| Network | IP over DMR and M17, ping, confirmed data; USB Network on Windows and macOS; web page and test services, also by radio; password; other addresses than 12.x |
| Recorder | sending a recording, recording your own FM |
| More tools | all of them, see [More tools](more-tools.md) |
| GPS | waypoints, trip, signal log, nearest repeaters outdoors |
| Scope | Auto listen with real signals |
| Standby | how long the battery lasts, what Battery save saves |
| Power | the levels Min to 25 mW were never measured. They are estimates |

These features were tested by automatic tests and mostly in an emulator on a PC.
They may work. Try them with a dummy load or low power before you count on them.

## Limits that stay

- One receiver. Scan, dual watch and the scope share it.
- M17, System Fusion and weather balloons need the hardware modification.
- No D-STAR, P25, NXDN, SSB, air band AM or broadcast FM.
- No encryption.
- Data is slow: about 200 bytes a second in DMR.
- File transfer up to 64 KB. DMR and M17 texts up to 64 characters.
- System Fusion is not recorded. DMR, M17 and the recorder share the voice codec,
  so not every format can be recorded in every mode.
- Nothing proves who sent a digital message. Anybody can use any callsign or ID.
- The serial port asks for no password. UDP and the web page do, but do not
  encrypt. The password is kept as text on the radio.
- The PIN does not protect the files, nor the keys of the one-time codes in them.
- Factory programming software does not work.
- The 16 MB flash is shared by all files. With voice files and a user list about
  3.5 MB were free.

## Small faults you may notice

- The help text of **F1 long** says it speaks a summary. It always opens
  Messages, unless you assign another action.
- The key map in **Menu > Help** misses newer keys.
- In SSTV mode the main screen says "M1" for the sent picture, also when Robot 36
  or 72 is chosen.
- `#` shows no help on some entries, for example VOX (TX), Busy ch. and SSTV TX.
  The [settings reference](settings.md) has the text.
- An OOK preset is chosen by opening it and pressing Save Profile.
- The mode OOK does not read pulses shorter than 0.25 ms. Many weather stations
  and all tyre sensors send another kind of signal, which it does not hear.
- Some settings can be changed but have no effect any more. They are listed
  under [Unused](settings.md#unused).
