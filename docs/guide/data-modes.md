<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Data modes

[Back to the guide](README.md)

Choose the mode with **MONI + 5**. In RTTY, POCSAG and CW the PTT opens the
message editor. **Messages > Settings > Text PTT: Send last** makes it repeat
the last message instead.

| Mode | Send | Receive | Tried on the air |
|---|---|---|---|
| APRS | messages, position, relay | stations, messages | both ways |
| RTTY | texts | texts | both ways |
| POCSAG | pages | pages, FLEX too | both ways, FLEX received |
| CW | text | text, sent as a tone | both ways |
| Hell | text | - | sent |
| DTMF | digits | - | sent |
| SSTV | pictures | pictures | both ways |
| OOK | remote control codes | remotes, sensors | received an EV1527 code, from a software radio |
| SONDE | - | weather balloons, 406 MHz beacons | received, from a software radio |

Receiving was tried on one modified radio. Unmodified radios use another path
inside the radio that has not been tried.

## APRS

Frequencies differ by region, for example 144.800 MHz in Europe.

- The radio uses 1200 baud and your callsign from the settings, with an SSID if
  you write one: `N0CALL-7`. **Settings > APRS > SSID** sets one for APRS alone.
- **PTT** sends one position report. It needs a GPS fix. Nothing is sent
  without one, and nothing is sent at regular times unless you switch it on:
- **Settings > APRS > Beacons** has all about them, and in the first row,
  **Status**, when the next one goes out or what it waits for. Enter shows more.
  - **Beacon** sends the position every 1 to 60 minutes, **After move** after
    100 m to 3 km on the way. Both need a GPS fix.
  - **By speed** instead of Beacon: often when fast, rarely when slow, and at a
    turn. Choose how you move, and the times **When slow** and **When fast**.
  - **Rarer standing** doubles the time while you stay where you are, up to an
    hour.
  - **Symbol**: up and down go through the usual ones, `*` and `#` through all.
    **Comment** is up to 27 characters. **Send also** adds course, speed and
    altitude. The PTT sends the same.
  - **Frequency**: beacons go out in the other modes too. When your channel has
    been quiet for 5 s the radio changes to this frequency, sends one, and comes
    back: about 1.5 s in which it hears nothing on your channel. The PTT brings it
    back at once. Type it in MHz, `*` is the point; nothing typed is off.
    **TX power** and **Width** are for these.
- **Acknowledge: On** answers messages to your callsign that ask for it. Without
  it the sender may repeat the message; the radio stores it once.
- **Path** lets digipeaters relay these. **Direct** is for a short distance;
  WIDE1-1, WIDE2-1 is usual on the road.
- These transmit by themselves, on a quiet channel, with the radio on its main
  screen in the APRS mode (beacons with a **Frequency** in others too). An open menu and standby stop them, unless [TX without
  PTT](screens-and-keys.md#transmitting-from-any-screen) allows more. A
  receive-only channel always does.
- **SOS**: give F1 the action **APRS emergency** (**Settings > Accessibility**).
  In the APRS mode it sends your position as an emergency at once and every
  minute, until you press it again. The screen shows "SOS beacon on". Try it
  only on a channel where nobody can take it for real. Do not rely on it: it
  helps only if somebody receives it.
- **Menu > APRS** lists the stations heard, with distance and direction when the
  radio knows its own place. It also reads Mic-E positions and telemetry.
- Texts: **Messages > New Message**, addressed to a callsign such as `N0CALL-7`.
- Packets with error correction, FX.25 and IL2P, are always received. **Settings >
  APRS > Error correction** sends them: *For all* is FX.25, which old receivers
  read as plain packets; *Short* is IL2P, only for receivers that have it.
- **Settings > APRS > Speed**, with the audio modification: *4800 baud* is four
  times as fast, always with error correction (IL2P as FSK). All stations of the
  link have to use it, and normal APRS is not heard meanwhile. Choose a free
  channel of 12.5 kHz, not the APRS frequency.
- **Settings > APRS > Digipeater**: Off, Fill-in or WIDE. A digipeater
  transmits by itself for others. Ask the operators in your area first.
- APRS programs on a PC can use the radio as a modem. See
  [KISS](networking.md#kiss-for-aprs-programs).

### iGate: what the radio hears, on the internet

A PC on the USB cable can pass received APRS packets on to APRS-IS, the network
behind the map pages. It goes one way only: nothing from the internet is ever
transmitted. Put the radio in the APRS mode and run

```
scripts/rtxctl_igate.py
```

That only shows what it would send and connects to nothing. With
`--server`, `--callsign` and `--passcode` it connects. You need your own callsign
and its passcode. It was tried with programs only, never with a real server.

## SONDE: weather balloons

Weather services launch balloons with a transmitter called a radiosonde, most of
them twice a day. The mode SONDE receives the common types Vaisala RS41 and
Graw DFM. It needs the hardware modification, and it never transmits.

1. Choose the mode **SONDE** with **MONI + 5**.
2. Tune to the frequency of the sonde, between 400 and 406 MHz. Web sites that
   track sondes list the ones near you.
3. The main screen shows the serial number, height, climb and speed. A sonde
   sends once a second. A DFM shows up after some seconds, once its number came.

**Menu > APRS** lists every sonde heard, with distance and direction when the
radio knows its own place: that leads you to one that has landed. On the PC,
`rtxctl.py sonde --watch` prints each frame. Some military sondes are encrypted:
only their number is shown. Temperature and humidity are not decoded.

### Distress beacons on 406 MHz

The mode SONDE also reads the beacons that ships, aircraft and hikers carry for
an emergency. Tune to 406.025, 406.028, 406.031, 406.037 or 406.040 MHz. A beacon
sends for half a second every 50 seconds, and is shown as a message:

`TEST EPIRB ADCD00800440401, country 366, 43 32.0N 1 28.0E`

- **TEST**: the self-test of a beacon or an identity for tests. **Distress**: a
  real one. If you hear one and nobody near you knows of it, tell the rescue
  service: the number in the message says who owns it.
- With a position it is in **Menu > APRS**, with distance and direction.
- You must be near it. The satellites hear a far weaker signal.
- **Never send such a signal on these frequencies**, not even to try the radio.
  See [test signals](developer.md#test-signals).

## RTTY

45.45 baud with tones of 2125 and 2295 Hz, sent as audio over FM. Plain texts
are received and shown.

A text you send always goes in an envelope with sender, recipient and a check,
up to 20 characters. The envelope is our own: another RTTY program prints it
with the extra characters around the text. **Settings > RTTY > SMS Mode** makes
the radio read such envelopes and put the texts for you into the inbox.

## POCSAG

Pager messages at 512, 1200 or 2400 baud.

| Setting | Meaning |
|---|---|
| Destination RIC | pager number for texts you send |
| Baud Rate | speed for sending |
| Own RIC | your pager number |
| Pagers | which pagers to receive: POCSAG, FLEX or both |
| RIC filter | show all pages, or only those of listed numbers |
| Save pages | keep received pages in `/pocsag/pages.csv` |
| Merge copies | a page sent again within this time is one page |
| TX shift | correction of the transmit frequency. Leave it as delivered |

The list is the file `/pocsag/rics.csv` with the columns `ric,name`, up to 32
lines. The names are then shown instead of the numbers. **Received** shows the
last pages, and `x3` behind the time says that one was heard three times: of the
copies the best is kept, and it is a message once, or again when a later copy
completes the text. Reading pages that are not for you is restricted in many countries.

With the modification the mode also receives **FLEX**, the later pager system, at
all of its speeds, which it finds by itself. Set the channel to 25 kHz. Each page is
a message of the kind "FLEX" to the pager's number (capcode); the RIC filter and
the list count for it too. A long text comes as several messages, with `...`
where it goes on. FLEX pages cannot be sent or answered.

## CW, Hell and DTMF

**Messages > New Message** and the mode. Texts have up to 52 characters.

- **CW**: 5 to 60 words a minute. **Keying Mode** switches the carrier, or sends
  a tone over FM.
- **Hell** (Hellschreiber) paints letters in a waterfall display or in a program
  such as fldigi. The receiver must listen in FM.
- **DTMF** sends telephone tones.

With **Keying Mode** on the tone the mode CW also shows Morse that comes as a tone of
700 Hz over FM. It was only tested by programs. A keyed carrier, as most stations on
the air send it, is not read. There is no key input for hand keying.

## SSTV

In SSTV mode the radio decodes pictures by itself and shows them.

- **Received modes**: Martin M1 and M2, Scottie S1 and S2, Robot 36 and 72,
  Wraase SC2-180, PD50, PD90, PD120, PD160, PD180, PD240 and PD290.
- **Sent modes**, chosen in **Messages > SSTV > SSTV TX**: Martin M1 (114 s) and
  M2 (58 s), Scottie S1 (110 s) and S2 (71 s), Robot 36 (36 s) and 72 (72 s),
  Wraase SC2-180 (182 s), PD50 (50 s), PD90 (90 s), PD120 (126 s), PD160 (161 s),
  PD180 (187 s), PD240 (248 s) and PD290 (289 s). Sent on the air:
  all but PD160 and slower. Received on the air: Robot 36. The pictures of the radio have 160 x 128 points: a slower mode has less
  noise, not more detail.
- **Messages > SSTV** has all options. **SSTV Source** is the present screen or a
  test card. **Send Picture** takes a picture stored on the radio.
- **PTT** sends the chosen source. The PTT of the PC (`rtxctl.py ptt`) does not;
  use `sstv-send`.
- **SSTV Save** stores received pictures in `/sstv` as BMP files of 160 x 128
  points. **SSTV Keep** is how many stay. Off as delivered.

A picture of the PC goes over the air like this:

```
scripts/rtxctl.py sstv-send --file picture.png
```

A transmission takes up to five minutes, by its mode. Use low power and let the radio cool.

## OOK remotes

Sends the codes of simple 433 MHz remote controls, and hears them and cheap
weather sensors. Use it only for your own devices and with the power your country allows
on that band.

1. **Settings > OOK Remotes > New preset**.
2. Fill in the fields:

   | Field | Meaning |
   |---|---|
   | Name | your name for it |
   | Protocol | PT2262, EV1527, rc-switch, Intertechno or Manchester |
   | Code, Argument, Extra | depend on the protocol |
   | Pulse us | length of the shortest pulse |
   | Repeats | how often the code is sent |
   | TX freq | frequency of this preset, empty for the VFO |

3. **Save Profile**. This also makes it the preset that the PTT sends.
4. Choose the mode OOK and press the PTT.

Opening a preset in the list chooses it for the PTT; a star marks it. All
presets, up to 64, are in the file `/ook/presets.csv`.

### What the mode OOK hears

This needs the hardware modification. Choose the mode **OOK**, tune to
433.920 MHz and press the remote near the radio, for a second or more. The main
screen shows the last device for a minute. The green light shows a carrier.

**Settings > OOK Remotes** lists the presets, then **Receive** (on or off), **RX
level**, and the devices heard, the last one first.

- To keep a remote, choose it in the list, check the fields and press **Save
  Profile**. From then on the PTT sends it. This works for the fixed codes that
  OOK can send.
- Read: remotes, sockets, bells and door or motion contacts with a PT2262 or
  EV1527 code, rc-switch and Intertechno codes, and temperature sensors of the
  kinds Nexus, La Crosse TX3, Oregon Scientific 2.1 and 3.0, WH2, SL-109H,
  AcuRite and F007TH.
- **Rolling code** is all you see of a car key, an alarm or a modern gate
  remote. Its code is not kept and cannot be sent.
- **Unknown 28** is a signal with 28 pulses that repeats itself. `rtxctl.py ook
  list` prints its times. It cannot be sent.
- Without a checksum a device is shown when its message came twice.
- **RX level** 0 is for signals near the radio. A higher one reaches further, with
  more errors.

To record a remote for later study: `rtxctl.py ook capture remote.wav --seconds
10`, then press it. See the [rtxctl table](rtxctl.md).
