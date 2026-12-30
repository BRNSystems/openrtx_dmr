<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# IP over DMR

IP packets between radios as DMR packet data (ETSI TS 102 361-1 and
102 361-3), SAP 4, up to 500 bytes. The air side is `dmr_data`; this file is
about what carries the packets to a computer.

## Stage 1: `rtxctl.py tun`

```
sudo scripts/rtxctl.py mode dmr
sudo scripts/rtxctl.py tun                # until Ctrl-C
ping 12.35.55.253                         # radio 2308093
```

A TUN interface (`dmr0`) on a Linux PC. No firmware is involved beyond the
host link commands SEND_DMR_DATA and STATUS and the DMR data event.

* Addresses: radio N is 12.N, its ID written as three octets, in the network
  12.0.0.0/8. The interface gets the address of the radio's own ID. While it
  is up, hosts of the real 12.0.0.0/8 cannot be reached from that PC.
* MTU 500. IPv6 is turned off on the interface.

### What is transmitted

Every packet sent goes on the air, so the script drops more than a router
would:

* only packets to one radio (ID 1 to 16776415) are sent, as individual calls;
* a talkgroup is sent to only when named: `--group 91` sends packets for
  12.0.0.91 as group calls;
* broadcast (12.255.255.255 is the all call), multicast, IPv6, other
  networks and the radio's own address are dropped;
* before each packet the channel must be quiet: the level under the squelch
  in two looks in a row, 0.2 s apart. After `--wait` seconds (10) the packet
  is dropped; `--wait 0` sends at once. Firmware whose STATUS has no squelch
  level is refused, unless with `--wait 0` or `--rx-only`;
* `--queue` packets (8) wait for the air, further ones are dropped;
* `--rx-only` never transmits;
* `--confirmed` sends the packets to single radios as confirmed data (stage
  2), `--rate` sets the rate of the blocks.

Received packets reach the PC when sent to the radio's own ID or to a
talkgroup.

### Limits

A burst every 60 ms at rate 1/2 is about 200 bytes/s (computed, not
measured). Ping and UDP work with long timeouts; TCP crawls, since each
acknowledgement turns the radio round.

### Tests

`scripts/test_rtxctl.py`: the filter, the queue, the wait for the channel;
and `TunDriver`, pings of 84 and 500 bytes and a broadcast through the
kernel's TUN driver in a user namespace, with a simulated peer. On the air
between two radios: not tested.

## Stage 2: confirmed data, rates 3/4 and 1

Sources: ETSI TS 102 361-1 8.2, 9.2, 9.3 and B.3, TS 102 361-3 5.4, read
through RadioFoundry `docs/spec/dmr-data.md` 12 and `modem-hrc6000.md` (MIT,
prose; <https://github.com/RadioFoundry/RadioFoundry>), whose measurements
with a MOTOTRBO radio and BrandMeister also gave the choices below. Checked
against captured blocks and headers of ok-dmrlib.

### On the air

| Rate | Data type | Bytes a burst | Confirmed | Error correction |
|---|---|---|---|---|
| 1/2 | 7 | 12 | 10 | BPTC |
| 3/4 | 8 | 18 | 16 | trellis |
| 1 | 10 | 24 | 22 | none |

* A confirmed packet: data header with format 3, the answer bit, the number
  of blocks in this transmission, a 3-bit send sequence number and a flag
  for the first try; then blocks of a 7-bit serial number, a CRC-9 over the
  user data and the serial number (its mask gives the rate), and user data.
  The last block ends with the CRC-32 of the packet.
* On simplex a terminator with link control ends the transmission; through a
  repeater nothing does.
* The answer: a response header with class, type and sequence number. A
  selective one has a rate 1/2 block of 64 flags, a set bit for each block
  received, and a CRC-32.

### Sender (`protocols/data/dmr_arq.h`)

One packet at a time, 4 transmissions at most, 3 s for each answer.

| Answer | Next |
|---|---|
| received | done |
| selective | the missing blocks |
| CRC, format or memory error, or none | the whole packet, not as a first try |
| out of sequence | the whole packet, new under the number asked for |
| undeliverable, not allowed | failed |

An answer to an earlier try is ignored while another is on its way, unless
it says that all was received. Sequence numbers are kept for the last 4
radios; a new one starts from the clock, so that a radio which remembers us
from before a restart does not take the first packet for a repeat.

### Receiver (`protocols/data/dmr_data.h`)

* Blocks go to the place their serial number gives; those whose CRC-9 or
  rate is wrong are dropped. The packet ends with the announced number of
  blocks, or 300 ms after the last one heard.
* All blocks and the CRC-32 right: received. Blocks missing: selective, and
  the blocks are kept for the next try. No good block, or the CRC-32 wrong:
  CRC error.
* The answer goes out 120 ms after the last block, once the terminator of
  the sender is over, and only with the setting `dmr_data_ack` (Settings >
  DMR Extras > Data ack, off by default: it transmits by itself), to packets
  for our own ID, and never with TX inhibited.
* The same packet again within 20 s (source, destination, sequence number
  and CRC-32) is answered but not passed on: our answer was lost.
  BrandMeister numbers every packet 0, so the number alone does not tell.
* Text messages and positions are read from confirmed packets too.

### Rates sent

`rtxctl.py` picks 3/4 for confirmed packets and 1/2 for others: a MOTOTRBO
radio refuses the opposite pairs. Text messages, positions and file
transfers stay unconfirmed at 1/2.

| 500-byte packet | Blocks | Time |
|---|---|---|
| unconfirmed 1/2 | 42 | 2.6 s |
| confirmed 3/4 | 32 | 2.0 s |
| confirmed 1 | 23 | 1.5 s |

(60 ms a burst with header and terminator, without the answer; computed.)

### Tests

`tests/unit/dmr_confirmed.cpp`: CRC-9, blocks, header and acknowledgment
equal captured ones; every length at every rate; lost, damaged and repeated
blocks; sender and receiver over a channel that loses one burst in ten.
`tests/unit/dmr_opmode.cpp`: `OpMode_DMR` with a simulated link layer and
peer.

**Not tested on the air**: whether the HR_C6000 sends and receives 18 and 24
byte blocks as documented, and whether a radio back from TX hears an answer
that starts in the next frame (RadioFoundry had to change that on its own
radios; ours answer later, others may not).
