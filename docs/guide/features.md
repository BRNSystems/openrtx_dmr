<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# All features and their state

[Back to the guide](README.md)

For the MD-UV380 and MD-UV390, state of 2026-12-31.

## Is it complete?

**Nearly everything that was planned is built. Much of it has not been tried on
the air.**

- **Built and tried on the air**: the voice modes FM, DMR, M17, System Fusion,
  NXDN and D-STAR, and the common data modes. Always at a short distance and with the
  lowest power, against a software radio or a pager with an own firmware.
- **Built, but not tried on the air**: DMR over a repeater, most extras of DMR
  and M17, APRS acknowledgements, file transfer, mesh, games between radios.
  They passed the automatic tests. Some of them may not work.
- **Does not work yet**: a whole web page by radio, see
  [Limits](limits.md#what-does-not-work-yet).
- **Not built**: the voice of P25 and some smaller things. The
  list is [at the end](#not-built).

## How to read the tables

| State | Meaning |
|---|---|
| **On the air** | tried by radio, the cell says how |
| **On the radio** | tried on the radio, but not by radio |
| **Tests only** | tried by automatic tests or in the emulator on a PC |
| **Not built** | does not exist |

- "SDR" is a software radio, "pager" a small data device with its own firmware.
  All of this was at 433.5 MHz with about 1 mW, on **one modified MD-UV390 Plus**.
  No other radio was tried.
- **(mod)** marks what needs the [hardware modification](installing.md#what-to-choose).
- Where the notes of a test were not clear, the table has the lower state.
- In the column Where, *Settings* is **Menu > Settings**, *More tools* is **Menu >
  Tools > More tools**, and `rtxctl` is [`scripts/rtxctl.py`](rtxctl.md) on the PC.

## FM and tones

More in [Voice modes](voice-modes.md#fm).

| Feature | What it does | Where | State |
|---|---|---|---|
| FM voice | 12.5 and 25 kHz | MONI + 5, MONI + 4 | **On the air**: SDR, both ways |
| Squelch in dBm | opens at a signal strength | MONI + Up, Down | **On the radio** |
| Auto squelch | sets the squelch just above the noise | hold MONI + 7 or 8 | **Tests only** |
| Noise squelch | opens by noise, or by both | Settings > FM > Sql type | **Tests only** |
| CTCSS, DCS | tones for sending and receiving | MONI + 1, 2, 3 | **On the air**: SDR, both ways |
| Tone search | finds the tone of a signal | Settings > FM > Tone search | **On the air**: SDR, a CTCSS tone; DCS in tests only |
| Tone tail | no noise at the end of an over: the tone off, or turned by 120 or 180 degrees | Settings > FM > Tone tail | **On the air**: SDR, CTCSS off and turned by exactly 120 and 180 degrees, DCS |
| Roger beep | five patterns at the end of an over | Settings > FM > Roger beep | **On the air**: SDR, all five |
| 1750 Hz tone burst | opens older repeaters | PTT + `#` | **Tests only** |
| DTMF text | sends digits as tones | Messages > New Message, `rtxctl dtmf` | **On the air**: SDR read all 16 |
| 5-tone call | sends the ID of another station | Messages > New Message, `rtxctl selcall` | **On the air**: read by the SDR |
| DTMF reception | shows the digits received | Settings > Selcall > Show DTMF | **On the air**: SDR |
| Code squelch | silent until called by the own 5-tone ID or a DTMF code | Settings > Selcall > Code squelch | **On the air**: SDR, DTMF code; 5-tone in tests only |
| DTMF keys | digits typed while transmitting | PTT + digits, Settings > FM > DTMF keys | **Tests only** |
| 5-tone IDs | ZVEI1, CCIR, EEA: send yours, show others | Settings > Selcall | **On the air**: sent to the SDR in CCIR, received from the pager |
| MDC1200 IDs | send yours, show others | Settings > Selcall | **On the air**: both ways, SDR and pager |
| MDC1200 emergency | shown in red as `1234 EMERG`, six tones, in the log | Settings > Selcall > Data IDs | **Tests only** |
| FleetSync IDs | show others | Settings > Selcall > Data IDs | **Tests only** |
| Busy channel | refuses the PTT on a channel in use | Settings > FM > When busy | **On the air**: SDR as the other station |
| VOX | transmits when you speak | Settings > FM > VOX (TX) | **Tests only** |
| Microphone compressor | raises a quiet voice, lowers a loud one; not the noise between words | Settings > Radio > TX & shift > Mic compressor | **Tests only** |
| USB sound card | received audio or the microphone on the PC | Settings > FM > USB sound | **On the radio** |
| PC audio on the air | sends what the PC plays | Settings > FM > USB TX | **On the air**: tone heard by the SDR |
| Repeater shift | offset by band, by hand or by itself | MONI + 0, Settings > Radio > TX & shift | **Tests only** |
| DIRECT, REVERSE | use the output or the input of a repeater | MONI + 0 on a channel | **On the radio** |
| Equalizer and tone filter | changes the sound, takes out a whistle | More tools > Settings | **On the radio**: runs in FM, nobody listened |

## DMR

More in [Voice modes](voice-modes.md#dmr). Nothing was tried over a repeater, nor
with a radio of another maker.

| Feature | What it does | Where | State |
|---|---|---|---|
| DMR voice | calls to talkgroups | MONI + 5 | **On the air**: SDR, both ways |
| DMR2 voice | DMR with the free voice codec Codec2, ours only | MONI + 5 | **On the air**: SDR, both ways |
| Timeslot, colour code | for this channel | MONI + 1, 2, 3 | **On the air**: SDR |
| Use of a repeater | calls through a DMR repeater | channel | **Tests only** |
| Type a target | call any talkgroup or ID | Tools > DMR call, `rtxctl dmr-call` | **On the radio** |
| Timeslot of a contact | calling it also sets the slot | contact editor | **Tests only** |
| Private calls, reply time | PTT answers the call just heard | DMR Extras > Reply time | **On the air**: SDR played a call back, the answer went to the caller |
| Busy channel | refuses the PTT in a call, or on any signal | DMR Extras > When busy | **On the air**: SDR as the other station |
| Call tones | at the start and end of a call | DMR Extras > Call tones | **Tests only** |
| Talkgroup filter, listen all | which calls you hear | Settings > DMR > TG filter, F1 | **Tests only** |
| Names of callers | from a user list | `rtxctl userdb-import` | **Tests only** |
| Talker alias | your name in a call, that of others | DMR Extras > Alias TX | **On the air**: own call played back |
| Call alert, radio check | ask a radio, answer it | F1, DMR Extras | **Tests only** |
| Emergency call | alarm and marked calls. Do not rely on it | F1, DMR Extras > Emergency | **Tests only** |
| Colour code finder | shows the colour code heard | DMR Extras > CC finder | **Tests only** |
| Roaming | changes to the strongest repeater of the zone | DMR Extras > Search, Open repeater | **Tests only** |
| Position in a call | shows where the other is, sends yours | DMR Extras > Send position | **On the air**: own call played back |
| Position report | one report as data | Messages > Settings > Send Position | **Tests only** |
| Voice level | loud and soft talkers alike | DMR Extras > Voice level | **Tests only** |
| Confirmed data | answers packets that ask for it | DMR Extras > Data ack | **On the air**: SDR, 4 of 4 answered |
| Preamble | wakes radios that sleep | DMR Extras > Preamble | **Tests only** |

## M17 (mod)

More in [Voice modes](voice-modes.md#m17).

| Feature | What it does | Where | State |
|---|---|---|---|
| M17 voice | calls to all or to a callsign | MONI + 5 | **On the air**: SDR, both ways; sent without the microphone |
| Destination | whom you call | `#` on the main screen | **Tests only** |
| Reflector commands | link, unlink, info, echo | Settings > M17 > Destinations, `rtxctl m17x` | **Tests only** |
| Channel access number | hear only your group | Settings > M17 > CAN | **Tests only** |
| Text with the voice | sent beside the speech | Settings > M17 > Meta Txt | **Tests only** |
| BERT | bit errors of a link | Settings > M17 > BERT | **Tests only** |
| Busy wait | holds a text until the channel is free | Settings > M17 > Busy Wait | **Tests only** |
| Packets | IP and pings by M17 | see [Networking](#networking-and-services) | **On the air**: pager, pings |
| Confirmed packets | only what was lost is sent again | DMR Extras > USB net TX: Confirmed | **Tests only** |
| Fast packets | 1.3 to 5 times faster, ours only | Settings > M17 > IP Speed | **Tests only** |

## System Fusion (mod)

More in [Voice modes](voice-modes.md#system-fusion).

| Feature | What it does | Where | State |
|---|---|---|---|
| Voice in DN mode | calls to all | MONI + 5 (YSF) | **On the air**: SDR, both ways; sent without the microphone |
| Group number DG-ID | send one, hear one | Settings > System Fusion | **Tests only** |

## NXDN (mod)

More in [Voice modes](voice-modes.md#nxdn).

| Feature | What it does | Where | State |
|---|---|---|---|
| Hearing voice | 4800 and 9600 bit/s, with who calls whom | MONI + 5 (NXDN) | **On the air**: signals of our own test program |
| Sending voice | with your own ID, to a group or one radio | PTT, Settings > NXDN | **On the air**: 4800 bit/s, read by our own test program |
| Access number RAN | hear one or all, send one | Settings > NXDN, or the channel | **Tests only** |
| Encrypted calls | are named, not played | main screen | **Tests only** |

## D-STAR (mod)

More in [Voice modes](voice-modes.md#d-star).

| Feature | What it does | Where | State |
|---|---|---|---|
| Hearing voice | with callsigns, repeater and message | MONI + 5 (DSTAR) | **On the air**: a signal of our own test program |
| Positions | of others, among the APRS stations | APRS Stations | **Tests only** |
| Sending voice | direct or by a repeater, with a message | Settings > D-STAR > Transmit, off as delivered | **On the air**: direct, read by our own test program |

## P25 (mod)

More in [Voice modes](voice-modes.md#p25).

| Feature | What it does | Where | State |
|---|---|---|---|
| Who calls | IDs, talkgroup, NAC, emergency, encryption; no voice | MONI + 5 (P25) | **On the air**: a signal of our own test program |

## All modes on a channel (mod)

More in [Voice modes](voice-modes.md#all-modes).

| Feature | What it does | Where | State |
|---|---|---|---|
| Receive all | finds out whether FM, DMR, M17, System Fusion, NXDN, D-STAR or P25 is received and plays it; the PTT stays in the mode of the channel | Settings > All modes, off as delivered | **Tests only** |

## APRS and packet

More in [Data modes](data-modes.md#aprs).

| Feature | What it does | Where | State |
|---|---|---|---|
| Position | one report at the PTT, received ones shown | mode APRS | **On the air**: SDR and pager |
| Messages | to a callsign | Messages > New Message, `rtxctl aprs` | **On the air**: SDR and pager, both ways |
| Station list | distance and direction, Mic-E, telemetry | Menu > APRS | **Tests only** |
| Packet at 4800 baud (mod) | IL2P as FSK, both ways, for the whole APRS mode | Settings > APRS > Speed | **Tests only** |
| Error correction | FX.25 and IL2P | Settings > APRS > Error correction | **On the air**: both ways with Dire Wolf; not the old IL2P with weak parity |
| Beacons | by time, distance, speed and at turns, rarer standing still | Settings > APRS > Beacons | **Tests only** |
| Beacons from other modes | on an APRS frequency of its own, for a moment | Settings > APRS > Beacons > Frequency | **On the air**: from FM, every minute, read on a PC |
| What a position holds | own symbol, comment, SSID, course, speed, altitude | Settings > APRS > Beacons, SSID | **Tests only** |
| Acknowledge | answers messages | Settings > APRS > Acknowledge | **On the air**: a message of Dire Wolf answered, decoded with the SDR |
| Digipeater | relays others | Settings > APRS > Digipeater | **On the air**: SDR, own call, WIDE1-1 and WIDE2-2 |
| iGate, receive only | the PC passes what the radio hears on to APRS-IS; a dry run without server, callsign and passcode | `scripts/rtxctl_igate.py` | **Tests only** |
| KISS | a modem for APRS programs | Settings > APRS > KISS, `rtxctl kiss` | **Tests only** |
| MMDVM hotspot | modem of a hotspot program, System Fusion and D-STAR | Relay > Hotspot TX, [`rtxctl mmdvm`](networking.md#hotspot) | **Tests only** |

## Text and paging

More in [Data modes](data-modes.md) and [Messages](messages.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| POCSAG | sends and receives pages, 512 to 2400 baud | mode POCSAG, `rtxctl pocsag` | **On the air**: SDR both ways, pager to radio |
| FLEX pagers (mod) | receives pages, 1600 to 6400 bit/s | mode POCSAG, Settings > POCSAG > Pagers | **On the air**: all four speeds, from our own test program only |
| Copies of a page combined | shown once, the best copy kept | Settings > POCSAG > Merge copies | **Tests only** |
| Pager list, saved pages | names, filter, a file of the pages | Settings > POCSAG | **Tests only** |
| RTTY | texts, 45.45 baud over FM | mode RTTY, `rtxctl rtty` | **On the air**: SDR and pager, both ways |
| CW, sending | texts as Morse | Messages > New Message, `rtxctl cw` | **On the air**: SDR and pager read it |
| CW, receiving | shows Morse sent as a tone over FM, follows speed and pitch | mode CW, Keying Mode on audio | **On the air**: SDR, a sentence at 25 words a minute |
| Hell | texts as a picture, sending only | Messages > New Message, `rtxctl hell` | **On the air**: SDR read it |

## SSTV and pictures

More in [Data modes](data-modes.md#sstv).

| Feature | What it does | Where | State |
|---|---|---|---|
| Send, Robot 36 | a stored picture, the screen or a test card | Messages > SSTV, `rtxctl sstv-send` | **On the air**: SDR, whole picture |
| Send, Martin M1 and M2, Scottie S1 and S2, Robot 72, Wraase SC2-180, PD50, PD90, PD120 | the same | Messages > SSTV > SSTV TX | **On the air**: SDR, whole pictures |
| Send, PD160, PD180, PD240, PD290 | the same | Messages > SSTV > SSTV TX | **Tests only** |
| Receive | 14 modes, shown as they come | mode SSTV | **On the air**: SDR; nine modes whole, the five longest for 95 s |
| Save pictures | as BMP files | Messages > SSTV > SSTV Save | **On the radio** |
| Picture of the screen | as a file, or to the PC | MONI + F1, `rtxctl screenshot` | **On the radio** |

## OOK and decoders

More in [Data modes](data-modes.md#ook-remotes).

| Feature | What it does | Where | State |
|---|---|---|---|
| Send remote codes | PT2262, EV1527, rc-switch, Intertechno, Manchester | mode OOK, Settings > OOK Remotes | **Tests only** |
| Receive remotes (mod) | codes of simple remotes | mode OOK, `rtxctl ook list` | **On the air**: EV1527 from the SDR, no real remote |
| Receive sensors (mod) | temperature sensors of eight kinds | mode OOK, `rtxctl ook list` | **Tests only** |
| Record a signal (mod) | samples or times, to a file on the PC | `rtxctl ook capture`, `ook times` | **Tests only** |
| 406 MHz distress beacons (mod) | who, position, test or not, as a message | mode SONDE | **On the air**: test beacons at 433.5 MHz |
| Weather balloons (mod) | RS41 and DFM: position, height, speed | mode SONDE, `rtxctl sonde` | **On the air**: RS41 and DFM from the SDR, no real balloon |
| Ships: DSC and ATIS | calls, distress, position as a message; ATIS as the caller | Settings > Selcall > Ships | **On the air**: test calls at 433.5 MHz |
| Weather warnings (USA) | SAME data in FM as a message | Settings > Selcall > Warnings | **On the air**: a test alert from the SDR |
| Warnings by county, with sound | only your counties; beeps or a siren | Settings > Selcall > Warn counties, Warn sound | **Tests only** |

## Scanning and scope

More in [Scan, dual watch, scope, fox hunt](receive-tools.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| Scan | channels or a frequency range | `*`, `rtxctl scan` | **On the radio** |
| Scan lists, leave out | which channels are scanned | channel editor, `*` in the list | **On the radio** |
| Priority channel | looked at again and again | `#` in the channel list | **Tests only** |
| Sides A and B | two channels, one at a time | MONI + `*`, `rtxctl dual` | **On the radio** |
| Dual watch | looks at the other side | MONI + `#`, `rtxctl dual on` | **Tests only** |
| Full watch | dual watch also on the channels of a scan list | Settings > Radio > Dual watch > DW list | **On the air**: SDR, a call on a channel of the list |
| Zone by position | suggests a zone, or goes to it, when you come to its place | More tools > Zone places, `rtxctl zone-place` | **On the radio** |
| Band scope | signals around a frequency, waterfall | Menu > Scope, `rtxctl scope` | **On the radio** |
| Auto listen | the scope stops at a signal | Settings > Scope & Fox > Auto listen | **Tests only** |
| Fox hunt | beep and level while you search | Menu > Fox hunt, `rtxctl fox` | **Tests only** |
| Fox hunt: direction by ear | a steady tone that follows small changes as you turn | Fox hunt, `2` | **Tests only** |
| Fox hunt: history | graph of the level over 1 to 60 min, log file | Fox hunt, `*` | **Tests only** |

## Networking and services

More in [Networking](networking.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| USB Network | a network card for the PC | Menu > USB Network | **On the radio**: Linux only |
| Web page | channel, signal, files, message board, forms | USB Network > Services | **On the radio** |
| Read-only password | others may look, not change: web page, `rtxctl.py`, command line | USB Network > Read password | **Tests only** |
| Chat and board for guests | any number of people write in the browser, no password if you allow it | USB Network > Web pages, Writing | **On the radio**: eight people at once |
| Pages of what was heard | APRS, pager, sensors, balloons, warnings, signal, satellites, pictures, games | USB Network > Web pages | **On the radio** |
| Edit files in the browser | text files up to 8000 bytes, with the password, at the cable | USB Network > Edit files | **Tests only** |
| Pages by scripts | own pages in `/www` | USB Network > Web pages | **Tests only** |
| Test services | echo, time, SNTP and others | USB Network > Services: Page, test | **On the radio** |
| Command line, chat room | Telnet to the radio | USB Network > Command line, Group messages | **On the radio** |
| Browser | small web pages, forms, bookmarks | Tools > Web pages | **On the radio**: at the cable |
| Terminal, IRC | Telnet, TCP, UDP; one IRC channel | Tools > Terminal, IRC | **On the radio**: at the cable |
| List of addresses | who has which address | Tools > All addresses, `rtxctl net` | **On the radio** |
| Own addresses, name search | another network, a DNS server | USB Network > Addresses, Name search | **Tests only** |
| Ping by M17 (mod) | tests a link, answers others | Tools > Ping, DMR Extras > Answer pings | **On the air**: pager, 19 of 24 answered |
| Ping by DMR | the same | as above | **Tests only**: sent, never answered on the air |
| Packets heard | the last data packets | Tools > Packets heard | **Tests only** |
| PC network by radio | IP packets of the PC | DMR Extras > USB net TX, `rtxctl tun` | **Tests only** |
| Web page by radio | other stations open your page | USB Network > By radio | **Tests only**: only the login question got through |
| Radio control by radio | `rtxctl` for an own radio far away | USB Network > By radio > Host link | **Tests only** |
| PC and radio together | services beside the PC, second ID | USB Network > By radio | **Tests only** |
| Connections by radio | one connection from the PC | `rtxctl nc` | **Tests only** |
| Status by radio: Status | mode and running time | Tools > Status by radio | **On the air**: pager asked by M17, 3 of 3 |
| Status by radio: All | also battery and position | Tools > Status by radio | **Tests only** |

## Automation and scripts

More in [Scripts](scripts.md) and [More tools](more-tools.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| Scripts on the radio | react to messages, signals, times | Tools > Scripts, `rtxctl script` | **On the radio** |
| Scripts: files, pictures, data | react to a file, an SSTV picture, a data packet | events `file`, `picture`, `data` | **Tests only** |
| Start at power-on | without a PC | Tools > Scripts > Settings | **On the radio** |
| [Demo](demo.md) | scripts, web pages and samples for the flash | `rtxctl demo-install` | **On the radio** |
| Scripts that transmit | with limits of time and band | Tools > Scripts > Settings > May transmit | **On the air**: SDR, FM, cut off at the limit |
| Command files | commands run by the PC | `rtxctl run` | **Tests only** |
| Settings profiles | all settings under a name, with a look at what changes | More tools > Profiles, `rtxctl profile` | **On the radio** |
| Schedules | alarm, tunes to a net, only listens | More tools > Schedules | **On the radio** |
| Lone worker timer | asks for a key press, counts down, then the siren; **(TX)** an emergency of DMR or APRS only if you choose it | More tools > Lone worker | **Tests only** |
| Parrot | repeats each over | More tools > Relay > Repeat voice | **On the air**: SDR, FM |
| Text gateway | passes texts on in another mode | More tools > Relay > Repeat text | **On the air**: SDR, POCSAG to M17 and back |

## Messages and encryption

More in [Messages](messages.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| DMR texts | five formats | Messages > New Message, `rtxctl sms` | **On the air**: SDR both ways; the pager cannot read them |
| M17 texts (mod) | up to 64 characters | Messages > New Message, `rtxctl m17` | **On the air**: SDR and pager, both ways |
| Inbox, contacts, quick texts | read, answer, choose | Messages | **On the radio** |
| Calmer message screens | short list of modes, inbox with time and text on two lines; the old look is a setting | Messages > Settings | **Tests only** |
| Confirmation and repeats | DMR and APRS texts sent again | Messages > Settings > Repeat | **Tests only** |
| Encrypted texts, M17 (mod) | AES-256 between own radios | Messages > Settings > Private text | **On the air**: SDR, both ways |
| Encrypted texts, DMR | the same | as above | **Tests only** |
| Mesh (mod) | texts over radios in between | Messages > Settings > Mesh relay | **Tests only** |
| Mesh text to a callsign | the DMR ID comes from contacts or the user database | `#` when typing the recipient | **Tests only** |

## Storage and files

More in [Files on the radio](files.md) and [Recorder](recorder.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| File system | everything is a file on the 16 MB flash | Menu > Files | **On the radio** |
| Files after a power cut | the old or the new file, never half of one; a recording keeps what was saved before | nothing to do | **Tests only** |
| USB Files | the radio in the file manager (MTP) | Menu > USB Files | **On the radio**: Linux only |
| Files over the serial port | copy, list, delete | `rtxctl ls`, `get`, `put` | **On the radio** |
| File work beside USB Files | runs in the background, and after a transmission | by itself | Tests only |
| Saving settings and screenshots | in the background: keys and PTT do not wait, a transmission puts off the settings | by itself | **Tests only** |
| Settings as text | `/config/settings.ini` | `rtxctl config` | **On the radio** |
| Codeplug as tables | CSV for channels, contacts, zones | `rtxctl config import` | **On the radio** |
| Codeplug editor | on the radio itself | F1 in the lists | **On the radio** |
| Save what is tuned | the VFO as a new channel, also into the zone | MONI + Enter, `2` in the channel list, `rtxctl save-channel` | **On the radio**: from the PC |
| Channel by number | digits go to a channel | main screen on a channel | **On the radio**: from the PC |
| Find by name | channels, contacts, zones | `0` in the lists | **Tests only** |
| Recorder | records calls or the microphone | Menu > Recorder, `rtxctl rec` | **On the radio** |
| Auto record | a file for every over | Settings > Recorder > Auto record | **Tests only** |
| Record System Fusion | overs received and sent, as AMBE+2 | Menu > Recorder, or Auto record | **Tests only** |
| Send a recording | in FM, M17, DMR, DMR2 | Recorder, 5 | **Tests only** |
| Record your own FM | through another way to the transmitter | Settings > Recorder > FM TX rec | **Tests only** |
| File transfer | files up to 64 KB from radio to radio | Files > Send file, `rtxctl xfer-send` | **Tests only** |
| Going on after a break, packing | a file sent again goes on where it stopped; fewer packets for tables and pictures | by itself; Settings > Radio > File transfer > After a break | **Tests only** |
| Several files | all files of a folder | Files > `#` on a folder > Send files | **Tests only** |
| Files to a group | one sender, many receivers | Files > Send to group | **Tests only** |
| Share a zone | its channels as a file | Files > Zone to file, Import zone | **Tests only** |
| Event log, Last heard | every over with time and level | Menu > Last heard, `rtxctl events` | **On the radio** |
| Over reports | length, average and strongest level after each over | by itself, More tools > Over reports | **On the air**: SDR |
| Answer a station heard | call, message, call alert, save as contact | Enter in Last heard | **Tests only** |

## PC tools and companion app

More in [rtxctl.py](rtxctl.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| Control over USB | tune, keys, settings, state | `rtxctl` | **On the radio** |
| PTT of the PC | holds the PTT, ends by itself | `rtxctl ptt` | **On the air**: SDR |
| Backup and restore | all memory of the radio | `rtxctl backup`, `restore` | **On the radio**: the backup |
| Screen and keys in a window | on the PC | `rtxctl emulate` | **Tests only** |
| Companion app | messages, codeplug, heard, scope, pictures, recordings, scripts, satellites, files, settings, backup in the browser | `rtxctl serve` | **On the radio**: every page opens and reads; writing and sending not tried |
| rigctld | control by Hamlib programs | `scripts/rtxctl_rigctld.py` | **On the radio** |
| Fault reports | last crash, memory, stacks | `rtxctl crash`, Tools > Diagnostics | **On the radio** |
| Crash in the event log | cause and address, at the start after it | `rtxctl log`, the log pages | **Tests only** |
| Bootloader | update without opening the radio | Settings > Bootloader, `rtxctl dfu` | **On the radio** |

## Emergency tools

More in [More tools](more-tools.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| PACE plan | where to call when a channel fails | More tools > PACE plan | **On the radio** |
| Net control | who checked in to a net | More tools > Net control | **On the radio** |
| Quiet stations of a net | who was not heard for 30 minutes | More tools > Net control, `rtxctl net-control` | **Tests only** |
| APRS emergency | sends your position every minute | F1 > APRS emergency | **Tests only** |

The emergency call of DMR is [above](#dmr).

## Display and controls

More in [Screens and keys](screens-and-keys.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| Home screen: Frequency | larger digits | Settings > Display > Home screen | **On the radio** |
| Home screen: Channel, boot screen | larger name, callsign at power-on | Settings > Display | **Tests only** |
| Themes, colours | also high contrast | Settings > Display > Theme | **Tests only** |
| Night theme | another theme at night, by the clock or the sun | Settings > Display > Night theme on | **Tests only** |
| Boot picture | your own picture at power-on | `/config/boot.bmp`, Settings > Display > Boot screen | **Tests only** |
| MONI macros | tone, mode, power, squelch without menus | MONI + key | **On the radio** |
| F1 | opens Messages | F1 | **On the radio** |
| Other actions of F1 | 20 to choose from | Settings > Accessibility | **Tests only** |
| Digit shortcuts | a digit opens a menu or setting, runs a script | More tools > Shortcuts, `rtxctl shortcut` | **On the radio** |
| Help on a setting | explains the entry | hold `#` | **On the radio** |
| Help on every menu entry | menus, tools and games too | hold `#` | **Tests only** |
| Voice prompts, reading aloud | English, files on the flash | Settings > Accessibility > Voice | **On the radio**: runs, nobody judged it |
| Volume lock | the knob cannot change the volume | Settings > Accessibility | **Tests only** |
| Finer volume | 0.5 dB steps, smaller range of the knob | Settings > Accessibility > Volume steps, Volume range | **Tests only**: needs ears on the radio |

## Power, standby and transmitting

More in [Standby and event log](standby-and-log.md).

| Feature | What it does | Where | State |
|---|---|---|---|
| Power in watts | 1 W and more | MONI + 6 | **Tests only**: never measured |
| Power below 50 mW | down to Min | MONI + 6 | **On the air**: 1 mW; the values are estimates |
| Transmit timer | alert, ends the over | Settings > Radio > TX & shift | **On the air**: ended after 30 s |
| PTT toggle | press once to talk, again to end | Settings > Radio > TX & shift | **Tests only** |
| PTT in menus | transmits from any screen | Settings > Radio > TX & shift | **On the air**: M17 |
| TX without PTT: Any screen | messages and answers from any screen | Settings > Radio > TX & shift | **On the air**: M17 |
| TX without PTT: Also when dark | the same in the dark | as above | **Tests only** |
| Frequency trim | corrects the radio's reference | Settings > Radio > TX & shift | **Tests only** |
| On with the knob off | dark, silent, still receiving | Settings > Security > Knob off | **Tests only** |
| Dark with the knob on | for a radio that works unseen | Settings > Security > Blackout: Everything | **On the air**: answers sent in the dark |
| Battery save | the receiver sleeps in between | Settings > Security > Battery save | **On the air**: SDR, calls in four modes |
| Battery beep, battery trim | warning, correction of the voltage | Settings > Accessibility, Display | **Tests only** |
| Battery time left, history | graph of 24 hours, log file | More tools > Battery | **Tests only** |
| Safe power-on | for a while nothing transmits by itself, or the volume is limited | Settings > Security > Safe power on | **Tests only** |
| Power off when idle | after 10 min to 8 h without use | Settings > Security > Off when idle | **Tests only**: may start again by itself, see [Standby](standby-and-log.md#power-off-when-idle) |

## Security

| Feature | What it does | Where | State |
|---|---|---|---|
| PIN at power-on | against casual use | Settings > Security > PIN | **On the radio**: the menu, not a real power-on |
| Key lock, PTT lock | by hand or after a time | MONI + 9, Settings > Security | **Tests only** |
| Receive only | nothing transmits until you switch it off by hand | Settings > Security > Receive only | **Tests only** |
| Limit of automatic TX | at most so many beacons, acknowledgements, relayed packets in a minute and an hour, together | Settings > Security > Auto TX, minute / hour | **Tests only** |
| Dark LEDs and screen | no light at night | Settings > Security > Blackout | **Tests only** |
| Network password | for the page, the command line and UDP | USB Network > Password | **On the radio** |

## Games and tools

More in [GPS and tools](gps-and-tools.md), [More tools](more-tools.md) and
[Games](messages.md#games).

| Feature | What it does | Where | State |
|---|---|---|---|
| Chess against the radio | three levels | Menu > Games | **On the radio** |
| Seven other games | Breakout, Pong, Blocks, Snake, 2048, Mines, Four in a row | Menu > Games | **Tests only** |
| Games between radios | by APRS, M17 or DMR | Games > Radio games | **Tests only** |
| GPS position, trip, waypoints | also UTM and MGRS | Menu > GPS | **Tests only** |
| Another name for a waypoint | | GPS, 2, `*` | **Tests only** |
| Nearest repeaters | from your own list | GPS, 4 | **Tests only** |
| Satellites in view | map of the sky, signal of each GPS satellite | GPS, 5 | **Tests only** |
| Track log, signal log | files for a map | Settings > GPS | **Tests only** |
| Calculator, ciphers, RF, units | small helpers | Menu > Tools | **Tests only** |
| Frequency shift in SSTV | larger steps while a picture comes in | More tools > Settings > Track pictures | **Tests only** |
| Satellites | passes, direction, frequency shift | More tools > Satellites | **Tests only** |
| Offline map | roads, water and places from OpenStreetMap, with you, APRS stations and waypoints | More tools > Map, `scripts/make_map.py` | **Tests only** |
| Radar | APRS stations around you | More tools > Radar | **Tests only** |
| Locator, sun, fixed position | also without GPS | More tools | **Tests only** |
| Converter | shows the frequency at the antenna | More tools > Converter | **Tests only** |
| Missed calls | who called, with a recording | More tools > Missed calls | **Tests only** |
| Morse trainer | hear a letter, type it | More tools > Morse trainer | **Tests only** |
| One-time codes | login codes (TOTP), keys unprotected | More tools > One-time codes | **Tests only** |
| QR code | position, callsign, DMR ID or channel for a phone to read | More tools > QR code | **On the radio** |
| Audio scope, tone counter | the received audio as a wave; the frequency of a tone to 0.1 Hz, FM only | More tools > Audio scope, Tone counter | **Tests only** |
| Audio spectrum | tones of the received audio, FM only | More tools > Audio spectrum | **On the air**: SDR, a tone of 1700 Hz |

## Not built

| Feature | Remark | State |
|---|---|---|
| P25 voice | the order of its bits is only in a standard that is sold | **Not built** |
| Sending P25 | | **Not built** |
| Texts and data in NXDN, trunking of NXDN and P25 | | **Not built** |
| Own position in D-STAR | | **Not built** |
| dPMR | not planned | **Not built** |
| DMR repeater on one frequency | the radio cannot change from receiving to sending between two timeslots, [measured](../specs/dmr-sfr.md); the parrot repeater sends after the over | **Not built** |
| DMR in the MMDVM hotspot | the radio's chip does not give away the frames it needs | **Not built** |
| M17 and System Fusion without the modification | code is there but switched off and unproven | **Not built** |
| Encrypted voice | study only | **Not built** |
| Voice scrambler | planned for later | **Not built** |
| Support for the program qdmr | planned for later | **Not built** |
| Signal level of each over on a screen | the event log has it | **Not built** |
| Beacons that depend on the speed | | **Not built** |
| Ships (AIS), packet radio with 9600 baud | the receiver may be too narrow | **Not built** |
| Sensors with FSK, tyre sensors | the receiver is too narrow | **Not built** |
| Sending a recorded remote as it is | known codes can be sent from a preset | **Not built** |
| Decoder for DTMF | | **Not built** |
| Sending FleetSync, sending an MDC1200 emergency | no safe description found | **Not built** |
| Opening the squelch by your own 5-tone ID | | **Not built** |
| System Fusion texts, positions, Wires-X | not published by the maker | **Not built** |
| Import of factory scan lists | their layout is described nowhere | **Not built** |
| Phone app | the companion app runs on a PC | **Not built** |
| Menus in other languages | English only; a Spanish table is not used | **Not built** |
| SSB, AM, broadcast FM | the receiver cannot do it | **Not built** |
