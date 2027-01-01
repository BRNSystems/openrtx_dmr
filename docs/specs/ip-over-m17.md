<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# IP over M17

IP packets between radios as M17 packets (`CONFIG_M17_IP`; user, 2026-12-30).
What carries [IP over DMR](ip-over-dmr.md) to a PC works in an M17 channel
too: USB Network, `rtxctl.py tun`, ping, packets heard and file transfer.

Source: M17 specification 3.0.0 (draft of November 2025), section 3.6 and
table 3.5: packet mode, protocol identifier 0x04 for IPv4.

## Behaviour

- Radio N has the address 12.N, N being its **DMR ID**, in M17 as well. Without
  one nothing is sent. The callsign has no form of an address.
- The link setup frame carries the own callsign and the destination `ALL`: the
  sender knows the other's number, not its callsign. Receivers choose by the IP
  address. Channel access number and the M17 receive settings apply as to texts.
- Packets up to 500 bytes, as in DMR, although M17 would carry 822.
- A packet is sent once, or until the other radio has it with "USB net TX:
  Confirmed" and `send-data --confirmed`: see Confirmed packets.
- What may be sent, and when, is as in DMR: the setting USB net TX (off by
  default), the quiet channel, the TX inhibits.
- Received packets go to the PC, the tools and the file transfer. Only packets
  whose IP header is whole and whose addresses are 12.N, or 225.N for a
  talkgroup.
- File transfer packets are no IP packets by themselves. In M17 they travel in
  UDP, port 50711. Only between radios: `rtxctl.py file-send` and `file-recv`
  stay with DMR.

## Confirmed packets

M17 has none; these are our own, between radios with this firmware. Other
radios ignore them, or read them as a normal packet with a wrong CRC.

- The Payload bits of TYPE (12 to 15) are 8 plus the number of the speed, 8
  alone for frames as M17 has them ([m17-fast.md](m17-fast.md)). The META field
  of the link setup frame then has a block:

  | Byte | Content |
  |---|---|
  | 0 | 0xA1: data, 0xA2: answer |
  | 1 | number of the packet |
  | 2-4 | DMR ID of the sender |
  | 5-7 | DMR ID of the receiver |
  | 8 | frames of the packet |
  | 9-13 | bit N: frame N follows, or was received |

- The answer is a link setup frame without packet frames, 100 ms after the end
  of the transmission. It is given only with Settings > DMR Extras >
  Data ack (`dmr_data_ack`, off by default), as in DMR.
- Then only the missing frames are sent. Four transmissions at most; without an
  answer in 1.5 s the same frames go again.
- A frame has no CRC of its own. One with more than 3 % of its bits corrected
  counts as lost. If the CRC of the packet fails, the frames that needed the
  most correction are asked again.
- An answer lost makes the sender repeat; the receiver only answers again.
- The packets of the USB network waiting for the same radio, six at most, go
  together and are confirmed by one answer: a bundle. Those that do not fit at
  the speed chosen go with the next one. If it fails, the PC is told for each.

A bundle is an M17 packet with the identifier RAW (0x00), its data 0x4F 0xC6
and then for each packet:

| Bytes | Content |
|---|---|
| 1 | identifier, as that of an M17 packet: IPv4, or RAW for a shorter one |
| 2 | length, big endian |
| 0- | the data |

It has up to 3024 bytes with identifier and CRC, and up to 40 frames, 33 of
those of M17. So at normal speed only short packets share one.

Code: `protocols/M17/PacketArq.hpp`, `protocols/M17/Bundle.hpp`; tests
`M17_arq.cpp`, `M17_bundle.cpp`. Two emulators, 5x, six packets of about 470
bytes: 28 frames in one transmission, all six the same after it, and with two
frames damaged the answer names those two. Not tested on the air.

## Shorter packets

With Settings > DMR Extras > UDP compress (`dmr_udp_compress`, off by default)
IP packets are made shorter, if that saves anything. Of our own: other radios
ignore them. Every radio with this firmware reads them, whatever its setting.

An M17 packet with the identifier RAW (0x00):

| Byte | Content |
|---|---|
| 0-1 | 0x4F 0xC5 |
| 2 | bit 0: contents compressed, bit 1: short UDP headers |
| 3-5 | DMR ID of the sender |
| 6-8 | DMR ID of the receiver |
| 9- | the packet |

- Short UDP headers are those of DMR ([ip-over-dmr.md](ip-over-dmr.md)): 5 to 9
  bytes instead of 28. With the 9 above, 10 to 14 bytes are saved.
- Compressed contents: a byte of flags before each eight items, highest bit
  first. 0: a byte as it is. 1: two bytes, big endian, 9 bits how far back less
  one, 7 bits how many bytes less 3. A copy may reach into itself. It works
  within one packet: text gets 8 to 10 % shorter, measured on files of this
  repository in pieces of 240 bytes. Compressed files such as pictures stay as
  they are.
- Text messages are not compressed: other M17 radios have to read them.

Code: `core/pack.h`, `protocols/data/net_pack.h`; test `net_pack.cpp`, with
damaged data under the address sanitizer. Not tested on the air.

## Speed

As the M17 specification has it; [faster frames](m17-fast.md) are a setting.
Calculated, not measured on the air. 25 bytes in 40 ms, after 50 ms of
switching on, 160 ms of preamble and 40 ms of link setup, then 40 ms of end.

| Packet | M17 | DMR, rate 1/2, sent once |
|---|---|---|
| 64 bytes | 0.41 s | 0.42 s |
| 500 bytes | 1.13 s | 2.6 s |

## Code

| File | Task |
|---|---|
| `protocols/M17/Packet.hpp` | a packet: identifier, data, CRC, its frames, both ways |
| `protocols/M17/SmsPacket.hpp` | texts, on top of it |
| `protocols/data/dmr_udp.h` | `dmrUdp_readIp()`: checks an IP packet, gives sender and receiver |
| `protocols/M17/PacketArq.hpp` | confirmed packets: what to send again, what is there |
| `rtx/OpMode_M17.cpp` | takes packets from host link, USB Network, file transfer and tools; hands out the received ones |
| `rtx/rtx.h` | `rtx_carriesIp()`: the modes this works in |

The queues and the packet format towards them are those of the DMR data mode.

## Tests

- `M17_sms.cpp`: packets of every length there and back, damaged, out of order;
  `dmr_udp.cpp`, `netbridge.cpp`, `dmr_net.cpp`.
- Emulator, 2026-12-30: a ping of 128 bytes sent by the host link, its baseband
  decoded by `m17_replay_tool`, then played to a second emulator, which answered
  it; the answer decoded again.

- `M17_arq.cpp`: lost frames, lost answers, a wrong CRC, a silent radio. In the
  emulator, 2026-12-30, at normal speed, 2.6x and 5x: with frames of the
  baseband replaced by noise, the answer names just these. The whole exchange,
  with the frames sent again, ran only in the unit test.

- On the air at 433.5 MHz, 2026-12-31, with a pager: pings of 32 bytes, 10 of 13 and
  later 19 of 24 answered by the radio, about 620 ms; the radio's own pings 6 to 7
  of 10.

- Web pages between two virtual radios, 2027-01-01: [m17-test-net.md](m17-test-net.md).

**Not tested**: confirmed packets, bundles and shorter packets on the air; the CPU
load on the radio while receiving.

## Open

- Preamble of 160 ms instead of the 40 ms of the specification: a setting now
  ([m17-fast.md](m17-fast.md)). Whether 40 ms are enough is to be tried between
  two radios.
