<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Text gateway

A text message received in one mode is sent on in another (`CONFIG_PARROT`).
Off by default. On an MD-UV390 Plus, 433.5 MHz, 2026-12-31: a POCSAG page went out
as an M17 text and back as a page. The other modes were not tried there.

## What goes where

- The radio listens in the mode of its channel, as always. A message that goes
  to its inbox is sent on to the first contact named `Relay`
  (`/msg/contacts.csv`, also edited in Messages > Contacts) whose mode is another
  one. With one such contact per side it works in both directions, whichever
  mode the radio listens in.
- From: POCSAG, RTTY, APRS, M17, mesh and every DMR format. To: POCSAG, APRS,
  M17 and every DMR format. RTTY has room for 20 characters, too few; mesh
  messages are relayed by the mesh itself, and M17 and mesh are one mode.
- The text becomes `>OK1ABC text`: the address of the sender, or the RIC of a
  page, comes first. It is cut to what the other mode carries.
- Not sent on: weather alerts, mesh acknowledgements, positions of other
  stations, and what came encrypted. With the encryption of texts on, contacts
  with a key are passed over, also if the key stands with another entry of the
  same address, and all of them if a line of the contacts cannot be read.

## One receiver

`gateway` (Off, Until off, Always) and `gateway_channel`: 0 to send on the
frequency in use, else the number of the memory channel to send on. DMR needs
such a channel, for its colour code and timeslot. For each message the radio

1. changes to the other mode or channel, and listens there until it is quiet in
   three looks; after 5 s it goes back and tries again later,
2. sends, as the messenger does (`smsTxRequest`),
3. goes back once the mode is done (`smsTxGeneration`), at the latest after
   30 s.

Meanwhile it hears nothing in its own mode: a message sent then is lost. Four
messages wait at most, each for two minutes.

The PTT, of the PC too, and recordings do nothing on that channel (`pttLocked` in
the configuration of the rtx). The press brings the channel of the user back, and
held on it transmits there, in modes that take a PTT already down.

Nor is anything else sent there but the message of the gateway: packets of the
PC, of a file transfer, of the network tools and of a game, KISS frames, messages
of the mesh and beacons wait for the channel of the user. Answers to what is
heard there are not sent at all.

The channel of the user is put back at once, before anybody else uses, keeps or
saves it (`state_ownChannel()`): at a key press, the start of a scan, a change
of the side of the dual watch, a command of the PC or of a script that changes
the channel or sends a message, when the settings are read again and at the
power-off. A message being sent then is cut off and dropped, one that was not
begun is tried again. DMR roaming and the dual watch of the standby wait. The
gateway does not leave while a message of the user waits or a satellite is
followed.

## Limits

Those of the parrot, from one budget (parrot.md, `core/relay_tx.h`): every TX
inhibit, scan, scope and dual watch keep it from changing the mode and from
sending; `relay_time` and `relay_share` hold.

## Loops

- A text that begins with `>`, an address and a space comes from a gateway and
  is never sent on: one gateway on the way, no more.
- A gateway of another make may write otherwise: a text that contains one sent
  on in the last 10 minutes (6 characters or more) is not sent on, nor the same
  text from the same sender, as when a pager message is repeated.
- Messages with the own ID or callsign as the sender are not sent on.

## Code

`core/gateway.h`: the UI hands over what it puts in the inbox, the host link
thread does the rest. Its state is on the heap while it is on.
`tests/unit/gateway.cpp`.
