<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Mesh text messaging

Plan item 20. Our own design: a small flood-routing layer that carries
short text over any of the data modes, so a message can cross radios that
do not hear each other. Nothing in it is taken from another project; the
numbers are choices, not measurements ("verify on radio").

## Scope

- Pure logic in `core/mesh.[ch]`: frame codec, duplicate cache, relay and
  acknowledgement decisions. No hardware, no clock, no random source of
  its own: all four come in through `struct mesh_ops`.
- A data mode (RTTY, APRS, M17 packet, ...) joins by providing the ops
  table and carrying the frame bytes as an opaque payload. This branch
  ships the layer, its settings and its tests; binding a mode is
  described under "M17 binding".

## Frame

Binary, 11 byte header, text, CRC. Carried as a payload by the mode (a
mode that needs printable text wraps it, e.g. base64).

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | version (bits 7-4, 1) and flags (bits 3-0) |
| 1 | 1 | hop limit left TTL (bits 7-4), hops taken (bits 3-0) |
| 2 | 3 | source id, 24 bit, big endian (DMR-ID range) |
| 5 | 3 | destination id, 0xFFFFFF broadcast |
| 8 | 2 | sequence number, big endian, per source |
| 10 | 1 | text length, 0 to 48 |
| 11 | n | text (ACK frames: the acknowledged sequence, 2 bytes) |
| 11+n | 2 | CRC-16/CCITT of everything before, big endian |

Flags: bit 0 ACK request, bit 1 ACK. A frame with another version, a bad
CRC, a length mismatch or TTL/hops above 7 is dropped.

Message id = (source, sequence). The sequence increments per message
sent and wraps at 65536. Relays change TTL (-1), hops (+1) and the CRC
only; the id is never changed. There is no authentication: any station
can forge a source, as on any unencrypted amateur mode.

## Limits

| Item | Value |
|---|---|
| Text | 48 bytes (fits the 67 character Messages entry after truncation) |
| Frame | 61 bytes at most |
| Hop limit | 1 to 7, setting `mesh_ttl`, default 3 |
| Duplicate cache | 16 (source, sequence) entries, oldest replaced |
| Relay queue | 4 frames; a fifth is dropped |

RAM: the whole state is one `struct mesh` (about 0.4 kB), allocated when
the mode starts and freed when it ends.

## Receive decisions (`mesh_receive`)

1. Decode and verify; drop on error.
2. Source is our own id: drop (heard our own frame come back).
3. (source, sequence) in the cache: drop, and cancel a queued relay of
   the same id (somebody else relayed it already: suppression).
4. Insert into the cache.
5. Destination is us, or broadcast: deliver to the UI with its hop count
   (`hops`). If it is addressed to us, asks an ACK and `mesh_ack` is on,
   queue an ACK frame back to the source (a new message with its own
   sequence, destination the source, flag ACK, text the acknowledged
   sequence). An ACK addressed to us is delivered with the ACK flag.
6. Destination is not us, or broadcast: if `mesh_relay` is on and
   TTL > 0, queue a copy with TTL-1, hops+1 and a due time of
   now + 500 ms + random(0..2000 ms). Unicast to us is never relayed.

## Transmit (`mesh_poll`, `mesh_send`)

- `mesh_send` follows the existing send flow: it builds the frame, enters
  it in the cache (so our echo is ignored) and calls `ops->send` at once.
- `mesh_poll` is called by the mode's thread about every 100 ms. It sends
  every queued relay whose time has come, one per call, so the call stays
  enter-do-one-thing-exit.
- Both ask `ops->tx_allowed` first (txDisable clear, channel not busy). A
  relay refused is retried after another random backoff, three times at
  most, then dropped; `mesh_send` returns -EBUSY.

## Settings (append-only, `settings_t` end)

| Setting | Default | Meaning |
|---|---|---|
| `mesh_relay` | off | rebroadcast frames of other stations; transmits |
| `mesh_ack` | off | answer ACK requests addressed to us; transmits |
| `mesh_ttl` | 3 | hop limit of our own messages, 1 to 7 |

Relay and ACK transmit, so they default off and never bypass txDisable.

## Airtime

61 bytes is 0.41 s at 1200 baud, 0.05 s at 9600. A flood sends each
message once per relay station in range, so with N relaying stations the
channel carries up to N+1 copies. The backoff window (2 s) is five times
the longest frame at 1200 baud so that most relays hear an earlier one
and cancel theirs. Keep TTL low and relays few on a busy channel.

## M17 binding

The M17 text message (Packet Mode, 64 printable characters) carries it:

- A frame is wrapped as `~M` plus base64 without padding
  (`mesh_wrap`/`mesh_unwrap`), so at most 45 bytes: a text of 32 bytes.
  The M17 destination is empty (everybody).
- `OpMode_M17` owns the `struct mesh` (heap, from `enable()` to
  `disable()`), gives it the settings every update and a `mesh_ops`:
  `send` stores the wrapped text, `random` is rand() xor the tick,
  `tx_allowed` is txDisable clear, no message being sent or queued, no
  signal heard, `deliver` fills the received-message status.
- Received M17 texts starting with `~M` go to `mesh_receive`, others to
  the Messages inbox as before. `mesh_poll` runs on every RX update; a
  frame sent asks the existing text-message request, so it goes out
  through the same OFF to TX path as a typed message.
- The station id is the own DMR ID; with none set, relay and ACK stay off.

## Messages UI

- Messages > New Message > "Mesh (M17)": recipient is a station ID, or
  16777215 for everybody; a unicast asks an acknowledgement. Text up to
  32 characters.
- From the PC: `HOSTLINK_CMD_SEND_SMS` with transport 13 and the station ID
  (`rtxctl.py mesh ID TEXT`, the companion app). -EINVAL for a bad ID or
  text, -EADDRNOTAVAIL without an own DMR ID.
- Received mesh messages are in the inbox as "Mesh from <id>" (history
  transport 13), the text followed by " (Nh)" when it made N hops. An
  acknowledgement shows as "ACK of #n (Nh)".
- Messages menu: "Mesh relay", "Mesh ACK", "Mesh hops" (the settings).

## Callsigns

Frames carry IDs only. The sending radio turns a callsign into the ID before
it sends (`core/callsign_id.[ch]`); nothing is asked over the air.

1. Contacts of the messenger with the mode mesh or a DMR format, whose name is
   the callsign, alone or before a space ("OK1ABC Eva").
2. Private DMR contacts of the codeplug, by their name in the same way.
3. The user database `/db/users.bin`. It is sorted by ID, so all of it is read;
   how long a large one takes on the radio is not measured.

The first source that knows the callsign answers. Two IDs in one source are
an error (`-EEXIST`): many operators have several, and the radio cannot know
which one is switched on. A contact settles it. An unknown callsign is
`-ENOENT`. Nothing is sent in either case.

- On the radio: `#` while the recipient is typed changes to letters; Enter
  looks the callsign up and puts the ID in its place, or says "Callsign
  unknown" or "Has several IDs".
- Host link: `HOSTLINK_CMD_SEND_SMS` with transport 13 and the number 0: the
  text starts with the callsign and a NUL. `rtxctl.py mesh OK1ABC TEXT`, the
  companion app.

## Open

- Relay timing, the 32 character text and the M17 packet airtime need
  radio checks. Nothing was transmitted.
