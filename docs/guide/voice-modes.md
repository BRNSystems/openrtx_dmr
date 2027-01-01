<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Voice modes

[Back to the guide](README.md)

Choose the mode with **MONI + 5**, or store it in a channel.

| Mode | Radios | On the air |
|---|---|---|
| [FM](#fm) | all | tested both ways |
| [DMR](#dmr) | all | voice and texts tested both ways, not on a repeater |
| [DMR2](#dmr2) | all, this firmware only | tested both ways |
| [M17](#m17) | modified | tested both ways, transmit with a silent PC microphone only |
| [System Fusion](#system-fusion) | modified | tested both ways, transmit with a silent PC microphone only |
| [NXDN](#nxdn) | modified | not tried yet |
| [D-STAR](#d-star) | modified | not tried yet |
| [P25](#p25) | modified | who calls only, not tried yet |

"Tested" means: against a software radio at the lowest power, on one modified
MD-UV390 Plus.

## FM

- **Bandwidth**: MONI + 4.
- **Tones**: MONI + 1 switches them on, MONI + 2 and 3 choose. The list runs
  through CTCSS, then DCS, then inverted DCS. The macro sets the same tone for
  sending and receiving. Different tones for each go into a channel.
- **Tone burst**: hold PTT and press `#` for 1750 Hz.
- **DTMF**: hold PTT and type the digits, 0 to 9 and `*`. The microphone is off
  meanwhile. **Settings > FM > DTMF keys** adds `#`, which then no longer sends
  the tone burst, or turns it off.
- **Repeater shift**: MONI + 0 in the VFO. The offset is the usual one of the
  band and of **Shift Region**. **Auto Shift** follows the band plan by itself.
  Check it against the plan of your country.

### Squelch

The squelch is in dBm. MONI + Up and Down change it, and holding MONI + 7 or 8
sets it just above the present noise.

**Settings > FM > Sql type** chooses the signal strength, the noise, or both.
The noise squelch was not tried with weak signals.

### Useful entries of Settings > FM

| Entry | What it does |
|---|---|
| Tone search | finds the CTCSS tone or DCS code of a signal and sets it |
| Tone tail | drops the tone shortly before the end, so the other radio closes without noise. 120 and 180 degrees keep the tone and turn its phase, for radios that listen for that; not measured yet |
| Roger beep | a short tone pattern after you let go of the PTT |
| When busy | refuses the PTT while the channel is in use: a low tone and "busy" |
| VOX (TX) | transmits when you speak, 0 is off |
| Mic gain | -12 to +12 dB |
| USB sound | the radio as a sound card of the PC: received audio or the microphone |
| USB TX | sends the audio of the PC, with the PTT or by itself |

### Selective calls

**Settings > Selcall**:

- 5-tone IDs in ZVEI1, CCIR and EEA: send your ID at the press or the release of
  the PTT, and show the ID of others (**Show callers**).
- **Data IDs** shows MDC1200 and FleetSync IDs of others. An MDC1200 emergency
  stands there in red, `1234 EMERG`, with six tones.
- **Send MDC1200** sends your own MDC1200 ID. FleetSync is received only.

None of these was tried with a real radio of another maker.

### Weather warnings (USA)

NOAA weather stations, 162.400 to 162.550 MHz, send the kind of a warning, the
places and the time as data before they read it out. **Settings > Selcall >
Warnings** shows it as a message, for example
`Tornado Warning: OH173 OH051, 0:30 from 18:29 UTC`: the event, the counties,
valid for 30 minutes from 18:29 UTC.

- Off as delivered. *Warnings* leaves out the weekly tests, *All* shows them.
- A county is the state and its three-digit FIPS number. `+5` means five more.
- **Warn counties** shows only those for your counties: five digits each, the
  number of the state and that of the county, for example `39173` for OH173. Type
  up to six one after the other. `39000` is all of Ohio. Empty means all. A
  warning that came with errors (`?`) is always shown.
- **Warn sound** is three beeps, a siren of ten seconds, or off.
- A `?` in front: the data came only once and may have an error.
- The message is also in the inbox and in the event log.
- The radio must be on the channel of the station in FM. It is a help, not a
  replacement for a weather radio that is always on.
- Canada has ended its service, which used the same signal.

### Ships: DSC and ATIS

Ships call each other, and for help, with data on marine channel 70. **Settings >
Selcall > Ships** shows it.

1. Make an FM channel with 156.525 MHz, 25 kHz wide.
2. Set **Ships** to *DSC*, or *Both*.
3. A call is a message, for example
   `Distress: sinking 50 05N 014 25E 12:34 UTC`, from the number (MMSI) of the
   ship. With a position the ship is in **Menu > APRS** too.

*ATIS* shows the number of a ship on inland waters (Rhine, Danube, Elbe) after
it spoke, on any of the ship channels, where other FM IDs are shown.

- Off as delivered. The radio only listens. It cannot send these signals.
- **A distress signal, also a test one, must never be sent on its real
  frequency**: a rescue starts. To try the receiver see
  [developer](developer.md#test-signals).
- It is a help to look at, not a safety device: a watch on channel 70 needs an
  approved marine radio.

## DMR

Set your **DMR ID** first. Get one from the registration site of your region.

On the main screen MONI + 1 changes the timeslot, MONI + 2 and 3 the colour
code. Channels hold both, and also the contact and the RX group list.

### Whom you call

The first of these that applies:

1. **The call you just heard**, if **DMR Extras > Reply time** is set. The
   screen shows `Re`. Off as delivered.
2. **A target you typed in** at **Menu > Tools > DMR call**. The screen shows
   `>`. In that screen `*` switches between talkgroup and private call, Enter
   sets the number, an empty number goes back to the channel's contact.
   Pressing Enter on a DMR contact does the same.
3. **The contact of the channel.**

`TG` on the screen means a talkgroup, `ID` a private call.

### What you hear

**Settings > DMR > TG filter**:

| Choice | You hear |
|---|---|
| None | every call on the timeslot |
| TG+RXG (as delivered) | the channel's talkgroup and its RX group list |
| TG only | only the channel's talkgroup |

**Any CC** ignores the colour code. **DMR Extras > CC finder** shows the colour
code heard, for setting up a channel.

To hear everything for a moment, give F1 the action
[DMR listen all](screens-and-keys.md#f1).

**DMR Extras > Voice level** makes loud and soft talkers alike (Auto), or adds
or takes a fixed amount. As delivered voices sound as they were sent.

### Before and during a call

- **When busy**: refuse the PTT during a call, or on any DMR signal.
- **Call tones**: a tone at the end of a call, when the PTT is refused, and with
  All also when the transmission starts.
- Names instead of numbers need the [user list](files.md#user-list).

### Extras

**Alias TX**, **Call alert ack**, **Radio check reply** and **Emergency** are in
**Settings > DMR Extras**, off as delivered. Call alert, radio check and
emergency are started by F1 after you assign the key. They were written from
descriptions of the standard and never tried with another radio. **Do not rely
on the emergency call.**

When the other radio sends its position within a call, the screen shows how far
and in which direction it is, or its locator while your own position is not
known. **Send position** sends yours with every call, off at first: everyone on
the channel receives it.

There is no encryption. The AES page in the specs is a study only.

### From repeater to repeater

**DMR Extras > Search repeater**, off at first: when the repeater of the channel
is not heard for the time set, the radio listens on the other repeaters of the
zone that have the same contact, and changes to the strongest one. Put the
repeaters of one talkgroup in one zone for it. A repeater nobody uses is silent;
**Open repeater** sends a short burst to make each one answer. That transmits by
itself, so it is off at first.

### DMR data

- Texts: see [Messages](messages.md).
- Position: **Messages > Settings > Send Position** sends one report.
- IP packets, files and pings: see [Networking](networking.md).

### DMR2

Our own mix: DMR frames with the free Codec2 voice in place of AMBE+2. Only
radios with this firmware understand it. Do not use it on repeaters or networks
for normal DMR.

## M17

Only on modified radios.

- **Settings > M17 > Callsign**: your callsign. Needed.
- **Destination**: `#` on the main screen. Empty means everybody. While typing,
  `#` clears it.
- **CAN** is the channel access number. **CAN RX Check** ignores other numbers.
- **Meta Txt** is a text sent with your voice.
- **Destinations** keeps up to 32 reflectors and 32 stations and sends the
  commands link, unlink, info and echo to a hotspot. Enter chooses an entry,
  `#` held deletes it. **Cmd Send** chooses if a command goes with the next PTT
  or at once.
- **BERT** measures the bit errors of a link between two radios.
- **Busy Wait** holds a text until the channel is free.
- **IP Speed** and **Preamble** are experiments for data. The fast speeds are
  our own and only this firmware reads them.

An unmodified radio cannot do M17 in the normal build. The code has a way
through the radio's own modem, but it is switched off and unproven.

## System Fusion

Only on modified radios. The mode is called YSF on the radio.

- Voice in DN mode (V/D mode 2) is sent and received. Calls go to `ALL`.
- The callsign is the one of M17.
- During a call the screen shows the caller, the destination or room, the
  repeater or internet station it comes through, and the group number (DG-ID).
- **Settings > System Fusion > TX group** is the DG-ID sent, **RX group** the
  only one heard; 0 hears all.
- There are no Wires-X functions, no texts and no positions: Yaesu has not
  published how they are sent.
- The recorder does not record this mode.

## NXDN

Only on modified radios. The systems NEXEDGE of Kenwood and IDAS of Icom use it.

- **Settings > NXDN > Rate** chooses 4800 bit/s in 6.25 kHz or 9600 bit/s in
  12.5 kHz. A radio hears only the one it is set to.
- During a call the screen shows who calls which group or radio, and the RAN,
  the access number of the system.
- **RX RAN** 0 hears every RAN, another number only that one. **TX RAN** is the
  one sent. A channel can have its own.
- To send, set your **Own ID** and whom to call (**Call to**, **Call type**).
  Without an own ID the PTT does nothing. 65535 calls everyone.
- Encrypted calls and those of the full rate codec are named on the screen and
  stay silent.
- Calls are in the event log and the recorder.

## D-STAR

Only on modified radios. The mode is called DSTAR in lists, D-STAR on the
screen.

- During a call the screen shows the caller with the four letters after the
  callsign, and below them the message or the called station and the repeater.
- Positions sent along appear among the APRS stations.
- As delivered the radio only receives. **Settings > D-STAR > Transmit** switches
  the PTT on. It also needs your callsign, the one of M17.
- **Call to** is CQCQCQ for everyone. **RPT1** is the repeater you use, **RPT2**
  where it sends the call. A callsign there has 8 places: the letter of the
  repeater, or G for the gateway, stands in the eighth. `0` types a space.
  RPT1 empty: direct, without a repeater.
- **Message** is sent along, up to 20 letters.
- Your position is not sent, and calls are not recorded.

## P25

Only on modified radios, phase 1, receive only and **without the voice**.

- The screen shows the caller, the talkgroup or the called radio, and the NAC,
  the access code of the system. The caller comes after about half a second.
- ENC marks an encrypted call, EMERGENCY an emergency call.
- Calls are in the event log, and the scan can stop at them.

## All modes

Only on modified radios, and not tried on the air yet. **Settings > All modes >
Receive all** makes the radio find out by itself what is on the channel: FM,
DMR, M17, System Fusion, NXDN, D-STAR or P25. Off as delivered.

- The channel keeps its own mode, and **the PTT always sends in that one**, also
  while another mode is heard. The screen says `ALL TX FM` while the radio
  searches, and `ALL RX DMR` or the caller once it has found something.
- The first half second of an over is lost. **Keep mode** is how long the radio
  then stays in the mode it found, so that the answer is not cut off.
- A signal without a digital mode is played as FM after the time of **FM
  after**.
- Other modes are heard with all filters open: any talkgroup, colour code and
  slot. The settings of the channel count for its own mode.
- It rests while VOX, dual watch, the scan, the parrot repeater, satellites or
  USB Network are in use, and for 30 seconds after a message.
- Short texts of others may be missed. To wait for messages, leave it off.

## Not there

dPMR does not exist in this firmware.
