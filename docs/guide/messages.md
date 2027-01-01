<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Messages, contacts, files between radios, games

[Back to the guide](README.md)

Open Messages with **F1** on a main screen, or from the menu.

## Sending a text

1. **New Message**, then the mode. **More modes** has the other DMR formats, RTTY
   and the modes without a recipient; **Settings > Mode list: All** puts everything
   in one list.
2. **Recipient**: a contact, or type it.
3. **Message**, or **Quick Text** for a text from your list.
4. **Send**. The radio changes to the mode, sends on the present frequency and
   goes back. Only DMR texts need a DMR channel chosen before: the radio must
   know the colour code and the timeslot.

| Mode | Recipient | Longest text |
|---|---|---|
| DMR (five formats) | DMR ID | 64 |
| M17 (modified radios) | callsign, empty for all | 64 |
| Mesh over M17 (modified radios) | station number or callsign | 32 |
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
offers **Reply** and **Add contact**. Each message has two lines: who and when (the
time of today, else the day), and the text. **Settings > Inbox rows: 1 line** shows
twice as many, without the time. **Settings > Clear Inbox** removes all.
The files in `/sms/inbox`
are in the radio's own format, not text.

## Contacts and quick texts

| File on the radio | Content | Limit |
|---|---|---|
| `/msg/contacts.csv` | `name,mode,address`, and a key, see [Encrypted texts](#encrypted-texts) | 64 |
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

## Encrypted texts

> **Most countries forbid encryption on amateur bands.** The radio warns you when
> you turn this on. Use it only where your licence allows it. It is off as
> delivered.

Texts between your own radios over M17 and DMR can be encrypted with AES-256. In M17
this was tried on the air in both directions, in DMR not.

1. Make a key on the PC and put it on **each** radio, over the USB cable:

   ```
   echo "home,$(openssl rand -hex 32)" > messages.csv
   scripts/rtxctl.py mkdir /keys
   scripts/rtxctl.py put messages.csv /keys/messages.csv
   ```

   `home` is the name of the key, up to 8 letters and digits. A file holds up to
   8 keys, one a line. Never send a key over the air.
2. Choose the key in the contact: **Contacts**, the contact, **Edit**, **Key**. Or
   write it in the file: `Base,dmr,1234567,home`. The callsign or the DMR ID of
   both radios has to be set.
3. Turn on **Settings > Private text** on both radios, and confirm the warning.

- Beside **Send Now** stands the name of the key, or **In clear**.
- A text to a contact with a key has at most 32 characters. If it cannot be
  encrypted, it is not sent. This also holds for texts from the PC and scripts.
- In the inbox `*` marks a text that was encrypted. **Not readable**: you have
  another key, or somebody changed it. **Old copy**: somebody sent a recording
  of an earlier text again; the sender gets no confirmation for it.
- **Private text: Off** turns all of it off. Then everything is sent in clear.

Who calls whom, when, and how long the text is, everyone still hears. Who has the
radio in his hands can read the inbox and the keys. Do not copy
`/keys/state.csv` from a backup back into the radio; delete it instead.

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
  times. DMR carries about 200 bytes a second at best, so 10 KB take minutes. Tables,
  texts and screenshots are packed and need fewer pieces.
- If the radios lose each other, send the same file again later: it goes on where it
  stopped, also after the receiver was switched off. It must be the next file the
  receiver gets. **Settings > Radio > File transfer > After a break** lets the sender
  ask again by itself for 5, 15 or 60 minutes; this transmits without you and is off
  as delivered.
- Several files: press `#` on a folder in Files, then **Send files (TX)**. All files in
  it go one after the other, not its folders. What the receiver has already is passed
  over.
- A radio with an older version of this firmware can send to and receive from this one.
  Files are then not packed, and only the receiver with the new version can go on
  after a break.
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
- For a callsign press `#` when you type the recipient. The radio looks its DMR ID
  up in your contacts and in the user database. If it says **Has several IDs**,
  make a contact with the right one.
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
