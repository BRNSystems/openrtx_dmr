<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Guide to this firmware

This is the user guide of an OpenRTX fork for the TYT MD-UV380 and MD-UV390
handheld radios. It replaces the factory firmware. It adds analog, digital and
data modes, a file system on the radio's flash, a recorder, small scripts and
control from a PC.

## Pages

| Page | What is in it |
|---|---|
| [Installing and updating](installing.md) | build, flash, DFU mode, backup, first conversion |
| [Screens and keys](screens-and-keys.md) | main screen, MONI macros, F1, menu tree, codeplug editor |
| [Voice modes](voice-modes.md) | FM and tones, DMR, M17, System Fusion, NXDN, D-STAR, P25 |
| [Data modes](data-modes.md) | APRS, weather balloons, RTTY, POCSAG, CW, Hell, DTMF, SSTV, OOK remotes |
| [Scan, dual watch, scope, fox hunt](receive-tools.md) | finding and following signals |
| [Messages and contacts](messages.md) | texts, contacts, files between radios, mesh, games |
| [GPS and tools](gps-and-tools.md) | position, waypoints, trip, logs, calculator, ping |
| [More tools](more-tools.md) | battery, QR code, audio spectrum, missed calls, over reports, satellites, radar of APRS stations, locator, sunrise, fixed position, converter, Morse trainer, one-time codes, relay, PACE plan, schedules, net control, settings profiles, digit shortcuts, zones by position |
| [Recorder and voice prompts](recorder.md) | recording, playing, sending, spoken menus |
| [Files on the radio](files.md) | folders, USB Files, settings.ini, CSV codeplug |
| [Scripts on the radio](scripts.md) | automation, with worked examples |
| [The demo](demo.md) | scripts, web pages and samples in one command, a five minute tour |
| [Standby and event log](standby-and-log.md) | staying on with the knob off, Last heard |
| [Networking](networking.md) | USB Network, web pages, terminal, IRC, IP over DMR and M17, KISS, what reaches what |
| [rtxctl.py](rtxctl.md) | the PC tool, by task |
| [Settings reference](settings.md) | every setting, key, choices, default |
| [All features and their state](features.md) | what there is, where it is, and how far it was tested |
| [Limits and what is untested](limits.md) | read this before you rely on something |
| [For developers](developer.md) | where things are, how to add things |

The design notes behind each feature are in [../specs](../specs/README.md).

## Which radios

| Radio | Firmware | Notes |
|---|---|---|
| MD-UV380/UV390 Plus, 10 W | `mduv3x0p` | |
| MD-UV380/UV390, 5 W | `mduv3x0` | not tested on such a radio |
| Either one with the OpenRTX hardware modification | `mduv3x0p_mod`, `mduv3x0_mod` | adds M17, System Fusion, NXDN, D-STAR, P25 |

All tests on a radio were made on one modified MD-UV390 Plus. See
[Limits](limits.md).

On an unmodified radio these modes and weather balloons are missing from
the mode list, and the mode OOK only sends. Mesh and what else uses M17 are
missing too. Everything else in this guide is there. APRS, RTTY, POCSAG, CW and SSTV
reception on an unmodified radio takes another path inside the radio, and that
path has not been tried on real hardware.

## Safety and law

- **You need a licence to transmit**, or a frequency band and power that are
  free of licence in your country. The firmware does not know your rights. It
  lets you tune the whole range the radio can do.
- This firmware removes the type approval of the radio. In licence-free
  services such as PMR446 only approved radios may be used in most countries.
- Set your own callsign (**Settings > M17 > Callsign**, also used by APRS) and
  your own DMR ID (**Settings > DMR > DMR ID**). The callsign is `N0CALL` and
  the ID is 0 as delivered. On unmodified radios there is no M17 menu: set the
  callsign with `rtxctl.py config set callsign=...` or in `settings.ini`.
- Encrypting what you send is forbidden in amateur radio in most countries.
  Voice and data are never encrypted here. Texts over M17 and DMR can be, see
  [Encrypted texts](messages.md#encrypted-texts); this is off as delivered. The
  Ciphers tool is a toy.
- Never transmit without an antenna or a dummy load.
- There is no transmit time limit as delivered. Set **Settings > Radio >
  TX & shift > TX Timer** and **Timer ends TX** if a stuck key would be a
  problem.

### What transmits by itself

Everything that would transmit without your key press is **off** as delivered:

| Feature | Where to turn it on |
|---|---|
| Voice operated transmit | Settings > FM > VOX (TX) |
| PC audio starts a transmission | Settings > FM > USB TX |
| Answers to call alert, radio check, data, pings | Settings > DMR Extras |
| Receiving files (it sends answers) | Settings > Radio > File transfer > File receive |
| IP packets of the PC | Settings > DMR Extras > USB net TX |
| APRS beacons, acknowledgements, digipeater, frames of APRS programs | Settings > APRS |
| Texts sent again until confirmed | Messages > Settings > Repeat |
| Waking repeaters while looking for one | Settings > DMR Extras > Open repeater |
| Position with each DMR call | Settings > DMR Extras > Send position |
| Parrot repeater, text gateway | Tools > More tools > Relay |
| Answer to a question for the status | Tools > Status by radio > Answer |
| Mesh relay and mesh answers | Messages > Settings |
| Web page, command line and chat by radio | USB Network > By radio > Answer |
| Radio games | Games > Radio games |
| Scripts | Tools > Scripts > Settings > May transmit |
| Transmitting while the knob is off | Settings > Security > Stay on, TX |
| All of these in menus, or in the dark too | Settings > Radio > TX & shift > TX without PTT |

One thing works without a setting: a PC connected to the USB port can make the
radio transmit with `rtxctl.py`. Connect it only to a PC you trust.

On the radio, an entry that transmits when you choose it ends in **(TX)** in
most places.

## First steps

1. [Back up the radio and install the firmware](installing.md). Do not skip the
   backup: it holds the calibration of your radio.
2. Set your callsign and your DMR ID.
3. Check the transmit power (**MONI + 6**). It is 1 W as delivered.
4. Hold `#` on any entry of a settings menu to read what it does.
5. Learn the [MONI macros](screens-and-keys.md#moni-macros). They are the
   quickest way to tones, bandwidth, mode, power and squelch.
6. Optional: load the [voice prompts](recorder.md#voice-prompts), a
   [DMR user list](files.md#user-list) and your
   [channels as CSV](files.md#codeplug-as-csv).
