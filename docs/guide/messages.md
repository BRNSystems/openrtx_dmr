<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Messages, contacts, files between radios, games

[Back to the guide](README.md)

Open Messages with **F1** on a main screen, or from the menu.

## Sending a text

1. **New Message**, then the mode.
2. **Recipient**: a contact, or type it.
3. **Message**, or **Quick Text** for a text from your list.
4. **Send**. The radio changes to the mode, sends on the present frequency and
   goes back. Only DMR texts need a DMR channel chosen before: the radio must
   know the colour code and the timeslot.

| Mode | Recipient | Longest text |
|---|---|---|
| DMR (five formats) | DMR ID | 64 |
| M17 (modified radios) | callsign, empty for all | 64 |
| Mesh over M17 (modified radios) | station number | 32 |
| APRS | callsign | 67 |
| POCSAG | RIC | 40 |
| RTTY | number, 16777215 for all | 20 |
| CW, Hell, DTMF | none | 52 |

There is no single format for DMR texts. If the other radio stays silent, try
another one:

| Format | Meant for |
|---|---|
| DMR | Motorola style (TMS). Start with this one |
| DMR standard | the "DMR Standard" of AnyTone radios |
| DMR ETSI | the text of the ETSI standard |
| DMR Hytera | Hytera style |
| DMR defined | short defined data |

Only our own test receiver has read these texts so far, no radio of another
maker.

A sent message does not mean a received message. Most modes have no answer.
In the first DMR format and in APRS the other radio can confirm a text. In the
inbox `+` means confirmed, `!` no answer, `>` only sent. **Settings > Repeat**
sends an unconfirmed text again, 2, 3 or 5 times with longer and longer pauses;
it is off at first. For APRS the radio stays in APRS until the answer comes, or
until it gives up after some minutes. Without repeats it goes back at once and
hears the answer only on an APRS channel.

## Reading

**Inbox** has the newest first, also sent messages. Enter opens one, Enter again
offers **Reply** and **Add contact**. **Settings > Clear Inbox** removes all.
The files in `/sms/inbox`
are in the radio's own format, not text.

## Contacts and quick texts

| File on the radio | Content | Limit |
|---|---|---|
| `/msg/contacts.csv` | `name,mode,address` | 64 |
| `/msg/quick.txt` | one text a line | 16 |

The mode is one of `dmr`, `dmr-standard`, `dmr-etsi`, `dmr-hytera`,
`dmr-defined`, `m17`, `mesh`, `aprs`, `pocsag`, `rtty`. An example:

```
name,mode,address
Base,dmr,1234567
Pager,pocsag,1000
```

These are separate from the **Contacts** of the main menu. Those belong to the
codeplug and are for calls.

## From the PC

`rtxctl.py` sends the same texts. They transmit. For `sms` choose a DMR
channel first:

```
scripts/rtxctl.py sms 1234567 "On my way"
scripts/rtxctl.py aprs N0CALL-7 "On my way"
scripts/rtxctl.py pocsag 1000 "On my way"
```

## Files between two radios

Files up to 64 KB go from radio to radio in a DMR or M17 channel. Both need this
firmware and a DMR ID. This works in tests between two simulated radios and was
not tried on the air.

**Receiver**: Settings > Radio > File transfer > **File receive: On**. It then
answers by transmitting. Files arrive in `/inbox`.

**Sender**: Files, choose a file, **Send file (TX)**, type the DMR ID, Enter. Esc
stops.

- The file goes in pieces of 240 bytes. Each is checked and repeated up to five
  times. DMR carries about 200 bytes a second at best, so 10 KB take minutes.
- **Send to group (TX)** sends to all radios of a talkgroup. Nobody answers.
  Extra pieces replace lost ones; **Group spare** sets how many.
- **Zone to file** in Files writes the present zone with its channels as
  `/share/NAME.zone.csv`. Send that file, and the receiver uses **Import zone**.

## Mesh

Only on modified radios. Short texts travel over radios in between, up to 7
hops. It uses M17 texts and only this firmware understands it.

- Every station needs a DMR ID.
- **Messages > Settings**: **Mesh relay** passes on texts of others, **Mesh ACK**
  answers texts for you, **Mesh hops** limits your own texts. Relay and answers
  transmit by themselves and are off as delivered.
- The recipient 16777215 is everybody.
- Nothing proves who sent a text.

It was tested by programs only, never on the air.

## Games

**Menu > Games**: Breakout, Pong, Blocks, Snake, 2048, Mines, Chess and Four in
a row. The radio goes on receiving.

| Key | Action |
|---|---|
| 2, 4, 6, 8, arrows, knob | direction |
| 5 or Enter | act: serve, turn, open, pick and put |
| Esc | pause; in the pause Enter goes on, Esc leaves |
| 0 | Blocks: drop. Mines: flag, also `*` |

There are three levels. Chess and Four in a row also work for two people at one
radio.

**Against another radio**: turn on **Radio games**, set the same frequency and
the mode APRS, M17 or DMR on both, start a game **With a radio (TX)** on one and
choose **Join a radio game** on the other. Both transmit for every move, so pick
a frequency where that is allowed. DMR needs a DMR ID. Not tried on the air.
