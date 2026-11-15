<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# On-Radio Menu Tree

This describes the default UI used by the MD-UV380/390 builds. Items marked
with a build condition appear only when that `CONFIG_*` option is enabled.
The Module17 target has a separate UI.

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
- Long F1 opens the Messages menu; short F1 replays the last voice prompt.

**Messages (long F1)**

```text
Messages
|-- New Message
`-- Inbox (latest 8 received)

New Message
|-- Transport (RTTY / POCSAG)
|-- Recipient
|-- Message
`-- Send Now
```

 Enter opens the keypad editor for the selected field. RTTY supports up to 20
 characters per SMS, POCSAG up to 40, and APRS text up to 67. Sending switches
 to the selected transport and starts one transmission. APRS GPS position
 reports remain in APRS mode and are not part of Messages. Inbox Enter opens a
 message; Enter there starts a reply. RTTY replies address the stored sender
 ID, APRS replies use the sender callsign, and POCSAG replies use the last
 destination because pages do not carry a sender ID.
After a one-shot messenger send completes, the radio returns to the mode that
was active before composing. Manual PTT sends from a protocol mode stay there.

While editing text or a numeric field, red deletes the character before the
cursor; when the field is empty, red exits the editor. HASH+red or a long red
press exits immediately.

## Top-Level Menu

Enter opens an item; Esc returns to the previous main screen.

```text
Menu
|-- Banks
|   |-- All Channels
|   `-- Available banks/zones
|-- Channels
|   |-- Saved channel list
|   `-- F1: Edit Channel              [CONFIG_CPS_EDIT]
|-- Contacts
|   `-- Contact list (read-only; Enter has no selection action currently)
|-- GPS                               [CONFIG_GPS]
|-- Settings
|-- Info
`-- About
```

Selecting **All Channels** or a bank loads its first channel and enters Memory
mode. Selecting a channel loads that channel and enters Memory mode.

## Macro Menu

Hold MONI and press a number. On no-keyboard targets, use the knob to select an
item and Enter to activate it. A long MONI press can latch the menu when Macro
Latch is enabled. On T-TWR Plus, long VOLDOWN is used instead.

| Key | Action |
|---|---|
| 1 | Cycle FM CTCSS RX/TX encode/decode combinations |
| 2 | Decrease the FM TX CTCSS tone; RX tone follows TX |
| 3 | Increase the FM TX CTCSS tone; RX tone follows TX |
| 4 | Toggle FM bandwidth between 12.5 and 25 kHz |
| 5 | Cycle enabled radio modes |
| 6 | Cycle master TX power 50mW → 250mW → 500mW → 750mW → 1W → 2W → 3W → 4W/5W → 5W/10W |
| 7 | Decrease display brightness (`CONFIG_SCREEN_BRIGHTNESS`) |
| 8 | Increase display brightness (`CONFIG_SCREEN_BRIGHTNESS`) |
| 9 | Toggle keypad lock |

On MD-UV3x0, the mode cycle is FM → CW → SSTV → RTTY → POCSAG → OOK → APRS → M17 → DMR → FM
on `_mod` builds, and FM → CW → SSTV → RTTY → POCSAG → OOK → APRS → DMR → FM on stock builds.
The Macro Menu and main screen display these mode names.

## Settings

```text
Settings
|-- Display
|   |-- Brightness                  [CONFIG_SCREEN_BRIGHTNESS]
|   |-- Contrast                    [CONFIG_SCREEN_CONTRAST]
|   |-- Timer
|   `-- Battery Icon
|-- Time & Date                     [CONFIG_RTC]
|-- GPS                             [CONFIG_GPS]
|   |-- GPS Enabled
|   |-- GPS Set Time                [CONFIG_RTC]
|   `-- UTC Timezone                [CONFIG_RTC]
|-- Radio
|   |-- Offset
|   |-- Direction
|   |-- Step
|   |-- TX Power Level                 [CONFIG_MASTER_TX_POWER]
|   `-- Custom APC (0..4095)           [CONFIG_MASTER_TX_POWER]
|-- RTTY                            [CONFIG_RTTY]
|   |-- Message
|   |-- SMS Mode
|   |-- SMS Source ID
|   `-- SMS Destination ID
|-- POCSAG                          [CONFIG_POCSAG]
|   |-- Destination RIC
|   |-- Baud Rate
|   |-- Message
|   `-- Own RIC (0 accepts all)
|-- OOK Remotes                     [CONFIG_OOK]
|   |-- Remote 1..4
|   `-- Profile Editor
|       |-- Name
|       |-- Protocol
|       |-- Code
|       |-- Argument
|       |-- Extra
|       |-- Pulse us
|       |-- Repeats
|       `-- Save Profile
|-- CW                              [CONFIG_CW]
|   |-- Message
|   |-- Speed WPM (5..60)
|   `-- Keying Mode (Carrier / Audio)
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
|   `-- CTCSS En.
|-- Accessibility
|   |-- Macro Latch
|   |-- Voice
|   `-- Phonetic
`-- Default Settings
```

RTTY **Message** uses the keypad text editor. Enter confirms the message and
Esc discards the edit. The RTTY OpMode sends this text once on PTT. SMS Mode
wraps a message of up to 20 characters in a CRC-protected one-way envelope;
source and destination IDs are 24-bit decimal values. ACK/retry is not yet
implemented.

POCSAG stores a destination RIC, a baud rate (512, 1200, or 2400), and a
printable alphanumeric message. Own RIC filters received pages; zero accepts all
RICs. Modded builds decode received pages; stock builds are TX-only. The SMS
composer remembers the destination independently from Own RIC.

**OOK Remotes** has four fixed-code profile slots. A profile stores protocol,
code, secondary fields, pulse length, and repeats. Save Profile commits the
temporary edit; Esc cancels it. PTT in OOK mode transmits the selected profile.
The current board has no OOK envelope receiver, and RF pulse timing has not yet
been verified on a radio. KeeLoq rolling-code features are not included.

M17 **Meta Txt** uses a multi-line editor. M17 **Callsign** and the RTTY
message are separate settings. DMR **TG filter** cycles None, TG+RXG, and
TG-only; **Any CC** toggles color-code auto-lock.

**Default Settings** opens a confirmation screen; Enter twice resets settings
and the VFO, while Esc cancels.

## Channel Editor

When `CONFIG_CPS_EDIT` is enabled, F1 from the saved Channels list opens the
selected existing channel in a temporary editor:

```text
Edit Channel
|-- Name
|-- Mode (FM / DMR)
|-- RX Frequency
|-- TX Frequency
|-- TX Power
|-- Bandwidth
|-- RX Only
`-- Save Channel (Write flash)
```

Up/Down selects fields. Enter begins editing the selected value; Up/Down
adjusts numeric/toggle values. Name opens the keypad editor. Enter on **Save
Channel** writes the existing record; Esc abandons the edit. The writer
preserves unknown record fields and neighboring records in the same flash
sector. It does not create/delete channels or edit zones, contacts, or RX
groups. The write path compiles but has not been tested on a radio; make a
codeplug backup before hardware testing.

## Other Screens

- **GPS** shows current GPS status and position when the target has GPS support.
- **Info** is a read-only list: Git version, battery voltage/charge, RSSI, used
  heap, band, VHF/UHF limits, and hardware version. T-TWR Plus adds radio model
  and firmware version.
- **About** scrolls through contributor names.
- **Backup & Restore**, **Backup**, and **Restore** have internal screen
  handlers but no route from the current default menu tree.

## Source Map

- Menu labels and Settings arrays: [ui.c](openrtx/src/ui/default/ui.c)
- Key navigation and state transitions: [ui.c](openrtx/src/ui/default/ui.c)
- List rendering and screen contents: [ui_menu.c](openrtx/src/ui/default/ui_menu.c)
- Screen IDs and edit state: [ui_default.h](openrtx/include/ui/ui_default.h)
- Feature conditions: [hwconfig.h](platform/targets/MD-UV3x0/hwconfig.h)