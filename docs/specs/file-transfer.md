<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# File Transfer and Zone Share

Plan item 6. A file of the radio's file system goes to another radio over
the DMR data packets that already exist (protocols/data/dmr_data.h), is
saved there under `/inbox/`, and a zone with its channels travels the same
way as a CSV file the receiver imports. Our own protocol, written from the
need: stop and wait with a CRC per chunk and one over the whole file.
In an M17 channel the same packets travel by [IP over M17](ip-over-m17.md); the
chunk engine does not know the transport.

## Behaviour

### Sending

- Files > a file > **Send file (TX)**: type the destination DMR ID (the
  messenger's last destination is the default), confirm with Enter. The
  radio must be on a DMR or M17 channel; otherwise the answer is "Needs DMR or
  M17" and nothing is sent. Nothing transmits before that confirmation,
  and `txDisable` and a missing own DMR ID refuse the transfer.
- A progress screen shows the file, the peer, chunks done of the total, a
  bar and the retries. Esc cancels (the receiver drops the part file after
  its timeout).
- Files > a folder (hold `#` or Enter on files) > **Zone to file** writes
  the current zone (the bank selected on the main screens) as
  `/share/<zone>.zone.csv`, created if missing, so it can be sent like any
  file (see Zone share).
- Host link, `HOSTLINK_CMD_XFER` (0x6D): `rtxctl.py xfer-send DST PATH`
  (the radio sends a file of its file system, it transmits),
  `xfer-status`, `xfer-cancel`, `zone-export N`, `zone-import PATH`. The
  older `file-send` / `file-recv` drive the radio's modem from the PC with
  the same wire format.

### Receiving

- Setting `file_rx` (Settings > Radio > File transfer > File receive, default **Off**) lets the radio
  accept files and answer with ACKs. Answers are transmissions: off means
  the radio never answers a data packet.
- Only on a DMR or M17 channel, only private calls to the radio's own ID, one
  transfer at a time. A start from another sender while one runs is
  ignored.
- Files go to `/inbox/<name>`; the name is the sender's, cleaned: only
  letters, digits and `._-` stay, other characters become `_`, a leading
  `.` becomes `_`, at most 40 characters. A name that exists gets `-1`,
  `-2` ... before the extension. The data is written to `<name>.part` and
  renamed when the whole file's CRC matches.
- The size limit is 64 KiB and the free space of the volume minus 16 KiB.
  A file above either is refused with an abort.
- A transfer with no chunk for 60 s is dropped and its `.part` deleted.
- When a file is complete the radio shows "Received <name>" (from the main
  screens at once, else when the user returns to them) and keeps it in
  `/inbox/`. A `.zone.csv` file gets an **Import zone** action in Files.

### Wire format

One DMR data packet, SAP proprietary (0x09), unconfirmed, private call
(the DMR layer has its own CRC-32 over the packet). Payload, little endian:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | magic `RF` |
| 2 | 1 | type: 0 data, 1 ack, 2 nak |
| 3 | 2 | transfer id (sender's random number) |
| 5 | 2 | chunk index |
| 7 | 2 | chunk count (chunk 0 included) |
| 9 | 2 | CRC-16/CCITT (`crc_ccitt`) of bytes 0..8 and the payload |
| 11 | n | payload, data chunks only |

- Chunk 0 is the start: size (4), CRC-32 of the whole file (4, IEEE,
  `crc_ieee32`), then the name. Chunks 1 to count-1 carry 240 bytes of the
  file each, the last one the rest. An empty file has count 1.
- ACK: the chunk index acknowledged, no payload. The ACK of the last chunk
  is sent after the whole file was checked and renamed.
- NAK: chunk index to send again (bad chunk CRC), or 0xFFFF: the transfer
  is over, the receiver drops it (file CRC or size wrong, no space, name
  refused, write error).
- A chunk before the one expected (the ACK was lost) is acknowledged again
  and not written again; one after it is ignored. This includes the last chunk
  for 60 s after the file was saved.
- The sender sends chunk i, waits for its ACK up to 10 s from when the
  packet was handed to the radio, sends it again up to 5 times, then fails.
  A NAK for the chunk sends it at once; a NAK 0xFFFF fails the transfer.
- ACK, NAK and data of other transfer ids or peers are ignored.

Not decided, so settings or notes: the chunk size and timeout are constants
(verify on the radio: a 240 byte chunk is about 23 bursts, 1.4 s on air);
confirmed data (ETSI 102 361-1 selective retransmission) is not used.

### Files for many radios

- Files > a file > **Send to group (TX)**: type the talkgroup, confirm. All
  radios in reach with `file_rx` on save the file, on a DMR or M17 channel.
  None of them transmits, so none can ask for a lost packet: the sender adds
  spare pieces. Setting `share_spare` (Settings > Radio > File transfer > Group
  spare): 25, 50 (default) or 100 % more, at least two for each block.
- Host link: operation 5 of `HOSTLINK_CMD_XFER`: talkgroup (4), percent (1),
  path; `rtxctl.py xfer-send 91 PATH --group --spare 50`.
- What is sent: size (4), CRC-32 of the file (4), length of the name (1), the
  name, then the file, all cut in pieces of 240 bytes, zeros after the end. 16
  pieces are a block, the last block has the rest. The name is protected as the
  file is; there is no start packet to miss.
- Packets are those above with type 3 to a talkgroup. The count is that of the
  pieces without spare ones; the chunk field is block * 32 + piece, spare
  pieces from 16 on.
- Spare piece S is the sum over the pieces I of the block of piece I times
  1 / ((16 + S) xor I), in GF(256) with the polynomial 0x11D: a Cauchy matrix.
  Any pieces, as many as the block has, give the block back.
- The receiver holds one block, 3840 bytes on the heap from the first packet
  until `file_rx` is off. It gives up when a packet of a later block comes
  before the block is whole, and after 60 s without a packet. A radio switched
  on after the first block gets nothing of that transmission.
- A long fade can take more than the spare pieces of a block: blocks are sent
  one after the other, not mixed.
- With the fast formats of M17 several pieces go in one transmission.

### Zone share

- Export: `<zone>.zone.csv`: a first line `#zone,<name>`, then the
  channels.csv header and one line per channel of the zone, numbered 1..n
  in zone order. The columns are those of `/config/channels.csv`; `contact`, `scan_list` and
  `group_list` are written empty and ignored on import (their indices mean
  something only in the sender's codeplug).
- Import (`zoneShare_import`): each line becomes a channel: an identical
  channel already in the codeplug is reused, otherwise the first free
  channel slot takes it. Then a zone of the file's name is made from those
  channels: a zone of that name is rewritten, otherwise the first free zone
  slot is used. Nothing else in the codeplug changes. The answer says
  channels added, reused, skipped and the zone slot.

## Interfaces

- `protocols/data/filexfer.h`: `struct filexferTx`, `struct filexferRx`,
  the chunk codec, the I/O table (`struct filexferIo`: read for the
  sender; open, write, close for the receiver).
- `protocols/data/fileshare.h`: both sides of a file for many;
  `core/erasure.h`: the spare pieces.
- `core/xfer.h`: the session between the UI thread and the rtx thread:
  `xfer_send`, `xfer_cancel`, `xfer_poll`, `xfer_status`, and for the rtx
  thread `xfer_rxPacket`, `xfer_takeTx`, `xfer_txFailed`. Heap buffers are
  allocated when a send starts or the setting turns on, freed when both
  end.
- `core/zone_share.h`: `zoneShare_export`, `zoneShare_import`.
- `core/crc.h`: `crc_ieee32Update`.

## Hardware facts

- The rtx thread never touches the file system: it hands packets through
  two one-slot mailboxes under a mutex; the UI thread (`xfer_poll`, from
  the UI loop, outside the state lock) does all file I/O.
- DMR data bursts are 60 ms; a 500 byte packet is 43 blocks (dmr_data.h).

## Edge cases

- File system not mounted: -ENODEV. Sender's file changes while sending:
  the final CRC fails on the receiver, which aborts.
- Two chunks in flight cannot happen (stop and wait).
- The receiver's own ACK is only sent while TX is allowed; with `txDisable`
  the data packet's refusal is reported to the sender at once as a failed
  send ("TX disabled").

## Tests

Catch2: chunk codec and CRC, a loopback of a sender and a receiver engine
with a lossy link (dropped, corrupted, duplicated packets) over memory
files; the session loopback over the real emulated file system; zone share
export and import; the CRC-32 vector.

Files for many: any mix of pieces and spare ones, random and damaged packets
with the address sanitizer, the session with a quarter of the packets lost. Two
emulators, M17 5x, 6000 bytes, 50 %: 9.4 s of signal, whole with 17 of its
40 ms slots damaged. Not tested on the air.

## Isolation

`CONFIG_FILE_TRANSFER` (hwconfig.h; needs CONFIG_FILE_BROWSER and, for the
air path, CONFIG_DMR). Commits: spec, crc, protocol engine, session, zone
share, setting, rtx, ui, host link, docs.

## Open

- Resume of an interrupted transfer; several files at once; compression.
- Radio check: chunk size and timeout on the air; TX approval needed for
  any send and for ACKs.
