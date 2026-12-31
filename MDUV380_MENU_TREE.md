<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# On-Radio Menu Tree

This describes the default UI used by the MD-UV380/390 builds. Items marked
with a build condition appear only when that `CONFIG_*` option is enabled;
the MD-UV3x0 enables all of them except `CONFIG_SCREEN_BRIGHTNESS` and
`CONFIG_SCREEN_CONTRAST`, and `CONFIG_M17` / `CONFIG_DATA_RX` only on the
`_mod` builds. The Module17 target has a separate UI. Protocol details behind
these settings are in [MDUV380_DATA_MODES.md](MDUV380_DATA_MODES.md).

## Main Screens

**VFO**

- Enter opens the top-level Menu.
- Up/Down or the channel knob steps both RX and TX frequencies by the selected
  frequency step.
- Entering digits opens frequency input. Enter confirms RX then TX; Up/Down
  switches between the RX and TX field, and Esc cancels.
- Esc loads the current memory channel and switches to Memory mode.
- Hash enables the 1750 Hz tone in FM. In M17 it opens destination-callsign
  entry.
- MONI opens the Macro Menu.
- Long F1 opens the Messages menu; short F1 replays the last voice prompt.

**Memory**

- Enter opens the top-level Menu.
- Esc returns to VFO mode.
- Up/Down or the channel knob selects the previous/next channel in the current
  bank.
- F1 repeats the channel summary; long F1 speaks the full summary.
- Hash enables the 1750 Hz tone in FM. In M17 it opens destination-callsign
  entry.
- MONI opens the Macro Menu.
- Long F1 opens the Messages menu.

**Mode line.** The second line of both main screens shows the active mode:

| Mode | Shows |
|---|---|
| DMR | `DMR TG<n> TS<n> CC<n>`; caller and talkgroup during a call; `DMR: set ID` without a DMR ID |; `heard CC<n>` with the CC finder, alias after the caller, `EMERGENCY` in the warning colour
| RTTY | Last received text on `_mod` builds, else `RTTY RX/TX`; `RTTY TX only` on stock builds |
| POCSAG | Last received page on `_mod` builds, else `POCSAG RX/TX`; `POCSAG TX only` on stock builds |
| OOK | `OOK <name>` of the preset PTT will send, `OOK no preset` without one |
| CW | `CW carrier <n> WPM` or `CW audio <n> WPM`; received text in audio keying on `_mod` builds |
| SSTV | `SSTV M1 screen` or `SSTV M1 test card` |
| APRS | `APRS 1200 AFSK` |
| M17 | Destination and source callsigns when a stream is received |

While the PC records from the USB sound card, a mode that decodes the
received audio itself (SSTV, RTTY, POCSAG, APRS, CW audio, M17, YSF) takes it
over: the PC records silence, the main screen shows `USB audio off: in
use` at the meter, and the stream goes on in a mode that leaves it, such
as FM.

PTT transmits in the active mode. RTTY, POCSAG, OOK, CW, SSTV and APRS send
one transmission per PTT press; release PTT before the next one.

## Messages (long F1)

```text
Messages
|-- New Message        list: RTTY / POCSAG / APRS text / M17 / DMR / DMR Standard /
|   |                    DMR ETSI / DMR Hytera / DMR Defined / CW / Hell / DTMF
|   `-- <Transport> Message
|       |-- Recipient
|       |-- Message
|       `-- Send Now
|-- Inbox                every stored message, newest first: Inbox 8/300
|-- SSTV: Screen / SSTV: Test Card   [CONFIG_SSTV]
`-- DMR: Send Position   GPS fix to the BrandMeister APRS gateway, DMR channel
```

- **New Message** opens the list of transports, on the one of the current
  channel or VFO mode (POCSAG, APRS, M17, DMR, CW, otherwise RTTY). Enter
  opens the message for that transport; Esc from the message goes back to
  the list. The recipient field depends on the transport:
  - **RTTY:** recipient is the 24-bit decimal destination ID; message up to
    20 characters.
  - **POCSAG:** recipient is the RIC; message up to 40 characters.
  - **APRS text:** recipient is the addressee callsign; message up to 67
    characters.
  - **DMR** [CONFIG_DMR]: recipient is the DMR ID; message up to 64
    characters. Sent on the current channel, which must be in DMR or DMR2.
  - **CW** [CONFIG_CW]: no recipient; message up to 52 characters, at the
    speed and keying set in Settings → CW.
  - **Hell** [CONFIG_CW]: Hellschreiber, a keyed 1000 Hz tone, no
    recipient; up to 52 characters.
  - **DTMF** [CONFIG_CW]: digits 0–9, `*`, `#`, A–D, no recipient.
- **Send Now** switches to the selected mode, sends once, then returns to the
  mode that was active before. DMR sends in the current mode.
- **Inbox:** Enter opens a message, and Enter there starts a reply. RTTY
  replies go to the sender ID and APRS replies to the sender callsign. POCSAG
  pages carry no sender, so replies use the last destination.
- **SSTV** toggles the SSTV source with Enter: **Screen** sends the live LCD,
  **Test Card** sends colour bars. The item shows the current choice.

While editing text or a numeric field, red deletes the character before the
cursor; when the field is empty, red exits the editor. HASH+red or a long red
press exits immediately.

## Top-Level Menu

Enter opens an item; Esc returns to the previous main screen.

```text
Menu
|-- Banks
|   |-- All Channels
|   |-- Available banks/zones
|   `-- F1 edit, 1 new, 9 delete     [CONFIG_CPS_EDIT]
|-- Channels
|   |-- Saved channel list
|   `-- F1 edit, 1 new, 9 delete     [CONFIG_CPS_EDIT]
|-- Contacts
|   |-- Contact list (Enter has no selection action currently)
|   `-- F1 edit, 1 new, 9 delete     [CONFIG_CPS_EDIT]
|-- GPS                               [CONFIG_GPS]
|-- Scope                             [CONFIG_BAND_SCOPE]
|   `-- Keys: Up/Down marker, 0 auto marker, Enter re-centre on it,
|       2 re-centre on the strongest peak, 5 next span preset
|       (200 kHz, 800 kHz, 3.2 MHz, 12.8 MHz), 1/3 step, 4/6 bins,
|       7 waterfall, * clear peaks, # listen. With Auto listen on it
|       listens on signals by itself: # leaves one, * allows it again
|-- Fox hunt                          [CONFIG_FOX_HUNT]
|-- Last heard                        [CONFIG_EVENT_LOG]
|-- APRS                              [CONFIG_APRS]
|   `-- Stations heard, newest first; Enter: details
|-- Recorder                          [CONFIG_VOICE_RECORDER]
|-- Files                             [CONFIG_FILE_BROWSER]
|-- USB Files                         [CONFIG_USB_MTP]
|-- USB Network                       [CONFIG_USB_NET]
|   |-- PC (its address), USB net TX
|   |-- Addresses: 12.ID|10.184|Own   [CONFIG_NET_SERVICES]
|   |-- Own IP                        [CONFIG_NET_SERVICES]
|   |   `-- Enter: digits, * is the dot, # the slash, Enter keeps it
|   |-- Services, Page may change     [CONFIG_NET_SERVICES]
|   |-- Password                      [CONFIG_NET_SERVICES]
|   |   `-- Enter: type 6 to 20 characters, Enter keeps them; Enter with
|   |       nothing typed removes the password
|   |-- Web pages                     [CONFIG_NET_SERVICES]
|   |   `-- One switch for each thing the web page may show. "Locked": on,
|   |       but closed until there is a password
|   `-- By radio                      [CONFIG_NET_SERVICES]
|       `-- Answer (transmits by itself), Changes, Host link, Refusals,
|           Contacts only, Longest answer, Share of time
|       Enter/Right and Left change a value; Esc ends USB Network
|-- Tools                             [CONFIG_TOOLS]
|-- Settings
|-- Info
|-- About
`-- Help
    `-- Key map of the main screens, the Macro Menu and the menus
```

In Display, GPS, Radio, M17, RTTY, POCSAG, CW, DMR, FM and Accessibility,
holding # opens the help of the selected entry: its help text and choices
from the settings file comments, or "No help". Up/Down scroll a help page,
Esc closes it.

Selecting **All Channels** or a bank loads its first channel and enters Memory
mode. Selecting a channel loads that channel and enters Memory mode.

## Macro Menu

Hold MONI and press a number. On no-keyboard targets, use the knob to select an
item and Enter to activate it. A long MONI press can latch the menu when Macro
Latch is enabled. On T-TWR Plus, long VOLDOWN is used instead.

| Key | Action |
|---|---|
| 1 | FM: cycle CTCSS RX/TX encode/decode combinations. DMR: switch timeslot 1/2 |
| 2 | FM: step the TX tone back through CTCSS, DCS (D023N…) and inverted DCS (D023I…); RX tone follows TX. DMR: colour code down |
| 3 | FM: step the TX tone forward, as key 2. DMR: colour code up |
| 4 | Toggle FM bandwidth between 12.5 and 25 kHz |
| 5 | Cycle enabled radio modes |
| 6 | Cycle master TX power Min → 1mW → 5mW → 10mW → 25mW → 50mW → 250mW → 500mW → 750mW → 1W → 2W → 3W → 4W/5W → 5W/10W |
| 7 | Decrease display brightness (`CONFIG_SCREEN_BRIGHTNESS`); without it (MD-UV3x0) "Sql-": squelch one step down; held, Auto squelch |
| 8 | Increase display brightness; without it "Sql+": squelch one step up; held, Auto squelch |
| 9 | Toggle keypad lock |
| Up/Down, Left/Right | Squelch one step up/down (every target) |

The squelch step is Settings > FM > Sql step (1, 3 or 6 dB). The new level,
or "SQL auto..." while Auto squelch listens, replaces the menu title.

On MD-UV3x0, the mode cycle is FM → CW → SSTV → RTTY → POCSAG → OOK → APRS →
M17 → DMR → DMR2 → YSF → FM on `_mod` builds, and the same without M17 and
YSF on stock builds. The order is the `cycleModes` table in `ui.c`.
The Macro Menu and main screen display these mode names.

## Settings

```text
Settings
|-- Display
|   |-- Brightness                  [CONFIG_SCREEN_BRIGHTNESS]
|   |-- Contrast                    [CONFIG_SCREEN_CONTRAST]
|   |-- Timer
|   |-- Battery Icon
|   |-- S-meter S9
|   |-- Menu memory
|   |-- Text scroll                 [CONFIG_FILE_BROWSER]
|   |-- Battery trim
|   |-- Theme                       [colour screens]
|   `-- Bg/Text/Dim/Accent/Select/Warn/Bar/Good/Grid colour
|-- Time & Date                     [CONFIG_RTC]
|-- GPS                             [CONFIG_GPS]
|   |-- GPS Enabled
|   |-- GPS Set Time                [CONFIG_RTC]
|   |-- UTC Timezone                [CONFIG_RTC]
|   |-- Format                      DD, DMS, UTM, MGRS
|   |-- Trip bearing                From start, To start
|   |-- Track log                   Off, 10 s, 30 s, 60 s: GPX of the fix
|   |                               to /gpx/YYYYMMDD.gpx [CONFIG_FLASH_FS]
|   `-- Signal log                  Off, 2 s, 5 s, 15 s: position and mean
|                                   signal level of the channel to
|                                   /signal/YYYYMMDD.csv [CONFIG_FLASH_FS]
|-- Radio
|   |-- Offset
|   |-- Direction
|   |-- Step
|   |-- TX Power Level              [CONFIG_MASTER_TX_POWER]
|   |-- Custom APC                  [CONFIG_MASTER_TX_POWER]
|   |-- Low pwr trim                [CONFIG_MASTER_TX_POWER]
|   |-- Pulse PA Hold               [CONFIG_OOK or CONFIG_CW]
|   |-- Pulse PA Lead               [CONFIG_OOK or CONFIG_CW]
|   |-- Timer ends TX               [CONFIG_TX_STATUS] FM: Shown only / Ends TX
|   |-- Timer alert                 [CONFIG_TX_STATUS] Off / 10 s / 30 s before
|   `-- PTT toggle                  [CONFIG_TX_STATUS] FM: short press latches
|-- RTTY                            [CONFIG_RTTY]
|   |-- Message
|   |-- SMS Mode
|   |-- SMS Source ID
|   `-- SMS Destination ID
|-- POCSAG                          [CONFIG_POCSAG]
|   |-- Destination RIC
|   |-- Baud Rate
|   |-- Message
|   |-- Own RIC
|   |-- RIC filter                  [CONFIG_DATA_RX]
|   `-- Received                    [CONFIG_DATA_RX]
|-- OOK Remotes                     [CONFIG_OOK]
|   |-- <preset>..   (from /ook/presets.csv)
|   `-- New preset
|       |-- Name
|       |-- Protocol
|       |-- Code       (label depends on protocol)
|       |-- Argument   (label depends on protocol)
|       |-- Extra      (label depends on protocol)
|       |-- Pulse us
|       |-- Repeats
|       |-- TX freq    (Channel, or MHz)
|       |-- Save Profile
|       `-- Delete
|-- CW                  [CONFIG_CW]
|   |-- Message
|   |-- Speed WPM
|   `-- Keying Mode
|-- SSTV Source         [CONFIG_SSTV, only without CONFIG_SMS_HISTORY]
|-- M17                             [CONFIG_M17]
|   |-- Callsign
|   |-- Meta Txt
|   |-- CAN
|   `-- CAN RX Check
|-- DMR                             [CONFIG_DMR]
|   |-- DMR ID
|   |-- TG filter
|   `-- Any CC
|-- FM
|   |-- CTCSS Tone
|   |-- CTCSS En.
|   |-- Tone search                 [CONFIG_TONE_SEARCH] Enter: start / stop / use
|   `-- Search sets                 [CONFIG_TONE_SEARCH] RX tone / RX and TX
|-- APRS                            [CONFIG_APRS]
|   |-- Digipeater                  Off / Fill-in / WIDE
|   `-- KISS TX                     Off / On: transmit the PC's KISS frames (rtxctl.py kiss)
|-- Accessibility
|   |-- Macro Latch
|   |-- Voice
|   |-- Phonetic
|   |-- Long press
|   |-- F1 short
|   `-- F1 long
|-- Default Settings
`-- Bootloader                      [CONFIG_BOOTLOADER_ENTRY]
```

On MD-UV3x0 (`CONFIG_SMS_HISTORY` on), the SSTV source is chosen from the
Messages menu instead of Settings, and CW messages are sent from
Messages → New Message.

Settings and the VFO are saved to flash about 2 s after a confirmed change,
never during TX, and again at power-off; see
[Settings Persistence](MDUV380_DATA_MODES.md#settings-persistence).

### Radio

| Item | Values | Notes |
|---|---|---|
| Offset | Frequency | TX offset from RX; Enter applies it if TX stays in band |
| Direction | + / − | Swaps the offset sign |
| Step | Frequency steps | VFO tuning step |
| TX Power Level | Min, 1, 5, 10, 25, 50 mW … 5 W (10 W on the Plus), `+W-` | Master level, caps every channel's power. Below 50 mW the levels are estimates ([tx-power-low.md](docs/specs/tx-power-low.md)); Min is the PA unbiased |
| Custom APC | 0–4095 | APC DAC value used by the `+W-` level; # changes it in steps of 100 instead of 10 |
| Low pwr trim | -8 … +8 | Power-control steps added to the 25, 10, 5 and 1 mW levels once measured |
| Pulse PA Hold | Off / On | Off: PA and APC switch together per pulse. On: PA stays on for the whole TX, only APC is keyed |
| Pulse PA Lead | 0–5000 ms, steps of 100 | Delay between TX start and the first OOK or CW carrier pulse |

Enter starts editing an item, Up/Down or the knob change it, and Enter or Esc
ends the edit.

### RTTY

| Item | Values | Notes |
|---|---|---|
| Message | Up to 52 characters | Sent once per PTT in RTTY mode |
| SMS Mode | Off / On | Wraps up to 20 characters in the CRC-protected SMS envelope |
| SMS Source ID | 24-bit decimal | This station's ID |
| SMS Destination ID | 24-bit decimal | Default destination |

### POCSAG

| Item | Values | Notes |
|---|---|---|
| Destination RIC | 0–2097151 | Capcode of the outgoing page |
| Baud Rate | 512 / 1200 / 2400 | Up/Down cycle it |
| Message | Up to 40 printable characters | Alphanumeric page |
| Own RIC | 0–2097151 | Receive filter on `_mod` builds; 0 accepts every RIC |
| RIC filter | All / Listed | Enter toggles. All: Own RIC, or every RIC when it is 0. Listed: Own RIC and the RICs of `/pocsag/rics.csv`; with neither, every RIC |
| Received | Pages kept | Enter shows the last 10 pages received since boot, newest first: RIC (and its name from the file), function bits, local time, text; Up/Down step, Esc back |

The Messages composer remembers its POCSAG recipient separately from Own RIC.

`/pocsag/rics.csv` holds one RIC per line with an optional name of up to 11
characters (`ric,name`, then `1234567,Club`); `#` starts a comment. It is
read at boot, on entering Received and on toggling RIC filter. A bad line is
skipped and logged with its number.

### OOK Remotes

The presets are in `/ook/presets.csv`, read again each time the list is
opened, so they can be edited on a computer (`rtxctl.py get/put`, MTP). The
list shows each preset as `<protocol> / <code>`, the one PTT sends marked
`*`, then **New preset**. Enter opens a temporary copy; **Save Profile**
writes the file and makes it the preset PTT sends, **Delete** removes it,
Esc discards the edit. Save is refused (error prompt) until the preset is
valid for its protocol and has a name; at most 64 presets.

**TX freq** is the frequency the preset is sent on, typed in MHz with `*` as
the decimal point; 0 is Channel, the frequency of the VFO or channel. While
a preset with a frequency is selected, OOK mode listens and transmits there
and the main screen shows it after the preset's name; the channel does not
change, and its RX only still blocks sending. A frequency outside the
radio's bands is refused.

The file has one preset per line, after a header line:

```
name,protocol,code,argument,extra,pulse_us,repeats,freq_hz
Gate,EV1527,0x12345,3,0,350,5,433920000
Shed,PT2262,0F0F11FF0F01,12,0,300,8
```

The protocol is its name (any case) or number 0–4; the code is decimal or
`0x` hex, for PT2262 the trits (0, 1, F) and the trit count follows from
them. Empty argument and extra are 0; `#` starts a comment. A bad line is
skipped and logged with its number. On the first boot without the file it is
written from the four remotes the settings held before (those saved once),
which are unused from then on.

| Item | Values | Notes |
|---|---|---|
| Name | Up to 15 characters | Keypad text editor |
| Protocol | PT2262 / EV1527 / rc-switch / Intertechno / Manchester | Enter, then Up/Down |
| Code, Argument, Extra | Depend on the protocol | Labelled per protocol, see below |
| Pulse us | 50–5000 | Base timing unit in microseconds |
| Repeats | 1–10 | Frames sent per PTT |
| TX freq | 0 (Channel) or a frequency in the bands | MHz, `*` types the point |

| Protocol | Code label | Argument label | Extra label |
|---|---|---|---|
| PT2262 | Trits (type 0, 1, 2 = F; shown as `0F01…`) | Trit Count (set from the trits typed) | Unused |
| EV1527 | Address (20-bit) | Key (0–15) | Unused |
| rc-switch | Code | Bit Count (1–32) | rc Protocol (1–7) |
| Intertechno | Address (26-bit) | Unit (0–15) | On/Off (0–1) |
| Manchester | Code | Bit Count (1–32) | Unused |

Numeric fields start empty and take digits only; Esc keeps the old value, and
an out-of-range value is rejected with the error prompt. The waveform each
protocol produces, and the nominal pulse unit for each rc-switch protocol,
are in [MDUV380_DATA_MODES.md](MDUV380_DATA_MODES.md#ook-fixed-code-remotes).

### CW

| Item | Values | Notes |
|---|---|---|
| Message | Up to 52 characters | Letters, digits, space and `. , ? / -` |
| Speed WPM | 5–60, steps of 5 | |
| Keying Mode | Carrier / Audio | Carrier: keyed unmodulated carrier. Audio: 700 Hz tone on a steady carrier |
| Send Now | | Only with `CONFIG_SMS_HISTORY`: sends once and returns |

### M17 and DMR

- M17 **Callsign** is the source callsign; **Meta Txt** uses a multi-line
  editor; **CAN** is the Channel Access Number; **CAN RX Check** accepts
  only matching CAN on receive.
- DMR **DMR ID** is this radio's ID (up to 16777215; TX is refused without
  one). **TG filter** cycles None, TG+RXG and TG-only. **Any CC** accepts
  any colour code.

### Other Settings

- **Display:** Timer is the backlight timeout; Battery Icon toggles icon or
  percentage. Battery trim (-300 to +300 mV, 10 mV steps) is added to
  the battery reading, so voltage and charge match a meter. Host link:
  `ui.battery_trim` in 10 mV steps. Theme: Default, Dark (high contrast),
  Light, Night (red on black), Mono (white on black) or Custom, whose nine
  colours come from an 18-colour palette in the entries below it; Custom
  falls back to Default while its text and background are too alike.
  Settings file: `theme` and `theme_background` ... `theme_grid`, palette
  indices. 1-bit screens keep the default look and have no theme entries.
- **FM:** CTCSS Tone, a CTCSS tone or DCS code (`CONFIG_DCS`), and whether
  the tone is enabled.
- **Accessibility:** Macro Latch, voice prompt level, phonetic spelling,
  long press time. F1 short and F1 long assign the side button F1 on the
  main screens: Default (as before: replay the voice prompt; long, the
  channel summary or Messages), None, Scan, A/B, Dual watch, Scope,
  Recorder, TX power, Mode, Bandwidth, Key lock, Macro menu (latched; MONI
  closes it) or Voice. While F1 long is not Default, F1 short runs on
  release. With the keypad locked only Key lock works. Host link:
  `config set ui.key_f1=N`, `ui.key_f1_long=N`.
- **Default Settings** opens a confirmation screen; Enter twice resets
  settings and the VFO, Esc cancels.
- **Bootloader** (`CONFIG_BOOTLOADER_ENTRY`) saves the settings and restarts
  into the TYT USB firmware update mode after Enter twice; Esc cancels. The
  radio stays in that mode, at every power on, until a firmware is written.
  Not while transmitting.
- **Recorder** (`CONFIG_VOICE_RECORDER`): Auto record (Off/RX/TX/Both),
  Auto FM, Auto M17, Auto DMR, Manual (RX/TX/Both), FM format and Mic
  format (Codec2/AMBE+2/WAV/WAV ulaw), FM TX rec (`CONFIG_FM_TX_MCU`: own
  FM overs through the MCU, recorded as WAV), RX stops play, Commit, Hang,
  Min free. Enter edits a line, Up/Down change it. The labels and values come
  from the settings file's help table (`ui_settings_list.c`).
- **APRS** (`CONFIG_APRS`): Digipeater, Off (default) / Fill-in / WIDE. In
  APRS mode, with receive (`CONFIG_DATA_RX`), Fill-in repeats frames whose
  next unused hop is WIDE1-1 or the own callsign; WIDE also repeats WIDEn-N
  up to WIDE2-2, decrementing N and inserting the own callsign while the
  path has room. A frame repeated in the last 30 s is not repeated again.
  It transmits without PTT, never while TX is disabled. Host link:
  `config set aprs.aprs_digi=N`.

## Codeplug Editor

When `CONFIG_CPS_EDIT` is enabled, the Channels, Contacts and Banks lists
edit the codeplug: F1 edits the selected record, 1 creates one in the first
free slot (a codeplug file grows; a volume without one gets
`/cps/codeplug.rtxc`), 9 deletes the selected record after Enter confirms
(Esc keeps it). A deleted channel also leaves every zone. Empty slots before
the last record show as `-`.

```text
New/Edit Channel
|-- Name, Mode (FM / DMR / DMR2 / M17), RX freq, TX freq,
|   Bandwidth, Power (Low / Mid / High), RX only
|-- FM: RX tone, TX tone (Off, CTCSS, DCS normal, DCS inverted)
|-- DMR: RX colour code, TX colour code, Timeslot, Contact, RX group list
|   `-- Group IDs: the IDs of that list (32 at most)
|       `-- 1 add after the selected one (Up/Down a DMR contact, or type an
|           ID, # deletes a digit; Enter adds), 9 remove, * move up,
|           # move down, Enter save the list, Esc leave it as it was
|-- M17: RX CAN, TX CAN, Contact (0 = None)
|-- Scan list (0 = none)
|   `-- Scan channels: the channels of that list (32 at most)
|       `-- 1 add after the selected one (Up/Down choose, Enter adds),
|           9 remove, * move up, # move down, Enter save the list,
|           Esc leave it as it was
`-- Save
New/Edit Contact
|-- Name, Mode (DMR / M17)
|-- DMR: ID (1-16777215), Call type (Group / Private / All), RX tone
|-- M17: Callsign (9 characters; ALL is broadcast)
`-- Save
New/Edit Zone
|-- Name
|-- Channels: the zone's list
|   `-- 1 add after the selected one (Up/Down choose, Enter adds),
|       9 remove, * move up, # move down, Esc back
`-- Save
```

Up/Down select a field, Enter edits it. Up/Down step the value
(frequencies by the VFO step); digits type a number or a frequency in MHz,
`*` is the decimal point, `#` deletes a digit, Esc clears what was typed or
leaves the field unchanged, Enter accepts. A name is typed with the keypad,
16 characters at most. A value outside its range, a frequency outside the
radio's bands or an empty name is refused with a message on the bottom
line; Save writes the record, Esc leaves without writing. The fields only
the mode uses are shown; switching mode resets that mode's settings.

An M17 channel calls the destination set with `#`; when none is set, its
contact; without one, broadcast. The first contact, number 0, stands for None
there, so an M17 channel cannot use it. An RX group list belongs to every
channel with its number and is written apart from the channel; lists of the
TYT codeplug in the flash (no volume) are read only.

Not editable yet: channel description and location; M17 mode, encryption and
GPS (stored, but nothing uses them); the codeplug header. A scan list, like an RX
group list, belongs to every channel with its number. A zone has one channel list: side B selects
its own zone. The TYT codeplug stores DMR contacts only and no M17 channels.
Deleting a contact leaves the channels that use it pointing at the empty slot.

## Other Screens

- **APRS** (`CONFIG_APRS`, receive needs `CONFIG_DATA_RX`): the last 12
  stations decoded in APRS mode, newest first, with the time since each
  was heard. Enter shows the details: time heard, distance and bearing from
  the own GPS fix when both positions are known, the station's position in
  decimal degrees and its last comment or status. Esc or Enter returns to
  the list. Uncompressed and compressed positions are decoded; Mic-E is not
  yet, so those stations show without a position. The list is kept until
  power off.

- **Recorder** (`CONFIG_VOICE_RECORDER`): the state (Stopped, Recording,
  Rec mic, Auto rec, Paused, Playing, Sending, Full), the source (Mic or
  Radio), the file being written or played, else the selected recording of
  `/rec` and its place in the list; the time of the file; the recording
  time left at the bottom (for the format the next recording takes), or the
  last error. Keys: Enter record or stop, `*` pause or resume, `#` play or
  stop the selected recording, `0` source Mic or Radio, Up/Down the
  recording (newest first selected), `5` send it in the current mode (asks
  first: a transmission; `.c2` in M17/DMR2, `.amb` in DMR, `.wav` in FM),
  Esc back; a recording goes on after Esc.
- **Files**: Enter on a `.c2`, `.amb` or `.wav` offers Play, Send (TX, asks
  first), Rename and Delete. While a recording plays or is sent, `#` in the list stops
  it ("Playing: # stop" at the bottom); the Recorder screen says "# stop" or
  "Enter stop" at the bottom while it plays or records.

- **GPS** shows current GPS status and position when the target has GPS support.
  Up/Down change the format, Enter starts a trip line (distance and bearing),
  holding it clears the line. `1` stores the position as a waypoint
  ("WP 1"...), `2` lists the waypoints with their distance: Enter leads to
  one (name, distance and bearing on the bottom line; above 3 km/h the turn
  left or right, L or R, in place of the bearing), 9 deletes one after Enter confirms. They are in
  `/gps/waypoints.csv` (name,latitude,longitude in degrees), to rename or
  add them on a computer. `3` shows the trip since power-on: distance, time
  on the move, average and top speed, climb and descent; 9 resets it after
  Enter confirms. Only the way made with a GPS position counts.
- **Info** is a read-only list: Git version, build date, battery voltage/charge, RSSI, used
  heap, band, VHF/UHF limits, and hardware version. T-TWR Plus adds radio model
  and firmware version.
- **About** scrolls through contributor names.
- **Backup & Restore**, **Backup**, and **Restore** have internal screen
  handlers but no route from the current default menu tree.

## Source Map

- Menu labels and Settings arrays: [ui.c](openrtx/src/ui/default/ui.c)
- Key navigation and state transitions: [ui.c](openrtx/src/ui/default/ui.c)
- List rendering and screen contents: [ui_menu.c](openrtx/src/ui/default/ui_menu.c)
- Main-screen mode line: [ui_main.c](openrtx/src/ui/default/ui_main.c)
- Screen IDs and edit state: [ui_default.h](openrtx/include/ui/ui_default.h)
- Feature conditions: [hwconfig.h](platform/targets/MD-UV3x0/hwconfig.h)

## Settings > DMR Extras [CONFIG_DMR]

Alias TX, Call alert ack, Radio check reply, Emergency (Off|Alarm|
Alarm+calls), CC finder, Data ack, USB net TX (Off|On|
Confirmed), UDP compress (Off|Auto|All); all off by default. F1 short/long (Settings >
Accessibility) can be Call alert, Radio check or Emergency
(docs/specs/dmr-extras.md).
